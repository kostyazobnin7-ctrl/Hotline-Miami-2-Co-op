#include "net/net_session.hpp"
#include "core/kill_report_policy.hpp"
#include "game/door_filter.hpp"
#include "game/enemy_filter.hpp"
#include "game/hm2_state.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>

using namespace hm2coop;
using namespace hm2coop::net;

static_assert(sizeof(EnemySyncPayload) <= MAX_PACKET_SIZE);
static_assert(sizeof(CombatEventPayload) == 24);

// Player death state observed live in room 11 (s199-s209): the par=36 slot
// switches from the character object (185) to obj=85.
static_assert(game::is_dead_player_state(85, 36));
static_assert(!game::is_dead_player_state(185, 36));
static_assert(!game::is_dead_player_state(35, 36));
static_assert(!game::is_dead_player_state(85, 171));

// Player presence for EnemySync: the family slot keeps local_player.found=true
// after death (obj=85, par=36), so host snapshots and client kill reports do
// not stop when the host dies (s307: player_found=1, pobj=85).
static_assert(game::is_local_player_candidate(85, 36));
static_assert(game::is_local_player_candidate(185, 36));
static_assert(game::is_local_player_candidate(35, 36));
static_assert(!game::is_local_player_candidate(170, 171));
static_assert(!game::is_local_player_candidate(51, 50));

int main() {
    // Enemy family classification: regular enemies (par 50), victims (1337),
    // tutorial hostiles (2308/2309) and other enemy roots sync; effects, corpses,
    // bullets, the player, cursor, camera ghost, doors and props never do.
    struct EnemyFilterCase { int32_t obj; int32_t par; bool expected; };
    static constexpr EnemyFilterCase kFilterCases[] = {
        {40, 2309, true},  // room 2 tutorial enemy
        {41, 1337, true},  // room 2 tutorial victim
        {126, 50, true},   // objVictim4 under objEnemy (room 8)
        {233, 50, true},   // objVictim6 under objEnemy (room 8)
        {125, 1337, true}, // objVictim5 (room 8)
        {170, 171, true},  // gang family
        {673, 673, true},  // soldier root
        {883, 50, true},   // mafia under objEnemy
        {935, 935, true},  // police root
        {50, 50, true},    // objEnemy itself
        {1337, 1337, true},{2309, 2309, true}, {2308, 2308, true},
        {51, 50, false},   // objDeadBody even under enemy family
        {80, 50, false},   // objKnockedOut marker
        {181, 50, false},  // objEBullet
        {774, 50, false},  // objDyingBody
        {1053, 50, false}, // objBodyPiece
        {49, 49, false},   // blood effect
        {38, -100, false}, // aim cursor objEffector
        {2300, -100, false}, // objPlayerGhost
        {35, 36, false},   // player sprite
        {36, 36, false},   // player parent
        {100, -100, false},// shotgun wall pickup
        {144, 145, false}, // thrown hammer
        {145, 145, false}, // weapon
        {129, 39, false},  // wardrobe door
        {25, -100, false}, // editor door marker
        {39, 39, false},   // furniture root
    };
    for (const auto& c : kFilterCases) {
        if (game::is_syncable_enemy(c.obj, c.par) != c.expected) {
            std::fprintf(stderr, "enemy filter mismatch obj=%d par=%d expected=%d\n",
                         c.obj, c.par, c.expected ? 1 : 0);
            return 40;
        }
    }

    // Door filter: editor door markers and their children sync; furniture,
    // weapons, enemies and prop doors never do.
    struct DoorFilterCase { int32_t obj; int32_t par; bool expected; };
    static constexpr DoorFilterCase kDoorCases[] = {
        {25, -100, true},  // objEditorDoorV (room 8 live dump)
        {26, -100, true},  // objEditorDoorH
        {25, 25, true},    // child of door marker
        {1068, -100, true},{1069, -100, true},
        {2254, -100, true},{2255, -100, true},
        {129, 39, false},  // objDoorWardrobe prop
        {39, 39, false},   // furniture root
        {40, 50, false},   // enemy
        {38, -100, false}, // cursor
        {144, 145, false}, // hammer
    };
    for (const auto& c : kDoorCases) {
        if (game::is_syncable_door(c.obj, c.par) != c.expected) {
            std::fprintf(stderr, "door filter mismatch obj=%d par=%d expected=%d\n",
                         c.obj, c.par, c.expected ? 1 : 0);
            return 41;
        }
    }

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

    // Client kill-report policy (84547d5, core/kill_report_policy.hpp): a kill
    // is reported whenever the fresh host snapshot still lists the enemy and
    // no report is pending - distance is not a gate. The long-range case that
    // used to fail (kill >110 px away never reached the host) must report.
    {
        using core::should_report_client_kill;
        using core::should_suppress_client_enemy;
        static_assert(should_report_client_kill(true, true, false));
        static_assert(!should_report_client_kill(false, true, false)); // stale snapshot
        static_assert(!should_report_client_kill(true, false, false)); // host already dropped it
        static_assert(!should_report_client_kill(true, true, true));   // report pending
        static_assert(should_suppress_client_enemy(true, false, false));
        static_assert(!should_suppress_client_enemy(true, true, false));   // truncated snapshot
        static_assert(!should_suppress_client_enemy(true, false, true));   // report pending
        static_assert(!should_suppress_client_enemy(false, false, false)); // stale snapshot
        const bool long_range_kill_reports = should_report_client_kill(true, true, false);
        const bool stale_snapshot_stays_silent = !should_report_client_kill(false, true, false);
        const bool pending_report_not_duplicated = !should_report_client_kill(true, true, true);
        const bool truncated_snapshot_not_suppressed = !should_suppress_client_enemy(true, true, false);
        if (!long_range_kill_reports || !stale_snapshot_stays_silent ||
            !pending_report_not_duplicated || !truncated_snapshot_not_suppressed) return 34;
    }

    std::puts("Enemy sync: host snapshot delivery, validation, combat events, 4-peer fan-out and manual-plan RoomFlow passed");
    return 0;
}
