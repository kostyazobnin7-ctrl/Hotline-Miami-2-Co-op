#pragma once

// Host-side co-op consistency for knocked-out enemies.
//
// Live room 11 (s168-s209): a punch drops an enemy from the active enemy list
// and leaves an objKnockedOut marker (obj=80) near the body. If nobody
// executes the victim, it gets up ~7 s later as a fresh instance (new
// instance_id, obj=170 or obj=183). Clients treat every enemy missing from a
// fresh host snapshot as removed and deactivate their local copy, so a host
// knockdown that was never executed would leave the revived enemy alive on the
// host only. The host also treats a client punch as a permanent kill
// (CombatEvent Kill -> +0xD4), so keeping host knockdowns permanent gives the
// whole team one consistent rule: a knocked-out enemy never comes back.
//
// KnockdownTracker remembers host enemies that vanished while an objKnockedOut
// marker was present near their last position, and reports any fresh instance
// that appears near such a drop within the revive window. The host deactivates
// that instance before the next EnemySync. Enemies that vanish without a
// marker (kills) are never remembered, so a legitimate reinforcement spawning
// near a corpse is not suppressed.
//
// Remembering a knockdown as a drop must be separated from wake-ups of a
// sleeping enemy (obj=229/230): sleepers never drop from a punch, their vanish
// is a wake-up or death. A fresh enemy appearing on the sleeper's last spot
// within kSleepingLinkRadius is that wake-up, not a revive.
//
// Pure standard C++ (no Windows or game-process dependencies); verified by
// tests/knockdown_tracker_test.cpp.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace hm2coop::game {

struct KnockdownEnemy {
    int32_t instance_id = 0;
    int32_t object_index = -1;
    float x = 0.0f;
    float y = 0.0f;
};

struct KnockdownRevive {
    int32_t instance_id = 0;
    int32_t object_index = -1;
    float x = 0.0f;
    float y = 0.0f;
    float dropped_x = 0.0f;
    float dropped_y = 0.0f;
    uint32_t elapsed_ms = 0;
};

class KnockdownTracker {
public:
    // A knocked-out body can slide with knockback: the marker may sit up to
    // ~50 px from where the enemy was last seen (s208: 46 px).
    static constexpr float kMarkerLinkRadius = 100.0f;
    // A revived enemy appears at the body, which stays close to where the
    // victim was last seen (observed revives: 1.8-34.9 px).
    static constexpr float kReviveLinkRadius = 50.0f;
    // A knocked-out enemy gets up after ~7 s; allow a wide margin before the
    // memory expires.
    static constexpr uint32_t kReviveWindowMs = 15000;
    // Real revives take at least ~2.4 s (observed 2417..4031 ms); a fresh
    // instance within the first second is a spawn, not a get-up.
    static constexpr uint32_t kMinReviveDelayMs = 1000;
    // A fresh enemy appearing this close to a vanished sleeper's last spot is
    // its wake-up (s326: 0 px, s329: 0 px), never a knockdown revive.
    static constexpr float kSleepingLinkRadius = 8.0f;

    void reset() {
        last_.clear();
        dropped_.clear();
        sleeping_gone_.clear();
        pending_.clear();
    }

    // Call when an enemy was removed on purpose (a client Kill report applied
    // on the host) so it is not mistaken for a knockdown.
    void forget(int32_t instance_id) {
        erase_id(last_, instance_id);
        erase_pending(instance_id);
        for (auto it = dropped_.begin(); it != dropped_.end();) {
            if (it->instance_id == instance_id) it = dropped_.erase(it);
            else ++it;
        }
        for (auto it = sleeping_gone_.begin(); it != sleeping_gone_.end();) {
            if (it->instance_id == instance_id) it = sleeping_gone_.erase(it);
            else ++it;
        }
    }

