#pragma once

#include "Matcher.h"
#include "Settings.h"

// The encounter engine. A background thread wakes once a second and queues a tick
// on the game thread; the tick runs the poll (pairs and groups), the solo check
// (driven crazy and desperation) and watches running scenes. No Papyrus runs
// between scenes.

namespace SNCasual
{
    class Core
    {
    public:
        static Core& Get();

        void StartTimer();
        void SetGameReady(bool a_ready);

        // From SNCasual_Native.OnSceneResult (game thread).
        void OnSceneResult(std::int32_t a_requestId, std::int32_t a_threadId);
        // The player's answer to the Classic consent box (game thread).
        void OnConsent(std::uint32_t a_requestId, bool a_yes);
        // SexLab's version from SNCasual_SexLab.Init (SexLabUtil.GetVersion()).
        void SetSexLabVersion(std::int32_t a_version) { _sexlabVersion = a_version; }

        // Debug: run a scan now and describe it (does not start anything).
        json DebugScan();
        // Debug: run one poll now, ignoring the timer and the chance roll result order.
        void DebugPollNow();
        // The LLM picked GoSomewherePrivate for this actor (game thread).
        void GoPrivate(RE::FormID a_actor);
        // Debug: stop counting every SNCasual scene toward the max (SexLab scenes keep playing).
        void ClearActiveScenes();

        void Notify(NotifyLevel a_level, const std::string& a_text) const;

        void Save(SKSE::SerializationInterface* a_intfc) const;
        void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
        void Revert();
        // Approaches in flight when the game was saved: their walk-over is undone after the load.
        void SaveWalks(SKSE::SerializationInterface* a_intfc) const;
        void LoadWalks(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);
        // AI-driven rejection desperation and the pairs barred after a "no".
        void SaveRejections(SKSE::SerializationInterface* a_intfc) const;
        void LoadRejections(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);

        [[nodiscard]] std::size_t ActiveEncounters() const { return _encounters.size(); }

    private:
        struct Encounter
        {
            std::uint32_t requestId{ 0 };
            std::vector<RE::FormID> actors;
            bool solo{ false };
            bool soloRejected{ false };  // a solo after being turned down (AI-driven rejections)
            bool started{ false };
            std::int32_t threadId{ -1 };
            bool ostim{ false };      // started (or being started) in OStim
            bool preferBed{ false };  // kept for a SexLab fallback
            double requestedAt{ 0.0 };
            double startedAt{ 0.0 };
        };

