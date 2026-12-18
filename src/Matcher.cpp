#include "Matcher.h"

#include "Relationships.h"
#include "Rules.h"
#include "Settings.h"

namespace SNCasual
{
    std::vector<RE::Actor*> Group::Actors() const
    {
        std::vector<RE::Actor*> out;
        out.reserve(members.size());
        for (const auto& m : members) {
            out.push_back(m.actor);
        }
        return out;
    }

    bool Group::HasPlayer() const
    {
        return std::any_of(members.begin(), members.end(), [](const Candidate& c) { return c.isPlayer; });
    }

    bool Matcher::GroupAllowed(const std::vector<const Candidate*>& a_members)
    {
        const auto& f = Settings::Get().filters;
        std::int32_t males = 0;
        std::int32_t creatures = 0;
        std::int32_t humanMales = 0;
        bool allSame = true;
        bool allFemale = true;
        bool allFuta = true;

        for (const auto* m : a_members) {
            const auto g = m->gender;
            if (SexLab::IsMaleLike(g)) {
                ++males;
            }
            if (m->isCreature) {
                ++creatures;
            } else if (g == SLGender::kMale || g == SLGender::kFuta) {
                ++humanMales;
            }
            if (g != a_members.front()->gender) {
                allSame = false;
            }
            if (g != SLGender::kFemale) {
                allFemale = false;
            }
            if (g != SLGender::kFuta) {
                allFuta = false;
            }
        }

        if (creatures > 1) {
            return false;  // one creature per scene, as in ABMM
        }
        // Jealous followers: a group with a follower holds only the player and followers.
        if (Settings::Get().participants.followersPlayerOnly && a_members.size() >= 2 &&
            std::ranges::any_of(a_members, [](const Candidate* m) { return m->isFollower; })) {
            const bool hasPlayer = std::ranges::any_of(a_members, [](const Candidate* m) { return m->isPlayer; });
            const bool othersOk = std::ranges::all_of(a_members, [](const Candidate* m) { return m->isPlayer || m->isFollower; });
            if (!hasPlayer || !othersOk) {
                return false;
            }
        }
        if (a_members.size() >= 2 && (f.respectMarriage || f.respectOrientation)) {
            for (const auto* m : a_members) {
                if (m->isPlayer || m->isCreature) {
                    continue;  // the player's choices are their own; creatures have no stats
                }
                // Married NPCs (vanilla marriages) pair only with their spouse.
                if (f.respectMarriage && Rules::IsMarried(m->actor)) {
                    for (const auto* o : a_members) {
                        if (o != m && !Rules::AreSpouses(m->actor, o->actor)) {
                            logger::debug("{} is married and {} is not their spouse", m->actor->GetDisplayFullName(), o->actor->GetDisplayFullName());
                            return false;
                        }
                    }
                }
                // Orientation from SexLab's sexuality stat; a desperate NPC may experiment when allowed.
                if (f.respectOrientation && SexLab::Found() && !(f.orientationExperiment && m->desperate)) {
                    for (const auto* o : a_members) {
                        if (o != m && !o->isCreature && !Rules::OrientationAllows(m->gender, m->sexuality, o->gender)) {
                            logger::debug("{} (sexuality {}) is not interested in {}", m->actor->GetDisplayFullName(), m->sexuality, o->actor->GetDisplayFullName());
                            return false;
                        }
                    }
                }
            }
        }
        if (creatures == 1 && f.noCreaturesWithMales && humanMales > 0) {
            return false;
        }
        if (a_members.size() >= 2) {
            if (f.skipSameSex && allSame) {
                return false;
            }
            if (f.noMultipleMales && males > 1) {
                return false;
            }
            if (f.femalesOnly && !allFemale) {
                return false;
            }
            if (f.futaOnly && !allFuta) {
                return false;
            }
        }
        return true;
    }

    Group Matcher::Solo(const Candidate& a_actor)
    {
        Group g;
        g.members.push_back(a_actor);
        g.solo = true;
        g.preferBed = false;
        return g;
    }

