#pragma once

// Arousal 0..100 per actor.
//
// Built-in model: each actor's value rises by gainPerGameHour for every game hour
// since it was last read, gets witnessBoost when the actor sees a scene start
// nearby, and drops to afterScene when the actor's own scene ends. Values live in
// the SKSE co-save.
//
// Arousal mod: when SexLab Aroused (or OSL Aroused, which provides the same
// faction) is installed, its arousal faction rank is read instead. The faction is
// handed over by SNCasual_SexLab.Init() in Papyrus.

namespace SNCasual
{
    class Arousal
    {
    public:
        static float Get(RE::Actor* a_actor);
        static void OnOwnSceneEnded(RE::Actor* a_actor);
        static void OnWitnessedScene(RE::Actor* a_actor);

        static void SetArousalModFaction(RE::TESFaction* a_faction);
        static bool ArousalModFound();
        // True when reads currently come from the arousal mod.
        static bool UsingArousalMod();

        static void Save(SKSE::SerializationInterface* a_intfc);
        static void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
        static void Revert();

        struct Entry
        {
            float value{ 0.0f };
            float lastHours{ 0.0f };
        };

    private:
        static float GetBuiltIn(RE::Actor* a_actor);
        static Entry& Touch(RE::FormID a_id);
    };
}