        // AI-driven mode: the initiator walks to the partner and is prompted to speak;
        // SkyrimNet SexLab's own action decides whether a scene follows.
        struct Approach
        {
            enum class Stage { kWalking, kArrived, kPrompted, kWaitingQuiet };
            std::uint32_t id{ 0 };
            RE::FormID walker{ 0 };
            RE::FormID target{ 0 };               // the anchor: the one the others gather around
            std::vector<RE::FormID> others;       // a third member (AI-driven groups); walks to the anchor
            bool targetWalks{ false };            // pairs of NPCs walk toward each other
            Stage stage{ Stage::kWalking };
            // Every member: initiator, anchor, then the others.
            [[nodiscard]] std::vector<RE::FormID> Members() const
            {
                std::vector<RE::FormID> out{ walker, target };
                out.insert(out.end(), others.begin(), others.end());
                return out;
            }
            // Each walk-over package in use: (mover, destination).
            [[nodiscard]] std::vector<std::pair<RE::FormID, RE::FormID>> Walks() const
            {
                if (privateSpot) {  // GoSomewherePrivate: everyone heads for the spot
                    std::vector<std::pair<RE::FormID, RE::FormID>> all;
                    for (auto id : Members()) {
                        if (id != privateSpot) {  // regrouping around one of them: they stay put
                            all.emplace_back(id, privateSpot);
                        }
                    }
                    return all;
                }
                std::vector<std::pair<RE::FormID, RE::FormID>> out{ { walker, target } };
                if (targetWalks) {
                    out.emplace_back(target, walker);
                }
                for (auto other : others) {
                    out.emplace_back(other, target);
                }
                return out;
            }
            double startedAt{ 0.0 };
            double stageAt{ 0.0 };
            bool evaluated{ false };
            bool walkChecked{ false };  // checked once, a few seconds in, that someone is actually walking
            RE::FormID privateSpot{ 0 };   // GoSomewherePrivate picked: where they are walking (0 = not)
            RE::FormID privateBy{ 0 };     // who picked it; speaks on arrival
            bool privateArrived{ false };
            bool privateRegroup{ false };  // the walk timed out: privateSpot is now the member who got closest
            std::vector<RE::FormID> privateSeen;  // members who have been at the spot (its package then sandboxes, so they may drift or sit)
            double privateReadyAt{ -1.0 };        // everyone is there; waiting for a gap in the talk
            std::string cueText;        // a narration sent after the opening, until its speaker answers it
            RE::FormID cueBy{ 0 };
            double cueAt{ -1.0 };
            std::uint32_t cueResends{ 0 };
            std::chrono::steady_clock::time_point cueSince{};
            double keptAt{ -1.0 };      // last check that the walkers still run the talk package
            std::uint32_t restores{ 0 };  // times it was put back after SkyrimNet dropped it
            std::string heldBy;        // the other mod's package that kept the walker from walking, if that ended it
            bool retried{ false };  // the prompt was sent a second time
            double lastPushAt{ -1.0 };   // when the last nudge went out (stall rescue spacing)
            std::uint32_t pushesDone{ 0 };  // nudges sent (or skipped) so far: the halfway one, or the flirty ones
            bool lockSeen{ false };      // SkyrimNet SexLab claimed the actors for a scene (an action was chosen)
            double lockLostAt{ -1.0 };   // when that claim ended without a scene showing up yet
            double ostimAcceptedAt{ -1.0 };  // OStimNet's evaluation accepted: when (a scene should follow)
            bool extended{ false };      // the wait ran out mid-conversation and was extended
            std::chrono::steady_clock::time_point promptedAt{};
            float startDistance{ 0.0f };
            std::string place;  // location (or cell) name where it started
        };

        // Classic private place: the NPCs walk to a quieter spot, then the scene starts there.
        struct PrivateWalk
        {
            std::uint32_t id{ 0 };
            std::vector<RE::FormID> actors;
            RE::FormID spot{ 0 };
            bool bed{ false };
            bool preferBed{ false };  // the group's own setting, for a start where they stand
            double startedAt{ 0.0 };
        };

        Core() = default;

        void Tick();
        void Poll();
        void SoloCheck();
        void CheckEncounters();
        void FinishEncounter(const Encounter& a_enc);
        bool Launch(const Group& a_group);
        // Hands the actors to SexLab or OStim (Classic); false if the request could not be sent.
        bool StartFrameworkScene(const std::vector<RE::Actor*>& a_actors, bool a_solo, bool a_preferBed);
        // Classic: sends the NPCs to a private spot first when the setting allows; false = start where they are.
        bool StartPrivateWalk(const std::vector<RE::Actor*>& a_actors, bool a_preferBed);
        void CheckPrivateWalks();
        static void StopPrivateWalk(const PrivateWalk& a_walk);
        // Load-time check of the required mods; popup once per session when something is wrong.
        void CheckRequirements();
        // Why new encounters may not start right now ("" if they may): time window, combat.
        [[nodiscard]] std::string PauseReason(const ScanReport& a_scan) const;
        // SKSE mod event for other mods and SkyrimNet triggers (mod_event).
        static void SendHook(const char* a_event, const std::vector<RE::Actor*>& a_actors, const std::string& a_extra = {});
        void MarkDesperate(ScanReport& a_scan);
        // Popup, notification and witness boost for a scene that just began.
        void OnSceneStarted(const Encounter& a_enc);
        [[nodiscard]] bool AIDriven();
        bool StartApproach(const Group& a_group);
        void CheckApproaches();
        // Holds SkyrimNet's speaker selector on strict for the approaches that are talking (ai.quietBystanders).
        void UpdateQuiet() const;
        void EndApproach(const Approach& a_approach, bool a_sceneStarted, const char* a_why);
        bool TakeLlmCall();
        static void StopWalks(const Approach& a_approach);
        // Current rejection level after decay (AI-driven).
        [[nodiscard]] float RejectionLevel(RE::FormID a_id) const;
        void SetRejectionLevel(RE::FormID a_id, float a_level);
        [[nodiscard]] bool PairBarred(RE::FormID a_a, RE::FormID a_b) const;
        void SoloCheckAI();
        void PruneRejections();  // drop decayed levels and expired bars; caps both at 64
        // How many more SNCasual scenes may start (general.maxActiveScenes minus pending and running).
        [[nodiscard]] std::size_t SceneRoom(bool a_solo = false) const;
        bool IsReserved(RE::FormID a_id) const;
        float NowHours() const;