    std::vector<Group> Matcher::FindGroups(const ScanReport& a_scan, std::mt19937& a_rng, std::size_t a_maxGroups,
        const std::function<bool(RE::FormID, RE::FormID)>& a_barred, std::int32_t a_maxSize)
    {
        auto barred = [&](const Candidate* a, const Candidate* b) { return a_barred && a_barred(a->id, b->id); };
        const auto& s = Settings::Get();
        std::vector<Group> groups;
        std::vector<const Candidate*> pool;
        for (const auto& c : a_scan.eligible) {
            if (c.Aroused()) {
                pool.push_back(&c);
            }
        }
        if (pool.size() < 2) {
            return groups;
        }

        // Relationship comes first: actors with the strongest bond to someone nearby
        // act first and get a higher chance. Random order only breaks ties.
        std::unordered_map<RE::FormID, std::int32_t> bestRank;
        auto rankBetween = [&](const Candidate* a, const Candidate* b) {
            return Relationships::EffectiveRank(a->actor, b->actor);
        };
        // Partners have to see each other (both ways), so each knows the other is there and aroused.
        // Phase 4 (SkyrimNet) builds on this: both must see each other and be aware the other is aroused.
        // Called only after the cheap checks (used, distance, rank); cached per pair for this poll.
        std::unordered_map<std::uint64_t, bool> losCache;
        auto seeEachOther = [&](const Candidate* a, const Candidate* b) {
            if (!s.participants.requireLineOfSight) {
                return true;
            }
            const auto lo = std::min(a->id, b->id);
            const auto hi = std::max(a->id, b->id);
            const auto key = (static_cast<std::uint64_t>(lo) << 32) | hi;
            if (auto it = losCache.find(key); it != losCache.end()) {
                return it->second;
            }
            bool unused = false;
            const bool sees = a->actor->HasLineOfSight(b->actor, unused) && b->actor->HasLineOfSight(a->actor, unused);
            if (!sees) {
                logger::debug("No line of sight between {} and {}", a->actor->GetDisplayFullName(), b->actor->GetDisplayFullName());
            }
            losCache.emplace(key, sees);
            return sees;
        };
        for (const auto* a : pool) {
            std::int32_t best = -5;
            for (const auto* b : pool) {
                if (a != b && b->position.GetDistance(a->position) <= s.location.scanRadius) {
                    best = std::max(best, rankBetween(a, b));
                }
            }
            bestRank[a->id] = best;
        }
        std::shuffle(pool.begin(), pool.end(), a_rng);
        // Desperate initiators (AI-driven: turned down before) go first, then relationship.
        std::stable_sort(pool.begin(), pool.end(), [&](const Candidate* a, const Candidate* b) {
            if (a->desperation != b->desperation) {
                return a->desperation > b->desperation;
            }
            return bestRank[a->id] > bestRank[b->id];
        });
        auto minRankFor = [&](const Candidate* c) {
            return s.participants.minRelationshipRank - (c->lessPicky ? 1 : 0);
        };

        std::unordered_set<RE::FormID> used;
        std::uniform_real_distribution<float> roll(0.0f, 100.0f);
        const auto maxSize = a_maxSize >= 2 ? std::min(a_maxSize, s.participants.maxParticipants) : s.participants.maxParticipants;

        for (const auto* initiator : pool) {
            if (groups.size() >= a_maxGroups) {
                break;
            }
            if (used.contains(initiator->id)) {
                continue;
            }
            const auto initiatorBest = bestRank[initiator->id];
            if (initiatorBest < minRankFor(initiator)) {
                continue;  // nobody nearby they like enough
            }
            const float chance = s.arousal.baseChance +
                                 s.participants.relationshipChanceBonus * static_cast<float>(std::max(0, initiatorBest)) +
                                 s.ai.chancePerLevel * initiator->desperation;
            if (const float r = roll(a_rng); r >= chance) {
                logger::trace("{} rolled {:.0f} vs {:.0f}%: no", initiator->actor->GetDisplayFullName(), r, chance);
                continue;
            }
            if (Scanner::LocationBlocked(initiator->actor)) {
                logger::debug("{} won the roll but the location rules block scenes there", initiator->actor->GetDisplayFullName());
                continue;
            }

            // Partners: aroused, unused, close to the initiator, liked enough.
            std::vector<std::pair<const Candidate*, std::int32_t>> ranked;
            for (const auto* p : pool) {
                if (p == initiator || used.contains(p->id)) {
                    continue;
                }
                if (p->position.GetDistance(initiator->position) > s.location.scanRadius) {
                    continue;
                }
                const auto rank = rankBetween(initiator, p);
                if (rank < minRankFor(initiator) || barred(initiator, p)) {
                    continue;
                }
                ranked.emplace_back(p, rank);
            }
            if (ranked.empty()) {
                continue;
            }
            // Closest relationship first (lover, ally, confidant, friend...), then
            // most aroused, then nearest.
            std::sort(ranked.begin(), ranked.end(), [&](const auto& a, const auto& b) {
                if (a.second != b.second) {
                    return a.second > b.second;
                }
                if (std::abs(a.first->arousal - b.first->arousal) > 5.0f) {
                    return a.first->arousal > b.first->arousal;
                }
                return a.first->position.GetDistance(initiator->position) < b.first->position.GetDistance(initiator->position);
            });
            std::vector<const Candidate*> partners;
            for (const auto& [p, rank] : ranked) {
                partners.push_back(p);
            }

            // A pair first; each further member who qualifies joins only on a Group chance roll.
            std::vector<const Candidate*> members{ initiator };
            for (const auto* p : partners) {
                if (members.size() >= static_cast<std::size_t>(std::max(2, maxSize))) {
                    break;
                }
                // Everyone in a group must clear the relationship bar with, and see, each other.
                bool liked = true;
                for (const auto* m : members) {
                    const auto minRank = m == initiator ? minRankFor(initiator) : s.participants.minRelationshipRank;
                    if (Relationships::EffectiveRank(m->actor, p->actor) < minRank || barred(m, p) || !seeEachOther(m, p)) {
                        liked = false;
                        break;
                    }
                }
                if (!liked) {
                    continue;
                }
                members.push_back(p);
                if (!GroupAllowed(members)) {
                    members.pop_back();
                    continue;
                }
                if (members.size() > 2) {
                    const float r = roll(a_rng);
                    const bool grows = r < s.participants.groupChance;
                    logger::debug("Group roll for {} joining {}: {:.0f} vs {:.0f}% -> {}", p->actor->GetDisplayFullName(),
                        initiator->actor->GetDisplayFullName(), r, s.participants.groupChance, grows ? "joins" : "stays a pair");
                    if (!grows) {
                        members.pop_back();
                        break;
                    }
                }
            }
            if (members.size() < 2 || !GroupAllowed(members)) {
                continue;
            }

            Group g;
            std::vector<RE::Actor*> actors;
            for (const auto* m : members) {
                g.members.push_back(*m);
                actors.push_back(m->actor);
            }
            if (s.location.limitBystanders &&
                Scanner::CountBystanders(initiator->position, 1500.0f, actors) > s.location.maxBystanders) {
                continue;
            }
            // ABMM: NPC-only scenes look for a bed; scenes with the player play where they are.
            g.preferBed = s.location.preferBeds && !g.HasPlayer();
            for (const auto* m : members) {
                used.insert(m->id);
            }
            groups.push_back(std::move(g));
        }
        return groups;
    }
}
