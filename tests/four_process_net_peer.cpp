// One ordinary loopback NetSession per child. Test events control timing only.
#include "net/net_session.hpp"
#include <winsock2.h>
#include <windows.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <string>

using namespace hm2coop;
using namespace hm2coop::net;

namespace {
static_assert(MAX_PLAYERS == 4);
constexpr const char* names[] = {"host", "guest1", "guest2", "guest3"};
constexpr const char* loopback = "127.0.0.1";
constexpr uint32_t fixture_crc = 0x1234abcd;
constexpr uint32_t deadline_ms = 30000;
constexpr unsigned departing = 2;

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); return false; } } while (false)

struct Worker {
    unsigned self;
    uint16_t port;
    std::string run;
    NetSession session;
    uint16_t local_port = 0;
    const ULONGLONG origin = GetTickCount64();
    // Row 0 releases the last Ready vote; rows 1-4 prevent overwriting unread samples.
    std::array<std::array<HANDLE, MAX_PLAYERS>, 5> signals{};

    ~Worker() {
        for (auto& row : signals) for (HANDLE h : row) if (h) CloseHandle(h);
    }

    uint32_t now() const { return static_cast<uint32_t>(GetTickCount64() - origin) + 1; }

    template<class Predicate>
    bool until(Predicate done) {
        while (now() < deadline_ms) {
            session.update(now());
            if (done()) return true;
            Sleep(3);
        }
        return false;
    }

    bool open_signals() {
        for (unsigned row = 0; row < signals.size(); ++row) {
            for (unsigned slot = 0; slot < MAX_PLAYERS; ++slot) {
                if ((!row && slot != 3) || (row > 2 && slot == departing)) continue;
                auto& handle = signals[row][slot];
                const auto name = "Local\\HM2Four_" + run + "_" + std::to_string(row) + "_" + std::to_string(slot);
                if (!self) {
                    SetLastError(ERROR_SUCCESS);
                    handle = CreateEventA(nullptr, TRUE, FALSE, name.c_str());
                    CHECK(handle && GetLastError() != ERROR_ALREADY_EXISTS);
                } else {
                    const DWORD access = SYNCHRONIZE | (row && slot == self ? EVENT_MODIFY_STATE : 0);
                    handle = OpenEventA(access, FALSE, name.c_str());
                    CHECK(handle);
                }
            }
        }
        return true;
    }

    bool barrier(unsigned round) {
        HANDLE active[MAX_PLAYERS]{};
        DWORD count = 0;
        for (HANDLE h : signals[round]) if (h) active[count++] = h;
        CHECK(SetEvent(signals[round][self]));
        const auto elapsed = now();
        CHECK(elapsed < deadline_ms);
        const auto limit = (std::min)(3000u, deadline_ms - elapsed);
        return WaitForMultipleObjects(count, active, TRUE, limit) == WAIT_OBJECT_0;
    }

    bool marker(const char* label) const {
        std::printf("%s %s %s %lu %u %u %u\n", label, names[self], run.c_str(), GetCurrentProcessId(),
                    unsigned(port), unsigned(local_port), self);
        return !std::ferror(stdout) && std::fflush(stdout) == 0;
    }

    bool blocked(LobbyStartStatus expected) {
        CHECK(session.lobby_start_status() == expected);
        const auto before = session.packets_sent();
        const auto started = session.session_started();
        session.start_session();
        return session.packets_sent() == before && session.session_started() == started;
    }

    bool join() {
        CHECK(open_signals());
        session.set_local_mask_choice(static_cast<uint8_t>(self + 1));
        if (!self) {
            CHECK(session.start_host(port, names[0], fixture_crc, true));
            CHECK(session.role() == Role::Host && session.local_port() == port);
            CHECK(session.set_level_plan(LevelPlan::NativeMenu) && blocked(LobbyStartStatus::NoClients));
        } else {
            CHECK(session.start_client(loopback, port, names[self], fixture_crc, true));
            CHECK(until([&]{ return session.has_level_plan(); }));
            Endpoint expected{};
            CHECK(session.role() == Role::Client && session.local_port() > port && session.local_port() <= port + 8);
            CHECK(Endpoint::parse(loopback, port, expected) && session.peers()[0].ep == expected);
            CHECK(!session.set_level_plan(LevelPlan::Continue) && blocked(LobbyStartStatus::HostUnavailable));
        }
        local_port = session.local_port();
        CHECK(session.local_player_id() == self && session.peers()[self].occupied);
        return marker("HM2_READY");
    }

    bool roster(bool after_leave, bool all_ready) const {
        if (!session.has_level_plan() || session.level_plan() != LevelPlan::NativeMenu ||
            session.local_player_id() != self || session.local_port() != local_port ||
            session.connected_peer_count() != (after_leave ? 3 : 4)) return false;
        for (unsigned i = 0; i < MAX_PLAYERS; ++i) {
            const auto& p = session.peers()[i];
            if (after_leave && i == departing) {
                if (p.occupied || p.ready || p.has_state || p.mask_choice ||
                    p.lobby_generation || p.lobby_request) return false;
            } else if (!p.occupied || p.player_id != i || p.nick != names[i] ||
                       p.mask_choice != i + 1 || ((!i || all_ready) && !p.ready)) return false;
        }
        return true;
    }