        std::vector<Encounter> _encounters;
        std::vector<Approach> _approaches;
        std::vector<PrivateWalk> _privateWalks;
        std::deque<double> _llmCalls;
        std::vector<std::pair<RE::FormID, RE::FormID>> _staleWalks;
        struct Rejection
        {
            float level{ 0.0f };
            float atHours{ 0.0f };  // game hours when level was last set
        };
        std::unordered_map<RE::FormID, Rejection> _rejections;
        std::map<std::uint64_t, float> _pairBars;  // pair key -> game hours the bar lasts until  // walker, target from the loaded save
        // AI-driven outcomes since the game was loaded (the 50/50 tuning target).
        struct ApproachStats
        {
            std::uint32_t started{ 0 };
            std::uint32_t scenes{ 0 };
            std::uint32_t notArrived{ 0 };
            std::uint32_t noScene{ 0 };
            std::uint32_t other{ 0 };  // lost, combat, joined another scene, no prompt budget
            std::uint32_t neverSpoke{ 0 };  // prompted twice, never got a line in
        } _stats;
        struct PlaceStats
        {
            std::uint32_t finished{ 0 };
            std::uint32_t scenes{ 0 };
            std::uint32_t noScene{ 0 };
            std::uint32_t notArrived{ 0 };
            std::uint32_t other{ 0 };
            std::uint32_t neverSpoke{ 0 };
        };
        std::map<std::string, PlaceStats> _statsByPlace;  // _clock of each prompt sent in the last minute
        std::unordered_map<RE::FormID, float> _cooldownUntil;  // game hours
        std::unordered_map<RE::FormID, float> _desperation;
        std::mt19937 _rng{ std::random_device{}() };
        std::uint32_t _nextRequest{ 1 };
        double _clock{ 0.0 };  // seconds of unpaused game time seen by the ticker
        double _lastLaunchAt{ -1.0e9 };  // _clock of the last scene request (sceneStartDelay)
        bool _ignoreDelay{ false };      // set by the debug poll
        bool _childPaused{ false };      // the last poll was paused by a child (popup once per pause)
        float _pollAccum{ 0.0f };
        float _soloAccum{ 0.0f };
        bool _warnedAIMode{ false };
        struct Consent
        {
            std::uint32_t id{ 0 };
            std::vector<RE::FormID> actors;
            bool preferBed{ false };
            double askedAt{ 0.0 };
        };
        std::optional<Consent> _consent;  // a Classic scene with the player waiting for their Yes/No
        std::int32_t _sexlabVersion{ 0 };
        // A scene framework is ready: SexLab, or OStim alone once SexLab had its chance to answer.
        bool CanStartScenes() const;
        bool _noOStimSolo[2]{ false, false };  // OStim-only: no solo animation for this sex (0 female, 1 male) this session
        bool _requirementsChecked{ false };
        double _readyAt{ 0.0 };
        std::string _lastPause;  // last pause reason logged (logged once per change)
        std::string _pollNote;   // what the last poll found when nothing started (shown after Poll now)
        RE::FormID _placeKey{ 0 };      // the player's interior cell, else their location (or worldspace)
        std::string _placeName;
        double _placeChangedAt{ 0.0 };  // when the player arrived there (real seconds, _clock)
        void UpdatePlace();

        std::atomic<bool> _ready{ false };
        std::atomic<bool> _tickQueued{ false };
        std::jthread _timer;
    };
}
