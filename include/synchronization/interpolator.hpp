#pragma once
#include "core/version.hpp"
#include "net/protocol.hpp"

#include <array>
#include <cstdint>
#include <deque>

namespace hm2coop::sync {

struct InterpolatedPlayer {
    bool     active = false;
    uint8_t  player_id = 0;
    uint32_t room_id = 0;
    float    x = 0.0f;
    float    y = 0.0f;
    float    angle = 0.0f;
    uint16_t sprite_id = 0;
    float    frame = 0.0f;
    uint32_t buffer_depth = 0;
};

class RemoteInterpolator {
public:
    void push_snapshot(uint8_t player_id, uint32_t recv_ms, const net::PlayerStatePayload& st);
    void clear_player(uint8_t player_id);
    InterpolatedPlayer sample(uint8_t player_id, uint32_t now_ms, uint32_t render_delay_ms = 60) const;

private:
    struct Sample {
        uint32_t recv_ms = 0;
        net::PlayerStatePayload st{};
    };
    std::array<std::deque<Sample>, MAX_PLAYERS> history_{};
};

} // namespace hm2coop::sync
