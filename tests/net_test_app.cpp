#include "core/version.hpp"
#include "diag/logger.hpp"
#include "net/net_session.hpp"
#include "net/udp_socket.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

using namespace hm2coop;

namespace {
uint32_t now_ms() {
    using namespace std::chrono;
    return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
} // namespace

int main() {
    diag::Logger::instance().init("hm2_net_test.log");
    if (!net::UdpSocket::init_network_subsystem()) {
        std::printf("FAIL: WSAStartup failed\n");
        return 1;
    }

    net::NetSession host;
    net::NetSession client;
    const uint32_t dummy_exe_crc = 0x12345678;

    if (!host.start_host(DEFAULT_PORT, "HostP1", dummy_exe_crc, true)) {
        std::printf("FAIL: Host failed to bind\n");
        return 1;
    }
    if (!client.start_client("127.0.0.1", DEFAULT_PORT, "ClientP2", dummy_exe_crc, true)) {
        std::printf("FAIL: Client failed to start\n");
        return 1;
    }

    bool connected = false;
    for (int i = 0; i < 60; ++i) {
        uint32_t t = now_ms();
        host.update(t);
        client.update(t);
        if (client.state() == net::ConnectionState::Connected) {
            connected = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    if (!connected) {
        std::printf("FAIL: Client did not connect\n");
        return 1;
    }

    // Exchange 20 ticks of player positions + ping
    for (int tick = 1; tick <= 20; ++tick) {
        uint32_t t = now_ms();
        net::PlayerStatePayload hst{};
        hst.tick = tick;
        hst.room_id = 5;
        hst.x = 100.0f + tick * 2.5f;
        hst.y = 200.0f;
        host.send_local_player_state(hst);

        net::PlayerStatePayload cst{};
        cst.tick = tick;
        cst.room_id = 5;
        cst.x = 300.0f;
        cst.y = 400.0f + tick * 1.5f;
        client.send_local_player_state(cst);

        host.update(t);
        client.update(t);
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    const auto& host_p2 = host.peers()[1];
    const auto& client_p1 = client.peers()[0];

    bool ok = host_p2.occupied && host_p2.has_state &&
              client_p1.occupied && client_p1.has_state &&
              std::fabs(host_p2.last_state.y - 430.0f) < 5.0f &&
              std::fabs(client_p1.last_state.x - 150.0f) < 5.0f;

    std::printf("Connected: %s, Host->P2 pos=(%.1f, %.1f), Client->P1 pos=(%.1f, %.1f), Pkts(H=%u/%u, C=%u/%u)\n",
                ok ? "OK" : "FAIL",
                host_p2.last_state.x, host_p2.last_state.y,
                client_p1.last_state.x, client_p1.last_state.y,
                host.packets_sent(), host.packets_recv(),
                client.packets_sent(), client.packets_recv());

    // Test lobby Ready / LobbyState / Start
    client.set_local_ready(true);
    for (int i = 0; i < 10; ++i) {
        uint32_t t = now_ms();
        host.update(t);
        client.update(t);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    bool ready_ok = host.peers()[1].ready && client.peers()[1].ready;
    host.start_session(2);
    for (int i = 0; i < 10; ++i) {
        uint32_t t = now_ms();
        host.update(t);
        client.update(t);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    bool start_ok = client.session_started();
    std::printf("Lobby Ready: %s, Start: %s\n", ready_ok ? "OK" : "FAIL", start_ok ? "OK" : "FAIL");
    if (!ready_ok || !start_ok) ok = false;

    // Test RoomFlow, Doors, StoryEvent
    net::RoomFlowPayload rf_send{2, 7, 0, 1, 0};
    host.send_room_flow(rf_send);
    net::DoorsPayload dp_send{};
    dp_send.room_id = 2;
    dp_send.count = 1;
    dp_send.doors[0] = {320.0f, 356.0f, 90.0f, 26};
    host.send_doors(dp_send);
    net::StoryEventPayload ev_send{static_cast<uint8_t>(net::StoryEventType::PauseState), {}, 1, 2, 1, 0};
    host.send_story_event(ev_send);

    net::RoomFlowPayload rf_recv{};
    net::DoorsPayload dp_recv{};
    net::StoryEventPayload ev_recv{};
    bool got_rf = false, got_dp = false, got_ev = false;
    for (int i = 0; i < 15; ++i) {
        uint32_t t = now_ms();
        host.update(t);
        client.update(t);
        if (!got_rf) got_rf = client.consume_pending_room_flow(rf_recv);
        if (!got_dp) got_dp = client.consume_pending_doors(dp_recv);
        if (!got_ev) got_ev = client.consume_pending_story_event(ev_recv);
        if (got_rf && got_dp && got_ev) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    bool world_sync_ok = got_rf && rf_recv.room_id == 2 && rf_recv.flow_seq == 7 &&
                         got_dp && dp_recv.count == 1 && std::fabs(dp_recv.doors[0].angle - 90.0f) < 0.1f &&
                         got_ev && ev_recv.event_type == static_cast<uint8_t>(net::StoryEventType::PauseState) && ev_recv.arg0 == 1;
    std::printf("World Sync (RoomFlow/Doors/StoryEvent): %s\n", world_sync_ok ? "OK" : "FAIL");
    if (!world_sync_ok) ok = false;

    // Test 4-player session (P1 Host + P2, P3, P4 Clients) + P5 LobbyFull reject
    net::NetSession c3, c4, c5;
    c3.start_client("127.0.0.1", DEFAULT_PORT, "ClientP3", dummy_exe_crc, true);
    c4.start_client("127.0.0.1", DEFAULT_PORT, "ClientP4", dummy_exe_crc, true);
    for (int i = 0; i < 40; ++i) {
        uint32_t t = now_ms();
        host.update(t);
        client.update(t);
        c3.update(t);
        c4.update(t);
        if (c3.state() == net::ConnectionState::Connected && c4.state() == net::ConnectionState::Connected) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    c5.start_client("127.0.0.1", DEFAULT_PORT, "ExtraP5", dummy_exe_crc, true);
    for (int i = 0; i < 20; ++i) {
        uint32_t t = now_ms();
        host.update(t);
        c5.update(t);
        if (c5.state() == net::ConnectionState::Rejected) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    bool four_p_ok = (c3.local_player_id() == 2) && (c4.local_player_id() == 3) &&
                     (host.connected_peer_count() == 4) &&
                     (c5.state() == net::ConnectionState::Rejected && c5.reject_reason() == net::RejectReason::LobbyFull);
    std::printf("4-Player & LobbyFull check: %s\n", four_p_ok ? "OK" : "FAIL");
    if (!four_p_ok) ok = false;

    // P2 and P3 operate separate doors during one host step. P4 is out of range.
    net::PlayerStatePayload walker{};
    walker.flags = 1;
    walker.room_id = 2;
    walker.tick = 41;
    host.send_local_player_state(walker);
    c4.send_local_player_state(walker);
    walker.x = 194; walker.y = 470;
    client.send_local_player_state(walker);
    walker.x = 320; walker.y = 350;
    c3.send_local_player_state(walker);
    auto pump = [&] {
        for (int i = 0; i < 6; ++i) {
            host.update(now_ms()); client.update(now_ms()); c3.update(now_ms()); c4.update(now_ms());
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    };
    pump();
    net::DoorsPayload doors{};
    doors.room_id = 2; doors.count = 2;
    doors.doors[0] = {192, 452, 33, 25};
    doors.doors[1] = {320, 356, 65, 26};
    client.send_doors(doors); c3.send_doors(doors);
    doors.doors[0].angle = doors.doors[1].angle = 99;
    c4.send_doors(doors);
    pump();
    net::DoorsPayload merged{};
    const bool hinges = host.consume_pending_doors(merged) && merged.count == 2 &&
        merged.doors[0].angle + merged.doors[1].angle == 98;
    std::printf("Concurrent door ownership: %s\n", hinges ? "OK" : "FAIL");
    if (!hinges) ok = false;

    // Stability: invalid/malformed packets + disconnect + reconnect
    net::UdpSocket fuzz_sock;
    fuzz_sock.open(0, true, 10, true);
    net::Endpoint host_ep{};
    net::Endpoint::parse("127.0.0.1", DEFAULT_PORT, host_ep);
    const uint8_t junk1[] = {0xDE, 0xAD, 0xBE, 0xEF, 0x01};
    const uint8_t junk2[] = {'H','M','2','C', 0xFF,0xFF, 10, 0, 1,0,0,0, 0,0,0,0}; // bad proto + truncated PlayerState
    fuzz_sock.send_to(host_ep, junk1, sizeof(junk1));
    fuzz_sock.send_to(host_ep, junk2, sizeof(junk2));
    c4.stop();
    for (int i = 0; i < 10; ++i) {
        host.update(now_ms());
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    bool freed_ok = (host.connected_peer_count() == 3);
    c4.start_client("127.0.0.1", DEFAULT_PORT, "ClientP4_Reconn", dummy_exe_crc, true);
    for (int i = 0; i < 30; ++i) {
        uint32_t t = now_ms();
        host.update(t);
        c4.update(t);
        if (c4.state() == net::ConnectionState::Connected) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    bool reconn_ok = freed_ok && (c4.state() == net::ConnectionState::Connected) && (host.connected_peer_count() == 4);
    std::printf("Stability (Malformed/Disconnect/Reconnect): %s\n", reconn_ok ? "OK" : "FAIL");
    if (!reconn_ok) ok = false;

    // SaveSync / SaveAck multi-chunk test (700 bytes -> 2 chunks)
    std::vector<uint8_t> save_blob(700);
    for (size_t i = 0; i < save_blob.size(); ++i) save_blob[i] = static_cast<uint8_t>((i * 37) & 0xFF);
    const uint32_t save_crc = 0xCAFEBABE;
    host.send_save_sync(save_blob, save_crc);
    std::vector<uint8_t> recv_blob;
    uint32_t recv_crc = 0;
    bool got_save = false;
    for (int i = 0; i < 20; ++i) {
        uint32_t t = now_ms();
        host.update(t);
        client.update(t);
        if (!got_save) got_save = client.consume_received_save(recv_blob, recv_crc);
        if (got_save && host.save_acks_received() >= 2) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    bool save_ok = got_save && recv_crc == save_crc && recv_blob == save_blob && host.save_acks_received() >= 2;
    std::printf("SaveSync / SaveAck (multi-chunk): %s\n", save_ok ? "OK" : "FAIL");
    if (!save_ok) ok = false;

    // Character selection sync across peers
    net::PlayerStatePayload sk1{}; sk1.sprite_id = 2; // Tiger
    net::PlayerStatePayload sk2{}; sk2.sprite_id = 3; // Bear
    c3.send_local_player_state(sk1);
    c4.send_local_player_state(sk2);
    for (int i = 0; i < 10; ++i) {
        uint32_t t = now_ms();
        host.update(t);
        client.update(t);
        c3.update(t);
        c4.update(t);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    bool skin_sync_ok = (host.peers()[2].last_state.sprite_id == 2) &&
                        (host.peers()[3].last_state.sprite_id == 3) &&
                        (client.peers()[2].last_state.sprite_id == 2) &&
                        (client.peers()[3].last_state.sprite_id == 3);
    std::printf("Character Mask Sync (4P): %s\n", skin_sync_ok ? "OK" : "FAIL");
    if (!skin_sync_ok) ok = false;

    // Test version mismatch rejection
    net::NetSession bad_client;
    bad_client.start_client("127.0.0.1", DEFAULT_PORT, "BadExe", 0xDEADBEEF, true);
    for (int i = 0; i < 20; ++i) {
        uint32_t t = now_ms();
        host.update(t);
        bad_client.update(t);
        if (bad_client.state() == net::ConnectionState::Rejected) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    bool rej_ok = (bad_client.state() == net::ConnectionState::Rejected &&
                   bad_client.reject_reason() == net::RejectReason::ExeMismatch);
    std::printf("Reject check: %s\n", rej_ok ? "OK" : "FAIL");

    client.stop();
    host.stop();
    net::UdpSocket::shutdown_network_subsystem();
    diag::Logger::instance().shutdown();

    return (ok && rej_ok) ? 0 : 1;
}
