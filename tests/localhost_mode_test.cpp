// Exercise the real network library only on loopback. Off-host addresses below
// are policy inputs: no external connection is pumped and no wildcard is opened.
#include "net/localhost_mode.hpp"
#include "net/net_session.hpp"

#include <chrono>
#include <cstdio>
#include <thread>

using namespace hm2coop::net;

#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL line %d: %s\n", __LINE__, #expr); return 1; } } while (false)

int main() {
    const wchar_t* normal[] = {L"fixture", L"-coop_host"};
    const wchar_t* host_args[] = {L"fixture", L"-coop_localhost", L"-coop_host"};
    const wchar_t* join_args[] = {L"fixture", L"-coop_join", L"127.0.0.1", L"-coop_localhost"};
    const wchar_t* unrelated[] = {L"-coop_localhost", L"-coop_localhost_extra", L"-COOP_LOCALHOST"};
    const bool host_only = localhost_only_requested(3, host_args);
    const bool client_only = localhost_only_requested(4, join_args);
    const bool normal_mode = localhost_only_requested(2, normal);
    CHECK(host_only && client_only && !normal_mode);
    CHECK(!localhost_only_requested(1, unrelated) && !localhost_only_requested(3, unrelated));
    CHECK(!localhost_only_requested(0, nullptr));

    constexpr auto local = "127.0.0.1";
    constexpr auto other = "192.0.2.1"; // Documentation-only address, never send to it.
    CHECK(localhost_target_allowed(local, client_only));
    CHECK(!localhost_target_allowed(other, client_only));
    CHECK(!localhost_target_allowed("127.0.0.2", client_only));
    CHECK(localhost_target_allowed(other, normal_mode) && localhost_target_allowed(local, normal_mode));
    CHECK(localhost_port_allowed(1024, host_only) && localhost_port_allowed(65527, client_only));
    CHECK(!localhost_port_allowed(1023, host_only) && !localhost_port_allowed(65528, client_only));
    CHECK(localhost_port_allowed(65528, normal_mode)); // The opt-in filter adds no default restriction.

    uint16_t parsed = 0;
    CHECK(parse_localhost_port("65527", parsed) && parsed == 65527);
    CHECK(!parse_localhost_port("65536", parsed) && parsed == 65527);
    CHECK(!parse_localhost_port("47800x", parsed) && parsed == 65527);

    CHECK(UdpSocket::init_network_subsystem());
    struct Cleanup { ~Cleanup() { UdpSocket::shutdown_network_subsystem(); } } cleanup;
    NetSession host, guest;
    constexpr uint16_t port = 48230;
    constexpr uint32_t fixture = 0x1234abcd;
    CHECK(!host.start_host(65528, "Host", fixture, host_only));
    CHECK(!guest.start_client(local, 65528, "Guest", fixture, client_only));
    CHECK(!host.local_port() && !guest.local_port() && !host.packets_sent() && !guest.packets_sent());
    CHECK(host.start_host(port, "Host", fixture, host_only) && host.local_port() == port);

    uint32_t tick = 1;
    auto pump = [&](auto done) {
        for (int i = 0; i < 250; ++i) {
            host.update(tick);
            guest.update(tick);
            if (done()) return true;
            tick += 8;
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        return false;
    };

    uint64_t generation = 0;
    for (int round = 1; round <= 2; ++round) {
        const auto sent = guest.packets_sent();
        CHECK(!guest.start_client(other, port, "Guest", fixture, client_only));
        CHECK(guest.role() == Role::None && guest.state() == ConnectionState::Disconnected &&
              !guest.local_port() && guest.packets_sent() == sent);
        CHECK(guest.start_client(local, port, "Guest", fixture, client_only));
        const auto bound = guest.local_port();
        CHECK(bound > port && bound <= port + 8);
        CHECK(pump([&] { return host.connected_peer_count() == 2 && guest.has_level_plan() &&
                                guest.connected_peer_count() == 2; }));
        Endpoint server{}, peer{};
        CHECK(Endpoint::parse(local, port, server) && Endpoint::parse(local, bound, peer));
        CHECK(guest.local_player_id() == 1 && guest.peers()[0].ep == server && host.peers()[1].ep == peer);
        CHECK(!host.peers()[1].ready && !guest.peers()[1].ready &&
              host.lobby_start_status() == LobbyStartStatus::WaitingForReady);
        CHECK(host.peers()[1].lobby_generation && host.peers()[1].lobby_generation != generation);
        generation = host.peers()[1].lobby_generation;
        guest.set_local_ready(true);
        CHECK(pump([&] { return host.peers()[1].ready &&
                                host.lobby_start_status() == LobbyStartStatus::CanStart; }));
        std::printf("Round %d: host=%s guest=%s Ready confirmed\n", round,
                    server.to_string().c_str(), peer.to_string().c_str());
        guest.stop();
        CHECK(pump([&] { return host.connected_peer_count() == 1 && !host.peers()[1].occupied; }));
    }
    host.stop();
    CHECK(!host.local_port() && !guest.local_port());
    std::puts("localhost_mode PASS: opt-in policy, local join, leave and fresh rejoin");
    return 0;
}