    bool host_start() {
        const auto& peers = session.peers();
        for (unsigned i = 1; i < MAX_PLAYERS; ++i) {
            const auto remote = ntohs(peers[i].ep.port_be);
            Endpoint expected{};
            CHECK(remote > port && remote <= port + 8 && Endpoint::parse(loopback, remote, expected) &&
                  peers[i].ep == expected);
            for (unsigned j = 1; j < i; ++j) CHECK(!(peers[j].ep == expected));
            std::printf("HM2_SLOT %s %s %u %u %u\n", names[i], run.c_str(), unsigned(port), unsigned(remote), i);
        }
        CHECK(until([&]{ return peers[1].ready && peers[2].ready; }));
        CHECK(roster(false, false) && !peers[3].ready && !session.session_started());
        CHECK(blocked(LobbyStartStatus::WaitingForReady) && !session.set_level_plan(LevelPlan::Continue));
        std::puts("Start blocked: all four slots occupied; only guest1 and guest2 Ready");
        CHECK(SetEvent(signals[0][3]));
        CHECK(until([&]{ return roster(false, true) && session.lobby_start_status() == LobbyStartStatus::CanStart; }));
        session.start_session();
        CHECK(session.session_started() && blocked(LobbyStartStatus::AlreadyStarted));
        std::puts("Start accepted with three votes; repeated Start sent nothing");
        return true;
    }

    bool start() {
        CHECK(until([&]{ return roster(false, false); }));
        CHECK(!session.session_started());
        if (self) {
            if (self == 3) {
                CHECK(until([&]{ return WaitForSingleObject(signals[0][3], 0) == WAIT_OBJECT_0 &&
                                       session.peers()[1].ready && session.peers()[2].ready; }));
            }
            CHECK(!session.peers()[self].ready && !session.session_started());
            session.set_local_ready(true);
        } else {
            CHECK(host_start());
        }
        return until([&]{ return session.session_started() && roster(false, true); });
    }

    static PlayerStatePayload sample(unsigned round, unsigned slot) {
        PlayerStatePayload st{};
        st.tick = 100 * round + slot + 1;
        st.x = static_cast<float>(st.tick) + 0.25f;
        st.y = -static_cast<float>(st.tick) - 0.50f;
        st.angle = 45.f * slot;
        st.flags = 1;
        return st;
    }

    static void log_state(const char* direction, unsigned round, unsigned slot, const PlayerStatePayload& st) {
        std::printf("%s%s %s tick=%u x=%.2f y=%.2f\n", direction, round > 2 ? "3" : "",
                    names[slot], st.tick, st.x, st.y);
    }

    bool exchange(unsigned round) {
        const bool reduced = round > 2;
        CHECK(session.session_started() && roster(reduced, true));
        const auto tx = sample(round, self);
        const auto before = session.packets_sent();
        session.send_local_player_state(tx);
        CHECK(session.packets_sent() == before + (self ? 1u : reduced ? 2u : 3u));
        log_state("TX", round, self, tx);
        for (unsigned i = 0; i < MAX_PLAYERS; ++i) {
            if (i == self || (reduced && i == departing)) continue;
            const auto& p = session.peers()[i];
            const auto expected = sample(round, i);
            CHECK(until([&]{ return p.occupied && p.has_state && p.last_state.tick == expected.tick; }));
            const auto& rx = p.last_state;
            CHECK(rx.player_id == i && rx.x == expected.x && rx.y == expected.y &&
                  rx.angle == expected.angle && rx.flags == expected.flags);
            log_state("RX", round, i, rx);
        }
        CHECK(session.session_started() && roster(reduced, true));
        if (self) CHECK(!session.peers()[self].has_state); // No relayed self-echo.
        return barrier(round);
    }

    bool exercise() {
        CHECK(join() && start());
        const auto initial = session.peers();
        CHECK(exchange(1) && exchange(2));
        if (self == departing) {
            const auto sent = session.packets_sent();
            session.stop();
            CHECK(session.packets_sent() == sent + 1 && session.state() == ConnectionState::Disconnected);
            std::puts("guest2 sent Leave");
        } else {
            const auto before = now();
            const auto last = session.peers()[departing].last_recv_ms;
            CHECK(until([&]{ return roster(true, true); }));
            CHECK(session.session_started() && now() - before < PEER_TIMEOUT_MS);
            if (!self) {
                CHECK(last && now() - last < PEER_TIMEOUT_MS);
                for (unsigned i : {1u, 3u}) {
                    const auto& peer = session.peers()[i];
                    CHECK(peer.ep == initial[i].ep && peer.lobby_request == initial[i].lobby_request &&
                          peer.lobby_generation == initial[i].lobby_generation && peer.lobby_generation);
                }
            }
            std::puts("guest2 cleared; original host, guest1 and guest3 remain started");
            CHECK(exchange(3) && exchange(4));
            session.stop();
        }
        return now() < deadline_ms && marker("HM2_PASS");
    }
};
} // namespace

int main(int argc, char** argv) {
    if (argc != 7 || std::strcmp(argv[1], "--role") || std::strcmp(argv[3], "--port") ||
        std::strcmp(argv[5], "--run-id")) return 2;
    unsigned slot = 0;
    while (slot < MAX_PLAYERS && std::strcmp(names[slot], argv[2])) ++slot;
    uint16_t port = 0;
    const auto* end = argv[4] + std::strlen(argv[4]);
    const auto result = std::from_chars(argv[4], end, port);
    const std::string id = argv[6];
    if (slot == MAX_PLAYERS || result.ec != std::errc{} || result.ptr != end || port < 1024 ||
        port > 65527 || id.empty() || id.size() > 64 ||
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos)
        return 2;
    if (!UdpSocket::init_network_subsystem()) return 3;
    bool ok = false;
    {
        Worker worker{slot, port, id};
        ok = worker.exercise();
    }
    UdpSocket::shutdown_network_subsystem();
    return ok ? 0 : 1;
}
