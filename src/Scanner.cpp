#include "Scanner.h"

#include "Arousal.h"
#include "Rules.h"
#include "Settings.h"
#include "SkyrimNet.h"

namespace SNCasual
{
    namespace
    {
        bool InDialogue(RE::Actor* a_actor)
        {
            auto* topics = RE::MenuTopicManager::GetSingleton();
            if (!topics) {
                return false;
            }
            const auto speaker = topics->speaker.get();
            const auto last = topics->lastSpeaker.get();
            return (speaker && speaker.get() == a_actor) || (last && last.get() == a_actor);
        }

        bool EditorIdContains(const char* a_editorId, std::string_view a_needle)
        {
            if (!a_editorId) {
                return false;
            }
            std::string_view id{ a_editorId };
            return id.find(a_needle) != std::string_view::npos;
        }

        bool RaceExcluded(RE::TESRace* a_race, const std::vector<std::string>& a_list)
        {
            if (!a_race) {
                return false;
            }
            const char* edid = a_race->GetFormEditorID();
            if (!edid || !*edid) {
                return false;
            }
            for (const auto& name : a_list) {
                if (_stricmp(name.c_str(), edid) == 0) {
                    return true;
                }
            }
            return false;
        }

        // "Plugin.esp|0x123456" -> faction, or nullptr.
        RE::TESFaction* ResolveFaction(const std::string& a_ref)
        {
            const auto bar = a_ref.find('|');
            if (bar == std::string::npos) {
                return nullptr;
            }
            const auto plugin = a_ref.substr(0, bar);
            const auto idText = a_ref.substr(bar + 1);
            RE::FormID localId = 0;
            try {
                localId = static_cast<RE::FormID>(std::stoul(idText, nullptr, 16));
            } catch (...) {
                return nullptr;
            }
            auto* data = RE::TESDataHandler::GetSingleton();
            return data ? data->LookupForm<RE::TESFaction>(localId, plugin) : nullptr;
        }

        // Quest types whose packages mean "the story needs this NPC right now". Misc and None
        // quests are left alone: follower frameworks, SkyrimNet and schedule mods run there.
        bool IsStoryQuest(const RE::TESQuest* a_quest)
        {
            using T = RE::QUEST_DATA::Type;
            switch (a_quest->GetType()) {
            case T::kNone:
            case T::kMiscellaneous:
                return false;
            default:
                return true;
            }
        }

        // "QuestEditorID" or "Plugin.esp|0x123456" -> quest, or nullptr.
        RE::TESQuest* ResolveQuest(const std::string& a_ref)
        {
            const auto bar = a_ref.find('|');
            if (bar == std::string::npos) {
                return RE::TESForm::LookupByEditorID<RE::TESQuest>(a_ref);
            }
            RE::FormID localId = 0;
            try {
                localId = static_cast<RE::FormID>(std::stoul(a_ref.substr(bar + 1), nullptr, 16));
            } catch (...) {
                return nullptr;
            }
            auto* data = RE::TESDataHandler::GetSingleton();
            return data ? data->LookupForm<RE::TESQuest>(localId, a_ref.substr(0, bar)) : nullptr;
        }

        // Why an actor is busy with a quest, or nullptr.
        const char* QuestBusy(RE::Actor* a_actor, const std::vector<RE::TESQuest*>& a_skipped)
        {
            const auto* scene = a_actor->GetCurrentScene();
            const auto* package = a_actor->GetCurrentPackage();
            const RE::TESQuest* sceneQuest = scene ? scene->parentQuest : nullptr;
            const RE::TESQuest* packageQuest = package ? package->ownerQuest : nullptr;
            for (const auto* q : a_skipped) {
                if (q && (q == sceneQuest || q == packageQuest)) {
                    return "in a skipped quest";
                }
            }
            if (scene) {
                logger::debug("{} is in a scene of quest {}", a_actor->GetDisplayFullName(), sceneQuest ? sceneQuest->GetFormEditorID() : "?");
                return "in a quest scene";
            }
            if (packageQuest && IsStoryQuest(packageQuest)) {
                logger::debug("{} runs package {:08X} of quest {} ({:08X})", a_actor->GetDisplayFullName(), package->GetFormID(),
                    packageQuest->GetFormEditorID(), packageQuest->GetFormID());
                return "busy with a quest";
            }
            return nullptr;
        }

