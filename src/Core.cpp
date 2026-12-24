#include "Core.h"

#include "Relationships.h"
#include "Rules.h"

#include "Arousal.h"
#include "ConfigUI.h"
#include "SexLabBridge.h"
#include "SkyrimNet.h"
#include "Strictness.h"

namespace SNCasual
{
    namespace
    {
        constexpr double kPendingTimeout = 30.0;   // seconds to wait for Papyrus to answer
        constexpr double kMinSceneTime = 5.0;      // ignore "not animating" right after the start
        constexpr double kNoFactionSceneTime = 180.0;  // fallback when SexLab's faction is unknown
        constexpr std::size_t kMaxGroupsPerPoll = 2;
        constexpr std::size_t kMaxSolosPerCheck = 2;
    constexpr double kSceneFailGraceSeconds = 20.0;  // after SkyrimNet SexLab's lock ends, time for the scene to show up
    constexpr double kOStimNetStartSeconds = 120.0;  // after OStimNet accepts, how long its scene may take to start
    constexpr float kTalkToNpcArrival = 280.0f;  // TalkToNPC's travel radius is 256
    constexpr double kWalkCheckSeconds = 6.0;  // after this long, someone should be walking on our package
    constexpr double kStallSeconds = 30.0;  // flirty: this long without a word from the pair sends the next push early
    constexpr double kStillTalkingSeconds = 20.0;    // a line this recent counts as an ongoing conversation
        constexpr double kQuietSeconds = 8.0;  // no SkyrimNet line for this long = its queue is clear
        constexpr double kCueWaitSeconds = 45.0;    // longest wait for a gap before the private spot cue goes out anyway
        constexpr double kCueAnswerSeconds = 20.0;  // no line by then: SkyrimNet dropped the cue (it drops them after 15 s)
        constexpr std::int32_t kMinSexLabVersion = 16200;  // SexLabUtil.GetVersion() of SexLab 1.62

        // SkyrimNet 1.5 (Actions v2): is SkyrimNet SexLab's content written for it? 0.37.x ships only version 1 actions, whose
        // prompt still asks for an "ACTION" line; under 1.5 its scenes may then never start. -1: its folder was not found.
        int SexLabActionsReady()
        {
            const std::filesystem::path dir{ "Data/SKSE/Plugins/SkyrimNet/external/goodprovider.sexlab/actions" };
            std::error_code ec;
            if (!std::filesystem::is_directory(dir, ec)) {
                return -1;
            }
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                if (entry.path().extension() != ".yaml") {
                    continue;
                }
                std::ifstream file(entry.path());
                std::string line;
                while (std::getline(file, line)) {
                    if (line.starts_with("version: 2") || line.starts_with("version: \"2\"")) {
                        return 1;
                    }
                }
            }
            return 0;
        }

        std::string JoinNames(const std::vector<RE::Actor*>& a_actors)
        {
            std::string out;
            for (std::size_t i = 0; i < a_actors.size(); ++i) {
                const char* name = a_actors[i] ? a_actors[i]->GetDisplayFullName() : nullptr;
                if (i > 0) {
                    out += (i + 1 == a_actors.size()) ? " and " : ", ";
                }
                out += (name && *name) ? name : "someone";
            }
            return out;
        }

        std::string NameOf(RE::Actor* a_actor)
        {
            const char* name = a_actor ? a_actor->GetDisplayFullName() : nullptr;
            return (name && *name) ? name : "someone";
        }

        // {initiator}, {partner} and {names} in the SkyrimNet texts.
        std::string Fill(std::string a_text, RE::Actor* a_initiator, RE::Actor* a_partner, const std::vector<RE::Actor*>& a_all)
        {
            std::vector<RE::Actor*> others;
            for (auto* a : a_all) {
                if (a != a_initiator && a != a_partner) {
                    others.push_back(a);
                }
            }
            const std::pair<std::string_view, std::string> keys[] = {
                { "{initiator}"sv, NameOf(a_initiator) }, { "{partner}"sv, NameOf(a_partner) }, { "{names}"sv, JoinNames(a_all) },
                { "{others}"sv, JoinNames(others) }
            };
            for (const auto& [key, value] : keys) {
                for (auto pos = a_text.find(key); pos != std::string::npos; pos = a_text.find(key, pos + value.size())) {
                    a_text.replace(pos, key.size(), value);
                }
            }
            return a_text;
        }

        // "Whiterun, The Bannered Mare": the most specific named location, else the cell's name.
        std::string PlaceOf(RE::Actor* a_actor)
        {
            if (!a_actor) {
                return "unknown";
            }
            if (auto* loc = a_actor->GetCurrentLocation()) {
                const char* name = loc->GetFullName();
                if (name && *name) {
                    return name;
                }
            }
            if (auto* cell = a_actor->GetParentCell()) {
                const char* name = cell->GetFullName();
                if (name && *name) {
                    return name;
                }
            }
            return "wilderness";
        }

        std::uint64_t PairKey(RE::FormID a_a, RE::FormID a_b)
        {
            return (static_cast<std::uint64_t>(std::min(a_a, a_b)) << 32) | std::max(a_a, a_b);
        }

