#include "net/udp_socket.hpp"
#include "diag/logger.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>

namespace hm2coop::net {

std::string Endpoint::to_string() const {
    char ip_buf[INET_ADDRSTRLEN]{};
    IN_ADDR addr{};
    addr.S_un.S_addr = ip_be;
    inet_ntop(AF_INET, &addr, ip_buf, sizeof(ip_buf));
    return std::string(ip_buf) + ":" + std::to_string(ntohs(port_be));
}

bool Endpoint::parse(const std::string& ip, uint16_t port, Endpoint& out) {
    IN_ADDR addr{};
    if (inet_pton(AF_INET, ip.c_str(), &addr) != 1) {
        return false;
    }
    out.ip_be = addr.S_un.S_addr;
    out.port_be = htons(port);
    return true;
}

bool UdpSocket::init_network_subsystem() {
    WSADATA wsa{};
    int res = WSAStartup(MAKEWORD(2, 2), &wsa);
    if (res != 0) {
        HM2_LOG_ERR("NET", "WSAStartup failed: " + std::to_string(res));
        return false;
    }
    return true;
}

void UdpSocket::shutdown_network_subsystem() {
    WSACleanup();
}

UdpSocket::~UdpSocket() {
    close();
}

bool UdpSocket::open(uint16_t bind_port, bool try_range, int max_tries, bool loopback_only) {
    close();
    int tries = try_range ? max_tries : 1;
    for (int i = 0; i < tries; ++i) {
        uint16_t p = static_cast<uint16_t>(bind_port + i);
        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) {
            HM2_LOG_ERR("NET", "socket() failed: " + std::to_string(WSAGetLastError()));
            return false;
        }

        u_long non_blocking = 1;
        if (ioctlsocket(s, FIONBIO, &non_blocking) != 0) {
            closesocket(s);
            continue;
        }

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(loopback_only ? INADDR_LOOPBACK : INADDR_ANY);
        addr.sin_port = htons(p);

        if (bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0) {
            if (loopback_only) {
                sockaddr_in bound{};
                int size = sizeof(bound);
                if (getsockname(s, reinterpret_cast<sockaddr*>(&bound), &size) != 0 ||
                    bound.sin_family != AF_INET || bound.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) {
                    closesocket(s);
                    HM2_LOG_ERR("NET", "Could not verify local-only UDP binding");
                    return false;
                }
            }
            loopback_only_ = loopback_only;
            sock_ = static_cast<uintptr_t>(s);
            local_port_ = p;
            HM2_LOG_INFO("NET", "UDP socket bound to port " + std::to_string(p));
            return true;
        }
        closesocket(s);
    }
    HM2_LOG_ERR("NET", "Failed to bind UDP socket starting at port " + std::to_string(bind_port));
    return false;
}

void UdpSocket::close() {
    if (sock_ != INVALID_HANDLE_VAL) {
        closesocket(static_cast<SOCKET>(sock_));
        sock_ = INVALID_HANDLE_VAL;
        local_port_ = 0;
        loopback_only_ = false;
    }
}

bool UdpSocket::send_to(const Endpoint& dst, const void* data, size_t len) {
    if (sock_ == INVALID_HANDLE_VAL || !data || len == 0) return false;
    if (loopback_only_ && dst.ip_be != htonl(INADDR_LOOPBACK)) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = dst.ip_be;
    addr.sin_port = dst.port_be;
    int sent = sendto(static_cast<SOCKET>(sock_),
                      reinterpret_cast<const char*>(data),
                      static_cast<int>(len),
                      0,
                      reinterpret_cast<const sockaddr*>(&addr),
                      sizeof(addr));
    return sent == static_cast<int>(len);
}

int UdpSocket::recv_from(Endpoint& src, void* buf, size_t max_len) {
    if (sock_ == INVALID_HANDLE_VAL || !buf || max_len == 0) return -1;
    sockaddr_in addr{};
    int addr_len = sizeof(addr);
    int recvd = recvfrom(static_cast<SOCKET>(sock_),
                         reinterpret_cast<char*>(buf),
                         static_cast<int>(max_len),
                         0,
                         reinterpret_cast<sockaddr*>(&addr),
                         &addr_len);
    if (recvd < 0) {
        int err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK || err == WSAECONNRESET) {
            return 0; // no packet available / ICMP unreachable ignored on UDP
        }
        return -1;
    }
    if (loopback_only_ && addr.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) return 0;
    src.ip_be = addr.sin_addr.S_un.S_addr;
    src.port_be = addr.sin_port;
    return recvd;
}

} // namespace hm2coop::net
