#include "synchronization/interpolator.hpp"

#include <algorithm>
#include <cmath>

namespace hm2coop::sync {

void RemoteInterpolator::push_snapshot(uint8_t player_id, uint32_t recv_ms, const net::PlayerStatePayload& st) {
    if (player_id >= MAX_PLAYERS) return;
    auto& q = history_[player_id];
    if (!q.empty()) {
        const auto& last = q.back().st;
        // Reset buffer on room change or huge teleport
        if (last.room_id != st.room_id ||
            std::fabs(last.x - st.x) > 300.0f || std::fabs(last.y - st.y) > 300.0f) {
            q.clear();
        }
    }
    q.push_back(Sample{recv_ms, st});
    while (q.size() > 16) {
        q.pop_front();
    }
}

void RemoteInterpolator::clear_player(uint8_t player_id) {
    if (player_id < MAX_PLAYERS) {
        history_[player_id].clear();
    }
}

InterpolatedPlayer RemoteInterpolator::sample(uint8_t player_id, uint32_t now_ms, uint32_t render_delay_ms) const {
    InterpolatedPlayer out{};
    if (player_id >= MAX_PLAYERS) return out;
    const auto& q = history_[player_id];
    if (q.empty()) return out;

    out.active = true;
    out.player_id = player_id;
    out.buffer_depth = static_cast<uint32_t>(q.size());

    uint32_t target_ms = (now_ms > render_delay_ms) ? (now_ms - render_delay_ms) : 0;

    if (target_ms <= q.front().recv_ms || q.size() == 1) {
        const auto& s = q.front().st;
        out.room_id = s.room_id;
        out.x = s.x;
        out.y = s.y;
        out.angle = s.angle;
        out.sprite_id = s.sprite_id;
        out.frame = s.frame;
        return out;
    }

    if (target_ms >= q.back().recv_ms) {
        const auto& s = q.back().st;
        out.room_id = s.room_id;
        out.x = s.x;
        out.y = s.y;
        out.angle = s.angle;
        out.sprite_id = s.sprite_id;
        out.frame = s.frame;
        return out;
    }

    for (size_t i = 0; i + 1 < q.size(); ++i) {
        const auto& a = q[i];
        const auto& b = q[i + 1];
        if (target_ms >= a.recv_ms && target_ms <= b.recv_ms) {
            uint32_t span = b.recv_ms - a.recv_ms;
            float t = (span > 0) ? static_cast<float>(target_ms - a.recv_ms) / static_cast<float>(span) : 1.0f;
            t = std::clamp(t, 0.0f, 1.0f);
            out.room_id = b.st.room_id;
            out.x = a.st.x + (b.st.x - a.st.x) * t;
            out.y = a.st.y + (b.st.y - a.st.y) * t;
            out.angle = b.st.angle;
            out.sprite_id = b.st.sprite_id;
            out.frame = b.st.frame;
            return out;
        }
    }

    const auto& s = q.back().st;
    out.room_id = s.room_id;
    out.x = s.x;
    out.y = s.y;
    out.angle = s.angle;
    out.sprite_id = s.sprite_id;
    out.frame = s.frame;
    return out;
}

} // namespace hm2coop::sync
