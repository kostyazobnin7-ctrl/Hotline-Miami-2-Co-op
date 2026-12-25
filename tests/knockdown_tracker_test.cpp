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
    //    new id 45.6 px away (live s208 geometry; case (d) of the fix spec).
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
        t.observe(cur, {E(50, 80, 101.0f + KnockdownTracker::kMarkerLinkRadius, 100.0f)}, 1000);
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
        cur.push_back(E(3, 170, 100.0f + KnockdownTracker::kReviveLinkRadius - 0.5f, 100.0f));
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

    // 12. (a) Fresh instance within the minimum revive delay is not a revive.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 300.0f, 300.0f)};
        t.observe(cur, {}, 0);
        cur.erase(cur.begin());
        const std::vector<KnockdownEnemy> marker = {E(80, 80, 100.0f, 100.0f)};
        t.observe(cur, marker, 1000);
        check(t.dropped_count() == 1, "a: drop recorded");
        cur.push_back(E(3, 170, 130.0f, 100.0f)); // 30 px away, +260 ms
        check(t.observe(cur, marker, 1260).empty(), "a: fresh at +260 ms is not a revive");
        check(t.dropped_count() == 1, "a: recent drop is kept");
    }

    // 13. (b) A real revive after the minimum delay inside 50 px is reported.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 300.0f, 300.0f)};
        t.observe(cur, {}, 0);
        cur.erase(cur.begin());
        const std::vector<KnockdownEnemy> marker = {E(80, 80, 100.0f, 100.0f)};
        t.observe(cur, marker, 1000);
        cur.push_back(E(3, 183, 135.0f, 100.0f)); // 35 px away, +4000 ms
        const auto rv = t.observe(cur, marker, 5000);
        check(rv.size() == 1, "b: revive at +4000 ms 35 px is reported");
        if (!rv.empty()) check(rv[0].elapsed_ms == 4000, "b: elapsed is 4000 ms");
    }

    // 14. (c) A fresh instance 60 px away is outside the revive link radius.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 300.0f, 300.0f)};
        t.observe(cur, {}, 0);
        cur.erase(cur.begin());
        const std::vector<KnockdownEnemy> marker = {E(80, 80, 100.0f, 100.0f)};
        t.observe(cur, marker, 1000);
        cur.push_back(E(3, 170, 160.0f, 100.0f)); // 60 px away, +4000 ms
        check(t.observe(cur, marker, 5000).empty(), "c: fresh 60 px away is not a revive");
    }

    // 15. (e) Two drops within 100 px: the fresh enemy is 260 ms from the
    //     closer one and 4000 ms from the older one; only the older matches.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 200.0f, 200.0f), E(2, 170, 230.0f, 200.0f),
                                           E(3, 170, 500.0f, 500.0f)};
        t.observe(cur, {}, 0);
        const std::vector<KnockdownEnemy> markers = {E(81, 80, 200.0f, 200.0f), E(82, 80, 230.0f, 200.0f)};
        cur.erase(cur.begin());
        t.observe(cur, markers, 1000); // drop #1 (200,200) at 1000 ms
        cur.erase(cur.begin());
        t.observe(cur, markers, 4740); // drop #2 at 4740 ms
        check(t.dropped_count() == 2, "e: two drops remembered");
        cur.push_back(E(4, 170, 230.0f, 200.0f)); // 0 px from #2, 30 px from #1
        const auto rv = t.observe(cur, markers, 5000); // 4000 ms from #1, 260 ms from #2
        check(rv.size() == 1, "e: only the older drop matches");
        if (!rv.empty()) {
            check(rv[0].dropped_x == 200.0f && rv[0].dropped_y == 200.0f, "e: matched drop #1");
            check(rv[0].elapsed_ms == 4000, "e: elapsed is 4000 ms");
        }
        check(t.dropped_count() == 1, "e: recent drop stays remembered");
    }

    // 16. (f) Live s326: 170 dropped at (190.2,179.6), sleeping 230 vanished
    //     at (196,160), fresh 170 appeared there at +1697 ms -> wake-up.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(100781, 170, 190.2f, 179.6f), E(101176, 230, 196.0f, 160.0f)};
        t.observe(cur, {}, 0);
        cur.clear();
        const std::vector<KnockdownEnemy> marker = {E(50, 80, 190.2f, 179.6f)};
        t.observe(cur, marker, 1000);
        check(t.dropped_count() == 1, "f: dropped 170 remembered, sleeper not dropped");
        cur.push_back(E(200935, 170, 196.0f, 160.0f));
        check(t.observe(cur, marker, 2697).empty(), "f: s326 sleeper wake-up at +1697 ms is not a revive");
        check(t.dropped_count() == 1, "f: dropped 170 stays for a real revive");
    }

    // 17. (g) Live s329: dropped 170 at (172,175.7), sleeping 230 vanished at
    //     (196,160), fresh 170 appeared there at +260 ms -> wake-up.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(100781, 170, 172.0f, 175.7f), E(101176, 230, 196.0f, 160.0f)};
        t.observe(cur, {}, 0);
        cur.clear();
        const std::vector<KnockdownEnemy> marker = {E(50, 80, 172.0f, 175.7f)};
        t.observe(cur, marker, 1000);
        cur.push_back(E(200845, 170, 196.0f, 160.0f));
        check(t.observe(cur, marker, 1260).empty(), "g: s329 sleeper wake-up at +260 ms is not a revive");
    }

    // 18. (h) Two eligible drops: the fresh enemy matches the nearest one.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 170, 130.0f, 100.0f),
                                           E(3, 170, 500.0f, 500.0f)};
        t.observe(cur, {}, 0);
        cur = {E(3, 170, 500.0f, 500.0f)};
        const std::vector<KnockdownEnemy> markers = {E(81, 80, 100.0f, 100.0f), E(82, 80, 130.0f, 100.0f)};
        t.observe(cur, markers, 1000);
        check(t.dropped_count() == 2, "h: two drops remembered");
        cur.push_back(E(4, 183, 128.0f, 100.0f)); // 2 px from second, 28 px from first
        const auto rv = t.observe(cur, markers, 5000);
        check(rv.size() == 1, "h: one revive reported");
        if (!rv.empty()) {
            check(rv[0].dropped_x == 130.0f && rv[0].dropped_y == 100.0f, "h: matched the nearest drop");
        }
        check(t.dropped_count() == 1, "h: other drop stays remembered");
    }

    // 19. (i1) Fresh enemy within 8 px of a vanished sleeper's spot is never a
    //     revive, even with a live drop 48 px away at +260 and +1697 ms.
    {
        for (uint32_t elapsed : {260u, 1697u}) {
            KnockdownTracker t;
            std::vector<KnockdownEnemy> cur = {E(1, 170, 100.0f, 100.0f), E(2, 230, 140.0f, 100.0f)};
            t.observe(cur, {}, 0);
            cur.clear();
            const std::vector<KnockdownEnemy> marker = {E(80, 80, 100.0f, 100.0f)};
            t.observe(cur, marker, 1000);
            check(t.dropped_count() == 1, "i1: dropped 170 remembered, sleeping 230 not dropped");
            cur.push_back(E(3, 170, 148.0f, 100.0f)); // 8 px from sleeper spot, 48 px from drop
            check(t.observe(cur, marker, 1000 + elapsed).empty(),
                  "i1: fresh at <=8 px from vanished sleeper is not a revive");
            check(t.dropped_count() == 1, "i1: drop survives the sleeper wake-up");
        }
    }

    // 20. (i2) Fresh enemy 9 px from the sleeper's spot and 30 px from the
    //     drop at +4000 ms is a normal revive.
    {
        KnockdownTracker t;
        std::vector<KnockdownEnemy> cur = {E(1, 170, 140.0f, 100.0f), E(2, 230, 161.0f, 100.0f)};
        t.observe(cur, {}, 0);
        cur.clear();
        const std::vector<KnockdownEnemy> marker = {E(80, 80, 140.0f, 100.0f)};
        t.observe(cur, marker, 1000);
        check(t.dropped_count() == 1, "i2: drop recorded");
        cur.push_back(E(3, 170, 170.0f, 100.0f)); // 9 px from sleeper spot, 30 px from drop
        const auto rv = t.observe(cur, marker, 5000);
        check(rv.size() == 1, "i2: fresh 9 px from sleeper spot is a normal revive");
        if (!rv.empty()) {
            check(rv[0].dropped_x == 140.0f && rv[0].dropped_y == 100.0f, "i2: matched the drop");
            check(rv[0].elapsed_ms == 4000, "i2: elapsed is 4000 ms");
        }
    }

    if (g_failures) {
        std::fprintf(stderr, "knockdown_tracker_test: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("knockdown_tracker_test: OK\n");
    return 0;
}
