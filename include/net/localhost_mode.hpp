#pragma once
#include <charconv>
#include <cstdint>
#include <string_view>

namespace hm2coop::net {

inline constexpr char localhost_ip[] = "127.0.0.1";

// Scan independently of the role/port options so their order cannot loosen the restriction.
inline bool localhost_only_requested(int argc, const wchar_t* const* argv) {
    if (!argv) return false;
    for (int i = 1; i < argc; ++i)
        if (argv[i] && std::wstring_view(argv[i]) == L"-coop_localhost") return true;
    return false;
}

inline bool localhost_target_allowed(std::string_view host, bool localhost_only) {
    return !localhost_only || host == localhost_ip;
}

inline bool localhost_port_allowed(uint16_t port, bool localhost_only) {
    return !localhost_only || (port >= 1024 && port <= 65527); // Client tries P+1 through P+8.
}

inline bool parse_localhost_port(std::string_view text, uint16_t& port) {
    if (text.empty()) return false;
    uint16_t parsed = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, parsed);
    if (result.ec != std::errc{} || result.ptr != end || !localhost_port_allowed(parsed, true))
        return false;
    port = parsed;
    return true;
}

} // namespace hm2coop::net
