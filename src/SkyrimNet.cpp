#include "SkyrimNet.h"

#ifndef NOMINMAX
#    define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "SkyrimNet/PublicAPI.h"
#include "Settings.h"

namespace SNCasual::SkyrimNet
{
    namespace
    {
        constexpr int kMinApiVersion = 11;  // event registration with an audience
        constexpr int kActionsV2Version = 20;  // SkyrimNet 1.5.0: Actions v2 and the new prompt layout
        constexpr auto kOwner = "SNCasual"sv;
        // SkyrimNet's own conversations run TalkToNPC/TalkToPlayer at priority 30 (seen in SkyrimNet.log);
        // -1 ("configured default") resolved to 0, which inn sandbox and furniture packages beat.
        constexpr std::int32_t kWalkPriority = 30;
        // SeverActions' home, relax and leisure sandboxes run as overrides at 100 (relax 105) for followers it tracks,
        // which beat 30. For an NPC on one of those, the approach goes in at 106: above them, below SeverActions'
        // work (110), guard and spell packages. Its own row comes off when the approach ends, and the sandbox resumes.
        constexpr std::int32_t kLeisureWalkPriority = 106;

        bool OnSeverActionsLeisure(RE::Actor* a_actor)
        {
            const auto* pack = a_actor ? a_actor->GetCurrentPackage() : nullptr;
            const auto* file = pack ? pack->GetFile(0) : nullptr;
            if (!file || file->GetFilename() != "SeverActions.esp"sv) {
                return false;
            }
            const auto local = pack->GetLocalFormID();
            return local == 0x16A788 || local == 0x16A789 ||    // HomeSandbox_V2, RelaxSandbox_V2
                   (local >= 0x128360 && local <= 0x128388) ||  // HomeSandbox_00 .. _39
                   local == 0x16567F || local == 0x165680 ||    // HomeSandboxB, PlaySandboxB
                   local == 0x0BDDFF || local == 0x14BA8C;      // LeisureSandbox, SafeInteriorSandbox
        }

        bool g_available{ false };
        int g_apiVersion{ 0 };
        std::string g_problem;  // why SkyrimNet is not usable, for the load-time popup
        std::mutex g_speechLock;
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_lastLine;
        std::chrono::steady_clock::time_point g_lastAnyLine{};

        // SkyrimNet's ThreadPool: no RE:: calls here.
        void OnDialogue(const char* a_json)
        {
            const auto j = json::parse(a_json ? a_json : "", nullptr, false);
            if (j.is_discarded() || !j.contains("originatingActorFormId") || !j["originatingActorFormId"].is_number()) {
                return;
            }
            const auto id = j["originatingActorFormId"].get<std::uint32_t>();
            const auto now = std::chrono::steady_clock::now();
            std::scoped_lock lock(g_speechLock);
            g_lastLine[id] = now;
            g_lastAnyLine = now;
            if (g_lastLine.size() > 512) {  // keep only recent speakers
                std::erase_if(g_lastLine, [&](const auto& kv) { return now - kv.second > 10min; });
            }
        }
        // TTS playback, from SkyrimNet's SkyrimNet_AudioStarted / SkyrimNet_AudioEnded ModEvents. The
        // dialogue callback above fires when a line is generated; these say when its audio actually plays.
        std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> g_audioPlaying;  // speaker -> started
        std::chrono::steady_clock::time_point g_lastAudioEnd{};
        bool g_audioSeen{ false };
        constexpr auto kAudioStaleAfter = 60s;  // an AudioEnded that never came

        RE::FormID SpeakerOf(const SKSE::ModCallbackEvent* a_event)
        {
            const auto j = json::parse(a_event->strArg.c_str() ? a_event->strArg.c_str() : "", nullptr, false);
            if (!j.is_discarded() && j.is_object() && j.contains("speakerFormId")) {
                const auto& id = j["speakerFormId"];
                if (id.is_number_unsigned() || id.is_number_integer()) {
                    return id.get<std::uint32_t>();
                }
                if (id.is_string()) {
                    try {
                        return static_cast<RE::FormID>(std::stoul(id.get<std::string>(), nullptr, 0));
                    } catch (...) {
                    }
                }
            }
            return a_event->sender ? a_event->sender->GetFormID() : 0;
        }

        class AudioSink final : public RE::BSTEventSink<SKSE::ModCallbackEvent>
        {
        public:
            static AudioSink* Get()
            {
                static AudioSink sink;
                return &sink;
            }

            RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
            {
                if (!a_event) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const std::string_view name{ a_event->eventName.c_str() ? a_event->eventName.c_str() : "" };
                const bool started = name == "SkyrimNet_AudioStarted";
                if (!started && name != "SkyrimNet_AudioEnded") {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const auto speaker = SpeakerOf(a_event);
                const auto now = std::chrono::steady_clock::now();
                {
                    std::scoped_lock lock(g_speechLock);
                    if (!g_audioSeen) {
                        g_audioSeen = true;
                        logger::info("SkyrimNet audio events heard: quiet moments follow the audio");
                    }
                    if (started) {
                        g_audioPlaying[speaker] = now;
                        if (speaker) {
                            g_lastLine[speaker] = now;
                        }
                    } else {
                        g_audioPlaying.erase(speaker);
                        g_lastAudioEnd = now;
                        if (speaker) {
                            g_lastLine[speaker] = now;  // "quiet for N seconds" counts from the end of the line, not its start
                        }
                    }
                }
                logger::debug("{} for {:08X}", name, speaker);
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        RE::BGSKeyword* g_dialogueTarget{ nullptr };  // SkyrimNet_DialogueTargetKeyword

        bool Dispatch(std::string_view a_class, std::string_view a_function, RE::BSScript::IFunctionArguments* a_args)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) {
                delete a_args;
                return false;
            }
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
            const bool ok = vm->DispatchStaticCall(a_class, a_function, a_args, callback);
            if (!ok) {
                logger::error("Could not call {}.{}", a_class, a_function);
            }
            return ok;
        }

        std::vector<std::uint32_t> Ids(const std::vector<RE::Actor*>& a_actors)
        {
            std::vector<std::uint32_t> out;
            for (auto* a : a_actors) {
                if (a) {
                    out.push_back(a->GetFormID());
                }
            }
            return out;
        }

        bool Register(const char* a_type, const std::string& a_text, RE::Actor* a_originator, RE::Actor* a_target,
            const std::vector<RE::Actor*>& a_audience)
        {
            if (!g_available || a_text.empty()) {
                return false;
            }
            const auto audience = Ids(a_audience);
            if (audience.empty()) {
                return false;  // an empty audience would mean "everyone nearby"
            }
            const int id = PublicRegisterEvent(a_type, a_text.c_str(), a_originator ? a_originator->GetFormID() : 0,
                a_target ? a_target->GetFormID() : 0, audience.data(), static_cast<std::uint32_t>(audience.size()));
            logger::info("SkyrimNet {} event {}: {}", a_type, id ? "registered" : "NOT registered", a_text);
            return id != 0;
        }
    }

    namespace
    {
        std::mutex g_privateLock;
        std::vector<RE::FormID> g_privateEligible;  // SkyrimNet checks eligibility off the game thread
        std::function<void(RE::FormID)> g_onPrivate;
        bool g_privateRegistered{ false };

        void RegisterPrivateAction()
        {
            if (g_privateRegistered || !PublicRegisterCPPAction) {
                return;
            }
            const bool ok = PublicRegisterCPPAction("GoSomewherePrivate",
                "Lead the person you are flirting with away to a quieter, more private spot nearby, right now, so the two of you can be alone together. "
                "Only when you set off with them now: not when you only suggest it, ask about it or put it off for later.",
                [](RE::Actor* a_actor) {
                    if (!a_actor) {
                        return false;
                    }
                    std::scoped_lock lock(g_privateLock);
                    return std::ranges::find(g_privateEligible, a_actor->GetFormID()) != g_privateEligible.end();
                },
                [](RE::Actor* a_actor, std::string) {
                    if (!a_actor) {
                        return false;
                    }
                    const auto id = a_actor->GetFormID();
                    if (auto* tasks = SKSE::GetTaskInterface()) {
                        tasks->AddTask([id]() {
                            std::function<void(RE::FormID)> onPick;
                            {
                                std::scoped_lock lock(g_privateLock);
                                onPick = g_onPrivate;
                            }
                            if (onPick) {
                                onPick(id);
                            }
                        });
                    }
                    return true;
                },
                "", "CPP", 50, "{}", "", "", "");
            g_privateRegistered = ok;
            if (ok) {
                logger::info("SkyrimNet action GoSomewherePrivate registered");
            } else {
                logger::warn("Could not register the SkyrimNet action GoSomewherePrivate");
            }
        }
    }