        // True while the actor fills an alias of one of these quests, or runs a package one of them owns.
        bool HeldByQuest(RE::Actor* a_actor, const std::vector<RE::TESQuest*>& a_quests)
        {
            if (a_quests.empty()) {
                return false;
            }
            auto listed = [&](const RE::TESQuest* a_quest) {
                return a_quest && std::find(a_quests.begin(), a_quests.end(), a_quest) != a_quests.end();
            };
            if (const auto* package = a_actor->GetCurrentPackage(); package && listed(package->ownerQuest)) {
                return true;
            }
            const auto* held = a_actor->extraList.GetByType<RE::ExtraAliasInstanceArray>();
            if (!held) {
                return false;
            }
            const RE::BSReadLockGuard lock(held->lock);
            return std::any_of(held->aliases.begin(), held->aliases.end(),
                [&](const RE::BGSRefAliasInstanceData* a_data) { return a_data && listed(a_data->quest); });
        }

        bool InExcludedFaction(RE::Actor* a_actor, const std::vector<RE::TESFaction*>& a_factions)
        {
            for (auto* f : a_factions) {
                if (f && a_actor->IsInFaction(f)) {
                    return true;
                }
            }
            return false;
        }

        void Exclude(ScanReport& a_report, const char* a_reason, RE::Actor* a_actor = nullptr)
        {
            ++a_report.excluded[a_reason];
            if (a_actor && spdlog::should_log(spdlog::level::trace)) {
                const char* name = a_actor->GetDisplayFullName();
                logger::trace("Scan: {} left out ({})", name && *name ? name : "?", a_reason);
            }
        }
    }

    json ScanReport::ToJson() const
    {
        json out;
        out["scanned"] = scanned;
        out["playerInScene"] = playerInScene;
        out["childNearby"] = childNearby;
        out["combatNearby"] = combatNearby;
        out["excluded"] = excluded;
        json list = json::array();
        for (const auto& c : eligible) {
            const char* name = c.actor ? c.actor->GetDisplayFullName() : "";
            list.push_back({
                { "name", name ? name : "" },
                { "formId", std::format("{:08X}", c.id) },
                { "arousal", std::round(c.arousal) },
                { "threshold", c.threshold },
                { "gender", static_cast<std::int32_t>(c.gender) },
                { "player", c.isPlayer },
                { "follower", c.isFollower },
                { "creature", c.isCreature },
            });
        }
        out["eligible"] = std::move(list);
        return out;
    }

    std::int32_t Scanner::RelationshipRank(RE::Actor* a_a, RE::Actor* a_b)
    {
        auto* npcA = a_a ? a_a->GetActorBase() : nullptr;
        auto* npcB = a_b ? a_b->GetActorBase() : nullptr;
        if (!npcA || !npcB) {
            return 0;
        }
        const auto* rel = RE::BGSRelationship::GetRelationship(npcA, npcB);
        if (!rel) {
            return 0;
        }
        // RELATIONSHIP_LEVEL runs kLover (0) .. kArchnemesis (8); Papyrus ranks run 4 .. -4.
        const auto level = static_cast<std::int32_t>(rel->level.get());
        return 4 - level;
    }

