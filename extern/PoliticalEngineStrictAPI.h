#pragma once
#include <cstdint>

// Optional exports in PoliticalLetters.dll. Resolve at kDataLoaded.
// One token per activity. Never serialize tokens or patch SkyrimNet in parallel.
namespace PoliticalEngineStrictAPI {
using Version = std::uint32_t (*)();                                // PE_StrictApiVersion
using Acquire = std::uint64_t (*)(std::uint32_t owner);             // PE_AcquireStrict
using Release = std::uint32_t (*)(std::uint32_t owner,std::uint64_t token); // PE_ReleaseStrict
using Query = std::uint32_t (*)(std::uint32_t owner);               // PE_QueryStrict
inline constexpr std::uint32_t version=1;
enum Flag : std::uint32_t {
    Meeting = 1,           // Live council or attended Moot requested Strict.
    Yours = 2,             // At least one external request matches owner.
    Other = 4,             // Another external owner has an active request.
    ObservedStrict = 8,    // Last coordinator read confirmed Strict during this cycle.
    Recovery = 16,         // Original non-Strict preference backed up.
    Restoring = 32,        // Last release, reload or interrupted recovery.
    Available = 64         // Query succeeded. Pass owner=0 for a neutral view.
};
}