    // Feed the active syncable enemies and the active objKnockedOut markers
    // read from the host world. Returns revived enemies to deactivate on the
    // host; the same decision repeats on later calls until the caller reports
    // success with confirm_suppressed().
    std::vector<KnockdownRevive> observe(const std::vector<KnockdownEnemy>& current,
                                         const std::vector<KnockdownEnemy>& knockout_markers,
                                         uint32_t now_ms) {
        expire(now_ms);

        std::vector<KnockdownRevive> out;
        // 1) Retry decisions that were not confirmed yet while the instance lives.
        for (auto it = pending_.begin(); it != pending_.end();) {
            if (find_id(current, it->instance_id)) {
                out.push_back(*it);
                ++it;
            } else {
                it = pending_.erase(it);
            }
        }

        // 2) Remember enemies that vanished next to a knocked-out marker.
        //    A sleeping enemy (obj 229/230) is never a knockdown: its vanish is
        //    a wake-up or death, so remember the spot separately instead.
        for (const auto& prev : last_) {
            if (find_id(current, prev.instance_id)) continue;
            if (prev.object_index == 229 || prev.object_index == 230) {
                record_sleeping_gone(prev, now_ms);
                continue;
            }
            if (find_dropped(prev.instance_id)) continue;
            if (!near_marker(prev.x, prev.y, knockout_markers)) continue;
            dropped_.push_back({prev.instance_id, prev.object_index, prev.x, prev.y, now_ms});
        }

        // 3) A fresh instance near a remembered drop is the revived victim,
        //    unless it simply woke up on a vanished sleeper's spot.
        for (const auto& cur : current) {
            if (find_id(last_, cur.instance_id)) continue;
            if (consume_sleeping_gone_match(cur)) continue;
            size_t best = dropped_.size();
            float best_d2 = kReviveLinkRadius * kReviveLinkRadius;
            for (size_t i = 0; i < dropped_.size(); ++i) {
                const auto& d = dropped_[i];
                const uint32_t elapsed = now_ms - d.dropped_ms;
                if (elapsed < kMinReviveDelayMs || elapsed > kReviveWindowMs) continue;
                const float dx = cur.x - d.x;
                const float dy = cur.y - d.y;
                const float d2 = dx * dx + dy * dy;
                if (d2 > best_d2) continue;
                if (best == dropped_.size() || d2 < best_d2) {
                    best = i;
                    best_d2 = d2;
                }
            }
            if (best == dropped_.size()) continue;
            const Dropped d = dropped_[best];
            dropped_.erase(dropped_.begin() + static_cast<std::ptrdiff_t>(best));
            KnockdownRevive rv{};
            rv.instance_id = cur.instance_id;
            rv.object_index = cur.object_index;
            rv.x = cur.x;
            rv.y = cur.y;
            rv.dropped_x = d.x;
            rv.dropped_y = d.y;
            rv.elapsed_ms = now_ms - d.dropped_ms;
            if (!has_pending(rv.instance_id)) out.push_back(rv);
        }

        last_ = current;
        for (const auto& rv : out) {
            if (!has_pending(rv.instance_id)) pending_.push_back(rv);
        }
        return out;
    }

    // The host deactivated the revived instance; stop reporting it.
    void confirm_suppressed(int32_t instance_id) { erase_pending(instance_id); }

    size_t dropped_count() const { return dropped_.size(); }
    size_t tracked_count() const { return last_.size(); }

private:
    struct Dropped {
        int32_t instance_id;
        int32_t object_index;
        float x;
        float y;
        uint32_t dropped_ms;
    };

    struct SleepingGone {
        int32_t instance_id;
        float x;
        float y;
        uint32_t gone_ms;
    };

    static bool find_id(const std::vector<KnockdownEnemy>& list, int32_t id) {
        for (const auto& e : list)
            if (e.instance_id == id) return true;
        return false;
    }
    static void erase_id(std::vector<KnockdownEnemy>& list, int32_t id) {
        for (auto it = list.begin(); it != list.end();) {
            if (it->instance_id == id) it = list.erase(it);
            else ++it;
        }
    }
    static bool near_marker(float x, float y, const std::vector<KnockdownEnemy>& markers) {
        for (const auto& m : markers) {
            const float dx = m.x - x;
            const float dy = m.y - y;
            if (dx * dx + dy * dy <= kMarkerLinkRadius * kMarkerLinkRadius) return true;
        }
        return false;
    }
    void record_sleeping_gone(const KnockdownEnemy& prev, uint32_t now_ms) {
        for (const auto& g : sleeping_gone_)
            if (g.instance_id == prev.instance_id) return;
        sleeping_gone_.push_back({prev.instance_id, prev.x, prev.y, now_ms});
    }
    // A fresh enemy at the vanished sleeper's spot is its wake-up. Consume the
    // memory so a genuine revive at that spot much later is not blocked.
    bool consume_sleeping_gone_match(const KnockdownEnemy& cur) {
        for (auto it = sleeping_gone_.begin(); it != sleeping_gone_.end(); ++it) {
            const float dx = cur.x - it->x;
            const float dy = cur.y - it->y;
            if (dx * dx + dy * dy <= kSleepingLinkRadius * kSleepingLinkRadius) {
                sleeping_gone_.erase(it);
                return true;
            }
        }
        return false;
    }
    bool find_dropped(int32_t instance_id) const {
        for (const auto& d : dropped_)
            if (d.instance_id == instance_id) return true;
        return false;
    }
    bool has_pending(int32_t instance_id) const {
        for (const auto& p : pending_)
            if (p.instance_id == instance_id) return true;
        return false;
    }
    void erase_pending(int32_t instance_id) {
        for (auto it = pending_.begin(); it != pending_.end();) {
            if (it->instance_id == instance_id) it = pending_.erase(it);
            else ++it;
        }
    }
    void expire(uint32_t now_ms) {
        for (auto it = dropped_.begin(); it != dropped_.end();) {
            if (now_ms - it->dropped_ms > kReviveWindowMs) it = dropped_.erase(it);
            else ++it;
        }
        for (auto it = sleeping_gone_.begin(); it != sleeping_gone_.end();) {
            if (now_ms - it->gone_ms > kReviveWindowMs) it = sleeping_gone_.erase(it);
            else ++it;
        }
    }

    std::vector<KnockdownEnemy> last_;
    std::vector<Dropped> dropped_;
    std::vector<SleepingGone> sleeping_gone_;
    std::vector<KnockdownRevive> pending_;
};

} // namespace hm2coop::game
