#pragma once

// SNCasual's link to SkyrimNet: its C++ API (events, prompts, busy state), loaded at
// runtime so SkyrimNet stays optional, plus its Papyrus package API for the
// walk-over. Game thread only.

namespace SNCasual::SkyrimNet
{
    // At kDataLoaded. Logs what was found.
    void Init();

    // The C++ API was found and is new enough (event registration with an audience).
    [[nodiscard]] bool Available();
    // SkyrimNet's C++ API version (0 when not found).
    [[nodiscard]] int ApiVersion();
    // SkyrimNet 1.5 or newer (API v20+): NPCs pick actions from a menu of labels, and a check after the reply decides
    // whether one runs. Actions written for older versions (SkyrimNet SexLab 0.37) may no longer start.
    [[nodiscard]] bool ActionsV2();
    // "" when SkyrimNet is usable, else a sentence for the load-time popup.
    [[nodiscard]] std::string Problem();

    // SkyrimNet marks an actor busy while one of its multi-step actions runs.
    [[nodiscard]] bool IsBusy(RE::Actor* a_actor);

    // A context-only event: stored in the audience's history and prompts, nobody is made to speak.
    bool ContextEvent(const std::string& a_text, RE::Actor* a_originator, RE::Actor* a_target, const std::vector<RE::Actor*>& a_audience);

    // Narration the originator answers out loud, addressing the target.
    bool Prompt(const std::string& a_text, RE::Actor* a_speaker, RE::Actor* a_target, const std::vector<RE::Actor*>& a_audience);

    // Speech heard through SkyrimNet's dialogue events (any thread may call these).
    // True if a_actor spoke a line after a_since.
    [[nodiscard]] bool SpokeSince(RE::FormID a_actor, std::chrono::steady_clock::time_point a_since);
    // Seconds since anyone spoke a SkyrimNet line (large if never): the "queue is clear" signal.
    // 0 while SkyrimNet audio is playing (SkyrimNet_AudioStarted .. SkyrimNet_AudioEnded).
    [[nodiscard]] double SecondsSinceAnyLine();

    // The walk-over: SkyrimNet's own conversation package (TalkToNPC, or TalkToPlayer), aimed at
    // a_target through SkyrimNet's dialogue-target linked ref. Kept behind these two calls so
    // another travel system can replace it.
    // a_target may be any reference (a bed or marker for a private spot); TalkToNPC walks to it.
    bool StartApproach(RE::Actor* a_walker, RE::TESObjectREFR* a_target);
    void EndApproach(RE::Actor* a_walker, RE::TESObjectREFR* a_target);
    // SkyrimNet drops TalkToNPC (any owner) when a line ends. Re-registers ours if it is gone and the walker
    // is not talking to someone else or mid-line. True if it was put back.
    // a_midLine: put it back even while they speak (a walk somewhere that must not stall on every line).
    bool KeepApproach(RE::Actor* a_walker, RE::TESObjectREFR* a_target, bool a_midLine = false);

    // "GoSomewherePrivate": an action the LLM may pick for someone in an approach. The game thread keeps the
    // list of who may use it; when picked, a_onPick runs on the game thread with the actor who picked it.
    void SetPrivateEligible(std::vector<RE::FormID> a_actors);
    void OnPrivatePicked(std::function<void(RE::FormID)> a_onPick);
}
