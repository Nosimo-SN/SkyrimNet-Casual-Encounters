#pragma once

// Quiet bystanders: SkyrimNet's speaker selector ("dialogue.speakerSelector.strictness") is held on
// "strict" while an approach wants it, then goes back to the player's own choice. The setting is global
// and SkyrimNet saves it to disk, so there must be one writer:
//  - Political Engine loaded with its shared strictness API: it is the writer, SNCasual only asks.
//  - An older Political Engine without that API: no switching, the two could not coordinate.
//  - No Political Engine: SNCasual writes, and keeps the original in the same recovery file PE uses.
// Game thread only, except the Papyrus replies.

namespace SNCasual::Strictness
{
    // At kDataLoaded: picks the path above.
    void Init();
    // Every second in a loaded game, with the ids of the approaches that want quiet right now. Requests are
    // made and dropped to match, so however an approach ends, its request ends with it.
    void Update(const std::vector<std::uint32_t>& a_approaches);
    // Before a load and on a new game: requests do not survive it. A pending restore does.
    void Reset();
}