    void SetPrivateEligible(std::vector<RE::FormID> a_actors)
    {
        std::scoped_lock lock(g_privateLock);
        g_privateEligible = std::move(a_actors);
    }

    void OnPrivatePicked(std::function<void(RE::FormID)> a_onPick)
    {
        std::scoped_lock lock(g_privateLock);
        g_onPrivate = std::move(a_onPick);
    }

    void Init()
    {
        g_available = false;
        if (!FindFunctions()) {
            logger::warn("SkyrimNet not found; AI-driven mode will run as Classic");
            g_problem = "SkyrimNet was not found. Classic scenes still work; AI-driven mode and SkyrimNet events are off.";
            return;
        }
        const int version = PublicGetVersion ? PublicGetVersion() : 0;
        g_apiVersion = version;
        if (version < kMinApiVersion || !PublicRegisterEvent || !PublicIsActorBusy) {
            logger::warn("SkyrimNet API v{} is too old (SNCasual needs v{}); AI-driven mode will run as Classic", version, kMinApiVersion);
            g_problem = std::format("SkyrimNet is too old (API v{}; SNCasual needs v{}). Classic scenes still work; AI-driven mode and SkyrimNet events are off.", version, kMinApiVersion);
            return;
        }
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            g_dialogueTarget = data->LookupForm<RE::BGSKeyword>(0x000002, "SkyrimNet.esp"sv);
        }
        if (!g_dialogueTarget) {
            logger::warn("SkyrimNet_DialogueTargetKeyword not found in SkyrimNet.esp; NPCs cannot walk over");
        }
        g_available = true;
        RegisterPrivateAction();
        if (PublicRegisterEventCallback) {
            const bool ok = PublicRegisterEventCallback("dialogue", OnDialogue) != 0;
            PublicRegisterEventCallback("dialogue_background", OnDialogue);
            if (!ok) {
                logger::warn("Could not listen for SkyrimNet dialogue; 'never got to speak' cannot be told from a no");
            }
        }
        if (auto* mods = SKSE::GetModCallbackEventSource()) {
            static bool registered = false;
            if (!registered) {
                mods->AddEventSink(AudioSink::Get());
                registered = true;
            }
        }
        if (version >= kActionsV2Version) {
            // SkyrimNet 1.5: the reply names its action from a menu of labels; a check afterwards decides whether it runs.
            logger::info("SkyrimNet API v{} found (1.5 or newer: Actions v2; GoSomewherePrivate is a v1 action, listed under Other)", version);
            return;
        }
        logger::info("SkyrimNet API v{} found", version);
    }

    std::string Problem()
    {
        return g_problem;
    }

    bool Available()
    {
        return g_available;
    }

    int ApiVersion()
    {
        return g_apiVersion;
    }

    bool ActionsV2()
    {
        return g_available && g_apiVersion >= kActionsV2Version;
    }

    bool SpokeSince(RE::FormID a_actor, std::chrono::steady_clock::time_point a_since)
    {
        std::scoped_lock lock(g_speechLock);
        const auto it = g_lastLine.find(a_actor);
        return it != g_lastLine.end() && it->second > a_since;
    }

    double SecondsSinceAnyLine()
    {
        std::scoped_lock lock(g_speechLock);
        const auto now = std::chrono::steady_clock::now();
        std::erase_if(g_audioPlaying, [&](const auto& kv) { return now - kv.second > kAudioStaleAfter; });
        if (!g_audioPlaying.empty()) {
            return 0.0;  // someone is mid-line
        }
        double since = 1.0e9;
        if (g_lastAnyLine.time_since_epoch().count() != 0) {
            since = std::chrono::duration<double>(now - g_lastAnyLine).count();
        }
        if (g_lastAudioEnd.time_since_epoch().count() != 0) {
            since = std::min(since, std::chrono::duration<double>(now - g_lastAudioEnd).count());
        }
        return since;
    }

    bool IsBusy(RE::Actor* a_actor)
    {
        return g_available && a_actor && PublicIsActorBusy(a_actor->GetFormID());
    }

    bool ContextEvent(const std::string& a_text, RE::Actor* a_originator, RE::Actor* a_target, const std::vector<RE::Actor*>& a_audience)
    {
        // persistent_generic is SkyrimNet's "inform, don't react" event (Papyrus RegisterPersistentEvent).
        return Register("persistent_generic", a_text, a_originator, a_target, a_audience);
    }

