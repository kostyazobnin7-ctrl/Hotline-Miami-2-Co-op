#include "net/net_session.hpp"
#include <chrono>
#include <thread>
#include <cstdio>
using namespace hm2coop;
using namespace hm2coop::net;
int main() {
    if (!UdpSocket::init_network_subsystem()) return 1;
    NetSession host, client;
    constexpr uint16_t port = 48130;
    uint32_t t = 100;
    auto pump = [&](auto condition) {
        for (int i = 0; i < 250; ++i) {
            t += 8;
            host.update(t);
            client.update(t);
            if (condition()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        return false;
    };
    host.set_local_mask_choice(1);
    client.set_local_mask_choice(3);
    if (!host.start_host(port,"Host",1,true) || !client.start_client("127.0.0.1",port,"Client",1,true)) return 2;
    if (!pump([&]{return host.peers()[1].mask_choice == 3 && client.peers()[0].mask_choice == 1 &&
                         client.peers()[1].mask_choice == 3;})) return 3;
    client.set_local_ready(true);
    client.set_local_mask_choice(4);
    if (!pump([&]{return host.peers()[1].ready && client.peers()[1].ready &&
                         host.peers()[1].mask_choice == 4 && client.peers()[1].mask_choice == 4;})) return 4;
    client.stop();
    if (!pump([&]{return !host.peers()[1].occupied && host.peers()[1].mask_choice == 0;})) return 5;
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
    return 0;
}
