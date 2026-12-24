#include "core/room_flow_policy.hpp"
#include "net/net_session.hpp"
#include "ui/level_select.hpp"
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <thread>

using namespace hm2coop;
using namespace hm2coop::net;
using ui::level_action;
using ui::LevelAction;

constexpr auto legacy = LevelPlan::Continue;
constexpr auto manual = LevelPlan::NativeMenu;
static_assert(NET_PROTO_VERSION == 4 && sizeof(LobbyStatePayload) == 132);
static_assert(offsetof(LobbyStatePayload, level_plan) == 2 && offsetof(LobbyStatePayload, entries) == 4);
static_assert(offsetof(LobbyStatePayload, lobby_generation) == 124);
static_assert(sizeof(ReadyPayload) == 1 && sizeof(StartPayload) == 8);
static_assert(ready_code(legacy) == 1 && ready_code(manual) == 3);
static_assert(!valid_level_plan(static_cast<LevelPlan>(0x101)));
static_assert(sizeof(ui::level_options) / sizeof(ui::level_options[0]) == 2);
static_assert(ui::level_options[0].plan == legacy && ui::level_options[1].plan == manual);
static_assert(level_action(legacy, true) == LevelAction::ContinueCampaign);
static_assert(level_action(legacy, false) == LevelAction::CurrentRoom);
static_assert(level_action(manual, true) == LevelAction::ManualMenu);
static_assert(level_action(manual, false) == LevelAction::Unavailable);
static_assert(level_action(static_cast<LevelPlan>(2), true) == LevelAction::Unavailable);
static_assert(core::is_known_safe_client_room_flow(0, 118) && core::is_known_safe_client_room_flow(118, 7));
static_assert(!core::is_known_safe_client_room_flow(0, 82) && !core::is_known_safe_client_room_flow(82, 15));
static_assert(!core::is_known_safe_client_room_flow(2, 8) && !core::is_known_safe_client_room_flow(15, 5));
static_assert(!core::is_known_safe_client_room_flow(7, 2) && !core::is_known_safe_client_room_flow(5, 11));
static_assert(!core::should_defer_client_room_flow(0, 118, false, 0));
static_assert(!core::should_defer_client_room_flow(118, 7, false, 0));
static_assert(core::should_defer_client_room_flow(0, 118, true, 0));
static_assert(core::should_defer_client_room_flow(0, 82, false, 0));
static_assert(core::should_defer_client_room_flow(82, 15, false, 0));
static_assert(core::should_defer_client_room_flow(2, 8, false, 0));
static_assert(core::should_defer_client_room_flow(2, 8, true, 0));
static_assert(core::should_defer_client_room_flow(5, 11, false, 0));
static_assert(!core::should_defer_client_room_flow(0, 82, false, 32));
static_assert(!core::should_defer_client_room_flow(2, 8, true, 32));

#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL line %d: %s\n", __LINE__, #expr); return 1; } } while (false)

static bool unchanged(NetSession& session, LevelPlan choice) {
    const auto packets = session.packets_sent();
    const auto prior = session.level_plan();
    return !session.set_level_plan(choice) && session.level_plan() == prior &&
           packets == session.packets_sent();
}

