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
    auto pump = [&](auto condition) {
        for (int i = 0; i < 250; ++i) {
            const auto t = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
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
    std::puts("Lobby mask: initial, change, Ready, reconnect and Auto passed");
    return 0;
}
