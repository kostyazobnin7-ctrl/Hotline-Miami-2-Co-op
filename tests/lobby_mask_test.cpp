#include "net/net_session.hpp"
#include <chrono>
#include <thread>
#include <cstdio>
using namespace hm2coop;
using namespace hm2coop::net;

static bool start_blocked(NetSession& session, LobbyStartStatus expected) {
    if (session.lobby_start_status() != expected) return false;
    const auto sent = session.packets_sent();
    const auto started = session.session_started();
    session.start_session(42);
    return session.packets_sent() == sent && session.session_started() == started;
}

int main() {
    if (!UdpSocket::init_network_subsystem()) return 1;
    NetSession host, client, third, fourth;
    constexpr uint16_t port = 48130;
    uint32_t t = 100;
    auto pump = [&](auto condition) {
        for (int i = 0; i < 250; ++i) {
            t += 8;
            host.update(t);
            client.update(t);
            third.update(t);
            fourth.update(t);
            if (condition()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        return false;
    };
    host.set_local_mask_choice(1);
    client.set_local_mask_choice(3);
    if (!host.start_host(port,"Host",1,true)) return 2;
    if (!start_blocked(host, LobbyStartStatus::NoClients)) return 16;
    if (!client.start_client("127.0.0.1",port,"Client",1,true)) return 2;
    if (!pump([&]{return host.peers()[1].mask_choice == 3 && client.peers()[0].mask_choice == 1 &&
                         client.peers()[1].mask_choice == 3;})) return 3;
    if (!start_blocked(host, LobbyStartStatus::WaitingForReady) ||
        !start_blocked(client, LobbyStartStatus::HostUnavailable)) return 17;
    client.set_local_ready(true);
    client.set_local_mask_choice(4);
    if (!pump([&]{return host.peers()[1].ready && client.peers()[1].ready &&
                         host.peers()[1].mask_choice == 4 && client.peers()[1].mask_choice == 4;})) return 4;
    if (host.lobby_start_status() != LobbyStartStatus::CanStart) return 18;
    client.stop();
    if (!pump([&]{return !host.peers()[1].occupied && host.peers()[1].mask_choice == 0;})) return 5;
    if (!start_blocked(host, LobbyStartStatus::NoClients)) return 19;
    if (!client.start_client("127.0.0.1",port,"Client",1,true)) return 6;
    if (!pump([&]{return !host.peers()[1].ready && host.peers()[1].mask_choice == 4 &&
                         client.peers()[1].mask_choice == 4;})) return 7;
    client.set_local_mask_choice(0);
    if (!pump([&]{return host.peers()[1].mask_choice == 0 && client.peers()[1].mask_choice == 0;})) return 8;
    client.set_local_mask_choice(2);
    client.set_local_ready(true);
    if (!pump([&]{return host.peers()[1].ready && client.peers()[1].ready &&
                         host.peers()[1].mask_choice == 2 && client.peers()[1].mask_choice == 2;})) return 9;

    const auto previous_client_port = client.local_port();

    // Pause the host's updates: no responses are sent while the client times out.
    // Repeated logical ticks use real benign NetSession traffic over loopback.
    for (uint32_t elapsed = 0; elapsed <= PEER_TIMEOUT_MS + 2000 &&
         client.state() == ConnectionState::Connected; elapsed += 100) {
        t += 100;
        client.update(t);
    }
    if (client.state() != ConnectionState::Disconnected || !host.peers()[1].occupied) return 10;

    // Consume legitimate in-flight traffic, then allow host-side silence to expire.
    // We never call stop() while connected in this outage branch, so it sends no Leave.
    host.update(++t);
    if (!host.peers()[1].occupied) return 11;
    t += PEER_TIMEOUT_MS + 1;
    host.update(t);
    if (host.peers()[1].occupied || host.peers()[1].ready || host.peers()[1].mask_choice != 0) return 12;

    // Set a different local choice during the disconnect and reconnect manually.
    client.set_local_mask_choice(3);
    if (!client.start_client("127.0.0.1",port,"Client",1,true)) return 13;
    if (client.local_port() != previous_client_port) return 15;
    if (!pump([&]{return client.state() == ConnectionState::Connected &&
                         host.peers()[1].occupied && client.peers()[1].occupied &&
                         !host.peers()[1].ready && !client.peers()[1].ready &&
                         host.peers()[1].mask_choice == 3 && client.peers()[1].mask_choice == 3;})) return 14;
    std::puts("Lobby mask: initial, change, Ready, graceful reconnect, Auto and silent timeout/reconnect passed");

    // A rejoined player must opt in again. All sockets here bind to loopback only.
    if (!start_blocked(host, LobbyStartStatus::WaitingForReady)) return 20;
    client.set_local_ready(true);
    if (!pump([&]{return host.lobby_start_status() == LobbyStartStatus::CanStart;})) return 21;

    auto join_and_ready = [&](NetSession& peer, const char* nick, int count) {
        if (!peer.start_client("127.0.0.1", port, nick, 1, true)) return false;
        if (!pump([&]{return peer.state() == ConnectionState::Connected &&
                             host.connected_peer_count() == count;})) return false;
        if (!start_blocked(host, LobbyStartStatus::WaitingForReady)) return false;
        peer.set_local_ready(true);
        return pump([&]{return host.lobby_start_status() == LobbyStartStatus::CanStart;});
    };
    if (!join_and_ready(third, "P3", 3)) return 22;
    if (!join_and_ready(fourth, "P4", 4)) return 23;

    // Ready can be withdrawn even after every player has opted in.
    third.set_local_ready(false);
    if (!pump([&]{return !host.peers()[third.local_player_id()].ready;}) ||
        !start_blocked(host, LobbyStartStatus::WaitingForReady)) return 24;
    third.set_local_ready(true);
    if (!pump([&]{return host.lobby_start_status() == LobbyStartStatus::CanStart;})) return 25;

    host.start_session(42);
    if (!host.session_started() || !pump([&]{
        return client.session_started() && third.session_started() && fourth.session_started();
    })) return 26;
    if (!start_blocked(host, LobbyStartStatus::AlreadyStarted)) return 27;
    std::puts("Lobby start: 2-4 players, reconnect, unready, single start passed");
    return 0;
}
