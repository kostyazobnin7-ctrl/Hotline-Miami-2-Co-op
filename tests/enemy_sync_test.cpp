#include "net/net_session.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>

using namespace hm2coop;
using namespace hm2coop::net;

static_assert(sizeof(EnemySyncPayload) <= MAX_PACKET_SIZE);
static_assert(sizeof(CombatEventPayload) == 24);

int main() {
    if (!UdpSocket::init_network_subsystem()) return 1;
    NetSession host, client;
    constexpr uint16_t port = 48144;
    uint32_t t = 100;
    auto pump = [&](auto condition) {
        for (int i = 0; i < 300; ++i) {
            t += 8;
            host.update(t);
            client.update(t);
            if (condition()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        return false;
    };
    auto settle = [&](int ms) {
        for (int i = 0; i < ms; i += 8) {
            t += 8;
            host.update(t);
            client.update(t);
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    };

    if (!host.start_host(port, "Host", 1, true)) return 2;
    if (!host.set_level_plan(LevelPlan::NativeMenu)) return 2;
    if (!client.start_client("127.0.0.1", port, "Client", 1, true)) return 2;
    if (!pump([&] { return client.state() == ConnectionState::Connected && host.peers()[1].occupied; })) return 3;
    if (!pump([&] { return client.has_level_plan() && client.level_plan() == LevelPlan::NativeMenu; })) return 3;
    client.set_local_ready(true);
    if (!pump([&] { return host.lobby_start_status() == LobbyStartStatus::CanStart; })) return 4;
    host.start_session(2);
    if (!pump([&] { return client.session_started(); })) return 5;

    // EnemySync is host -> client only.
    EnemySyncPayload es{};
    es.room_id = 2;
    es.host_tick = 42;
    es.count = 2;
    es.enemies[0] = {100141, 41, 210.0f, 432.0f, 90.0f, 0, {0, 0, 0}};
    es.enemies[1] = {100142, 41, 300.5f, 220.25f, 180.0f, 0, {0, 0, 0}};
    host.send_enemy_sync(es);
    es.count = 1;
    es.enemies[0].x = 211.0f;
    host.send_enemy_sync(es);
    if (!pump([&] { return client.enemy_sync_recv_count() >= 2; })) return 6;
    EnemySyncPayload got{};
    if (!client.consume_pending_enemy_sync(got)) return 7;
    if (got.room_id != 2 || got.count != 1 || got.enemies[0].instance_id != 100141 ||
        got.enemies[0].x != 211.0f || got.enemies[0].y != 432.0f || got.seq != 2) return 8;
    if (client.consume_pending_enemy_sync(got)) return 9;

    // Invalid room and non-finite coordinates are rejected before queueing.
    const uint32_t recv_before = client.enemy_sync_recv_count();
    es.room_id = 0;
    es.count = 1;
    host.send_enemy_sync(es);
    es.room_id = 2;
    es.enemies[0].x = std::numeric_limits<float>::quiet_NaN();
    host.send_enemy_sync(es);
    es.enemies[0].x = 211.0f;
    es.count = MAX_SYNC_ENEMIES + 1;
    host.send_enemy_sync(es);
    settle(80);
    if (client.enemy_sync_recv_count() != recv_before || client.consume_pending_enemy_sync(got)) return 10;

    // Client-originated enemy sync is not sent and cannot update the host.
    client.send_enemy_sync(es);
    settle(60);
    if (host.enemy_sync_recv_count() != 0) return 11;

    // Combat events are client -> host and only valid for the host's current room.
    PlayerStatePayload pst{};
    pst.flags = 1;
    pst.room_id = 2;
    pst.x = 200.0f;
    pst.y = 430.0f;
    host.send_local_player_state(pst);
    CombatEventPayload ev{};
    ev.room_id = 2;
    ev.instance_id = 100141;
    ev.object_index = 41;
    ev.x = 210.0f;
    ev.y = 432.0f;
    ev.kind = static_cast<uint8_t>(CombatEventType::Kill);
    client.send_combat_event(ev);
    CombatEventPayload host_ev{};
    if (!pump([&] { return host.consume_pending_combat_event(host_ev); })) return 12;
    if (host_ev.instance_id != 100141 || host_ev.room_id != 2 ||
        host_ev.kind != static_cast<uint8_t>(CombatEventType::Kill)) return 13;
    if (host.consume_pending_combat_event(host_ev)) return 14;

    // Wrong room, bad kind and client-sent-to-host direction checks.
    ev.room_id = 3;
    client.send_combat_event(ev);
    ev.room_id = 2;
    ev.kind = 0;
    client.send_combat_event(ev);
    ev.kind = static_cast<uint8_t>(CombatEventType::Kill);
    host.send_combat_event(ev);
    settle(80);
    if (host.consume_pending_combat_event(host_ev)) return 15;

    // In manual NativeMenu plan, RoomFlow is suppressed (clients navigate the native menu).
    RoomFlowPayload rf{};
    rf.room_id = 2;
    rf.flow_seq = 1;
    host.send_room_flow(rf);
    RoomFlowPayload got_rf{};
    settle(80);
    if (client.consume_pending_room_flow(got_rf)) return 16;

    // Four-peer fan-out: one host broadcasts snapshots to three clients, a client kill
    // report reaches the host and the next (empty) snapshot clears all clients.
    {
        constexpr uint16_t port4 = 48155;
        NetSession h2, c1, c2, c3;
        uint32_t t4 = 100;
        auto pump4 = [&](auto done, int limit = 400) {
            for (int i = 0; i < limit; ++i) {
                t4 += 8;
                h2.update(t4); c1.update(t4); c2.update(t4); c3.update(t4);
                if (done()) return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(8));
            }
            return false;
        };
        if (!h2.start_host(port4, "Host4", 1, true)) return 20;
        if (!c1.start_client("127.0.0.1", port4, "C1", 1, true)) return 21;
        if (!c2.start_client("127.0.0.1", port4, "C2", 1, true)) return 22;
        if (!c3.start_client("127.0.0.1", port4, "C3", 1, true)) return 23;
        if (!pump4([&] {
                return h2.connected_peer_count() == 4 &&
                       c1.state() == ConnectionState::Connected &&
                       c2.state() == ConnectionState::Connected &&
                       c3.state() == ConnectionState::Connected &&
                       c1.has_level_plan() && c2.has_level_plan() && c3.has_level_plan();
            })) return 24;
        c1.set_local_ready(true);
        c2.set_local_ready(true);
        c3.set_local_ready(true);
        if (!pump4([&] { return h2.lobby_start_status() == LobbyStartStatus::CanStart; })) return 25;
        h2.start_session(2);
        if (!pump4([&] { return c1.session_started() && c2.session_started() && c3.session_started(); })) return 26;

        EnemySyncPayload fan{};
        fan.room_id = 2;
        fan.count = 1;
        fan.enemies[0] = {100141, 41, 210.0f, 432.0f, 90.0f, 0, {0, 0, 0}};
        h2.send_enemy_sync(fan);
        if (!pump4([&] {
                return c1.enemy_sync_recv_count() >= 1 && c2.enemy_sync_recv_count() >= 1 &&
                       c3.enemy_sync_recv_count() >= 1;
            })) return 27;
        for (NetSession* c : {&c1, &c2, &c3}) {
            EnemySyncPayload got{};
            if (!c->consume_pending_enemy_sync(got)) return 28;
            if (got.room_id != 2 || got.count != 1 || got.enemies[0].instance_id != 100141) return 29;
        }

        PlayerStatePayload p2{};
        p2.flags = 1;
        p2.room_id = 2;
        h2.send_local_player_state(p2);
        c2.send_combat_event(ev);
        CombatEventPayload hev{};
        if (!pump4([&] { return h2.consume_pending_combat_event(hev); })) return 30;
        if (hev.instance_id != 100141 || hev.kind != static_cast<uint8_t>(CombatEventType::Kill)) return 31;

        fan.count = 0;
        h2.send_enemy_sync(fan);
        if (!pump4([&] {
                return c1.enemy_sync_recv_count() >= 2 && c2.enemy_sync_recv_count() >= 2 &&
                       c3.enemy_sync_recv_count() >= 2;
            })) return 32;
        for (NetSession* c : {&c1, &c2, &c3}) {
            EnemySyncPayload got{};
            if (!c->consume_pending_enemy_sync(got) || got.count != 0 || got.seq != 2) return 33;
        }
        h2.stop(); c1.stop(); c2.stop(); c3.stop();
    }

    std::puts("Enemy sync: host snapshot delivery, validation, combat events, 4-peer fan-out and manual-plan RoomFlow passed");
    return 0;
}