    std::int32_t Scanner::CountBystanders(const RE::NiPoint3& a_center, float a_radius, const std::vector<RE::Actor*>& a_ignore)
    {
        std::int32_t count = 0;
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!lists) {
            return 0;
        }
        auto consider = [&](RE::Actor* a) {
            if (!a || a->IsDead() || !a->Is3DLoaded() || a->IsDisabled()) {
                return;
            }
            if (std::find(a_ignore.begin(), a_ignore.end(), a) != a_ignore.end()) {
                return;
            }
            if (!a->HasKeywordString("ActorTypeNPC"sv)) {
                return;
            }
            if (a->GetPosition().GetDistance(a_center) <= a_radius) {
                ++count;
            }
        };
        for (auto& handle : lists->highActorHandles) {
            consider(handle.get().get());
        }
        consider(RE::PlayerCharacter::GetSingleton());
        return count;
    }

    namespace
    {
        // People within a_radius with a clear line from their head to a_point. Walls, floors and closed doors block;
        // other people do not. Stops counting at a_limit. Without physics data everyone in range counts.
        std::int32_t CountViewers(RE::bhkWorld* a_world, const RE::NiPoint3& a_point, float a_radius,
            const std::vector<RE::Actor*>& a_ignore, std::int32_t a_limit)
        {
            std::int32_t count = 0;
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) {
                return 0;
            }
            const float scale = RE::bhkWorld::GetWorldScale();
            auto consider = [&](RE::Actor* a) {
                if (!a || count >= a_limit || a->IsDead() || !a->Is3DLoaded() || a->IsDisabled() || !a->HasKeywordString("ActorTypeNPC"sv) ||
                    std::ranges::find(a_ignore, a) != a_ignore.end()) {
                    return;
                }
                auto eye = a->GetPosition();
                if (eye.GetDistance(a_point) > a_radius) {
                    return;
                }
                const auto* state = a->AsActorState();
                eye.z += state && state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal ? 80.0f : 115.0f;
                if (a_world) {
                    RE::bhkPickData pick;
                    pick.rayInput.from = RE::hkVector4(eye.x * scale, eye.y * scale, eye.z * scale, 0.0f);
                    pick.rayInput.to = RE::hkVector4(a_point.x * scale, a_point.y * scale, a_point.z * scale, 0.0f);
                    pick.rayInput.enableShapeCollectionFilter = false;
                    pick.rayInput.filterInfo.filter = 0;
                    pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
                    a_world->PickObject(pick);
                    if (pick.rayOutput.HasHit() && pick.rayOutput.hitFraction < 0.97f) {
                        const auto layer = pick.rayOutput.rootCollidable->GetCollisionLayer();
                        if (layer != RE::COL_LAYER::kBiped && layer != RE::COL_LAYER::kBipedNoCC && layer != RE::COL_LAYER::kDeadBip &&
                            layer != RE::COL_LAYER::kCharController) {
                            return;  // something solid is in the way
                        }
                    }
                }
                ++count;
            };
            for (auto& handle : lists->highActorHandles) {
                consider(handle.get().get());
            }
            consider(RE::PlayerCharacter::GetSingleton());
            return count;
        }
    }

    PrivateSpot Scanner::FindPrivateSpot(const std::vector<RE::Actor*>& a_actors, float a_maxRadius, float a_maxRise)
    {
        constexpr float kPrivacyRadius = 1000.0f;  // who counts as nearby
        constexpr float kViewRadius = 2000.0f;     // who could see them
        constexpr float kViewHeight = 90.0f;       // standing next to it, above the furniture itself
        constexpr std::int32_t kMaxViewers = 2;    // a spot more people can see is not private
        constexpr float kMinMove = 300.0f;         // closer than this is not worth a walk
        constexpr std::size_t kMaxCandidates = 600;
        PrivateSpot best;
        const auto& l = Settings::Get().location;
        auto* initiator = a_actors.empty() ? nullptr : a_actors.front();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* tes = RE::TES::GetSingleton();
        auto* cell = initiator ? initiator->GetParentCell() : nullptr;
        if (!initiator || !player || !tes || !cell) {
            best.why = "no initiator or cell";
            return best;
        }
        const auto center = initiator->GetPosition();
        best.here = CountBystanders(center, kPrivacyRadius, a_actors);
        if (best.here == 0) {
            best.why = "nobody else nearby already";
            best.alreadyPrivate = true;
            return best;
        }
        auto* world = cell->GetbhkWorld();
        std::optional<RE::BSReadLockGuard> worldLock;
        if (world) {
            worldLock.emplace(world->worldLock);
        }
        best.viewersHere = CountViewers(world, { center.x, center.y, center.z + kViewHeight }, kViewRadius, a_actors, 1000);
        if (best.viewersHere == 0) {
            best.why = "nobody can see them already";
            best.alreadyPrivate = true;
            return best;
        }
        const bool interior = cell->IsInteriorCell();
        const bool withFollower = std::ranges::any_of(a_actors, [](RE::Actor* a) { return a->IsPlayerTeammate(); });
        const auto playerPos = player->GetPosition();
        float radius = a_maxRadius > 0.0f ? std::min(a_maxRadius, l.privateRadius) : l.privateRadius;
        if (withFollower) {
            // The spot must stay within privateFollowerRadius of the player; it can be no farther from the initiator
            // than that plus the distance between them.
            radius = std::min(radius, l.privateFollowerRadius + center.GetDistance(playerPos));
        }

        // Furniture someone is using right now.
        std::vector<RE::TESObjectREFR*> occupied;
        if (auto* lists = RE::ProcessLists::GetSingleton()) {
            for (auto& handle : lists->highActorHandles) {
                auto ptr = handle.get();
                if (auto* a = ptr.get()) {
                    if (auto f = a->GetOccupiedFurniture().get()) {
                        occupied.push_back(f.get());
                    }
                }
            }
        }
        if (auto f = player->GetOccupiedFurniture().get()) {
            occupied.push_back(f.get());
        }

        std::size_t seen = 0;
        double bestKey = std::numeric_limits<double>::max();
        tes->ForEachReferenceInRange(initiator, radius, [&](RE::TESObjectREFR* a_ref) {
            if (++seen > kMaxCandidates * 20) {
                return RE::BSContainer::ForEachResult::kStop;
            }
            if (!a_ref || a_ref->IsDisabled() || a_ref->IsDeleted() || !a_ref->Is3DLoaded()) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            auto* base = a_ref->GetBaseObject();
            if (!base) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            bool bed = false;
            if (auto* furn = base->As<RE::TESFurniture>()) {
                bed = furn->furnFlags.any(RE::TESFurniture::ActiveMarker::kCanSleep);
            } else if (!base->Is(RE::FormType::IdleMarker)) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            if (std::ranges::find(occupied, a_ref) != occupied.end()) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            const auto pos = a_ref->GetPosition();
            const float distance = pos.GetDistance(center);
            if (distance < kMinMove) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            if (interior ? a_ref->GetParentCell() != cell : a_ref->GetParentCell() && a_ref->GetParentCell()->IsInteriorCell()) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            if (withFollower && pos.GetDistance(playerPos) > l.privateFollowerRadius) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            if (std::abs(pos.z - center.z) > a_maxRise) {
                return RE::BSContainer::ForEachResult::kContinue;  // another floor or a rooftop: often no way up
            }
            const auto count = CountBystanders(pos, kPrivacyRadius, a_actors);
            // Fewer people must see it than see them now, and no more than kMaxViewers.
            const auto limit = std::min(best.viewersHere, kMaxViewers + 1);
            const auto viewers = CountViewers(world, { pos.x, pos.y, pos.z + kViewHeight }, kViewRadius, a_actors, limit);
            if (viewers >= limit) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            // Fewest people who can see it; then a bed (when beds are preferred); then fewest nearby; then the shorter walk.
            const double key = viewers * 1.0e7 + ((bed && l.preferBeds) ? 0.0 : 5.0e6) + count * 1.0e4 + distance;
            if (key < bestKey) {
                bestKey = key;
                best.ref = a_ref;
                best.bed = bed;
                best.bystanders = count;
                best.viewers = viewers;
                best.distance = distance;
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
        if (!best.ref) {
            best.why = std::format("no spot out of sight within {:.0f} units; {} people can see them here{}", radius, best.viewersHere, withFollower ? " (a follower keeps it close to the player)" : "");
        }
        return best;
    }

    bool Scanner::LocationBlocked(RE::Actor* a_actor)
    {
        const auto& l = Settings::Get().location;
        if (!l.skipCities && !l.skipInns && !l.skipCastles) {
            return false;
        }
        auto* loc = a_actor ? a_actor->GetCurrentLocation() : nullptr;
        // Walk up the location tree: an inn inside a city counts for both.
        for (int depth = 0; loc && depth < 8; ++depth, loc = loc->parentLoc) {
            if (l.skipCities && (loc->HasKeywordString("LocTypeCity"sv) || loc->HasKeywordString("LocTypeTown"sv))) {
                return true;
            }
            if (l.skipInns && loc->HasKeywordString("LocTypeInn"sv)) {
                return true;
            }
            if (l.skipCastles && loc->HasKeywordString("LocTypeCastle"sv)) {
                return true;
            }
        }
        return false;
    }

    RE::Actor* Scanner::FindChild(const RE::NiPoint3& a_center, float a_radius)
    {
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!lists) {
            return nullptr;
        }
        for (auto& handle : lists->highActorHandles) {
            auto ptr = handle.get();
            auto* a = ptr.get();
            if (a && a->IsChild() && !a->IsDead() && a->Is3DLoaded() && !a->IsDisabled() &&
                a->GetPosition().GetDistance(a_center) <= a_radius) {
                return a;
            }
        }
        return nullptr;
    }

    ScanReport Scanner::Scan(const std::function<bool(RE::FormID)>& a_isReserved)
    {
        ScanReport report;
        const auto& s = Settings::Get();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!player || !lists) {
            return report;
        }

        report.playerInScene = SexLab::InAnyScene(player);
        if (s.location.pauseNearChildren) {
            if (auto* child = FindChild(player->GetPosition(), s.location.scanRadius)) {
                const char* name = child->GetDisplayFullName();
                report.childNearby = (name && *name) ? name : "a child";
            }
        }
        const auto playerPos = player->GetPosition();
        // Only real fighting pauses SNCasual: the player or anyone near them in combat. Sneaking
        // (the player stalking a busy pair) never does.
        if (s.general.pauseInCombat) {
            if (player->IsInCombat()) {
                report.combatNearby = "you";
            } else {
                for (auto& handle : lists->highActorHandles) {
                    auto ptr = handle.get();
                    auto* a = ptr.get();
                    if (a && !a->IsDead() && a->Is3DLoaded() && a->IsInCombat() && a->GetPosition().GetDistance(playerPos) <= s.location.scanRadius) {
                        const char* name = a->GetDisplayFullName();
                        report.combatNearby = (name && *name) ? name : "someone";
                        break;
                    }
                }
            }
        }

        std::vector<RE::TESFaction*> excludedFactions;
        for (const auto& ref : s.filters.excludedFactions) {
            if (auto* f = ResolveFaction(ref)) {
                excludedFactions.push_back(f);
            }
        }

        RE::TESFaction* bardFaction = nullptr;  // BardSingerFaction
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            bardFaction = data->LookupForm<RE::TESFaction>(0x0CF8F9, "Skyrim.esm"sv);
        }
        std::vector<RE::TESQuest*> skippedQuests;
        for (const auto& ref : s.participants.skippedQuests) {
            if (auto* q = ResolveQuest(ref)) {
                skippedQuests.push_back(q);
            }
        }

        // Political Letters' diplomatic delegations (envoys and their guards) are passing through on a quest.
        // Anyone else running one of its packages (envoy travel, PE_DelegationGuardFollowEnvoy, marches, battle orders,
        // court duty) is on orders too. Soft dependency: without the plugin both checks find nothing.
        std::vector<RE::TESQuest*> delegationQuests;
        const RE::TESFile* politicalLetters = nullptr;
        if (s.participants.skipDelegations) {
            if (auto* q = ResolveQuest("PoliticalLetters.esp|0x8F0")) {  // PE_DelegationController
                delegationQuests.push_back(q);
            }
            if (auto* data = RE::TESDataHandler::GetSingleton()) {
                politicalLetters = data->LookupModByName("PoliticalLetters.esp"sv);
            }
        }
        auto onPoliticalLettersPackage = [&](RE::Actor* a_actor) {
            const auto* pack = politicalLetters ? a_actor->GetCurrentPackage() : nullptr;
            return pack && pack->GetFile(0) == politicalLetters;
        };

        // SeverActions seats guards and travelers in quest aliases, which our walk-over package would outrank.
        std::vector<RE::TESQuest*> dutyQuests;
        if (s.participants.skipSeverActionsDuty) {
            for (const char* ref : { "SeverActions.esp|0x16A78E", "SeverActions.esp|0x16AC00" }) {  // GuardQuest, TravelQuest
                if (auto* q = ResolveQuest(ref)) {
                    dutyQuests.push_back(q);
                }
            }
        }

        auto consider = [&](RE::Actor* a) {
            if (!a) {
                return;
            }
            ++report.scanned;
            const bool isPlayer = a->IsPlayerRef();

            // Adults only: children are never eligible, with no setting to change it.
            if (a->IsChild()) {
                Exclude(report, "child", a);
                return;
            }
            if (a->IsDead() || a->IsDisabled() || !a->Is3DLoaded()) {
                Exclude(report, "not loaded or dead", a);
                return;
            }
            if (!isPlayer && a->GetPosition().GetDistance(playerPos) > s.location.scanRadius) {
                Exclude(report, "out of range", a);
                return;
            }
            if (isPlayer && !s.participants.allowPlayer) {
                Exclude(report, "player not allowed", a);
                return;
            }
            if (a_isReserved(a->GetFormID())) {
                Exclude(report, "already in an SNCasual scene or cooling down", a);
                return;
            }
            if (SexLab::IsAnimating(a)) {
                Exclude(report, "in a SexLab scene", a);
                return;
            }
            if (SexLab::InOStim(a)) {
                Exclude(report, "in an OStim scene", a);
                return;
            }
            if (a->IsInCombat()) {
                Exclude(report, "in combat", a);
                return;
            }
            if (InDialogue(a)) {
                Exclude(report, "in dialogue", a);
                return;
            }
            if (auto* state = a->AsActorState()) {
                if (state->IsWeaponDrawn()) {
                    Exclude(report, "weapon drawn", a);
                    return;
                }
                if (state->IsSwimming()) {
                    Exclude(report, "swimming", a);
                    return;
                }
                const auto sit = state->GetSitSleepState();
                if (sit == RE::SIT_SLEEP_STATE::kIsSleeping || sit == RE::SIT_SLEEP_STATE::kWaitingForSleepAnim) {
                    Exclude(report, "sleeping", a);
                    return;
                }
            }
            if (a->IsOnMount()) {
                Exclude(report, "mounted", a);
                return;
            }
            if (!isPlayer && s.participants.skipQuestBusy) {
                if (const char* why = QuestBusy(a, skippedQuests)) {
                    Exclude(report, why, a);
                    return;
                }
                if (SkyrimNet::IsBusy(a)) {
                    Exclude(report, "busy with a SkyrimNet action", a);
                    return;
                }
            }
            if (!isPlayer && HeldByQuest(a, delegationQuests)) {
                Exclude(report, "with a Political Letters delegation", a);
                return;
            }
            if (!isPlayer && onPoliticalLettersPackage(a)) {
                Exclude(report, "on Political Letters orders", a);
                return;
            }
            if (!isPlayer && HeldByQuest(a, dutyQuests)) {
                Exclude(report, "guarding or traveling for SeverActions", a);
                return;
            }
            // Inn and court bards: SkyrimNet's songs play as an animation, not a scene, so the
            // quest check cannot see a performance. Bards on duty sit encounters out.
            if (!isPlayer && s.participants.skipBards && bardFaction && a->IsInFaction(bardFaction)) {
                Exclude(report, "bard", a);
                return;
            }

            const bool creature = SexLab::IsCreature(a);
            if (creature && (!s.filters.creaturesAllowed || !SexLab::Found())) {
                Exclude(report, "creature", a);
                return;
            }
            if (!isPlayer && s.filters.excludeEssential && a->IsEssential()) {
                Exclude(report, "essential", a);
                return;
            }
            auto* race = a->GetRace();
            if (RaceExcluded(race, s.filters.excludedRaces)) {
                Exclude(report, "excluded race", a);
                return;
            }
            if (!s.participants.includeElders && race && EditorIdContains(race->GetFormEditorID(), "Elder"sv)) {
                Exclude(report, "elder", a);
                return;
            }
            if (Rules::IsExcluded(a)) {
                Exclude(report, "excluded by another mod", a);
                return;
            }
            if (!Rules::BlacklistedAt(a).empty()) {
                Exclude(report, "blacklisted location", a);
                return;
            }
            if (InExcludedFaction(a, excludedFactions)) {
                Exclude(report, "excluded faction", a);
                return;
            }

            const bool follower = !isPlayer && a->IsPlayerTeammate();
            if (!isPlayer) {
                if (follower && !s.participants.allowFollowers) {
                    Exclude(report, "follower not allowed", a);
                    return;
                }
                if (!follower && s.participants.followersOnly) {
                    Exclude(report, "not a follower", a);
                    return;
                }
                if (!s.participants.allowEnemies && a->IsHostileToActor(player)) {
                    Exclude(report, "hostile", a);
                    return;
                }
            }

            Candidate c;
            c.actor = a;
            c.id = a->GetFormID();
            c.isPlayer = isPlayer;
            c.isCreature = creature;
            c.isFollower = follower;
            c.gender = SexLab::GetGender(a);
            c.arousal = Arousal::Get(a);
            c.threshold = isPlayer ? s.arousal.minPlayerArousal :
                          creature ? s.filters.creatureArousal :
                                     s.arousal.minNpcArousal;
            c.position = a->GetPosition();
            c.sexuality = (isPlayer || creature) ? 50 : Rules::Sexuality(c.id);
            report.eligible.push_back(c);
        };

        for (auto& handle : lists->highActorHandles) {
            auto ptr = handle.get();
            consider(ptr.get());
        }
        if (!report.playerInScene) {
            consider(player);
        }
        return report;
    }
}