    bool Prompt(const std::string& a_text, RE::Actor* a_speaker, RE::Actor* a_target, const std::vector<RE::Actor*>& a_audience)
    {
        // direct_narration: the originator speaks next, addressing the target (Papyrus DirectNarration).
        return Register("direct_narration", a_text, a_speaker, a_target, a_audience);
    }

    bool StartApproach(RE::Actor* a_walker, RE::TESObjectREFR* a_target)
    {
        if (!g_available || !g_dialogueTarget || !a_walker || !a_target) {
            return false;
        }
        // The same two steps as SkyrimNet's own skynet_MainController.SetActorDialogueTarget.
        RE::TESObjectREFR* walker = a_walker;
        RE::TESObjectREFR* target = a_target;
        RE::BGSKeyword* keyword = g_dialogueTarget;
        if (!Dispatch("PO3_SKSEFunctions"sv, "SetLinkedRef"sv, RE::MakeFunctionArguments(std::move(walker), std::move(target), std::move(keyword)))) {
            return false;
        }
        std::int32_t priority = kWalkPriority;
        if (Settings::Get().participants.includeSeverActionsLeisure && OnSeverActionsLeisure(a_walker)) {
            priority = kLeisureWalkPriority;
            logger::info("{} is on a SeverActions home or leisure package; the approach goes in at priority {}", a_walker->GetDisplayFullName(), priority);
        }
        RE::Actor* actor = a_walker;
        RE::BSFixedString package{ a_target->IsPlayerRef() ? "TalkToPlayer" : "TalkToNPC" };
        return Dispatch("SkyrimNetApi"sv, "RegisterPackageEx"sv,
            RE::MakeFunctionArguments(std::move(actor), std::move(package), std::int32_t{ priority }, false,
                RE::BSFixedString{ kOwner }, RE::BSFixedString{ "SNCasual approach" }, false));
    }

    bool KeepApproach(RE::Actor* a_walker, RE::TESObjectREFR* a_target, bool a_midLine)
    {
        if (!g_available || !g_dialogueTarget || !a_walker || !a_target) {
            return false;
        }
        // SkyrimNet's EndDialogue removes TalkToNPC/TalkToPlayer by name (any owner, reason "dialogue") and clears
        // the linked ref when a speaker's line ends, so after one line our row is gone and the NPC wanders back
        // to its own packages. Put it back, unless SkyrimNet's package is running or they talk to someone else.
        const auto* pack = a_walker->GetCurrentPackage();
        const auto* file = pack ? pack->GetFile(0) : nullptr;
        const bool skyrimNetPackage = file && file->GetFilename() == "SkyrimNet.esp"sv;
        const auto* linked = a_walker->GetLinkedRef(g_dialogueTarget);
        if (skyrimNetPackage && linked == a_target) {
            return false;  // already heading for a_target
        }
        // a_midLine (a walk somewhere): SkyrimNet's own talk package turns a speaker toward the listener for each
        // line, which stalls the walk, so ours goes back on even then.
        if (!a_midLine) {
            if (skyrimNetPackage || (linked && linked != a_target)) {
                return false;
            }
            std::scoped_lock lock(g_speechLock);
            if (g_audioPlaying.contains(a_walker->GetFormID())) {
                return false;
            }
        }
        if (!StartApproach(a_walker, a_target)) {
            return false;
        }
        a_walker->EvaluatePackage();
        return true;
    }

    void EndApproach(RE::Actor* a_walker, RE::TESObjectREFR* a_target)
    {
        if (!g_available || !a_walker) {
            return;
        }
        RE::BSFixedString package{ a_target && a_target->IsPlayerRef() ? "TalkToPlayer" : "TalkToNPC" };
        // Only our own row: if SkyrimNet started a conversation with the same package meanwhile, it keeps it.
        RE::Actor* actor = a_walker;
        Dispatch("SkyrimNetApi"sv, "UnregisterPackageEx"sv,
            RE::MakeFunctionArguments(std::move(actor), std::move(package), RE::BSFixedString{ kOwner }));
        // Clear the linked ref only while it still points at our target, so a conversation SkyrimNet
        // started with someone else keeps its own.
        if (g_dialogueTarget && a_walker->GetLinkedRef(g_dialogueTarget) == a_target) {
            RE::TESObjectREFR* walker = a_walker;
            RE::TESObjectREFR* none = nullptr;
            RE::BGSKeyword* keyword = g_dialogueTarget;
            Dispatch("PO3_SKSEFunctions"sv, "SetLinkedRef"sv, RE::MakeFunctionArguments(std::move(walker), std::move(none), std::move(keyword)));
        }
    }
}
