// Standalone localhost fixture: one real NetSession per process, no game or save calls.
#include "net/net_session.hpp"
#include <winsock2.h>
#include <windows.h>
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <string>

using namespace hm2coop;
using namespace hm2coop::net;

namespace {
constexpr uint32_t fixture_crc = 0x1234abcd;
constexpr uint32_t deadline_ms = 35000;
constexpr const char* loopback = "127.0.0.1";
static_assert(MAX_PLAYERS == 4);

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); return false; } } while (false)

struct Worker {
    const char* role;
    const char* run_id;
    uint16_t port;
    HANDLE rebind;
    const ULONGLONG origin = GetTickCount64();
    NetSession session;
    uint16_t client_port = 0;

    uint32_t now() const { return static_cast<uint32_t>(GetTickCount64() - origin) + 1; }

    bool marker(const char* name, bool link = false) const {
        std::printf("%s %s %s %lu %u", name, role, run_id, GetCurrentProcessId(), unsigned(port));
        if (link) std::printf(" %u", unsigned(client_port));
        std::puts("");
        return !std::ferror(stdout) && std::fflush(stdout) == 0;
    }

    template<class Predicate>
    bool until(Predicate done) {
        const auto limit = (std::min)(deadline_ms, now() + 10000u);
        while (now() < limit) {
            session.update(now());
            if (done()) return true;
            Sleep(3);
        }
        return false;
    }

    // Only the rebind timing uses a local event. All evidence comes from UDP/session state.
    bool wait_to_rebind() const {
        const auto elapsed = now();
        if (elapsed >= deadline_ms) return false;
        return WaitForSingleObject(rebind, (std::min)(10000u, deadline_ms - elapsed)) == WAIT_OBJECT_0;
    }

    bool blocked(LobbyStartStatus expected) {
        const auto sent = session.packets_sent();
        const auto started = session.session_started();
        CHECK(session.lobby_start_status() == expected);
        session.start_session();
        return session.packets_sent() == sent && session.session_started() == started;
    }

    bool roster(unsigned phase) const {
        const auto& p = session.peers();
        return session.state() == ConnectionState::Connected && session.has_level_plan() &&
            session.level_plan() == LevelPlan::NativeMenu && session.connected_peer_count() == 2 &&
            p[0].occupied && p[0].ready && p[0].player_id == 0 && p[0].nick == "Host" &&
            p[0].mask_choice == 1 && p[1].occupied && p[1].player_id == 1 &&
            p[1].nick == "Guest" + std::to_string(phase) && p[1].mask_choice == phase + 1 &&
            !p[2].occupied && !p[3].occupied;
    }

    // Distinct ticks and coordinates for both directions and every connection.
    static PlayerStatePayload sample(uint32_t tick) {
        PlayerStatePayload state{};
        state.tick = tick;
        state.x = static_cast<float>(tick) + 0.25f;
        state.y = -static_cast<float>(tick) - 0.5f;
        state.angle = 90.0f;
        state.flags = 1;
        return state;
    }

    bool send(uint32_t tick) {
        const auto before = session.packets_sent();
        const auto state = sample(tick);
        session.send_local_player_state(state);
        CHECK(session.packets_sent() == before + 1);
        std::printf("TX %s tick=%u x=%.2f y=%.2f\n", role, tick, state.x, state.y);
        return true;
    }

    bool receive(uint32_t tick) {
        const unsigned id = session.role() == Role::Host ? 1u : 0u;
        const auto& other = session.peers()[id];
        CHECK(until([&]{ return other.occupied && other.has_state && other.last_state.tick == tick; }));
        const auto& state = other.last_state;
        const auto expected = sample(tick);
        CHECK(state.player_id == id && state.x == expected.x && state.y == expected.y &&
              state.angle == expected.angle && state.flags == expected.flags);
        std::printf("RX %s tick=%u x=%.2f y=%.2f\n", role, tick, state.x, state.y);
        return true;
    }

    bool released(bool silence) {
        const auto& peer = session.peers()[1];
        const auto observed = now();
        auto last = peer.last_recv_ms;
        CHECK(peer.occupied && peer.ready && peer.has_state && last);
        CHECK(until([&]{
            if (!peer.occupied) return true;
            last = peer.last_recv_ms;
            return false;
        }));
        const auto age = now() - last;
        CHECK(silence ? age > PEER_TIMEOUT_MS : age < PEER_TIMEOUT_MS);
        CHECK(session.connected_peer_count() == 1 && !peer.ready && !peer.has_state &&
              !peer.mask_choice && !peer.lobby_generation && !peer.lobby_request);
        // Wait a full interval after observing the client's final state, even on a tick boundary.
        if (silence) CHECK(until([&]{ return now() - observed > PEER_TIMEOUT_MS; }));
        std::printf("Host cleared P2: %s age_ms=%u\n", silence ? "timeout" : "Leave", age);
        return true;
    }

