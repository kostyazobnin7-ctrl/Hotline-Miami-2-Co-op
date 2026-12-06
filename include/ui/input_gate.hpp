#pragma once
#include <array>
#include <cstddef>
namespace hm2coop::ui {
class SessionStartEdge {
    bool active_ = false;
public:
    bool update(bool active) {
        const bool started = active && !active_;
        active_ = active;
        return started;
    }
};
// Tracks only presses actually delivered to the game, including repeats.
class InputGate {
    std::array<bool, 256> held_{};
public:
    bool forward(unsigned key, bool down, bool blocked) {
        if (key >= held_.size()) return false;
        if (down) {
            if (blocked) return false;
            held_[key] = true;
            return true;
        }
        const bool sent = held_[key];
        held_[key] = false;
        return sent;
    }
    bool release(unsigned key) {
        if (key >= held_.size()) return false;
        const bool sent = held_[key]; held_[key] = false; return sent;
    }
};
}
