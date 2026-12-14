#pragma once

// Relationship gains from finished SNCasual scenes (settings: relationships.*).
//
// Player scenes: each NPC partner rolls for +1 vanilla relationship rank with the
// player. With SexLab Eager NPCs installed the roll is handed to SLEN
// (SLENUtility.QueueModPlayerLoveA, as ABMM does); otherwise SNCasual rolls with
// SLEN's formula and sets the rank itself.
//
// NPC-only scenes: each NPC pair rolls for +1 bond. Bonds live in SNCasual's co-save
// and only affect SNCasual's matching, unless npcBondsWriteVanilla is on; then SNCasual
// raises the pair's vanilla rank instead, never past 2 (Confidant).
//
// Ranks are never lowered. Game thread only.

namespace SNCasual::Relationships
{
    // Vanilla rank plus SNCasual's stored bond, -4..4. Used by matching.
    [[nodiscard]] std::int32_t EffectiveRank(RE::Actor* a_a, RE::Actor* a_b);

    // A scene SNCasual started has ended. a_actors: everyone who was in it.
    void OnSceneEnded(const std::vector<RE::Actor*>& a_actors, std::mt19937& a_rng);

    [[nodiscard]] bool SlenLoaded();
    [[nodiscard]] std::size_t BondCount();
    void ClearBonds();
    // Up to a_max bonds, strongest first, for the debug page.
    [[nodiscard]] json BondsJson(std::size_t a_max);

    void Save(SKSE::SerializationInterface* a_intfc);
    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
    void Revert();
}