    bool host() {
        session.set_local_mask_choice(1);
        CHECK(session.start_host(port, "Host", fixture_crc, true));
        CHECK(session.role() == Role::Host && session.local_player_id() == 0 && session.local_port() == port);
        CHECK(session.set_level_plan(LevelPlan::NativeMenu) && blocked(LobbyStartStatus::NoClients));
        CHECK(marker("HM2_READY"));
        CHECK(until([&]{ return session.packets_recv() && session.packets_sent(); }));
        CHECK(session.connected_peer_count() == 1 && blocked(LobbyStartStatus::NoClients));
        CHECK(SetEvent(rebind));

        uint64_t request = 0, generation = 0;
        for (unsigned phase = 1; phase <= 3; ++phase) {
            const auto& peer = session.peers()[1];
            CHECK(until([&]{ return roster(phase); }));
            CHECK(!peer.ready && !peer.has_state && !session.session_started());
            CHECK(blocked(LobbyStartStatus::WaitingForReady));
            CHECK(peer.lobby_request && peer.lobby_request != request &&
                  peer.lobby_generation && peer.lobby_generation != generation);
            request = peer.lobby_request;
            generation = peer.lobby_generation;
            if (phase == 1) client_port = ntohs(peer.ep.port_be);
            Endpoint expected{};
            CHECK(client_port > port && client_port <= port + 8 &&
                  Endpoint::parse(loopback, client_port, expected) && peer.ep == expected);
            if (phase == 1) CHECK(marker("HM2_LINK", true));
            std::printf("Host phase %u: 127.0.0.1:%u roster P1/P2 + two empty; masks 1/%u\n",
                        phase, unsigned(client_port), phase + 1);

            const auto base = 100u * phase;
            CHECK(send(base + 1) && receive(base + 2));
            CHECK(until([&]{ return peer.ready && session.lobby_start_status() == LobbyStartStatus::CanStart; }));
            CHECK(!session.set_level_plan(LevelPlan::Continue));
            if (phase == 3) {
                session.start_session();
                CHECK(session.session_started() && blocked(LobbyStartStatus::AlreadyStarted));
            }
            CHECK(send(base + 3));
            if (phase == 2) CHECK(receive(base + 4)); // Last client packet before real silence.
            if (phase == 3) CHECK(receive(base + 4) && send(base + 5));
            CHECK(released(phase == 2));
            if (phase < 3) {
                CHECK(blocked(LobbyStartStatus::NoClients));
                CHECK(SetEvent(rebind));
            }
        }
        return true;
    }

    bool client() {
        CHECK(session.start_client(loopback, port, "Probe", fixture_crc + 1, true));
        CHECK(until([&]{ return session.state() == ConnectionState::Rejected; }));
        CHECK(session.reject_reason() == RejectReason::ExeMismatch && !session.session_started());
        std::puts("Client: synthetic CRC mismatch rejected");
        CHECK(wait_to_rebind());
        for (unsigned phase = 1; phase <= 3; ++phase) {
            session.set_local_mask_choice(static_cast<uint8_t>(phase + 1));
            CHECK(session.start_client(loopback, port, "Guest" + std::to_string(phase), fixture_crc, true));
            CHECK(until([&]{ return roster(phase); }));
            CHECK(session.role() == Role::Client && session.local_player_id() == 1);
            Endpoint expected{};
            CHECK(Endpoint::parse(loopback, port, expected) && session.peers()[0].ep == expected);
            if (phase == 1) client_port = session.local_port();
            CHECK(client_port > port && client_port <= port + 8 && session.local_port() == client_port);
            CHECK(!session.peers()[1].ready && !session.session_started());
            CHECK(!session.set_level_plan(LevelPlan::Continue) && blocked(LobbyStartStatus::HostUnavailable));
            if (phase == 1) CHECK(marker("HM2_READY") && marker("HM2_LINK", true));
            std::printf("Client phase %u: 127.0.0.1:%u roster P1/P2 + two empty; masks 1/%u\n",
                        phase, unsigned(port), phase + 1);

            const auto base = 100u * phase;
            CHECK(receive(base + 1));
            session.set_local_ready(true);
            CHECK(send(base + 2) && receive(base + 3));
            if (phase == 2) {
                const auto before = now();
                CHECK(send(base + 4));
                // No pump, stop or Leave until host independently expires the live slot.
                CHECK(wait_to_rebind() && now() - before > PEER_TIMEOUT_MS);
            } else if (phase == 3) {
                CHECK(until([&]{ return session.session_started(); }));
                CHECK(roster(phase) && send(base + 4) && receive(base + 5));
            }
            session.stop();
            CHECK(session.state() == ConnectionState::Disconnected && !session.has_level_plan());
            if (phase == 1) CHECK(wait_to_rebind());
        }
        return true;
    }
};
} // namespace

int main(int argc, char** argv) {
    if (argc != 7 || std::strcmp(argv[1], "--role") || std::strcmp(argv[3], "--port") ||
        std::strcmp(argv[5], "--run-id")) return 2;
    const bool host = std::strcmp(argv[2], "host") == 0;
    if (!host && std::strcmp(argv[2], "client")) return 2;
    uint16_t port = 0;
    const auto* end = argv[4] + std::strlen(argv[4]);
    const auto result = std::from_chars(argv[4], end, port);
    const std::string id = argv[6];
    if (result.ec != std::errc{} || result.ptr != end || port < 1024 || port > 65527 ||
        id.empty() || id.size() > 64 ||
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos)
        return 2;

    const auto name = "Local\\HM2TestRebind_" + id;
    SetLastError(ERROR_SUCCESS);
    HANDLE gate = host ? CreateEventA(nullptr, FALSE, FALSE, name.c_str()) :
                         OpenEventA(SYNCHRONIZE, FALSE, name.c_str());
    const bool collision = host && GetLastError() == ERROR_ALREADY_EXISTS;
    if (!gate) return 3;
    bool ok = false;
    if (!collision && UdpSocket::init_network_subsystem()) {
        {
            Worker worker{argv[2], argv[6], port, gate};
            ok = host ? worker.host() : worker.client();
            worker.session.stop();
            ok = ok && worker.now() < deadline_ms && worker.marker("HM2_PASS");
        }
        UdpSocket::shutdown_network_subsystem();
    }
    return CloseHandle(gate) && ok ? 0 : 1;
}
