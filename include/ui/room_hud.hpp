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

constexpr bool is_room_front_end(uint32_t room) noexcept {
    return room == 0 || room == 7 || room == 82 || room == 118;
}

constexpr bool is_room_for_presence(uint32_t room) noexcept {
    // Known front-end, pause and loading rooms are not playable presence.
    return room <= 0x7fffffffu && !is_room_front_end(room) &&
        room != 96 && room != 265 && room != 384 && room != 386;
}

enum class RoomHudHint { None, WaitingForRoom, UseChapterMenu, WaitingForControl, Paused };

constexpr RoomHudHint select_room_hud_hint(const RoomHudStatus& status, bool local_valid,
                                           bool local_playable, int32_t room_id) noexcept {
    if (status.local_room) return RoomHudHint::None;
    if (!local_valid || room_id < 0) return RoomHudHint::WaitingForRoom;
    if (room_id == 96) return RoomHudHint::Paused;
    if (local_playable) return RoomHudHint::WaitingForRoom;

    const auto room = static_cast<uint32_t>(room_id);
    if (is_room_front_end(room)) return RoomHudHint::UseChapterMenu;
    // Playerless in-room scenes may be intros or cutscenes, not chapter menus.
    if (is_room_for_presence(room)) return RoomHudHint::WaitingForControl;
    return RoomHudHint::WaitingForRoom;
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