int main() {
    CHECK(UdpSocket::init_network_subsystem());
    constexpr uint16_t port = 48170;
    NetSession host, p2, p3, p4;
    uint32_t t = 100;
    auto pump = [&](auto done) {
        for (int i = 0; i < 250; ++i) {
            t += 8;
            host.update(t);
            p2.update(t);
            p3.update(t);
            p4.update(t);
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        return false;
    };
    auto join = [&](NetSession& peer, const char* nick) {
        return peer.start_client("127.0.0.1", port, nick, 1, true) &&
            pump([&]{return peer.has_level_plan() && peer.level_plan() == host.level_plan();});
    };
    auto all_have = [&](LevelPlan plan) {
        return p2.level_plan() == plan && p3.level_plan() == plan && p4.level_plan() == plan;
    };
    constexpr RoomFlowPayload older_room{201, 10, 0, 0, 0};
    constexpr RoomFlowPayload latest_room{202, 11, 1, 1, 0};
    constexpr StoryEventPayload barrier{static_cast<uint8_t>(StoryEventType::PauseState),
                                        {0, 0, 0}, 71, 202, 1, 0};
    // Story events and room flows share one ordered reliable control inbox.
    // Reaching this barrier proves no earlier room is hiding behind a quiet poll.
    auto receive_barrier = [&](NetSession& peer) {
        StoryEventPayload ev{};
        return pump([&]{return peer.consume_pending_story_event(ev);}) &&
               ev.event_type == barrier.event_type && ev.seq == barrier.seq &&
               ev.room_id == barrier.room_id && ev.arg0 == barrier.arg0 && ev.arg1 == barrier.arg1 &&
               ev.reserved[0] == 0 && ev.reserved[1] == 0 && ev.reserved[2] == 0;
    };
    CHECK(!host.has_level_plan() && unchanged(host, manual));
    CHECK(host.start_host(port, "Host", 1, true));
    CHECK(host.has_level_plan() && host.level_plan() == legacy);
    CHECK(unchanged(host, static_cast<LevelPlan>(0x101)) && unchanged(host, legacy));
    // Populate the Continue cache before switching to NativeMenu.
    host.send_room_flow(older_room);
    CHECK(host.set_level_plan(manual) && join(p2, "P2"));
    CHECK(!p2.can_change_level_plan() && unchanged(p2, legacy));

    // Queue a Ready before changing plans. The host has not pumped that vote yet.
    // Test both directions; legacy Ready=1 cannot opt into a manual plan.
    for (auto next : {legacy, manual}) {
        const auto received = host.packets_recv();
        p2.set_local_ready(true);
        CHECK(host.set_level_plan(next));
        CHECK(pump([&]{return host.packets_recv() > received && p2.level_plan() == next && !p2.peers()[1].ready;}));
        CHECK(!host.peers()[1].ready && host.lobby_start_status() == LobbyStartStatus::WaitingForReady);
    }
    p2.set_local_mask_choice(2);
    p2.set_local_ready(true);
    CHECK(pump([&]{return host.peers()[1].ready && host.peers()[1].mask_choice == 2;}));
    CHECK(join(p3, "P3") && join(p4, "P4"));
    CHECK(!host.can_change_level_plan() && unchanged(host, legacy));
    host.start_session();
    CHECK(!host.session_started());
    p2.set_local_ready(false);
    CHECK(pump([&]{return host.can_change_level_plan();}));
    CHECK(host.set_level_plan(legacy) && pump([&]{return all_have(legacy);}));
    CHECK(host.set_level_plan(manual) && pump([&]{return all_have(manual);}));
    CHECK(host.peers()[1].mask_choice == 2 && unchanged(host, manual));

    p2.set_local_ready(true);
    p3.set_local_ready(true);
    p4.set_local_ready(true);
    CHECK(pump([&]{return host.lobby_start_status() == LobbyStartStatus::CanStart;}));
    host.start_session();
    CHECK(host.session_started() && pump([&]{return p2.session_started() && p3.session_started() && p4.session_started();}));
    CHECK(all_have(manual) && unchanged(host, legacy));
    const auto sent = host.packets_sent();
    host.start_session();
    CHECK(host.packets_sent() == sent);
    host.send_room_flow({2, 1, 0, 0, 0});
    for (unsigned i = 0; i < 10; ++i) {
        t += 16;
        host.update(t); p2.update(t); p3.update(t); p4.update(t);
    }
    RoomFlowPayload flow{};
    CHECK(!p2.consume_pending_room_flow(flow) && !p3.consume_pending_room_flow(flow) && !p4.consume_pending_room_flow(flow));

    p4.stop();
    CHECK(p4.level_plan() == legacy && !p4.has_level_plan());
    CHECK(pump([&]{return host.connected_peer_count() == 3;}));
    CHECK(join(p4, "P4-rejoined") && p4.session_started() && all_have(manual));
    host.send_story_event(barrier);
    CHECK(receive_barrier(p4));
    CHECK(!p4.consume_pending_room_flow(flow));

    p2.stop(); p3.stop(); p4.stop(); host.stop();
    CHECK(host.start_host(port, "New host", 1, true) && host.level_plan() == legacy);
    CHECK(join(p2, "P2-continue"));
    p2.set_local_ready(true);
    CHECK(pump([&]{return host.lobby_start_status() == LobbyStartStatus::CanStart;}));
    host.start_session();
    CHECK(host.session_started() && pump([&]{return p2.session_started();}));
    host.send_room_flow(older_room);
    host.send_room_flow(latest_room);

    // A late join in Continue replays the latest cached room, not room history.
    CHECK(join(p4, "P4-continue") && p4.session_started() && p4.level_plan() == legacy);
    host.send_story_event(barrier);
    CHECK(pump([&]{return p4.consume_pending_room_flow(flow);}));
    CHECK(flow.room_id == latest_room.room_id && flow.flow_seq == latest_room.flow_seq &&
          flow.paused == latest_room.paused && flow.flags == latest_room.flags &&
          flow.reserved == latest_room.reserved);
    CHECK(receive_barrier(p4));
    CHECK(!p4.consume_pending_room_flow(flow));
    p2.stop(); p4.stop(); host.stop();
    UdpSocket::shutdown_network_subsystem();
    std::puts("Level Select: host plan, stale Ready, four players and late-join room replay passed");
    return 0;
}
