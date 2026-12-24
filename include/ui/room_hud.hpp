#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace hm2coop::ui {

inline constexpr uint32_t room_peer_max_age_ms = 1000;

struct RoomHudPeer {
    uint32_t room_id = 0;
    uint32_t received_ms = 0;
    uint8_t roster_id = 0;
    uint8_t sample_id = 0;
    bool available = false; // Occupied slot with a received PlayerState.
    bool playable = false;
};

struct RoomHudStatus {
    uint32_t local_room = 0;
    uint32_t host_room_elsewhere = 0;
    int players_here = 0;
};

constexpr bool is_room_for_presence(uint32_t room) noexcept {
    // Known front-end, chapter picker and pause rooms are not playable presence.
    switch (room) {
    case 0: case 7: case 82: case 96: case 118: case 265: case 384: case 386:
        return false;
    default:
        return room <= 0x7fffffffu;
    }
}

constexpr uint32_t recent_peer_room(const RoomHudPeer& peer, std::size_t slot,
                                    uint32_t now_ms) noexcept {
    const auto age = static_cast<uint32_t>(now_ms - peer.received_ms);
    return peer.available && peer.playable && peer.roster_id == slot &&
        peer.sample_id == slot && age < room_peer_max_age_ms &&
        is_room_for_presence(peer.room_id) ? peer.room_id : 0;
}

template <std::size_t Count>
constexpr RoomHudStatus summarize_room_hud(const std::array<RoomHudPeer, Count>& peers,
    uint8_t local_id, bool local_valid, bool local_playable, int32_t local_room,
    uint32_t now_ms) noexcept {
    RoomHudStatus result{};
    if (local_id >= Count || !local_valid || !local_playable || local_room <= 0 ||
        !is_room_for_presence(static_cast<uint32_t>(local_room))) return result;

    result.local_room = static_cast<uint32_t>(local_room);
    result.players_here = 1;
    for (std::size_t slot = 0; slot < Count; ++slot) {
        if (slot == local_id) continue;
        const auto room = recent_peer_room(peers[slot], slot, now_ms);
        if (!room) continue;
        if (room == result.local_room) ++result.players_here;
        else if (slot == 0) result.host_room_elsewhere = room;
    }
    return result;
}

} // namespace hm2coop::ui
