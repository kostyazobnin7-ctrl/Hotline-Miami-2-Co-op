#pragma once
#include <cstdint>
#include <string>

namespace hm2coop::net {

struct Endpoint {
    uint32_t ip_be = 0;   // network byte order
    uint16_t port_be = 0; // network byte order

    bool operator==(const Endpoint& o) const {
        return ip_be == o.ip_be && port_be == o.port_be;
    }
    std::string to_string() const;
    static bool parse(const std::string& ip, uint16_t port, Endpoint& out);
};

class UdpSocket {
public:
    UdpSocket() = default;
    ~UdpSocket();

    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    static bool init_network_subsystem();
    static void shutdown_network_subsystem();

    bool open(uint16_t bind_port, bool try_range = false, int max_tries = 8, bool loopback_only = false);
    void close();
    bool is_open() const { return sock_ != INVALID_HANDLE_VAL; }
    uint16_t local_port() const { return local_port_; }

    bool send_to(const Endpoint& dst, const void* data, size_t len);
    int recv_from(Endpoint& src, void* buf, size_t max_len);

private:
    static constexpr uintptr_t INVALID_HANDLE_VAL = ~static_cast<uintptr_t>(0);
    uintptr_t sock_ = INVALID_HANDLE_VAL;
    uint16_t local_port_ = 0;
    bool loopback_only_ = false;
};

} // namespace hm2coop::net
