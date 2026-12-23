#pragma once
#ifndef HM2_LOOPBACK_LOSS_FIXTURE
#error This fixture belongs only to the standalone loss worker.
#endif

#include "core/version.hpp"
#include "net/protocol.hpp"
#include "net/udp_socket.hpp"
#include <winsock2.h>
#include <array>
#include <cstring>

namespace hm2coop::fixture {
// One NetSession in each worker process; retain evidence across its reconnects.
struct Evidence {
    unsigned control_drops = 0;
    unsigned dropped = 0, duplicated = 0;
    unsigned dropped_rx = 0, duplicate_rx = 0, follow_rx = 0;
    bool failed = false;

    bool valid() const {
        return !failed && control_drops == 1 && dropped == 1 && duplicated == 1 && dropped_rx == 0 &&
               duplicate_rx == 2 && follow_rx == 1;
    }
};
inline Evidence loss;
} // namespace hm2coop::fixture

namespace hm2coop::net {
// Only the first phase's exact synthetic player samples are eligible. No packet
// editing, arbitrary filters, external proxy or system socket substitution.
class LoopbackLossSocket final : private UdpSocket {
    static constexpr size_t state_size = sizeof(PacketHeader) + sizeof(PlayerStatePayload);
    std::array<unsigned char, state_size> first_copy_{};
    bool host_ = false;
    int host_port_ = 0;

    static bool fail() {
        fixture::loss.failed = true;
        return false;
    }

    bool local_peer(const Endpoint& peer) const {
        const int port = ntohs(peer.port_be);
        return peer.ip_be == htonl(INADDR_LOOPBACK) &&
               (host_ ? port > host_port_ && port <= host_port_ + 8 : port == host_port_);
    }

    static uint32_t sample(const void* bytes, size_t length, bool from_host) {
        if (length != state_size) return 0;
        PacketHeader header{};
        std::memcpy(&header, bytes, sizeof(header));
        if (header.magic != PACKET_MAGIC || header.proto_ver != NET_PROTO_VERSION ||
            header.type != static_cast<uint8_t>(MsgType::PlayerState)) return 0;
        PlayerStatePayload p{};
        std::memcpy(&p, static_cast<const unsigned char*>(bytes) + sizeof(header), sizeof(p));
        if (p.player_id != (from_host ? 0 : 1) || p.flags != 1 || p.sprite_id || p.room_id ||
            p.angle != 90.f || p.frame != 0.f || p.x != float(p.tick) + 0.25f ||
            p.y != -float(p.tick) - 0.5f) return 0;
        return p.tick;
    }

public:
    using UdpSocket::close;
    using UdpSocket::is_open;
    using UdpSocket::local_port;

    bool open(uint16_t port, bool try_range, int attempts, bool loopback_only) {
        host_ = !try_range;
        host_port_ = host_ ? port : int(port) - 1;
        if (!loopback_only || attempts != 8 || host_port_ < 1024 || host_port_ > 65527) return fail();
        return UdpSocket::open(port, try_range, attempts, true);
    }

    bool send_to(const Endpoint& dst, const void* bytes, size_t length) {
        if (!local_peer(dst)) return fail();
        auto& evidence = fixture::loss;
        if (length >= sizeof(PacketHeader) && !evidence.control_drops) {
            PacketHeader header{};
            std::memcpy(&header, bytes, sizeof(header));
            const auto target = host_ ? MsgType::StoryEvent : MsgType::ControlAck;
            if (header.type == static_cast<uint8_t>(target)) {
                ++evidence.control_drops;
                return true;
            }
        }
        const auto tick = sample(bytes, length, host_);
        if (tick == (host_ ? 91u : 92u)) {
            if (evidence.dropped || evidence.duplicated) return fail();
            ++evidence.dropped;
            return true; // accepted by NetSession, intentionally not sent on the wire
        }
        if (tick == (host_ ? 101u : 102u)) {
            if (evidence.dropped != 1 || evidence.duplicated) return fail();
            if (!UdpSocket::send_to(dst, bytes, length) || !UdpSocket::send_to(dst, bytes, length))
                return fail();
            ++evidence.duplicated;
            return true;
        }
        return UdpSocket::send_to(dst, bytes, length);
    }

    int recv_from(Endpoint& src, void* bytes, size_t capacity) {
        const int n = UdpSocket::recv_from(src, bytes, capacity);
        if (n <= 0) return n;
        if (!local_peer(src)) {
            fail();
            return -1;
        }
        auto& evidence = fixture::loss;
        const auto tick = sample(bytes, static_cast<size_t>(n), !host_);
        if (tick == (host_ ? 92u : 91u)) ++evidence.dropped_rx;
        if (tick == (host_ ? 102u : 101u)) {
            if (evidence.duplicate_rx == 0) std::memcpy(first_copy_.data(), bytes, state_size);
            else if (std::memcmp(first_copy_.data(), bytes, state_size) != 0) fail();
            ++evidence.duplicate_rx;
        }
        if (tick == (host_ ? 104u : 103u)) {
            if (evidence.duplicate_rx != 2) fail();
            ++evidence.follow_rx;
        }
        return n; // both copies go through normal NetSession processing
    }
};
} // namespace hm2coop::net

// Force-include this header uniformly for every TU of the isolated loss worker.
// The real UdpSocket declaration above is already complete. Substitute only the
// NetSession member type, never any OS function or the normal hm2_net library.
#define UdpSocket LoopbackLossSocket
#include "net/net_session.hpp"
#undef UdpSocket
