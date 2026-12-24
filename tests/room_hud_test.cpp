#include "ui/room_hud.hpp"

#include <array>
#include <cstdio>
#include <initializer_list>

using namespace hm2coop::ui;

namespace {
constexpr uint32_t now = 4000;
static_assert(select_room_hud_hint({}, true, false, 15) == RoomHudHint::WaitingForControl);
static_assert(select_room_hud_hint({}, false, false, 0) == RoomHudHint::WaitingForRoom);
static_assert(select_room_hud_hint({}, true, false, 96) == RoomHudHint::Paused);
bool check(bool good, const char* case_name) {
    if (!good) std::fprintf(stderr, "Room HUD failed: %s\n", case_name);
    return good;
}
}

int main() {
    std::array<RoomHudPeer, 4> peers{};
    const RoomHudPeer valid_host{15, now - 20, 0, 0, true, true};
    peers[0] = valid_host;
    peers[1] = {23, now, 1, 1, true, true};
    peers[2] = {23, now, 2, 2, true, true};
    peers[3] = {23, now - room_peer_max_age_ms, 3, 3, true, true};
    auto client = [&](int32_t room = 23, bool valid = true, bool playable = true,
                      uint32_t clock = now) {
        return summarize_room_hud(peers, 1, valid, playable, room, clock);
    };

    auto status = client();
    if (!check(status.local_room == 23 && status.host_room_elsewhere == 15 &&
               status.players_here == 2, "fresh different host room; stale peers do not count")) return 1;
    if (!check(client(15).host_room_elsewhere == 0 && client(15).players_here == 2,
               "local arrival clears hint and counts host")) return 2;
    peers[0].room_id = 23;
    if (!check(client().host_room_elsewhere == 0 && client().players_here == 3,
               "host arrival clears hint while remaining stale player stays absent")) return 3;
    peers[0] = valid_host;
    peers[0].received_ms = now - room_peer_max_age_ms;
    if (!check(client().host_room_elsewhere == 0 && client().players_here == 2,
               "exact freshness boundary is stale")) return 4;
    peers[0].received_ms = now - room_peer_max_age_ms + 1;
    if (!check(client().host_room_elsewhere == 15, "last fresh millisecond")) return 5;
    peers[0].received_ms = now + 1;
    if (!check(client().host_room_elsewhere == 0, "future timestamp excluded")) return 6;
    peers[0] = valid_host;
    peers[0].received_ms = 0xfffffff0u;
    if (!check(client(23, true, true, 4).host_room_elsewhere == 15, "clock rollover")) return 7;
    peers[0].received_ms = 0;
    if (!check(client(23, true, true, 4).host_room_elsewhere == 15, "valid receive at zero")) return 8;

    peers[0] = valid_host;
    peers[0].sample_id = 2;
    if (!check(client().host_room_elsewhere == 0, "relayed peer cannot masquerade as host")) return 9;
    peers[0] = valid_host;
    peers[0].roster_id = 2;
    if (!check(client().host_room_elsewhere == 0, "wrong roster slot excluded")) return 10;
    peers[0] = valid_host;
    peers[0].available = false;
    if (!check(client().host_room_elsewhere == 0, "no current host sample")) return 11;
    peers[0] = valid_host;
    peers[0].playable = false;
    if (!check(client().host_room_elsewhere == 0, "host not in a playable state")) return 12;

    for (uint32_t room : {0u, 7u, 82u, 96u, 118u, 265u, 384u, 386u, 0x80000000u}) {
        peers[0] = valid_host;
        peers[0].room_id = room;
        if (!check(client().host_room_elsewhere == 0, "pause/front-end/wire room excluded")) return 13;
    }
    peers[0] = valid_host;
    for (const auto invalid : {client(23, false, true), client(23, true, false), client(-1), client(96)}) {
        if (!check(invalid.local_room == 0 && invalid.host_room_elsewhere == 0 && invalid.players_here == 0,
                   "invalid local snapshot cannot claim presence")) return 14;
    }
    peers[2].sample_id = 3;
    if (!check(client().players_here == 1, "wrong peer sample identity cannot inflate count")) return 15;
    const auto host = summarize_room_hud(peers, 0, true, true, 15, now);
    if (!check(host.host_room_elsewhere == 0 && host.players_here == 1, "host does not follow itself")) return 16;
    const auto no_assignment = summarize_room_hud(peers, 4, true, true, 15, now);
    if (!check(no_assignment.local_room == 0 && no_assignment.players_here == 0,
               "invalid local assignment cannot claim presence")) return 17;

    auto hint = [&](int32_t room, bool valid, bool playable) {
        return select_room_hud_hint(client(room, valid, playable), valid, playable, room);
    };
    if (!check(hint(15, true, false) == RoomHudHint::WaitingForControl,
               "room 15 intro is not the chapter picker")) return 18;
    if (!check(hint(15, true, true) == RoomHudHint::None &&
               hint(23, true, true) == RoomHudHint::None,
               "known playable rooms add no waiting hint")) return 19;
    if (!check(hint(-1, true, false) == RoomHudHint::WaitingForRoom &&
               hint(15, false, false) == RoomHudHint::WaitingForRoom &&
               hint(96, false, false) == RoomHudHint::WaitingForRoom,
               "invalid or unknown room has a neutral waiting hint")) return 20;
    for (int32_t room : {0, 7, 82, 118}) {
        if (!check(hint(room, true, false) == RoomHudHint::UseChapterMenu &&
                   hint(room, true, true) == RoomHudHint::WaitingForRoom,
                   "chapter advice only on playerless front-end snapshots")) return 21;
    }
    for (int32_t room : {265, 384, 386}) {
        if (!check(hint(room, true, false) == RoomHudHint::WaitingForRoom,
                   "loading rooms are not chapter pickers")) return 22;
    }
    if (!check(hint(96, true, false) == RoomHudHint::Paused &&
               hint(96, true, true) == RoomHudHint::Paused,
               "valid pause snapshot is not the chapter picker")) return 23;

    std::puts("Room HUD: PASS (host advisory, native arrival, freshness, room hints and count guards)");
    return 0;
}
