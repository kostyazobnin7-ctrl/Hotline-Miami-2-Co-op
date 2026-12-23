#pragma once
#include <cmath>
#include <cstdint>

namespace hm2coop::game {
// Only the first encounter in room 2 of the supported executable.
struct TutorialEncounter {
    bool standing = false;
    bool down = false;
    bool body = false;
    bool effect = false;
    float x = 0, y = 0;
    void observe(int obj, int parent, double px, double py) {
        if (!(px >= 176 && px <= 242 && py >= 370 && py <= 448)) return;
        if (obj == 41 && parent == 1337) standing = true;
        if (obj == 78 && parent == 80) {
            down = true;
            x = float(px);
            y = float(py);
        }
        if (obj == 51 && parent == -100) body = true;
        if (obj == 52 && parent == -100) effect = true;
    }
    bool finished() const { return body && effect && !standing && !down; }
    bool in_reach(float px, float py) const {
        return down && !standing && !body && std::hypot(px - x, py - y) <= 27.f;
    }
};

enum class AssistKey { None, Press, Release };
struct TutorialAssist {
    bool held = false;
    int delay = 0;
    int attempts = 0;
    AssistKey step(bool active, bool partner_finished, bool nearby) {
        if (!active || !partner_finished || !nearby) {
            const bool release = held;
            *this = {};
            return release ? AssistKey::Release : AssistKey::None;
        }
        if (delay > 0) { --delay; return AssistKey::None; }
        if (held) { held = false; delay = 14; return AssistKey::Release; }
        if (attempts >= 3) return AssistKey::None;
        held = true;
        ++attempts;
        delay = 4;
        return AssistKey::Press;
    }
};
}
