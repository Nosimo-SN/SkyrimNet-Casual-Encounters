#pragma once

// The only part of SNCasual that needs Papyrus: SexLab starts scenes through its
// Papyrus API, so the DLL hands the chosen actors to the global script
// SNCasual_SexLab.psc, which calls SexLab and reports the thread id back through
// SNCasual_Native.OnSceneResult. Everything else (who is in a scene, genders) is read
// natively from SexLab's factions, which SNCasual_SexLab.Init() passes to the DLL.
//
// Only calls that base SexLab Framework and SexLab P+ share are used.

namespace SNCasual
{
    enum class SLGender : std::int32_t
    {
        kMale = 0,
        kFemale = 1,
        kFuta = 2,           // female actor that SexLab treats as male
        kCreatureMale = 3,
        kCreatureFemale = 4,
    };

    class SexLab
    {
    public:
        static void SetForms(RE::TESFaction* a_animating, RE::TESFaction* a_gender, bool a_found);
        static bool Found();
        static bool HasAnimatingFaction();

        static bool IsAnimating(RE::Actor* a_actor);
        // In an OStim scene (OStim.esp's OStimActorCountFaction); false when OStim is not loaded.
        static bool InOStim(RE::Actor* a_actor);
        // In a scene of either framework.
        static bool InAnyScene(RE::Actor* a_actor) { return IsAnimating(a_actor) || InOStim(a_actor); }
        // OStim.esp is loaded (after the data has loaded).
        static bool OStimLoaded();
        // Starts the scene in OStim through SNCasual_OStim; answers through OnSceneResult.
        static bool StartOStimScene(std::uint32_t a_requestId, const std::vector<RE::Actor*>& a_actors, bool a_solo, bool a_preferBed);
        static SLGender GetGender(RE::Actor* a_actor);
        static bool IsCreature(RE::Actor* a_actor);
        static bool IsMaleLike(SLGender a_gender);

        // Asks Papyrus to start a scene. The answer arrives later through
        // SNCasual_Native.OnSceneResult(requestId, threadId).
        static bool StartScene(std::uint32_t a_requestId, const std::vector<RE::Actor*>& a_actors,
            bool a_solo, bool a_preferBed, float a_bedRadius);

        // SkyrimNet SexLab's pre-start actor lock (SkyrimNet_SexLab_Locker.IsLocked): set once its Action_Start
        // claims the actors, before SexLab starts. Queried asynchronously: QueryLock asks, IsLocked returns the last
        // answer (false until one arrives, or without SkyrimNet_SexLab.dll).
        static bool LockerAvailable();
        static void QueryLock(RE::Actor* a_actor);
        static bool IsLocked(RE::FormID a_actor);
        // Drops a remembered answer, so a new approach never acts on an old one.
        static void ForgetLock(RE::FormID a_actor);

        // OStimNet (TT_OStimNet.esp), optional. Its LLM evaluation before a scene reports through the mod events
        // ostimnet_sexual_evaluation_finished / ostimnet_nonsexual_evaluation_finished (numArg 1 accepted, 2 declined),
        // with the actors' FormIDs in the JSON strArg ("main", "secondary").
        static void ListenToOStimNet();  // after the data has loaded
        static bool OStimNetLoaded();
        // The latest evaluation that named a_actor after a_since: 1 accepted, 2 declined, 0 none.
        static std::int32_t OStimNetEvaluation(RE::FormID a_actor, std::chrono::steady_clock::time_point a_since);
        // Logs the OStimNet scene type ("sexual", "care" = hug or kiss, "dance") of a_actor's OStim thread and counts
        // it for the stats. Asynchronous; does nothing without OStimNet.
        static void NoteOStimSceneType(std::uint32_t a_approachId, RE::Actor* a_actor);
        static std::map<std::string, std::uint32_t> OStimSceneTypes();

        // Calls SNCasual_SexLab.Init() so Papyrus hands over SexLab's factions.
        static void RequestInit();
    };
}
