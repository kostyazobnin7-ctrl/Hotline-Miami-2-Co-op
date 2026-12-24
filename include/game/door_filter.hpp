#pragma once

// Pure classification of Hotline Miami 2 door instances synchronized between
// host and clients (angle at GML slot 13). Header-only so standalone tests can
// verify it without touching game process memory.

#include <cstdint>

namespace hm2coop::game {

inline constexpr bool is_syncable_door(int32_t object_index, int32_t parent_index) {
    // Runtime-observed door markers/children: obj=25 (objEditorDoorV) live with
    // parent -100 (room 8 at (308,160) and (516,160)); par==25 matched children.
    if (parent_index == 25 || parent_index == 26) return true;
    switch (object_index) {
        case 25:   // /Editor/objEditorDoorV
        case 26:   // /Editor/objEditorDoorH
        case 1068: // /Editor/objEditorAtticDoorV
        case 1069: // /Editor/objEditorAtticDoorH
        case 2254: // /Editor/objEditorDoorH2
        case 2255: // /Editor/objEditorDoorV2
            return true;
        default:
            return false;
    }
}

} // namespace hm2coop::game
