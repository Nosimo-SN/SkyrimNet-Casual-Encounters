#pragma once

#include "Scanner.h"

// Turns a scan into encounter groups, ABMM style: every aroused eligible actor
// rolls the base chance; a winner looks for compatible aroused partners nearby.

namespace SNCasual
{
    struct Group
    {
        std::vector<Candidate> members;
        bool solo{ false };
        bool preferBed{ false };

        [[nodiscard]] std::vector<RE::Actor*> Actors() const;
        [[nodiscard]] bool HasPlayer() const;
    };

    class Matcher
    {
    public:
        // Pairs and groups for one poll. At most a_maxGroups are returned.
        // a_barred: pairs that may not be matched (AI-driven: they recently said no).
        static std::vector<Group> FindGroups(const ScanReport& a_scan, std::mt19937& a_rng, std::size_t a_maxGroups,
            const std::function<bool(RE::FormID, RE::FormID)>& a_barred = {}, std::int32_t a_maxSize = 0);

        // True if the members obey every gender and creature filter.
        static bool GroupAllowed(const std::vector<const Candidate*>& a_members);

        // Solo scene for one actor (driven crazy or desperation).
        static Group Solo(const Candidate& a_actor);
    };
}
