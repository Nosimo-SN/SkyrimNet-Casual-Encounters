#pragma once

#include "SexLabBridge.h"

// Finds every actor near the player who could take part in an encounter right now,
// applying all of the participant, filter and state rules. Game thread only.

namespace SNCasual
{
    struct Candidate
    {
        RE::Actor* actor{ nullptr };
        RE::FormID id{ 0 };
        bool isPlayer{ false };
        bool isCreature{ false };
        bool isFollower{ false };
        SLGender gender{ SLGender::kMale };
        float arousal{ 0.0f };
        float threshold{ 100.0f };  // the arousal this actor needs (NPC, player or creature setting)
        RE::NiPoint3 position{};
        float desperation{ 0.0f };  // AI-driven rejection desperation (levels), filled by Core
        bool lessPicky{ false };     // may pair one relationship rank lower
        bool desperate{ false };     // high desperation (either mode), filled by Core: may experiment
        std::int32_t sexuality{ -1 };  // SexLab sexuality stat (1 gay .. 100 straight), -1 unknown

        [[nodiscard]] bool Aroused() const { return arousal >= threshold; }
    };

    struct ScanReport
    {
        std::vector<Candidate> eligible;
        std::map<std::string, std::int32_t> excluded;  // reason -> count
        std::int32_t scanned{ 0 };
        bool playerInScene{ false };
        std::string childNearby;  // name of a child within the scan radius (pauses SNCasual when the setting is on)
        std::string combatNearby;  // who is fighting nearby (pauses SNCasual when the setting is on)

        [[nodiscard]] json ToJson() const;
    };

    // A quieter place for a Classic scene: a free bed, else a spot by furniture or an idle marker.
    struct PrivateSpot
    {
        RE::TESObjectREFR* ref{ nullptr };
        bool bed{ false };
        std::int32_t bystanders{ 0 };  // other NPCs (and the player) near the spot
        std::int32_t here{ 0 };        // the same count where the initiator stands
        std::int32_t viewers{ 0 };      // people who can see the spot (walls and closed doors block)
        std::int32_t viewersHere{ 0 };  // the same where the initiator stands
        bool alreadyPrivate{ false };   // no spot needed: nobody can see them where they are
        float distance{ 0.0f };        // from the initiator
        std::string why;               // when there is no spot: why not
    };

    class Scanner
    {
    public:
        // a_isReserved: actors SNCasual has already queued or is running a scene with.
        static ScanReport Scan(const std::function<bool(RE::FormID)>& a_isReserved);

        // Relationship rank between two actors, -4 (archnemesis) .. 4 (lover); 0 when none.
        static std::int32_t RelationshipRank(RE::Actor* a_a, RE::Actor* a_b);

        // Number of other living NPCs within a_radius of a_center, ignoring a_ignore.
        static std::int32_t CountBystanders(const RE::NiPoint3& a_center, float a_radius, const std::vector<RE::Actor*>& a_ignore);

        // A living, loaded child within a_radius of a_center, or nullptr.
        static RE::Actor* FindChild(const RE::NiPoint3& a_center, float a_radius);

        // A spot with fewer people around than where a_actors stand (they are not counted), within reach:
        // privateRadius of the first actor, and with a follower in the group, privateFollowerRadius of the player.
        // In an interior, only the same cell. ref is nullptr when there is none (why says so).
        // a_maxRadius 0 = the Location setting; a_maxRise: how far above or below the spot may be (stairs).
        static PrivateSpot FindPrivateSpot(const std::vector<RE::Actor*>& a_actors, float a_maxRadius = 0.0f, float a_maxRise = 600.0f);

        // True if the location rules forbid scenes where a_actor stands.
        static bool LocationBlocked(RE::Actor* a_actor);
    };
}