        RE::Actor* Loaded(RE::FormID a_id)
        {
            auto* a = RE::TESForm::LookupByID<RE::Actor>(a_id);
            return (a && !a->IsDead() && a->Is3DLoaded() && !a->IsDisabled()) ? a : nullptr;
        }
    }

    Core& Core::Get()
    {
        static Core core;
        return core;
    }

    void Core::StartTimer()
    {
        if (_timer.joinable()) {
            return;
        }
        _timer = std::jthread([this](std::stop_token a_stop) {
            while (!a_stop.stop_requested()) {
                std::this_thread::sleep_for(1s);
                if (!_ready.load() || _tickQueued.exchange(true)) {
                    continue;
                }
                if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddTask([this]() {
                        _tickQueued = false;
                        Tick();
                    });
                } else {
                    _tickQueued = false;
                }
            }
        });
    }

    void Core::SetGameReady(bool a_ready)
    {
        _ready = a_ready;
        if (a_ready) {
            _readyAt = _clock;
        }
        if (a_ready && !_staleWalks.empty()) {
            // The save was made mid-approach: SkyrimNet did not keep our package (not persistent),
            // but the walk target linked ref is saved with the NPC. Undo both.
            for (const auto& [walkerId, targetId] : _staleWalks) {
                if (auto* walker = RE::TESForm::LookupByID<RE::Actor>(walkerId)) {
                    SkyrimNet::EndApproach(walker, RE::TESForm::LookupByID<RE::TESObjectREFR>(targetId));
                    logger::info("Cleaned up {}'s walk-over from the loaded save", NameOf(walker));
                }
            }
            _staleWalks.clear();
        }
        if (!a_ready) {
            _encounters.clear();
            _approaches.clear();
            _pollAccum = 0.0f;
            _soloAccum = 0.0f;
        }
    }

    float Core::NowHours() const
    {
        auto* cal = RE::Calendar::GetSingleton();
        return cal ? cal->GetHoursPassed() : 0.0f;
    }

    void Core::Notify(NotifyLevel a_level, const std::string& a_text) const
    {
        const auto setting = static_cast<NotifyLevel>(Settings::Get().effects.notifications);
        if (setting == NotifyLevel::kOff || static_cast<std::int32_t>(a_level) > static_cast<std::int32_t>(setting)) {
            return;
        }
        RE::SendHUDMessage::ShowHUDMessage(a_text.c_str());
    }

    bool Core::IsReserved(RE::FormID a_id) const
    {
        for (const auto& e : _encounters) {
            if (std::find(e.actors.begin(), e.actors.end(), a_id) != e.actors.end()) {
                return true;
            }
        }
        for (const auto& ap : _approaches) {
            if (ap.walker == a_id || ap.target == a_id || std::ranges::find(ap.others, a_id) != ap.others.end()) {
                return true;
            }
        }
        if (_consent && std::ranges::find(_consent->actors, a_id) != _consent->actors.end()) {
            return true;
        }
        for (const auto& w : _privateWalks) {
            if (std::ranges::find(w.actors, a_id) != w.actors.end()) {
                return true;
            }
        }
        const auto it = _cooldownUntil.find(a_id);
        return it != _cooldownUntil.end() && it->second > NowHours();
    }

    bool Core::CanStartScenes() const
    {
        return SexLab::Found() || (_requirementsChecked && SexLab::OStimLoaded());
    }

    void Core::Tick()
    {
        if (!_ready) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        if (ui && ui->GameIsPaused()) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) {
            return;
        }
        _clock += 1.0;

        ConfigUI::Get().HideIfOrphaned();
        CheckEncounters();
        CheckApproaches();
        UpdateQuiet();
        CheckPrivateWalks();
        if (!_requirementsChecked && _clock - _readyAt >= 10.0) {
            CheckRequirements();  // SexLab answers through Papyrus, so give it a few seconds
        }
        // The consent box pauses the game while it is up; this only catches a box that never showed.
        if (_consent && _clock - _consent->askedAt > 120.0) {
            logger::warn("Consent request #{} got no answer; dropping it", _consent->id);
            _consent.reset();
        }

        UpdatePlace();
        const auto& s = Settings::Get();
        if (!s.general.enabled || !CanStartScenes()) {
            return;
        }

        _pollAccum += 1.0f;
        _soloAccum += 1.0f;
        if (_pollAccum >= s.general.pollingInterval) {
            _pollAccum = 0.0f;
            Poll();
        }
        if (_soloAccum >= s.arousal.soloCheckInterval) {
            _soloAccum = 0.0f;
            SoloCheck();
        }
    }

    void Core::Poll()
    {
        const auto& s = Settings::Get();
        const auto room = SceneRoom(false);
        if (room == 0 && SceneRoom(true) == 0) {
            logger::info("Poll: skipped ({} SNCasual scene(s) and {} approach(es) counted, max {} pairs and {} solos; or waiting out the delay between scenes)",
                _encounters.size(), _approaches.size(), s.general.maxActiveScenes, s.general.maxSoloScenes);
            _pollNote = std::format("Full: {} scene(s) and {} approach(es) running", _encounters.size(), _approaches.size());
            return;
        }
        auto scan = Scanner::Scan([this](RE::FormID id) { return IsReserved(id); });
        logger::debug("Poll: scanned {}, eligible {}", scan.scanned, scan.eligible.size());
        if (const auto why = PauseReason(scan); !why.empty()) {
            if (why != _lastPause) {
                logger::info("Poll: paused ({})", why);
                if (why.starts_with("location skipped") && s.effects.sceneToasts) {
                    ConfigUI::Get().ShowToast("No encounters here: " + why.substr(std::string_view("location skipped: ").size()), "Paused");
                }
            }
            _lastPause = why;
            _pollNote = "Paused: " + why;
            return;  // nothing starts: no pairs, no solos, no approaches
        }
        if (!_lastPause.empty()) {
            logger::info("Poll: no longer paused ({} is over)", _lastPause);
            _lastPause.clear();
        }
        MarkDesperate(scan);
        if (s.filters.respectOrientation && SexLab::Found()) {
            // SexLab's sexuality stat comes from Papyrus: ask for the aroused NPCs not known yet.
            std::vector<RE::Actor*> unknown;
            for (const auto& c : scan.eligible) {
                if (!c.isPlayer && !c.isCreature && c.Aroused()) {
                    unknown.push_back(c.actor);  // Rules skips the ones it knows and asked about lately
                }
            }
            Rules::RequestSexuality(unknown);
        }
        if (!scan.childNearby.empty()) {
            logger::info("Poll: paused, child nearby ({})", scan.childNearby);
            // One popup when the pause begins, not one every poll; a debug poll always shows it.
            if ((!_childPaused || _ignoreDelay) && s.effects.sceneToasts) {
                ConfigUI::Get().ShowToast("No pairing while children are around (" + scan.childNearby + ")", "Paused");
            }
            _childPaused = true;
            return;  // no pairs, no driven-crazy solos
        }
        if (_childPaused && s.effects.sceneToasts) {
            ConfigUI::Get().ShowToast("No children nearby; pairing goes on", "Resumed");
        }
        _childPaused = false;

        // ABMM's "driven crazy": while the player is in a scene, aroused NPCs nearby may go solo.
        if (scan.playerInScene) {
            if (!s.arousal.drivenCrazy) {
                _pollNote = "You are in a scene; no pairing (driven crazy is off)";
                return;
            }
            std::uniform_real_distribution<float> roll(0.0f, 100.0f);
            std::size_t started = 0;
            for (const auto& c : scan.eligible) {
                if (started >= kMaxSolosPerCheck) {
                    break;
                }
                if (c.isPlayer || c.isCreature || !c.Aroused()) {
                    continue;
                }
                if (roll(_rng) < s.arousal.drivenCrazyChance && Launch(Matcher::Solo(c))) {
                    ++started;
                }
            }
            return;
        }

        std::size_t aroused = 0;
        float maxNpc = 0.0f;
        for (const auto& c : scan.eligible) {
            if (c.Aroused()) {
                ++aroused;
            }
            if (!c.isPlayer && !c.isCreature) {
                maxNpc = std::max(maxNpc, c.arousal);
            }
        }
        std::size_t started = 0;
        std::function<bool(RE::FormID, RE::FormID)> barred;
        if (AIDriven()) {
            PruneRejections();
            const auto& ai = s.ai;
            for (auto& c : scan.eligible) {
                c.desperation = RejectionLevel(c.id);
                c.lessPicky = ai.desperateLessPicky && c.desperation > 0.0f &&
                              c.desperation >= static_cast<float>(ai.desperationMax - 1);
            }
            barred = [this](RE::FormID a, RE::FormID b) { return PairBarred(a, b); };
            if (_approaches.size() >= static_cast<std::size_t>(ai.maxApproaches)) {
                logger::info("Poll: {} approach(es) still in progress (max {} at once); no new pairing", _approaches.size(), ai.maxApproaches);
                _pollNote = std::format("{} approach(es) in progress (max {} at once); waiting", _approaches.size(), ai.maxApproaches);
                return;
            }
        }
        // SN SexLab's actions take at most three actors, so AI-driven groups stop at three.
        for (const auto& group : Matcher::FindGroups(scan, _rng, std::min(kMaxGroupsPerPoll, room), barred, AIDriven() ? 3 : 0)) {
            if (Launch(group)) {
                ++started;
            }
        }
        // One line per poll, so "why no scenes?" can be answered from SNCasual.log at the Info level.
        logger::info("Poll: {} nearby, {} eligible, {} at/above threshold {:.0f} (highest NPC arousal {:.0f}), {} scene(s) started",
            scan.scanned, scan.eligible.size(), aroused, s.arousal.minNpcArousal, maxNpc, started);
        if (started == 0) {
            _pollNote = aroused == 0 ? std::format("{} nearby, {} eligible, nobody aroused enough (highest {:.0f} of {:.0f})", scan.scanned,
                                           scan.eligible.size(), maxNpc, s.arousal.minNpcArousal) :
                                       std::format("{} nearby, {} eligible, {} aroused: no pair this time (chance rolls, line of sight, cooldowns)",
                                           scan.scanned, scan.eligible.size(), aroused);
        }
    }

    void Core::SoloCheck()
    {
        const auto& s = Settings::Get();
        if (AIDriven()) {
            SoloCheckAI();  // rejections, not time, build desperation in AI-driven mode
            return;
        }
        // Desperation Max of 51 (or more) means NPCs never go solo unless driven crazy.
        if (s.arousal.desperationMax >= 51.0f || SceneRoom(true) == 0) {
            return;
        }
        auto scan = Scanner::Scan([this](RE::FormID id) { return IsReserved(id); });
        if (scan.playerInScene || !scan.childNearby.empty() || !PauseReason(scan).empty()) {
            return;  // driven crazy is handled in Poll(); nothing starts near a child
        }
        std::size_t started = 0;
        std::unordered_set<RE::FormID> seen;
        for (const auto& c : scan.eligible) {
            seen.insert(c.id);
            if (c.isPlayer || c.isCreature) {
                continue;
            }
            auto& d = _desperation[c.id];
            if (!c.Aroused()) {
                d = 0.0f;
                continue;
            }
            d = std::min(d + s.arousal.desperationMultiplier, 50.0f);
            if (d >= s.arousal.desperationMax && started < kMaxSolosPerCheck) {
                if (Launch(Matcher::Solo(c))) {
                    d = 0.0f;
                    ++started;
                }
            }
        }
        // Forget actors who left the area.
        std::erase_if(_desperation, [&](const auto& kv) { return !seen.contains(kv.first); });
    }

    std::size_t Core::SceneRoom(bool a_solo) const
    {
        const auto& g = Settings::Get().general;
        // Pairs and groups (approaches and a consent box waiting for the player included) and
        // solos have caps of their own.
        const auto cap = static_cast<std::size_t>(a_solo ? g.maxSoloScenes : g.maxActiveScenes);
        std::size_t used = 0;
        for (const auto& e : _encounters) {
            used += e.solo == a_solo ? 1 : 0;
        }
        if (!a_solo) {
            used += _approaches.size() + _privateWalks.size() + (_consent ? 1 : 0);
        }
        if (used >= cap) {
            return 0;
        }
        if (g.sceneStartDelay > 0.0f && !_ignoreDelay) {
            if (_clock - _lastLaunchAt < g.sceneStartDelay) {
                return 0;  // still waiting after the last start
            }
            return 1;  // one start per poll; the delay spaces the rest out
        }
        return cap - used;
    }

    std::string Core::PauseReason(const ScanReport& a_scan) const
    {
        const auto& g = Settings::Get().general;
        if (g.timeWindowEnabled && g.timeWindowStart != g.timeWindowEnd) {
            const auto* cal = RE::Calendar::GetSingleton();
            const float hour = cal ? cal->GetHour() : 0.0f;
            const bool inside = g.timeWindowStart < g.timeWindowEnd ? (hour >= g.timeWindowStart && hour < g.timeWindowEnd) :
                                                                      (hour >= g.timeWindowStart || hour < g.timeWindowEnd);  // wraps past midnight
            if (!inside) {
                return std::format("outside the time window {:.1f}-{:.1f}, now {:.1f}", g.timeWindowStart, g.timeWindowEnd, hour);
            }
        }
        if (!a_scan.combatNearby.empty()) {
            return "combat: " + a_scan.combatNearby;
        }
        // The player is somewhere blacklisted: everyone nearby is excluded anyway, so say so once.
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            const auto entry = Rules::BlacklistedAt(player);
            if (!entry.empty() || Scanner::LocationBlocked(player)) {
                const char* place = nullptr;
                if (auto* loc = player->GetCurrentLocation()) {
                    place = loc->GetFullName();
                }
                if ((!place || !*place) && player->GetParentCell()) {
                    place = player->GetParentCell()->GetFullName();
                }
                return std::format("location skipped: {} ({})", (place && *place) ? place : "here",
                    entry.empty() ? "Location tab setting" : "blacklist entry " + entry);
            }
        }        // Passing through: nothing starts until the player has been somewhere for a while, so no trail of
        // encounters is left behind them on the road.
        if (!_ignoreDelay && g.arrivalDelaySeconds > 0.0f && _clock - _placeChangedAt < g.arrivalDelaySeconds) {
            return "just arrived in " + (_placeName.empty() ? std::string("a new place") : _placeName);
        }
        return {};
    }

    void Core::UpdatePlace()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }
        RE::FormID key = 0;
        std::string name;
        if (auto* cell = player->GetParentCell(); cell && cell->IsInteriorCell()) {
            key = cell->GetFormID();
            name = cell->GetFullName() ? cell->GetFullName() : "";
        } else if (auto* loc = player->GetCurrentLocation()) {
            key = loc->GetFormID();
            name = loc->GetFullName() ? loc->GetFullName() : "";
        } else if (auto* ws = player->GetWorldspace()) {
            key = ws->GetFormID();
            name = ws->GetFullName() ? ws->GetFullName() : "";
        }
        if (key != 0 && key != _placeKey) {
            _placeKey = key;
            _placeName = name;
            _placeChangedAt = _clock;
            logger::debug("Player arrived in {} ({:08X})", name.empty() ? "?" : name, key);
        }
    }

    void Core::MarkDesperate(ScanReport& a_scan)
    {
        const auto& s = Settings::Get();
        const bool ai = AIDriven();
        for (auto& c : a_scan.eligible) {
            if (ai) {
                const float level = RejectionLevel(c.id);
                c.desperate = level > 0.0f && level >= static_cast<float>(s.ai.desperationMax - 1);
            } else {
                const auto it = _desperation.find(c.id);
                c.desperate = s.arousal.desperationMax < 51.0f && it != _desperation.end() && it->second >= s.arousal.desperationMax * 0.5f;
            }
        }
    }

    void Core::SendHook(const char* a_event, const std::vector<RE::Actor*>& a_actors, const std::string& a_extra)
    {
        auto* source = SKSE::GetModCallbackEventSource();
        if (!source) {
            return;
        }
        std::vector<RE::Actor*> present;
        for (auto* a : a_actors) {
            if (a) {
                present.push_back(a);
            }
        }
        // strArg: "Belrand and Lydia", or "Belrand and Lydia|refused" when there is a reason.
        const auto text = a_extra.empty() ? JoinNames(present) : JoinNames(present) + "|" + a_extra;
        SKSE::ModCallbackEvent ev{ RE::BSFixedString{ a_event }, RE::BSFixedString{ text }, static_cast<float>(present.size()),
            present.empty() ? nullptr : present.front() };
        source->SendEvent(&ev);
        logger::debug("Mod event {}: {}", a_event, text);
    }

    bool Core::Launch(const Group& a_group)
    {
        const auto actors = a_group.Actors();
        if (actors.empty() || SceneRoom(a_group.solo) == 0) {
            return false;  // max scenes reached (pairs and solos have caps of their own)
        }
        if (!a_group.solo && AIDriven()) {
            // SkyrimNet runs one conversation at a time: approaches at once talk over each other and steal each other's pauses.
            if (_approaches.size() >= static_cast<std::size_t>(Settings::Get().ai.maxApproaches)) {
                logger::debug("Launch: {} approach(es) in progress, max {}; this pair waits", _approaches.size(), Settings::Get().ai.maxApproaches);
                return false;
            }
            if (!StartApproach(a_group)) {
                return false;
            }
            return true;
        }
        const bool withPlayer = std::ranges::any_of(actors, [](RE::Actor* a) { return a->IsPlayerRef(); });
        if (!a_group.solo) {
            SendHook("SNCasual_pair", actors);
        }
        if (withPlayer && Settings::Get().participants.askPlayerFirst) {
            // Classic with the player: ask first. The slot and the actors are held until the answer.
            Consent c;
            c.id = _nextRequest++;
            c.preferBed = a_group.preferBed;
            c.askedAt = _clock;
            std::vector<RE::Actor*> npcs;
            for (auto* a : actors) {
                c.actors.push_back(a->GetFormID());
                if (!a->IsPlayerRef()) {
                    npcs.push_back(a);
                }
            }
            _consent = c;
            _lastLaunchAt = _clock;
            logger::info("Consent #{}: asking the player about a scene with {}", c.id, JoinNames(npcs));
            ConfigUI::Get().AskConsent(c.id, JoinNames(npcs) + (npcs.size() == 1 ? " wants" : " want") + " you, right here and now. Go along with it?");
            return true;
        }
        if (!a_group.solo && !withPlayer && StartPrivateWalk(actors, a_group.preferBed)) {
            return true;
        }
        return StartFrameworkScene(actors, a_group.solo, a_group.preferBed);
    }

    void Core::OnConsent(std::uint32_t a_requestId, bool a_yes)
    {
        if (!_consent || _consent->id != a_requestId) {
            logger::info("Consent #{}: answer arrived after the request was dropped", a_requestId);
            return;
        }
        const auto consent = std::move(*_consent);
        _consent.reset();
        std::vector<RE::Actor*> actors;
        for (auto id : consent.actors) {
            if (auto* a = Loaded(id); a && !SexLab::InAnyScene(a) && !a->IsInCombat()) {
                actors.push_back(a);
            }
        }
        if (!a_yes) {
            // Like a refusal in AI-driven mode: the NPCs rest for the decline cooldown.
            const float until = NowHours() + Settings::Get().ai.declineCooldownMinutes / 60.0f;
            for (auto id : consent.actors) {
                if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id); a && !a->IsPlayerRef()) {
                    _cooldownUntil[id] = std::max(_cooldownUntil[id], until);
                }
            }
            logger::info("Consent #{}: the player said no; the NPCs rest for {:.0f} game minutes", consent.id, Settings::Get().ai.declineCooldownMinutes);
            return;
        }
        if (actors.size() != consent.actors.size()) {
            logger::info("Consent #{}: the player said yes, but someone left, died or got busy meanwhile", consent.id);
            return;
        }
        logger::info("Consent #{}: the player said yes", consent.id);
        StartFrameworkScene(actors, false, consent.preferBed);
    }

    bool Core::StartFrameworkScene(const std::vector<RE::Actor*>& a_actors, bool a_solo, bool a_preferBed)
    {
        const auto& actors = a_actors;
        const auto& loc = Settings::Get().location;
        const auto requestId = _nextRequest++;
        // Scene framework: OStim when chosen (or Auto, or SexLab is not installed) and loaded, and nobody in the group is a
        // creature (OStim has no creature scenes); otherwise SexLab. A failed OStim start falls back
        // to SexLab in OnSceneResult.
        const auto framework = Settings::Get().general.framework;
        bool ostim = (framework == 1 || framework == 2 || !SexLab::Found()) && SexLab::OStimLoaded();
        if (!SexLab::Found()) {
            if (!ostim || std::ranges::any_of(actors, [](RE::Actor* a) { return SexLab::IsCreature(a); })) {
                return false;  // OStim only: no creature scenes
            }
            if (a_solo && !actors.empty() && _noOStimSolo[SexLab::IsMaleLike(SexLab::GetGender(actors.front()))]) {
                return false;  // no solo animation installed
            }
        }
        if (ostim && std::ranges::any_of(actors, [](RE::Actor* a) { return SexLab::IsCreature(a); })) {
            logger::info("Scene #{}: a creature is in the group; OStim has no creature scenes, using SexLab", requestId);
            ostim = false;
        }
        if (framework == 1 && !SexLab::OStimLoaded()) {
            logger::info("Scene #{}: OStim is chosen but OStim.esp is not loaded; using SexLab", requestId);
        }
        if (ostim ? !SexLab::StartOStimScene(requestId, actors, a_solo, a_preferBed) :
                    !SexLab::StartScene(requestId, actors, a_solo, a_preferBed, loc.bedRadius)) {
            return false;
        }
        Encounter enc;
        enc.requestId = requestId;
        enc.solo = a_solo;
        enc.soloRejected = a_solo && !actors.empty() && RejectionLevel(actors.front()->GetFormID()) > 0.0f;
        enc.ostim = ostim;
        enc.preferBed = a_preferBed;
        enc.requestedAt = _clock;
        for (auto* a : actors) {
            enc.actors.push_back(a->GetFormID());
        }
        _encounters.push_back(std::move(enc));
        _lastLaunchAt = _clock;
        const bool withPlayer = std::ranges::any_of(actors, [](RE::Actor* a) { return a->IsPlayerRef(); });
        logger::info("Requested scene #{} ({}, {}): {}{}", requestId, ostim ? "OStim" : "SexLab",
            a_solo ? "solo" : "group", JoinNames(actors), withPlayer ? " [includes player]" : "");
        return true;
    }

    bool Core::StartPrivateWalk(const std::vector<RE::Actor*>& a_actors, bool a_preferBed)
    {
        const auto& l = Settings::Get().location;
        if (!l.privatePlaces || a_actors.size() < 2) {
            return false;
        }
        if (!SkyrimNet::Available()) {
            logger::debug("Private place: SkyrimNet's walk package is not available; starting where they are");
            return false;
        }
        for (auto* a : a_actors) {
            const auto* state = a->AsActorState();
            const auto sit = state ? state->GetSitSleepState() : RE::SIT_SLEEP_STATE::kNormal;
            if (sit != RE::SIT_SLEEP_STATE::kNormal) {
                // SkyrimNet's TalkToNPC waits while its actor sits, so a seated NPC would never walk.
                logger::info("Private place: {} is seated; the scene starts where they are", NameOf(a));
                return false;
            }
        }
        const auto spot = Scanner::FindPrivateSpot(a_actors);
        if (!spot.ref) {
            logger::info("Private place for {}: {}; starting where they are", JoinNames(a_actors), spot.why);
            return false;
        }
        PrivateWalk walk;
        walk.id = _nextRequest++;
        walk.spot = spot.ref->GetFormID();
        walk.bed = spot.bed;
        walk.preferBed = a_preferBed;
        walk.startedAt = _clock;
        for (auto* a : a_actors) {
            walk.actors.push_back(a->GetFormID());
        }
        for (auto* a : a_actors) {
            if (!SkyrimNet::StartApproach(a, spot.ref)) {
                logger::warn("Private place: could not give {} the walk package; starting where they are", NameOf(a));
                StopPrivateWalk(walk);
                return false;
            }
        }
        _privateWalks.push_back(std::move(walk));
        _lastLaunchAt = _clock;
        logger::info("Private walk #{}: {} head for {} {:08X} {:.0f} units away ({} can see it, {} nearby there; {} and {} here)", _privateWalks.back().id,
            JoinNames(a_actors), spot.bed ? "a bed" : "a quieter spot", spot.ref->GetFormID(), spot.distance, spot.viewers, spot.bystanders,
            spot.viewersHere, spot.here);
        return true;
    }

    void Core::StopPrivateWalk(const PrivateWalk& a_walk)
    {
        auto* spot = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_walk.spot);
        for (auto id : a_walk.actors) {
            if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id)) {
                SkyrimNet::EndApproach(a, spot);
            }
        }
    }

    void Core::CheckPrivateWalks()
    {
        constexpr float kArrived = 250.0f;
        const auto timeout = Settings::Get().location.privateWalkTimeout;
        std::vector<PrivateWalk> done;
        std::erase_if(_privateWalks, [&](const PrivateWalk& w) {
            std::vector<RE::Actor*> actors;
            for (auto id : w.actors) {
                auto* a = Loaded(id);
                if (!a || a->IsDead() || a->IsInCombat() || SexLab::InAnyScene(a)) {
                    logger::info("Private walk #{}: called off ({} is gone, fighting or in another scene)", w.id,
                        a ? NameOf(a) : "someone");
                    StopPrivateWalk(w);
                    return true;
                }
                actors.push_back(a);
            }
            auto* spot = RE::TESForm::LookupByID<RE::TESObjectREFR>(w.spot);
            const bool arrived = spot && std::ranges::all_of(actors, [&](RE::Actor* a) { return a->GetPosition().GetDistance(spot->GetPosition()) <= kArrived; });
            if (!arrived && spot && _clock - w.startedAt < timeout) {
                return false;
            }
            StopPrivateWalk(w);
            logger::info("Private walk #{}: {}", w.id, arrived ? "arrived" : "took too long; starting where they are");
            done.push_back(w);
            return true;
        });
        for (const auto& w : done) {
            std::vector<RE::Actor*> actors;
            for (auto id : w.actors) {
                actors.push_back(Loaded(id));
            }
            const bool arrived = std::ranges::all_of(actors, [&](RE::Actor* a) {
                auto* spot = RE::TESForm::LookupByID<RE::TESObjectREFR>(w.spot);
                return spot && a->GetPosition().GetDistance(spot->GetPosition()) <= kArrived;
            });
            // At a bed, ask SexLab for a bed (it picks the nearest one, the one they walked to).
            StartFrameworkScene(actors, false, arrived ? (w.bed || w.preferBed) : w.preferBed);
        }
    }

    void Core::OnSceneResult(std::int32_t a_requestId, std::int32_t a_threadId)
    {
        auto it = std::find_if(_encounters.begin(), _encounters.end(),
            [&](const Encounter& e) { return e.requestId == static_cast<std::uint32_t>(a_requestId); });
        if (it == _encounters.end()) {
            return;
        }
        if (a_threadId < 0) {
            if (it->ostim) {
                // OStim could not start it (no fitting animation, an actor it refuses...): try SexLab.
                std::vector<RE::Actor*> actors;
                for (auto id : it->actors) {
                    if (auto* a = Loaded(id)) {
                        actors.push_back(a);
                    }
                }
                if (!SexLab::Found()) {
                    logger::info("Scene #{} was not started by OStim (code {})", a_requestId, a_threadId);
                    if (it->solo && a_threadId == -4 && !actors.empty()) {
                        _noOStimSolo[SexLab::IsMaleLike(SexLab::GetGender(actors.front()))] = true;
                        logger::info("OStim has no solo animation for {}; no more solo scenes for that sex this session", NameOf(actors.front()));
                    }
                    _encounters.erase(it);
                    return;
                }
                logger::info("Scene #{} was not started by OStim (code {}); trying SexLab", a_requestId, a_threadId);
                it->ostim = false;
                if (actors.size() == it->actors.size() && SexLab::Found() &&
                    SexLab::StartScene(it->requestId, actors, it->solo, it->preferBed, Settings::Get().location.bedRadius)) {
                    return;  // SexLab answers through OnSceneResult again
                }
                logger::info("Scene #{}: no SexLab fallback (SexLab missing or an actor is gone)", a_requestId);
                _encounters.erase(it);
                return;
            }
            logger::info("Scene #{} was not started by SexLab (code {})", a_requestId, a_threadId);
            _encounters.erase(it);
            return;
        }
        logger::info("Scene #{} started in {} (thread {})", a_requestId, it->ostim ? "OStim" : "SexLab", a_threadId);
        it->started = true;
        it->threadId = a_threadId;
        it->startedAt = _clock;
        OnSceneStarted(*it);
        {
            std::vector<RE::Actor*> members;
            for (auto id : it->actors) {
                members.push_back(RE::TESForm::LookupByID<RE::Actor>(id));
            }
            SendHook("SNCasual_scene", members, it->solo ? "solo" : "");  // Classic only: AI-driven scenes belong to the framework
        }

        // Classic: SkyrimNet learns what happened (nobody is made to speak; SkyrimNet SexLab narrates the scene).
        const auto& ai = Settings::Get().ai;
        if (!it->solo && ai.classicEvents && SkyrimNet::Available()) {
            std::vector<RE::Actor*> present;
            for (auto id : it->actors) {
                if (auto* a = Loaded(id)) {
                    present.push_back(a);
                }
            }
            if (present.size() >= 2) {
                SkyrimNet::ContextEvent(Fill(ai.classicText, present[0], present[1], present), present[0], present[1], present);
            }
        }        // A solo: only the actor learns it (context, nobody speaks). Empty text sends nothing.
        if (it->solo && ai.classicEvents && SkyrimNet::Available()) {
            const auto& text = it->soloRejected && !ai.soloRejectedText.empty() ? ai.soloRejectedText : ai.soloText;
            if (auto* a = it->actors.empty() ? nullptr : Loaded(it->actors.front()); a && !text.empty()) {
                SkyrimNet::ContextEvent(Fill(text, a, nullptr, { a }), a, nullptr, { a });
            }
        }
    }

    void Core::OnSceneStarted(const Encounter& a_enc)
    {
        std::vector<RE::Actor*> actors;
        for (auto id : a_enc.actors) {
            if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id)) {
                actors.push_back(a);
            }
        }
        Notify(NotifyLevel::kAll, (a_enc.solo ? "SNCasual: " + JoinNames(actors) + " can't wait any longer" :
                                                "SNCasual: " + JoinNames(actors) + " give in to their desire"));
        if (Settings::Get().effects.sceneToasts && !actors.empty()) {
            ConfigUI::Get().ShowToast(a_enc.solo ? JoinNames(actors) + " (solo)" : JoinNames(actors),
                SexLab::OStimLoaded() ? (a_enc.ostim ? "Scene started (OStim)" : "Scene started (SexLab)") : "Scene started");
        }

        // Built-in arousal: nearby actors who see it get a boost.
        if (!actors.empty()) {
            const auto center = actors.front()->GetPosition();
            const float radius = Settings::Get().location.scanRadius;
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                for (auto& handle : lists->highActorHandles) {
                    auto ptr = handle.get();
                    auto* a = ptr.get();
                    if (!a || a->IsDead() || std::find(actors.begin(), actors.end(), a) != actors.end()) {
                        continue;
                    }
                    if (a->GetPosition().GetDistance(center) <= radius) {
                        Arousal::OnWitnessedScene(a);
                    }
                }
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (player && std::find(actors.begin(), actors.end(), player) == actors.end() &&
                player->GetPosition().GetDistance(center) <= radius) {
                Arousal::OnWitnessedScene(player);
            }
        }
    }

    void Core::CheckEncounters()
    {
        std::vector<Encounter> finished;
        std::erase_if(_encounters, [&](const Encounter& e) {
            if (!e.started) {
                if (_clock - e.requestedAt > kPendingTimeout) {
                    logger::warn("Scene #{} got no answer from Papyrus; dropping it", e.requestId);
                    return true;
                }
                return false;
            }
            const double running = _clock - e.startedAt;
            if (running < kMinSceneTime) {
                return false;
            }
            // Safety net: a stuck SexLab thread (or one whose actors unloaded) must not hold a slot forever.
            if (running >= Settings::Get().general.sceneTimeoutMinutes * 60.0) {
                logger::warn("Scene #{} still looks active after {:.0f} minutes; no longer counting it", e.requestId, running / 60.0);
                finished.push_back(e);
                return true;
            }
            bool ended = true;
            if (SexLab::HasAnimatingFaction() || e.ostim) {
                for (auto id : e.actors) {
                    auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
                    if (a && !a->IsDead() && SexLab::InAnyScene(a)) {
                        ended = false;
                        break;
                    }
                }
            } else {
                ended = running >= kNoFactionSceneTime;
            }
            if (ended) {
                finished.push_back(e);
            }
            return ended;
        });
        for (const auto& e : finished) {
            FinishEncounter(e);
        }
    }

    void Core::FinishEncounter(const Encounter& a_enc)
    {
        const float until = NowHours() + Settings::Get().general.cooldownMinutes / 60.0f;
        for (auto id : a_enc.actors) {
            _cooldownUntil[id] = until;
            _desperation.erase(id);
            _rejections.erase(id);
            if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id)) {
                Arousal::OnOwnSceneEnded(a);
            }
        }
        logger::info("Scene #{} ended", a_enc.requestId);
        if (!a_enc.solo) {
            std::vector<RE::Actor*> actors;
            for (auto id : a_enc.actors) {
                if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id); a && !a->IsDead()) {
                    actors.push_back(a);
                }
            }
            Relationships::OnSceneEnded(actors, _rng);
        }
    }

    float Core::RejectionLevel(RE::FormID a_id) const
    {
        const auto it = _rejections.find(a_id);
        if (it == _rejections.end()) {
            return 0.0f;
        }
        const float lost = (NowHours() - it->second.atHours) / Settings::Get().ai.desperationDecayHours;
        return std::max(0.0f, it->second.level - std::max(0.0f, lost));
    }

    void Core::SetRejectionLevel(RE::FormID a_id, float a_level)
    {
        if (a_level <= 0.0f) {
            _rejections.erase(a_id);
        } else {
            _rejections[a_id] = { a_level, NowHours() };
        }
    }

    bool Core::PairBarred(RE::FormID a_a, RE::FormID a_b) const
    {
        const auto it = _pairBars.find(PairKey(a_a, a_b));
        return it != _pairBars.end() && it->second > NowHours();
    }

    void Core::PruneRejections()
    {
        constexpr std::size_t kCap = 64;
        std::erase_if(_rejections, [&](const auto& kv) {
            auto* a = RE::TESForm::LookupByID<RE::Actor>(kv.first);
            return !a || a->IsDead() || RejectionLevel(kv.first) <= 0.0f;
        });
        const float now = NowHours();
        std::erase_if(_pairBars, [&](const auto& kv) { return kv.second <= now; });
        while (_rejections.size() > kCap) {  // backstop: drop the least desperate
            auto lowest = std::min_element(_rejections.begin(), _rejections.end(),
                [&](const auto& x, const auto& y) { return RejectionLevel(x.first) < RejectionLevel(y.first); });
            _rejections.erase(lowest);
        }
        while (_pairBars.size() > kCap) {  // backstop: drop the bar ending soonest
            auto soonest = std::min_element(_pairBars.begin(), _pairBars.end(),
                [](const auto& x, const auto& y) { return x.second < y.second; });
            _pairBars.erase(soonest);
        }
    }

    void Core::SoloCheckAI()
    {
        PruneRejections();
        if (_rejections.empty() || SceneRoom(true) == 0) {
            return;
        }
        auto scan = Scanner::Scan([this](RE::FormID id) { return IsReserved(id); });
        if (scan.playerInScene || !scan.childNearby.empty() || !PauseReason(scan).empty()) {
            return;
        }
        const auto max = static_cast<float>(Settings::Get().ai.desperationMax);
        std::size_t started = 0;
        for (const auto& c : scan.eligible) {
            if (started >= kMaxSolosPerCheck || c.isPlayer || c.isCreature || !c.Aroused()) {
                continue;
            }
            if (RejectionLevel(c.id) >= max && Launch(Matcher::Solo(c))) {
                logger::info("{} was turned down {} times; going solo", NameOf(c.actor), static_cast<int>(max));
                SetRejectionLevel(c.id, 0.0f);
                ++started;
            }
        }
    }

    bool Core::AIDriven()
    {
        if (Settings::Get().general.mode != static_cast<std::int32_t>(Mode::kAIDriven)) {
            return false;
        }
        if (!SkyrimNet::Available()) {
            if (!_warnedAIMode) {
                logger::warn("AI-driven mode needs SkyrimNet, which was not found; running as Classic");
                _warnedAIMode = true;
            }
            return false;
        }
        return true;
    }

    bool Core::TakeLlmCall()
    {
        while (!_llmCalls.empty() && _clock - _llmCalls.front() >= 60.0) {
            _llmCalls.pop_front();
        }
        if (_llmCalls.size() >= static_cast<std::size_t>(Settings::Get().ai.maxLlmCallsPerMinute)) {
            return false;
        }
        _llmCalls.push_back(_clock);
        return true;
    }

    bool Core::StartApproach(const Group& a_group)
    {
        // The initiator is an NPC. The anchor is the player when in the group (the player never
        // walks), else the partner the matcher chose first, who has the closest bond to the initiator.
        // A pair of NPCs walk toward each other; in a group of three the other two walk to the anchor.
        RE::Actor* walker = nullptr;
        RE::Actor* target = nullptr;
        std::vector<RE::Actor*> others;
        for (auto* a : a_group.Actors()) {
            if (a->IsPlayerRef()) {
                if (target) {
                    others.push_back(target);
                }
                target = a;
            } else if (!walker) {
                walker = a;
            } else if (!target) {
                target = a;
            } else {
                others.push_back(a);
            }
        }
        if (!walker || !target) {
            return false;
        }
        // SkyrimNet's TalkToNPC package (SkyrimNet_NPCDialoguePackage) waits while its actor sits, so a
        // seated NPC never walks to another NPC. TalkToPlayer has no such branch: walking to the player is fine.
        auto seated = [](RE::Actor* a) {
            const auto* state = a ? a->AsActorState() : nullptr;
            if (!state) {
                return false;
            }
            const auto sit = state->GetSitSleepState();
            return sit == RE::SIT_SLEEP_STATE::kWaitingForSitAnim || sit == RE::SIT_SLEEP_STATE::kIsSitting ||
                   sit == RE::SIT_SLEEP_STATE::kWantToStand;
        };
        if (!target->IsPlayerRef()) {
            const float arrival = Settings::Get().ai.arrivalDistance * (others.empty() ? 1.0f : 1.5f);
            const bool close = walker->GetPosition().GetDistance(target->GetPosition()) <= arrival;
            if (seated(walker) && !close) {
                if (others.empty() && !seated(target)) {
                    logger::debug("Approach: {} is seated, so {} does the walking", NameOf(walker), NameOf(target));
                    std::swap(walker, target);
                } else {
                    logger::info("Approach skipped: {} is seated and {} is out of reach", NameOf(walker), NameOf(target));
                    return false;
                }
            }
            for (auto it = others.begin(); it != others.end();) {
                if (seated(*it) && (*it)->GetPosition().GetDistance(target->GetPosition()) > arrival) {
                    logger::info("Approach: {} is seated and stays out of it", NameOf(*it));
                    it = others.erase(it);
                } else {
                    ++it;
                }
            }
        }
        std::vector<RE::Actor*> members{ walker, target };
        members.insert(members.end(), others.begin(), others.end());
        for (auto* a : members) {
            if (SkyrimNet::IsBusy(a)) {
                logger::info("Approach skipped: SkyrimNet has {} busy", NameOf(a));
                return false;
            }
        }
        for (auto* a : members) {
            SexLab::ForgetLock(a->GetFormID());
        }
        Approach ap;
        ap.id = _nextRequest++;
        ap.walker = walker->GetFormID();
        ap.target = target->GetFormID();
        ap.targetWalks = others.empty() && !target->IsPlayerRef() && !seated(target);
        for (auto* o : others) {
            ap.others.push_back(o->GetFormID());
        }
        for (const auto& [moverId, destId] : ap.Walks()) {
            auto* mover = RE::TESForm::LookupByID<RE::Actor>(moverId);
            auto* dest = RE::TESForm::LookupByID<RE::Actor>(destId);
            if (!mover || !dest || !SkyrimNet::StartApproach(mover, dest)) {
                logger::warn("Approach: could not give {} SkyrimNet's walk-over package", NameOf(mover));
                StopWalks(ap);
                return false;
            }
        }
        ap.startedAt = ap.stageAt = _clock;
        ap.place = PlaceOf(walker);
        ap.startDistance = walker->GetPosition().GetDistance(target->GetPosition());
        _approaches.push_back(ap);
        ++_stats.started;
        SendHook("SNCasual_pair", members);
        SendHook("SNCasual_approach", members);
        _lastLaunchAt = _clock;
        logger::info("Approach #{}: {} walks over to {}{}{}{}", ap.id,
            NameOf(walker), NameOf(target), ap.targetWalks ? " (who walks toward them too)" : "",
            others.empty() ? "" : ", joined by " + JoinNames(others), target->IsPlayerRef() ? " [player]" : "");
        if (Settings::Get().effects.sceneToasts) {
            ConfigUI::Get().ShowToast(others.empty() ? NameOf(walker) + " is approaching " + NameOf(target) :
                                                       NameOf(walker) + " and " + JoinNames(others) + " are approaching " + NameOf(target),
                "Approach");
        }
        return true;
    }

    void Core::UpdateQuiet() const
    {
        const auto& s = Settings::Get();
        const auto when = static_cast<QuietBystanders>(s.ai.quietBystanders);
        std::vector<std::uint32_t> ids;
        if (s.general.enabled && (when == QuietBystanders::kAll || (when == QuietBystanders::kFlirty && s.ai.flirtyApproach))) {
            for (const auto& ap : _approaches) {
                // From the opening line on, not during the walk over.
                if (ap.stage == Approach::Stage::kPrompted || ap.stage == Approach::Stage::kWaitingQuiet) {
                    ids.push_back(ap.id);
                }
            }
        }
        Strictness::Update(ids);
    }

    void Core::CheckApproaches()
    {
        if (_approaches.empty()) {
            SkyrimNet::SetPrivateEligible({});
            return;
        }
        const auto& ai = Settings::Get().ai;
        std::vector<std::pair<Approach, std::pair<bool, const char*>>> ended;
        // Remembers a narration until its speaker answers, so one SkyrimNet dropped can be sent again.
        auto noteCue = [this](Approach& a_ap, const std::string& a_text, RE::Actor* a_by) {
            a_ap.cueText = a_text;
            a_ap.cueBy = a_by->GetFormID();
            a_ap.cueAt = _clock;
            a_ap.cueResends = 0;
            a_ap.cueSince = std::chrono::steady_clock::now();
        };
        std::erase_if(_approaches, [&](Approach& ap) {
            auto* walker = Loaded(ap.walker);
            auto* target = Loaded(ap.target);
            auto end = [&](bool a_scene, const char* a_why) {
                ended.push_back({ ap, { a_scene, a_why } });
                return true;
            };
            if (!walker || !target) {
                return end(false, "one of them is gone (unloaded, dead or disabled)");
            }
            // A third member who is gone, fighting or busy elsewhere is let go; the pair carries on.
            auto dropOther = [&](RE::FormID a_id, const char* a_why) {
                if (auto* o = RE::TESForm::LookupByID<RE::Actor>(a_id)) {
                    SkyrimNet::EndApproach(o, target);
                }
                logger::info("Approach #{}: {} dropped out ({})", ap.id, NameOf(RE::TESForm::LookupByID<RE::Actor>(a_id)), a_why);
                std::erase(ap.others, a_id);
            };
            // A SexLab scene with the initiator and the anchor, from any mod: SkyrimNet SexLab took it from here.
            const bool walkerBusy = SexLab::InAnyScene(walker);
            const bool targetBusy = SexLab::InAnyScene(target);
            if (walkerBusy && targetBusy) {
                logger::info("Approach #{}: {} scene detected", ap.id, SexLab::InOStim(walker) ? "OStim" : "SexLab");
                if (SexLab::InOStim(walker)) {
                    SexLab::NoteOStimSceneType(ap.id, walker);
                }
                return end(true, "a scene started");
            }
            if (walkerBusy || targetBusy) {
                return end(false, "one of them joined another scene");
            }
            if (walker->IsInCombat() || target->IsInCombat()) {
                return end(false, "combat");
            }
            for (auto id : std::vector(ap.others)) {
                auto* o = Loaded(id);
                if (!o) {
                    dropOther(id, "gone");
                } else if (o->IsInCombat()) {
                    dropOther(id, "combat");
                } else if (SexLab::InAnyScene(o)) {
                    dropOther(id, "joined another scene");
                }
            }
            // Same rule as the poll pause (a child within the scan radius of the player), so an
            // approach the poll allowed is not called off by a child who was already there.
            if (ap.stage == Approach::Stage::kWalking || ap.stage == Approach::Stage::kArrived) {
                if (auto* player = RE::PlayerCharacter::GetSingleton(); player && Settings::Get().location.pauseNearChildren) {
                    if (auto* child = Scanner::FindChild(player->GetPosition(), Settings::Get().location.scanRadius)) {
                        logger::info("Approach #{}: called off, {} is nearby", ap.id, NameOf(child));
                        return end(false, "a child came near");
                    }
                }
            }
            std::vector<RE::Actor*> group{ walker, target };
            for (auto id : ap.others) {
                group.push_back(Loaded(id));
            }
            const bool isGroup = group.size() > 2;
            // Groups gather a little wider than a pair stands.
            const float gatherDistance = ai.arrivalDistance * 1.5f;
            // The flirty texts name only {partner}; in a group that stands for the partner and the others.
            auto flirty = [&](std::string a_text) {
                if (isGroup) {
                    for (auto pos = a_text.find("{partner}"); pos != std::string::npos; pos = a_text.find("{partner}", pos + 22)) {
                        a_text.replace(pos, 9, "{partner} and {others}");
                    }
                }
                return Fill(std::move(a_text), walker, target, group);
            };
            const double watch = ai.flirtyApproach ? ai.flirtyWatchSeconds : ai.watchSeconds;
            auto sendPrompt = [&](bool a_withAwareness) {
                const std::string awareness = ai.flirtyApproach ? flirty(ai.flirtyAwarenessText) :
                                                                  Fill(isGroup ? ai.groupAwarenessText : ai.awarenessText, walker, target, group);
                const std::string prompt = ai.flirtyApproach ? flirty(ai.flirtyOpenText) :
                                                               Fill(isGroup ? ai.groupPromptText : ai.promptText, walker, target, group);
                if (a_withAwareness && !awareness.empty()) {
                    SkyrimNet::ContextEvent(awareness, walker, target, group);
                }
                return SkyrimNet::Prompt(prompt, walker, target, group);
            };
            const double inStage = _clock - ap.stageAt;
            // SkyrimNet SexLab locks the actors as soon as its Action_Start claims them, before SexLab starts. A lock
            // means an action was chosen: wait for the scene however long the window says; if the lock goes away and
            // no scene shows up, the scene failed to start (not a "no").
            if (ap.stage == Approach::Stage::kPrompted || ap.stage == Approach::Stage::kWaitingQuiet) {
                bool locked = false;
                for (auto* a : group) {
                    SexLab::QueryLock(a);  // answered before the next tick
                    locked = locked || SexLab::IsLocked(a->GetFormID());
                }
                if (locked) {
                    if (!ap.lockSeen) {
                        logger::info("Approach #{}: SkyrimNet SexLab is setting up a scene", ap.id);
                    }
                    ap.lockSeen = true;
                    ap.lockLostAt = -1.0;
                    return false;
                }
                // OStimNet asks the LLM before it starts a scene. Accepted: keep waiting for the scene (a confirmation box or
                // the start can take a while). Declined: a "no", like a refusal in conversation.
                if (SexLab::OStimNetLoaded()) {
                    std::int32_t eval = 0;
                    for (auto* a : { walker, target }) {
                        const auto r = SexLab::OStimNetEvaluation(a->GetFormID(), ap.promptedAt);
                        eval = r == 2 ? 2 : std::max(eval, r);
                    }
                    if (eval == 2) {
                        logger::info("Approach #{}: OStimNet's evaluation declined the scene", ap.id);
                        return end(false, "no scene followed");
                    }
                    if (eval == 1) {
                        if (ap.ostimAcceptedAt < 0.0) {
                            ap.ostimAcceptedAt = _clock;
                            logger::info("Approach #{}: OStimNet accepted; waiting for its scene", ap.id);
                        }
                        if (_clock - ap.ostimAcceptedAt > kOStimNetStartSeconds) {
                            return end(false, "scene failed to start");
                        }
                        return false;
                    }
                }
                if (ap.lockSeen) {
                    if (ap.lockLostAt < 0.0) {
                        ap.lockLostAt = _clock;
                    } else if (_clock - ap.lockLostAt > kSceneFailGraceSeconds) {
                        return end(false, "scene failed to start");
                    }
                    return false;
                }
            }
            // SkyrimNet drops the talk package from a speaker when their line ends; keep ours on until the approach ends.
            // Walking somewhere private: check every second and override SkyrimNet even mid-line, so no one stalls.
            const bool goingPrivate = ap.privateSpot && !ap.privateArrived;
            if ((ap.stage != Approach::Stage::kWalking || inStage > 3.0) && _clock - ap.keptAt > (goingPrivate ? 1.0 : 4.0)) {
                ap.keptAt = _clock;
                for (const auto& [moverId, destId] : ap.Walks()) {
                    auto* mover = Loaded(moverId);
                    auto* dest = RE::TESForm::LookupByID<RE::TESObjectREFR>(destId);
                    if (mover && dest && SkyrimNet::KeepApproach(mover, dest, goingPrivate)) {
                        ++ap.restores;
                        logger::info("Approach #{}: {} lost the talk package (SkyrimNet ends it after a line); put back ({}x)", ap.id,
                            NameOf(mover), ap.restores);
                    }
                }
            }
            switch (ap.stage) {
            case Approach::Stage::kWalking:
                if (!ap.evaluated) {
                    for (const auto& [moverId, destId] : ap.Walks()) {
                        if (auto* mover = Loaded(moverId)) {
                            mover->EvaluatePackage();  // the packages registered last tick
                        }
                    }
                    ap.evaluated = true;
                }
                {
                    // SkyrimNet's TalkToNPC travels to within 256 units of the target, then sandboxes there. A walker
                    // that stops at 240 never reaches a 200 arrival distance, so NPC pairs count as arrived from 280.
                    const float pairDistance = target->IsPlayerRef() ? ai.arrivalDistance : std::max(ai.arrivalDistance, kTalkToNpcArrival);
                    const bool pairClose = walker->GetPosition().GetDistance(target->GetPosition()) <= (isGroup ? std::max(gatherDistance, pairDistance) : pairDistance);
                    bool othersClose = true;
                    for (std::size_t i = 2; i < group.size(); ++i) {
                        othersClose = othersClose && group[i]->GetPosition().GetDistance(target->GetPosition()) <= gatherDistance;
                    }
                    if (pairClose && !othersClose && inStage > ai.approachTimeout) {
                        // The initiator made it; whoever is still on the way is left out.
                        for (std::size_t i = 2; i < group.size(); ++i) {
                            if (group[i]->GetPosition().GetDistance(target->GetPosition()) > gatherDistance) {
                                dropOther(group[i]->GetFormID(), "did not arrive in time");
                            }
                        }
                        group = { walker, target };
                        for (auto id : ap.others) {
                            group.push_back(Loaded(id));
                        }
                        othersClose = true;
                    }
                    // A few seconds in: if nobody runs SkyrimNet's walk package and they are no closer, another mod's
                    // package outranks ours. End now, naming it, instead of waiting out the whole timeout.
                    if (!pairClose && !ap.walkChecked && inStage > kWalkCheckSeconds) {
                        ap.walkChecked = true;
                        bool anyWalking = false;
                        std::vector<std::string> held;
                        for (const auto& [moverId, destId] : ap.Walks()) {
                            auto* mover = Loaded(moverId);
                            const auto* pack = mover ? mover->GetCurrentPackage() : nullptr;
                            const auto* file = pack ? pack->GetFile(0) : nullptr;
                            if (!pack || !file || file->GetFilename() == "SkyrimNet.esp"sv) {
                                anyWalking = true;  // ours, or a runtime package we cannot place: give it the benefit
                            } else if (mover) {
                                const char* edid = pack->GetFormEditorID();
                                const std::string name = edid && *edid ? std::string{ edid } : std::format("{:06X}", pack->GetLocalFormID());
                                logger::info("Approach #{}: {} keeps {} from {} instead of walking", ap.id, NameOf(mover), name, file->GetFilename());
                                held.push_back(name);
                            }
                        }
                        const double distance = walker->GetPosition().GetDistance(target->GetPosition());
                        if (!anyWalking && !held.empty() && distance > ap.startDistance - 50.0f) {
                            ap.heldBy = held.front();
                            return end(false, "held by another mod's package");
                        }
                    }
                    if (pairClose && othersClose) {
                        ap.stage = Approach::Stage::kArrived;
                        ap.stageAt = _clock;
                        logger::info("Approach #{}: {} gathered", ap.id, JoinNames(group));
                    } else if (inStage > ai.approachTimeout) {
                        logger::info("Approach #{}: {} still {:.0f} units from {} (started {:.0f} away)", ap.id, NameOf(walker),
                            walker->GetPosition().GetDistance(target->GetPosition()), NameOf(target), ap.startDistance);
                        for (const auto& [moverId, destId] : ap.Walks()) {
                            if (auto* mover = Loaded(moverId)) {
                                const auto* pack = mover->GetCurrentPackage();
                                const auto* state = mover->AsActorState();
                                logger::info("Approach #{}: {} was running package {:08X} {}, sit state {}", ap.id, NameOf(mover),
                                    pack ? pack->GetFormID() : 0, pack ? pack->GetFormEditorID() : "",
                                    state ? static_cast<int>(state->GetSitSleepState()) : -1);
                            }
                        }
                        return end(false, "did not arrive in time");
                    } else {
                        break;
                    }
                }
                [[fallthrough]];  // arrived: prompt on this same tick
            case Approach::Stage::kArrived:
                if (!TakeLlmCall()) {
                    if (_clock - ap.stageAt > watch) {
                        return end(false, "no AI calls left this minute");
                    }
                    break;
                }
                if (!sendPrompt(true)) {
                    return end(false, "SkyrimNet did not take the prompt");
                }
                ap.stage = Approach::Stage::kPrompted;
                ap.stageAt = _clock;
                ap.promptedAt = std::chrono::steady_clock::now();
                logger::info("Approach #{}: {} prompted to speak to {}{}", ap.id, NameOf(walker), NameOf(target), isGroup ? " and " + JoinNames(std::vector<RE::Actor*>(group.begin() + 2, group.end())) : "");
                break;
            case Approach::Stage::kPrompted:
                if (ap.privateSpot && !ap.privateArrived) {
                    // GoSomewherePrivate: walk there first, then the one who picked it speaks and the wait starts over.
                    auto* spot = RE::TESForm::LookupByID<RE::TESObjectREFR>(ap.privateSpot);
                    bool there = spot != nullptr;  // everyone is at the spot right now
                    bool been = spot != nullptr;   // everyone has been there, though some may have drifted off or sat down
                    if (spot) {
                        for (auto* a : group) {
                            const bool at = a->GetPosition().GetDistance(spot->GetPosition()) <= kTalkToNpcArrival;
                            const bool seen = std::ranges::find(ap.privateSeen, a->GetFormID()) != ap.privateSeen.end();
                            if (at && !seen && !ap.privateRegroup) {
                                ap.privateSeen.push_back(a->GetFormID());
                                logger::info("Approach #{}: {} reached the private spot after {:.0f}s", ap.id, NameOf(a), inStage);
                            }
                            there = there && at;
                            been = been && (at || seen);
                        }
                    }
                    if (!there && spot && (!been || ap.privateRegroup) && inStage < (ap.privateRegroup ? 30.0 : Settings::Get().location.privateWalkTimeout + 30.0)) {
                        break;
                    }
                    if (!there && spot && !ap.privateRegroup) {
                        // Someone is stuck (stairs, a door, a crowd), or arrived first and wandered off or sat down
                        // (the walk package sandboxes within 512 units once there): everyone gathers around whoever got closest,
                        // so the scene does not start with one of them across the room.
                        RE::Actor* lead = nullptr;
                        float best = std::numeric_limits<float>::max();
                        for (auto* a : group) {
                            const float d = a->GetPosition().GetDistance(spot->GetPosition());
                            logger::info("Approach #{}: {} is {:.0f} units from the private spot", ap.id, NameOf(a), d);
                            if (d < best) {
                                best = d;
                                lead = a;
                            }
                        }
                        SkyrimNet::EndApproach(lead, spot);  // the one who got closest waits where they are
                        ap.privateRegroup = true;
                        ap.privateSpot = lead->GetFormID();
                        ap.stageAt = _clock;
                        ap.keptAt = -1.0;
                        for (const auto& [moverId, destId] : ap.Walks()) {
                            if (auto* mover = Loaded(moverId)) {
                                const auto* state = mover->AsActorState();
                                if (state && state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
                                    mover->StopInteractingQuick(true);  // TalkToNPC waits while its actor sits
                                    logger::info("Approach #{}: {} gets up to join {}", ap.id, NameOf(mover), NameOf(lead));
                                }
                                SkyrimNet::StartApproach(mover, lead);
                                mover->EvaluatePackage();
                            }
                        }
                        logger::info("Approach #{}: {}; gathering around {} instead", ap.id,
                            been ? "everyone arrived, but not at the same time" : "not everyone made it", NameOf(lead));
                        break;
                    }
                    // SkyrimNet drops a narration that waits more than 15 seconds behind other talk: send it in a gap.
                    if (ap.privateReadyAt < 0.0) {
                        ap.privateReadyAt = _clock;
                    }
                    if (SkyrimNet::SecondsSinceAnyLine() < 1.5 && _clock - ap.privateReadyAt < kCueWaitSeconds) {
                        break;
                    }
                    if (!TakeLlmCall()) {
                        break;
                    }
                    ap.privateArrived = true;
                    auto* by = Loaded(ap.privateBy);
                    auto* speaker = by ? by : walker;
                    auto* partner = speaker == target ? walker : target;
                    logger::info("Approach #{}: {} the private spot", ap.id, there ? "everyone reached" : "took too long walking to");
                    const auto arrivalText = Fill(ai.privateArrivalText, speaker, partner, group);
                    if (SkyrimNet::Prompt(arrivalText, speaker, partner, group)) {
                        noteCue(ap, arrivalText, speaker);
                    }
                    ap.stageAt = _clock;
                    ap.promptedAt = std::chrono::steady_clock::now();
                    ap.pushesDone = 99;  // the build-up is done; now it is up to them
                    ap.extended = false;
                    ap.retried = true;  // no second opening line if the initiator stays quiet from here
                    break;
                }
                // A cue nobody answered was dropped by SkyrimNet (others held the floor): send it again in a gap.
                if (!ap.cueText.empty()) {
                    auto* by = Loaded(ap.cueBy);
                    if (!by || SkyrimNet::SpokeSince(ap.cueBy, ap.cueSince)) {
                        ap.cueText.clear();
                    } else if (_clock - ap.cueAt > kCueAnswerSeconds) {
                        if (ap.cueResends >= 2 || _clock - ap.cueAt > kCueAnswerSeconds + 60.0) {  // or no gap for a minute
                            logger::info("Approach #{}: {} never answered the cue", ap.id, NameOf(by));
                            ap.cueText.clear();
                        } else if (SkyrimNet::SecondsSinceAnyLine() >= 1.5 && TakeLlmCall()) {
                            ++ap.cueResends;
                            ap.cueAt = _clock;
                            SkyrimNet::Prompt(ap.cueText, by, by == target ? walker : target, group);
                            logger::info("Approach #{}: {} did not get to speak; cue sent again ({} of 2)", ap.id, NameOf(by), ap.cueResends);
                            if (ap.privateArrived) {
                                ap.stageAt = _clock;  // the wait starts when they can actually talk
                            }
                        }
                    }
                    if (!ap.cueText.empty()) {
                        break;
                    }
                }
                // Nudges for a conversation that is going somewhere. Classic: one halfway, telling the initiator
                // to make their move. Flirty: a quarter through (flirt) and three quarters through (proposition).
                // An event is context only, sent at once. Narration makes the initiator speak, so it waits for a
                // gap in the talk (up to a quarter of the window), then that nudge is skipped.
                {
                    struct Push
                    {
                        double at;
                        std::string text;
                        bool speaks;
                    };
                    std::vector<Push> pushes;
                    if (ai.flirtyApproach) {
                        pushes.push_back({ 0.25, flirty(ai.flirtyEarlyText), ai.flirtyEarlySpeaks });
                        pushes.push_back({ 0.75, flirty(ai.flirtyLateText), ai.flirtyLateSpeaks });
                    } else {
                        pushes.push_back({ 0.5, Fill(ai.nudgeText, walker, target, group), ai.nudgeSpeaks });
                    }
                    if (ap.pushesDone < pushes.size()) {
                        const auto& push = pushes[ap.pushesDone];
                        const auto n = ap.pushesDone + 1;
                        // Flirty stall rescue: they talked, then went quiet for kStallSeconds with a push still to
                        // come (a side conversation took over, or they ran out of things to say). Send it now, spoken.
                        const auto stallFrom = std::chrono::steady_clock::now() - std::chrono::seconds(static_cast<int>(kStallSeconds));
                        const bool stalled = ai.flirtyApproach && !push.text.empty() && SkyrimNet::SpokeSince(ap.walker, ap.promptedAt) &&
                                             inStage > kStallSeconds && (ap.lastPushAt < 0.0 || _clock - ap.lastPushAt > kStallSeconds) &&
                                             std::ranges::none_of(group, [&](RE::Actor* a) { return SkyrimNet::SpokeSince(a->GetFormID(), stallFrom); });
                        if (push.text.empty()) {
                            ap.pushesDone = n;
                        } else if (stalled && inStage <= watch * push.at) {
                            // The pair is quiet; others may be talking. SkyrimNet queues the narration behind them.
                            if (TakeLlmCall()) {
                                ap.pushesDone = n;
                                ap.lastPushAt = _clock;
                                if (SkyrimNet::Prompt(push.text, walker, target, group)) {
                                    noteCue(ap, push.text, walker);
                                    logger::info("Approach #{}: quiet for {:.0f}s; {} nudged early ({} of {}, narration)", ap.id, kStallSeconds, NameOf(walker), n, pushes.size());
                                }
                            }
                        } else if (inStage > watch * push.at && SkyrimNet::SpokeSince(ap.walker, ap.promptedAt)) {
                            if (!push.speaks && !stalled) {
                                ap.pushesDone = n;
                                ap.lastPushAt = _clock;
                                if (SkyrimNet::ContextEvent(push.text, walker, target, group)) {
                                    logger::info("Approach #{}: {} nudged ({} of {}, event)", ap.id, NameOf(walker), n, pushes.size());
                                }
                            } else if (inStage > watch * (push.at + 0.25) && !stalled) {
                                ap.pushesDone = n;
                                logger::debug("Approach #{}: no quiet moment for nudge {}; skipped", ap.id, n);
                            } else if ((stalled || SkyrimNet::SecondsSinceAnyLine() >= 3.0) && TakeLlmCall()) {
                                ap.pushesDone = n;
                                ap.lastPushAt = _clock;
                                if (SkyrimNet::Prompt(push.text, walker, target, group)) {
                                    noteCue(ap, push.text, walker);
                                    logger::info("Approach #{}: {} nudged ({} of {}, narration)", ap.id, NameOf(walker), n, pushes.size());
                                }
                            }
                        }
                    }
                }
                if (inStage > watch) {
                    // Still talking: keep watching (up to twice the wait) instead of cutting a live conversation off.
                    const auto recent = std::chrono::steady_clock::now() - std::chrono::seconds(static_cast<int>(kStillTalkingSeconds));
                    const bool talking = std::ranges::any_of(group, [&](RE::Actor* a) { return SkyrimNet::SpokeSince(a->GetFormID(), recent); });
                    if (talking && inStage < watch * 2.0) {
                        if (!ap.extended) {
                            ap.extended = true;
                            logger::info("Approach #{}: still talking when the wait ran out; watching a while longer", ap.id);
                        }
                        break;
                    }
                    if (SkyrimNet::SpokeSince(ap.walker, ap.promptedAt)) {
                        return end(false, "no scene followed");  // she asked; the answer was no
                    }
                    if (ap.retried) {
                        return end(false, "never got to speak");
                    }
                    // Other conversations held the floor: wait for SkyrimNet to go quiet, then ask again.
                    ap.stage = Approach::Stage::kWaitingQuiet;
                    ap.stageAt = _clock;
                    logger::info("Approach #{}: {} never got to speak; waiting for a quiet moment to try again", ap.id, NameOf(walker));
                }
                break;
            case Approach::Stage::kWaitingQuiet:
                if (SkyrimNet::SpokeSince(ap.walker, ap.promptedAt)) {
                    // A late answer to the first prompt: watch for a scene again, as a real attempt.
                    ap.retried = true;
                    ap.stage = Approach::Stage::kPrompted;
                    ap.stageAt = _clock;
                    break;
                }
                if (inStage > ai.retryHoldSeconds) {
                    return end(false, "never got to speak");
                }
                if (SkyrimNet::SecondsSinceAnyLine() < kQuietSeconds || std::ranges::any_of(group, [](RE::Actor* a) { return SkyrimNet::IsBusy(a); }) ||
                    !TakeLlmCall()) {
                    break;
                }
                if (!sendPrompt(false)) {
                    return end(false, "SkyrimNet did not take the prompt");
                }
                ap.retried = true;
                ap.stage = Approach::Stage::kPrompted;
                ap.stageAt = _clock;
                ap.promptedAt = std::chrono::steady_clock::now();
                logger::info("Approach #{}: quiet now; {} prompted a second time", ap.id, NameOf(walker));
                break;
            }
            return false;
        });
        for (const auto& [ap, result] : ended) {
            EndApproach(ap, result.first, result.second);
        }
        // Who SkyrimNet may offer GoSomewherePrivate to: NPCs talking in an approach that has not gone private yet.
        std::vector<RE::FormID> canGoPrivate;
        if (ai.privateAction) {
            for (const auto& ap : _approaches) {
                if (ap.privateSpot || (ap.stage != Approach::Stage::kPrompted && ap.stage != Approach::Stage::kWaitingQuiet)) {
                    continue;
                }
                const auto members = ap.Members();
                if (std::ranges::any_of(members, [](RE::FormID id) { return id == 0x14; })) {
                    continue;  // the player is not walked anywhere
                }
                canGoPrivate.insert(canGoPrivate.end(), members.begin(), members.end());
            }
        }
        SkyrimNet::SetPrivateEligible(std::move(canGoPrivate));
    }

    void Core::GoPrivate(RE::FormID a_actor)
    {
        const auto& ai = Settings::Get().ai;
        auto it = std::ranges::find_if(_approaches, [&](const Approach& ap) {
            const auto m = ap.Members();
            return std::ranges::find(m, a_actor) != m.end();
        });
        auto* picker = Loaded(a_actor);
        if (!ai.privateAction || it == _approaches.end() || !picker) {
            logger::info("GoSomewherePrivate picked by {}, who is not in an approach; ignored", NameOf(picker));
            return;
        }
        auto& ap = *it;
        if (ap.privateSpot) {
            return;  // already on the way
        }
        std::vector<RE::Actor*> group;
        for (auto id : ap.Members()) {
            if (auto* a = Loaded(id)) {
                group.push_back(a);
            }
        }
        // The picker leads: the spot is searched from where they stand.
        std::ranges::stable_partition(group, [&](RE::Actor* a) { return a == picker; });
        const auto spot = Scanner::FindPrivateSpot(group, 1500.0f);  // nearby: a long walk mid-conversation stalls and looks odd
        auto* other = group.size() > 1 ? group[1] : nullptr;
        if (!spot.ref) {
            logger::info("Approach #{}: {} picked GoSomewherePrivate, but there is no better spot ({})", ap.id, NameOf(picker), spot.why);
            SkyrimNet::ContextEvent(Fill(spot.alreadyPrivate ? "{initiator} and {partner} are already alone here." :
                                                                                     "{initiator} looks around, but there is nowhere more private nearby.",
                                        picker, other, group),
                picker, other, group);
            return;
        }
        for (auto* a : group) {
            const auto* state = a->AsActorState();
            if (state && state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
                a->StopInteractingQuick(true);  // TalkToNPC waits while its actor sits; get up first
                logger::info("Approach #{}: {} gets up to go", ap.id, NameOf(a));
            }
        }
        ap.privateSpot = spot.ref->GetFormID();
        ap.privateBy = a_actor;
        ap.privateArrived = false;
        ap.cueText.clear();  // an unanswered nudge is moot now
        ap.stage = Approach::Stage::kPrompted;
        ap.stageAt = _clock;
        ap.keptAt = -1.0;
        for (const auto& [moverId, destId] : ap.Walks()) {
            auto* mover = Loaded(moverId);
            if (mover && SkyrimNet::StartApproach(mover, spot.ref)) {
                mover->EvaluatePackage();
            }
        }
        // Without this the partner often starts the scene in their very next reply, halfway there.
        if (other && !ai.privateLeaveText.empty()) {
            SkyrimNet::ContextEvent(Fill(ai.privateLeaveText, picker, other, group), picker, other, group);
        }
        logger::info("Approach #{}: {} picked GoSomewherePrivate; {} head for {} {:08X} {:.0f} units away ({} can see it, {} nearby there; {} and {} here)", ap.id,
            NameOf(picker), JoinNames(group), spot.bed ? "a bed" : "a quieter spot", spot.ref->GetFormID(), spot.distance, spot.viewers, spot.bystanders,
            spot.viewersHere, spot.here);
        if (Settings::Get().effects.sceneToasts) {
            ConfigUI::Get().ShowToast(NameOf(picker) + " leads " + (other ? NameOf(other) : std::string{ "them" }) + " somewhere private", "Approach");
        }
    }

    void Core::StopWalks(const Approach& a_approach)
    {
        for (const auto& [moverId, destId] : a_approach.Walks()) {
            if (auto* mover = RE::TESForm::LookupByID<RE::Actor>(moverId)) {
                SkyrimNet::EndApproach(mover, RE::TESForm::LookupByID<RE::TESObjectREFR>(destId));
            }
        }
    }

    void Core::EndApproach(const Approach& a_approach, bool a_sceneStarted, const char* a_why)
    {
        auto* walker = RE::TESForm::LookupByID<RE::Actor>(a_approach.walker);
        auto* target = RE::TESForm::LookupByID<RE::Actor>(a_approach.target);
        StopWalks(a_approach);
        const std::string_view why{ a_why };
        if (a_sceneStarted) {
            ++_stats.scenes;
        } else if (why == "did not arrive in time") {
            ++_stats.notArrived;
        } else if (why == "never got to speak") {
            ++_stats.neverSpoke;
        } else if (why == "no scene followed") {
            ++_stats.noScene;
        } else {
            ++_stats.other;
        }
        auto& place = _statsByPlace[a_approach.place];
        ++place.finished;
        if (a_sceneStarted) {
            ++place.scenes;
        } else if (why == "no scene followed") {
            ++place.noScene;
        } else if (why == "did not arrive in time") {
            ++place.notArrived;
        } else if (why == "never got to speak") {
            ++place.neverSpoke;
        } else {
            ++place.other;
        }
        logger::info("Approach #{} in {}: {} of {} led to a scene there", a_approach.id, a_approach.place, place.scenes, place.finished);
        const auto done = _stats.scenes + _stats.notArrived + _stats.noScene + _stats.other + _stats.neverSpoke;
        const std::string whyText = a_approach.heldBy.empty() ? std::string{ why } : "held by " + a_approach.heldBy;
        logger::info("Approach #{} in {} ended: {}. AI approaches: {}, led to scene: {} ({:.0f}%); no scene after prompt {}, never got to speak {}, did not arrive {}, other {}",
            a_approach.id, a_approach.place, whyText, done, _stats.scenes, done ? 100.0 * _stats.scenes / done : 0.0, _stats.noScene, _stats.neverSpoke, _stats.notArrived, _stats.other);
        if (a_sceneStarted) {
            // Counted, cooled down and rewarded like any SNCasual scene from here on.
            Encounter enc;
            enc.requestId = a_approach.id;
            enc.started = true;
            enc.requestedAt = enc.startedAt = _clock;
            enc.actors = { a_approach.walker, a_approach.target };
            for (auto id : a_approach.others) {
                if (auto* o = RE::TESForm::LookupByID<RE::Actor>(id); o && SexLab::InAnyScene(o)) {
                    enc.actors.push_back(id);
                    logger::info("Approach #{}: {} joined the scene too", a_approach.id, NameOf(o));
                } else {
                    logger::info("Approach #{}: {} was left out of the scene", a_approach.id, NameOf(o));
                }
            }
            {
                // SNCasual_approachsuccess: everyone the scene took, initiator first.
                std::vector<RE::Actor*> members;
                for (auto id : enc.actors) {
                    members.push_back(RE::TESForm::LookupByID<RE::Actor>(id));
                }
                SendHook("SNCasual_approachsuccess", members);
            }
            _encounters.push_back(enc);
            OnSceneStarted(enc);
            return;
        }
        {
            // SNCasual_failedapproach: "names|reason" for other mods and SkyrimNet triggers.
            const char* reason = why == "no scene followed"      ? "refused" :
                                 why == "scene failed to start" ? "scene_failed" :
                                 why == "never got to speak"     ? "never_spoke" :
                                 why == "did not arrive in time" ? "timeout" :
                                 (why == "combat" || why == "one of them joined another scene" || why == "a child came near" ||
                                     why.starts_with("one of them is gone")) ?
                                                                   "interrupted" :
                                                                   "other";
            std::vector<RE::Actor*> members;
            for (auto id : a_approach.Members()) {
                members.push_back(RE::TESForm::LookupByID<RE::Actor>(id));
            }
            // Held by another mod's package: "held:<package editor ID>".
            SendHook("SNCasual_failedapproach", members, a_approach.heldBy.empty() ? std::string{ reason } : "held:" + a_approach.heldBy);
        }
        const auto& ai = Settings::Get().ai;
        const float until = NowHours() + ai.declineCooldownMinutes / 60.0f;
        auto rest = [&](RE::FormID a_id) {
            if (auto* a = RE::TESForm::LookupByID<RE::Actor>(a_id); a && !a->IsPlayerRef() && ai.declineCooldownMinutes > 0.0f) {
                _cooldownUntil[a_id] = std::max(_cooldownUntil[a_id], until);
            }
        };
        if (why == "no scene followed") {
            // A real "no": the initiator gets keener instead of resting, and looks elsewhere.
            const float level = RejectionLevel(a_approach.walker) + 1.0f;
            SetRejectionLevel(a_approach.walker, level);
            _pairBars[PairKey(a_approach.walker, a_approach.target)] = NowHours() + ai.pairBarHours;
            for (auto id : a_approach.others) {
                _pairBars[PairKey(a_approach.walker, id)] = NowHours() + ai.pairBarHours;
                rest(id);
            }
            PruneRejections();
            rest(a_approach.target);
            logger::info("{} was turned down by {}: desperation {:.1f} of {}, kept apart for {:.1f} game hours", NameOf(walker),
                NameOf(target), level, ai.desperationMax, ai.pairBarHours);
            return;
        }
        for (auto id : a_approach.Members()) {
            rest(id);
        }
    }

    json Core::DebugScan()
    {
        auto scan = Scanner::Scan([this](RE::FormID id) { return IsReserved(id); });
        auto out = scan.ToJson();
        out["activeEncounters"] = _encounters.size();
        json scenes = json::array();
        for (const auto& e : _encounters) {
            std::vector<RE::Actor*> actors;
            for (auto id : e.actors) {
                if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id)) {
                    actors.push_back(a);
                }
            }
            scenes.push_back({ { "id", e.requestId }, { "actors", JoinNames(actors) }, { "solo", e.solo },
                { "started", e.started }, { "framework", e.ostim ? "OStim" : "SexLab" }, { "seconds", static_cast<int>(_clock - (e.started ? e.startedAt : e.requestedAt)) } });
        }
        out["scenes"] = std::move(scenes);
        json approaches = json::array();
        for (const auto& ap : _approaches) {
            auto* walker = RE::TESForm::LookupByID<RE::Actor>(ap.walker);
            auto* target = RE::TESForm::LookupByID<RE::Actor>(ap.target);
            const char* stage = ap.stage == Approach::Stage::kWalking ? "walking" :
                                ap.stage == Approach::Stage::kArrived ? "arrived" : ap.stage == Approach::Stage::kWaitingQuiet ? "waitingQuiet" :
                                (ap.privateSpot && !ap.privateArrived) ? "goingPrivate" : ap.privateSpot ? "private" : (ap.retried ? "retry" : "prompted");
            const float distance = walker && target ? walker->GetPosition().GetDistance(target->GetPosition()) : -1.0f;
            json others = json::array();
            for (auto id : ap.others) {
                auto* o = RE::TESForm::LookupByID<RE::Actor>(id);
                others.push_back({ { "name", NameOf(o) }, { "distance", o && target ? static_cast<int>(o->GetPosition().GetDistance(target->GetPosition())) : -1 } });
            }
            approaches.push_back({ { "id", ap.id }, { "walker", NameOf(walker) }, { "target", NameOf(target) }, { "stage", stage },
                { "seconds", static_cast<int>(_clock - ap.stageAt) }, { "distance", static_cast<int>(distance) },
                { "targetWalks", ap.targetWalks }, { "others", std::move(others) } });
        }
        out["approaches"] = std::move(approaches);
        json desperate = json::array();
        for (const auto& [id, r] : _rejections) {
            if (const float level = RejectionLevel(id); level > 0.0f) {
                desperate.push_back({ { "name", NameOf(RE::TESForm::LookupByID<RE::Actor>(id)) }, { "level", std::round(level * 10.0f) / 10.0f } });
            }
        }
        out["desperation"] = std::move(desperate);
        out["desperationMax"] = Settings::Get().ai.desperationMax;
        json bars = json::array();
        const float nowHours = NowHours();
        for (const auto& [key, until] : _pairBars) {
            if (until > nowHours) {
                bars.push_back({ { "a", NameOf(RE::TESForm::LookupByID<RE::Actor>(static_cast<RE::FormID>(key >> 32))) },
                    { "b", NameOf(RE::TESForm::LookupByID<RE::Actor>(static_cast<RE::FormID>(key & 0xFFFFFFFF))) },
                    { "minutes", static_cast<int>((until - nowHours) * 60.0f) } });
            }
        }
        out["pairBars"] = std::move(bars);
        out["approachStats"] = { { "started", _stats.started }, { "scenes", _stats.scenes }, { "notArrived", _stats.notArrived },
            { "noScene", _stats.noScene }, { "other", _stats.other }, { "neverSpoke", _stats.neverSpoke }, { "inProgress", _approaches.size() } };
        out["ostimSceneTypes"] = SexLab::OStimSceneTypes();
        json places = json::array();
        for (const auto& [name, p] : _statsByPlace) {
            places.push_back({ { "place", name }, { "finished", p.finished }, { "scenes", p.scenes }, { "noScene", p.noScene }, { "notArrived", p.notArrived }, { "other", p.other }, { "neverSpoke", p.neverSpoke } });
        }
        out["approachPlaces"] = std::move(places);
        out["skyrimNetFound"] = SkyrimNet::Available();
        out["paused"] = PauseReason(scan);
        out["consentPending"] = _consent.has_value();
        out["excludedByMods"] = Rules::ExcludedCount();
        out["blacklistedHere"] = Rules::BlacklistedAt(RE::PlayerCharacter::GetSingleton());
        out["aiDriven"] = Settings::Get().general.mode == static_cast<std::int32_t>(Mode::kAIDriven);
        out["sexlabFound"] = SexLab::Found();
        out["ostimFound"] = SexLab::OStimLoaded();
        out["arousalSource"] = Arousal::UsingArousalMod() ? "arousal mod" : "built-in";
        out["bondCount"] = Relationships::BondCount();
        out["bonds"] = Relationships::BondsJson(50);
        out["slenFound"] = Relationships::SlenLoaded();
        return out;
    }

    void Core::ClearActiveScenes()
    {
        logger::info("Cleared {} active SNCasual scene(s) and {} approach(es) from the Debug tab", _encounters.size(), _approaches.size());
        _consent.reset();
        _encounters.clear();
        auto approaches = std::move(_approaches);
        _approaches.clear();
        for (const auto& ap : approaches) {
            StopWalks(ap);
        }
    }

    void Core::DebugPollNow()
    {
        if (!_ready) {
            return;
        }
        _ignoreDelay = true;  // the debug poll skips the delay between scenes
        _pollNote.clear();
        if (CanStartScenes()) {
            Poll();
        } else {
            _pollNote = SexLab::OStimLoaded() ? "Still starting up; try again in a few seconds" : "Neither SexLab nor OStim was found";
        }
        _ignoreDelay = false;
        // A started approach or scene shows its own popup; otherwise say what the poll found.
        if (!_pollNote.empty()) {
            ConfigUI::Get().ShowToast(_pollNote, "Poll");
        }
    }

    void Core::Save(SKSE::SerializationInterface* a_intfc) const
    {
        const float now = NowHours();
        std::vector<std::pair<RE::FormID, float>> live;
        for (const auto& [id, until] : _cooldownUntil) {
            if (until > now) {
                live.emplace_back(id, until);
            }
        }
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(live.size()));
        for (const auto& [id, until] : live) {
            a_intfc->WriteRecordData(id);
            a_intfc->WriteRecordData(until);
        }
    }

    void Core::Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t)
    {
        _cooldownUntil.clear();
        if (a_version != 1) {
            return;
        }
        std::uint32_t count = 0;
        if (!a_intfc->ReadRecordData(count)) {
            return;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID oldId = 0;
            float until = 0.0f;
            if (!a_intfc->ReadRecordData(oldId) || !a_intfc->ReadRecordData(until)) {
                break;
            }
            RE::FormID newId = 0;
            if (a_intfc->ResolveFormID(oldId, newId)) {
                _cooldownUntil[newId] = until;
            }
        }
    }

    void Core::SaveWalks(SKSE::SerializationInterface* a_intfc) const
    {
        // Every walk-over package in use, as (mover, destination) pairs; removed again after loading.
        std::vector<std::pair<RE::FormID, RE::FormID>> walks;
        for (const auto& ap : _approaches) {
            const auto w = ap.Walks();
            walks.insert(walks.end(), w.begin(), w.end());
        }
        for (const auto& pw : _privateWalks) {
            for (auto id : pw.actors) {
                walks.emplace_back(id, pw.spot);
            }
        }
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(walks.size()));
        for (const auto& [mover, dest] : walks) {
            a_intfc->WriteRecordData(mover);
            a_intfc->WriteRecordData(dest);
        }
    }

    void Core::LoadWalks(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
    {
        _staleWalks.clear();
        std::uint32_t count = 0;
        if (a_version != 1 || !a_intfc->ReadRecordData(count)) {
            return;
        }
        for (std::uint32_t i = 0; i < count && i < 64; ++i) {
            RE::FormID walker = 0;
            RE::FormID target = 0;
            if (!a_intfc->ReadRecordData(walker) || !a_intfc->ReadRecordData(target)) {
                break;
            }
            RE::FormID w = 0;
            RE::FormID t = 0;
            if (a_intfc->ResolveFormID(walker, w)) {
                a_intfc->ResolveFormID(target, t);
                _staleWalks.emplace_back(w, t);
            }
        }
    }

    void Core::SaveRejections(SKSE::SerializationInterface* a_intfc) const
    {
        // Only live entries: decayed levels and expired bars are not saved.
        std::vector<std::pair<RE::FormID, Rejection>> levels;
        for (const auto& [id, r] : _rejections) {
            if (const float level = RejectionLevel(id); level > 0.0f) {
                levels.emplace_back(id, Rejection{ level, NowHours() });
            }
        }
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(levels.size()));
        for (const auto& [id, r] : levels) {
            a_intfc->WriteRecordData(id);
            a_intfc->WriteRecordData(r.level);
            a_intfc->WriteRecordData(r.atHours);
        }
        const float now = NowHours();
        std::vector<std::pair<std::uint64_t, float>> bars;
        for (const auto& [key, until] : _pairBars) {
            if (until > now) {
                bars.emplace_back(key, until);
            }
        }
        a_intfc->WriteRecordData(static_cast<std::uint32_t>(bars.size()));
        for (const auto& [key, until] : bars) {
            a_intfc->WriteRecordData(static_cast<RE::FormID>(key >> 32));
            a_intfc->WriteRecordData(static_cast<RE::FormID>(key & 0xFFFFFFFF));
            a_intfc->WriteRecordData(until);
        }
    }

    void Core::LoadRejections(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
    {
        _rejections.clear();
        _pairBars.clear();
        std::uint32_t count = 0;
        if (a_version != 1 || !a_intfc->ReadRecordData(count)) {
            return;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID id = 0;
            Rejection r;
            if (!a_intfc->ReadRecordData(id) || !a_intfc->ReadRecordData(r.level) || !a_intfc->ReadRecordData(r.atHours)) {
                return;
            }
            if (RE::FormID resolved = 0; a_intfc->ResolveFormID(id, resolved) && i < 64) {
                _rejections[resolved] = r;  // dead or vanished actors are pruned at the first poll
            }
        }
        if (!a_intfc->ReadRecordData(count)) {
            return;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID a = 0;
            RE::FormID b = 0;
            float until = 0.0f;
            if (!a_intfc->ReadRecordData(a) || !a_intfc->ReadRecordData(b) || !a_intfc->ReadRecordData(until)) {
                return;
            }
            RE::FormID ra = 0;
            RE::FormID rb = 0;
            if (a_intfc->ResolveFormID(a, ra) && a_intfc->ResolveFormID(b, rb)) {
                _pairBars[PairKey(ra, rb)] = until;
            }
        }
    }

    void Core::Revert()
    {
        _encounters.clear();
        _approaches.clear();  // SkyrimNet's package rows are not saved (isPersistent false)
        _privateWalks.clear();
        _staleWalks.clear();  // filled again by LoadWalks when the save has some
        _childPaused = false;
        _rejections.clear();
        _pairBars.clear();
        _llmCalls.clear();
        _stats = {};
        _statsByPlace.clear();
        _lastLaunchAt = -1.0e9;
        _cooldownUntil.clear();
        _desperation.clear();
        _pollAccum = 0.0f;
        _soloAccum = 0.0f;
        _warnedAIMode = false;
        _consent.reset();
        _lastPause.clear();
    }
}

