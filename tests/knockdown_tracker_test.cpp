// Standalone checks for the host-side knockdown consistency rule
// (include/game/knockdown_tracker.hpp). No Windows or game-process dependency.

#include "game/knockdown_tracker.hpp"
#include <cstdio>
#include <vector>

using namespace hm2coop::game;

namespace {

int g_failures = 0;

void check(bool cond, const char* what) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

KnockdownEnemy E(int32_t id, int32_t obj, float x, float y) {
    KnockdownEnemy e{};
    e.instance_id = id;
    e.object_index = obj;
    e.x = x;
    e.y = y;
    return e;
}

} // namespace

int main() {
    // 1. Baseline + vanish without marker is a kill, never a knockdown.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(100781, 170, 157.0f, 235.0f),
                                           E(100783, 170, 488.0f, 432.0f),
                                           E(100784, 170, 334.0f, 366.0f)};
        check(t.observe(cur, {}, 1000).empty(), "first observe has nothing to suppress");
        check(t.tracked_count() == 3, "first observe tracks all three enemies");

        cur.erase(cur.begin() + 2); // 100784 vanished with no obj=80 nearby
        check(t.observe(cur, {}, 1100).empty(), "kill without marker is not reported");
        check(t.dropped_count() == 0, "kill without marker is not remembered");
    }

    // 2. Knockdown: marker near the last position, revival as obj=183 with a
    //    new id 46 px away (live s208 geometry).
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(100781, 170, 157.0f, 235.0f),
                                           E(100784, 170, 467.6f, 459.5f)};
        check(t.observe(cur, {}, 1000).empty(), "baseline");

        cur.erase(cur.begin() + 1);
        const std::vector<KnockdownEnemy> marker = {E(200586, 80, 513.6f, 464.1f)};
        check(t.observe(cur, marker, 2000).empty(), "knockdown itself does not suppress anything");
        check(t.dropped_count() == 1, "knockdown with marker is remembered");

        cur.push_back(E(200763, 183, 513.0f, 464.0f)); // revived enemy
        auto rv = t.observe(cur, marker, 9200);
        check(rv.size() == 1, "revived enemy is reported once");
        if (!rv.empty()) {
            check(rv[0].instance_id == 200763, "revive keeps the fresh instance id");
            check(rv[0].object_index == 183, "revive carries the fresh object index");
            check(rv[0].dropped_x == 467.6f && rv[0].dropped_y == 459.5f, "revive remembers the drop position");
            check(rv[0].elapsed_ms == 7200, "revive reports elapsed milliseconds");
        }
        check(t.dropped_count() == 0, "matched drop is consumed");

        // 3. Unconfirmed decisions repeat until the host reports success.
        auto again = t.observe(cur, marker, 9300);
        check(again.size() == 1 && again[0].instance_id == 200763, "unconfirmed revive repeats");
        t.confirm_suppressed(200763);
        check(t.observe(cur, marker, 9400).empty(), "confirmed revive is not reported again");
    }

    // 4. A fresh instance far from the drop is a legitimate spawn.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 300.0f, 300.0f)};
        t.observe(cur, {}, 0);
        cur.erase(cur.begin());
        t.observe(cur, {E(50, 80, 100.0f, 100.0f)}, 1000);
        check(t.dropped_count() == 1, "drop recorded");
        cur.push_back(E(3, 170, 220.0f, 100.0f)); // 120 px away, > kLinkRadius
        check(t.observe(cur, {E(50, 80, 100.0f, 100.0f)}, 2000).empty(), "fresh instance outside radius is kept");
    }

    // 5. Revive window expiry.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 400.0f, 400.0f)};
        t.observe(cur, {}, 0);
        cur.erase(cur.begin());
        t.observe(cur, {E(50, 80, 100.0f, 100.0f)}, 1000);
        cur.push_back(E(3, 170, 105.0f, 100.0f));
        check(t.observe(cur, {E(50, 80, 100.0f, 100.0f)}, 1000 + KnockdownTracker::kReviveWindowMs + 1).empty(),
              "revive after the window is not suppressed");
    }

    // 6. forget(): client Kill applied on the host must not become a knockdown memory.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(10, 170, 100.0f, 100.0f), E(11, 170, 300.0f, 300.0f)};
        t.observe(cur, {}, 0);
        t.forget(10);
        cur.erase(cur.begin());
        const std::vector<KnockdownEnemy> marker = {E(50, 80, 100.0f, 100.0f)};
        t.observe(cur, marker, 100);
        check(t.dropped_count() == 0, "forgotten enemy is not remembered as knockdown");
        cur.push_back(E(12, 170, 102.0f, 100.0f));
        check(t.observe(cur, marker, 500).empty(), "fresh enemy near forgotten kill is not suppressed");
    }

    // 7. Marker too far means the vanished enemy was killed, not knocked out.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 400.0f, 400.0f)};
        t.observe(cur, {}, 0);
        cur.erase(cur.begin());
        t.observe(cur, {E(50, 80, 101.0f + KnockdownTracker::kLinkRadius, 100.0f)}, 1000);
        check(t.dropped_count() == 0, "marker outside radius does not mark a knockdown");
    }

    // 8. Radius boundary on the revive match itself.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 400.0f, 400.0f)};
        t.observe(cur, {}, 0);
        cur.erase(cur.begin());
        const std::vector<KnockdownEnemy> marker = {E(50, 80, 100.0f, 100.0f)};
        t.observe(cur, marker, 1000);
        cur.push_back(E(3, 170, 100.0f + KnockdownTracker::kLinkRadius - 0.5f, 100.0f));
        check(t.observe(cur, marker, 2000).size() == 1, "revive inside radius is suppressed");
    }

    // 9. Pending decision is dropped when the instance disappears by itself.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 400.0f, 400.0f)};
        t.observe(cur, {}, 0);
        cur.erase(cur.begin());
        const std::vector<KnockdownEnemy> marker = {E(50, 80, 100.0f, 100.0f)};
        t.observe(cur, marker, 1000);
        cur.push_back(E(3, 170, 105.0f, 100.0f));
        check(t.observe(cur, marker, 2000).size() == 1, "revive reported");
        cur.pop_back();
        check(t.observe(cur, marker, 2100).empty(), "pending revive disappears with the instance");
    }

    // 10. Two knocked-out enemies revive in the same tick; both are reported.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 300.0f, 300.0f),
                                          E(3, 170, 450.0f, 200.0f)};
        t.observe(cur, {}, 0);
        cur = {E(3, 170, 450.0f, 200.0f)};
        const std::vector<KnockdownEnemy> markers = {E(50, 80, 100.0f, 100.0f), E(51, 80, 300.0f, 300.0f)};
        t.observe(cur, markers, 1000);
        check(t.dropped_count() == 2, "two knocked-out enemies remembered");
        cur.push_back(E(4, 170, 110.0f, 100.0f));
        cur.push_back(E(5, 183, 295.0f, 305.0f));
        const auto rv = t.observe(cur, markers, 8000);
        check(rv.size() == 2, "both revives reported");
    }

    // 11. reset() clears everything (room change).
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 400.0f, 400.0f)};
        t.observe(cur, {}, 0);
        cur.erase(cur.begin());
        const std::vector<KnockdownEnemy> marker = {E(50, 80, 100.0f, 100.0f)};
        t.observe(cur, marker, 1000);
        check(t.dropped_count() == 1, "drop recorded before reset");
        t.reset();
        check(t.dropped_count() == 0 && t.tracked_count() == 0, "reset clears state");
        cur.push_back(E(3, 170, 105.0f, 100.0f));
        check(t.observe(cur, marker, 2000).empty(), "no revive after reset");
    }

    if (g_failures) {
        std::fprintf(stderr, "knockdown_tracker_test: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("knockdown_tracker_test: OK\n");
    return 0;
}
