#pragma once

#include "SexLabBridge.h"

// Pairing rules that need more than the scan's own state: actors other mods exclude,
// vanilla marriages, SexLab's sexuality stat and the location blacklist. Game thread only.

namespace SNCasual::Rules
{
    // ---- Exclusion API for other mods (no ESP needed)
    // Papyrus SNCasual_Native.SetExcluded(actor, true) (kept in the co-save), or the keyword
    // "SNCasual_Exclude" on the actor (SPID can create and hand it out by editor ID).
    void SetExcluded(RE::Actor* a_actor, bool a_excluded);
    [[nodiscard]] bool IsExcluded(RE::Actor* a_actor);
    [[nodiscard]] std::size_t ExcludedCount();

    // ---- Marriage (vanilla only: Spouse relationships and PlayerMarriedFaction)
    [[nodiscard]] bool IsMarried(RE::Actor* a_actor);
    [[nodiscard]] bool AreSpouses(RE::Actor* a_a, RE::Actor* a_b);

    // ---- Orientation: SexLab's sexuality stat (1 = gay .. 100 = straight), read through Papyrus.
    // -1 while unknown; RequestSexuality asks SNCasual_SexLab for the actors that are unknown or stale.
    [[nodiscard]] std::int32_t Sexuality(RE::FormID a_id);
    void SetSexuality(RE::Actor* a_actor, std::int32_t a_value);
    void RequestSexuality(const std::vector<RE::Actor*>& a_actors);
    // True if a_actor (with stat a_sexuality) is open to a partner of a_partnerGender.
    [[nodiscard]] bool OrientationAllows(SLGender a_self, std::int32_t a_sexuality, SLGender a_partnerGender);

    // ---- Location blacklist: the entry that blocks where a_actor stands, or "" if none.
    [[nodiscard]] std::string BlacklistedAt(RE::Actor* a_actor);
    // "Skyrim.esm|0x01BDB3 ; Dragonsreach" for the player's current location (or cell), "" if none.
    [[nodiscard]] std::string CurrentLocationEntry();

    void Save(SKSE::SerializationInterface* a_intfc);
    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);
    void Revert();
}
