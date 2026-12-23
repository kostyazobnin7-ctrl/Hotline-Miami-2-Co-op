#pragma once
#include <cstdint>

namespace hm2coop {

inline constexpr const char* MOD_NAME = "HM2 Co-op";
inline constexpr const char* MOD_VERSION = "1.1.0-dev.4";
inline constexpr uint16_t NET_PROTO_VERSION = 4;
inline constexpr uint16_t DEFAULT_PORT = 47800;
inline constexpr uint8_t MAX_PLAYERS = 4;

// Expected SHA-256 prefix / version tag of HotlineMiami2.exe (populated/verified at runtime)
inline constexpr const char* TARGET_EXE_NAME = "HotlineMiami2.exe";

} // namespace hm2coop