namespace SNCasual
{
    void Core::CheckRequirements()
    {
        _requirementsChecked = true;
        std::vector<std::string> problems;
        const auto& general = Settings::Get().general;
        if (!SexLab::Found()) {
            if (!SexLab::OStimLoaded()) {
                problems.emplace_back("Neither SexLab Framework nor OStim Standalone was found. SNCasual needs one of them to start scenes.");
            } else if (general.enabled && general.mode == static_cast<std::int32_t>(Mode::kAIDriven) && SkyrimNet::Available() &&
                       !SexLab::OStimNetLoaded()) {
                problems.emplace_back("AI-driven mode with OStim needs OStimNet to start scenes, and it was not found. Install it, or set Mode to Classic on the General tab.");
            }
        } else if (_sexlabVersion > 0 && _sexlabVersion < kMinSexLabVersion) {
            problems.emplace_back(std::format("SexLab Framework is too old ({}; SNCasual needs 1.62 or newer).", _sexlabVersion));
        }
        if (const auto sn = SkyrimNet::Problem(); !sn.empty()) {
            problems.push_back(sn);
        }
        // AI-driven scenes start through SkyrimNet SexLab's actions when SexLab is installed (OStimNet otherwise).
        if (SkyrimNet::ActionsV2() && SexLab::Found() && SexLab::LockerAvailable() && general.enabled &&
            general.mode == static_cast<std::int32_t>(Mode::kAIDriven)) {
            const int ready = SexLabActionsReady();
            logger::info("SkyrimNet API v{}: SkyrimNet SexLab actions {}", SkyrimNet::ApiVersion(),
                ready > 0 ? "include version 2 ones" : ready == 0 ? "are all version 1" : "folder not found; not checked");
            if (ready == 0) {
                problems.emplace_back("This SkyrimNet (1.5 or newer) picks actions in a new way, and the installed SkyrimNet SexLab was "
                                      "made for older versions. In AI-driven mode NPCs will still talk, but SexLab scenes may not start. "
                                      "Update SkyrimNet SexLab when a version for SkyrimNet 1.5 is out, or set Mode to Classic on the "
                                      "General tab.");
            }
        }
        if (const auto ml = ConfigUI::Get().Problem(); !ml.empty()) {
            problems.push_back(ml);
        }
        if (problems.empty()) {
            if (SexLab::Found()) {
                logger::info("Requirements check: SexLab {}, SkyrimNet and Magelight UI found", _sexlabVersion);
            } else {
                logger::info("Requirements check: no SexLab, using OStim; SkyrimNet and Magelight UI found");
            }
            return;
        }
        std::string text = "SkyrimNet Casual Encounters:";
        for (const auto& p : problems) {
            logger::error("Requirements check: {}", p);
            text += "\n\n" + p;
        }
        text += "\n\nDetails are in SKSE/SNCasual.log.";
        RE::DebugMessageBox(text.c_str());
    }
}
