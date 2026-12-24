#pragma once
#include <cstdint>

namespace hm2coop::core {

// Forced RoomFlow loads are only proven safe for the front-end chapter flow
// 0 -> 118 -> 7 (Continue). Loading gameplay/intro rooms directly through the
// engine override crashes the client in GML Variant copy:
//   2 -> 8   (s128z, 0xC0000005 at HM2+0x15192f)
//   0 -> 82  (s164, same crash signature before the client ever reached room 82)
// Safer rule: when there is no local player, only override the two known-safe
// front-end transitions; otherwise leave the client in the room and let it
// advance through native menus/triggers. QA mask bit 5 (32) can force it.
constexpr bool is_known_safe_client_room_flow(int32_t from_room, int32_t to_room) noexcept {
    return (from_room == 0 && to_room == 118) ||
           (from_room == 118 && to_room == 7);
}

constexpr bool should_defer_client_room_flow(int32_t from_room, int32_t to_room,
                                             bool local_player_found,
                                             uint32_t sync_mask) noexcept {
    if ((sync_mask & 32u) != 0) return false;
    if (local_player_found) return true;
    return !is_known_safe_client_room_flow(from_room, to_room);
}

} // namespace hm2coop::core
