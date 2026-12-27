// C++17 / Windows x86 - unit test for the QA hunt warp trigger geometry.
#include "core/hunt_math.hpp"

#include <cstdio>

using namespace hm2coop::core;

// Compile-time checks: melee (range 18, standoff 10) trigger 11.5;
// crawler 186 (range 18, standoff 4) trigger 5.5; far targets keep range*0.85.
static_assert(hunt_warp_trigger(18.0f, 10.0f) == 11.5f, "melee trigger");
static_assert(hunt_warp_trigger(18.0f, 4.0f) == 5.5f, "crawler trigger");
static_assert(hunt_warp_trigger(40.0f, 10.0f) == 11.5f, "trigger is clamped to standoff + 1.5");
static_assert(hunt_warp_trigger(18.0f, 14.0f) > 15.2f && hunt_warp_trigger(18.0f, 14.0f) < 15.4f,
              "large standoff keeps the range*0.85 clamp");
static_assert(hunt_warp_trigger(10.0f, 10.0f) > 8.4f && hunt_warp_trigger(10.0f, 10.0f) < 8.6f,
              "small range keeps the range*0.85 clamp");
static_assert(hunt_needs_warp(12.3f, 18.0f, 10.0f), "s338: 12.3 px must warp to standoff 10");
static_assert(hunt_needs_warp(13.4f, 18.0f, 10.0f), "guard dist 13.4 must warp");
static_assert(!hunt_needs_warp(10.0f, 18.0f, 10.0f), "10.0 px swings in place");
static_assert(!hunt_needs_warp(11.5f, 18.0f, 10.0f), "trigger boundary is not a warp");
static_assert(hunt_needs_warp(6.0f, 18.0f, 4.0f), "crawler 186 beyond 5.5 warps to 4");
static_assert(!hunt_needs_warp(4.0f, 18.0f, 4.0f), "crawler 186 at standoff swings");
// s343: after a warp the cursor snap window must block a second warp even when
// the moving target drifted back beyond the trigger (186 at 7.0 px > 5.5).
static_assert(!hunt_may_rewarp(4), "snap window just set: no re-warp");
static_assert(!hunt_may_rewarp(2), "snap window mid: no re-warp");
static_assert(!hunt_may_rewarp(1), "last snap frame: no re-warp");
static_assert(hunt_may_rewarp(0), "snap window over: warp allowed");
static_assert(hunt_may_rewarp(-1), "defensive: negative means not snapped");

int main() {
    bool ok = true;
    auto check = [&](bool good, const char* name) {
        if (!good) {
            std::fprintf(stderr, "hunt warp failed: %s\n", name);
            ok = false;
        }
    };
    check(hunt_needs_warp(12.3f, 18.0f, 10.0f), "s338 12.3 px -> warp");
    check(hunt_needs_warp(15.2f, 18.0f, 4.0f), "crawler at 15 px warps (trigger 5.5)");
    check(hunt_needs_warp(11.6f, 18.0f, 10.0f), "melee 11.6 warps");
    check(!hunt_needs_warp(9.4f, 18.0f, 10.0f), "melee 9.4 swings in place");
    check(hunt_warp_trigger(18.0f, 10.0f) == 11.5f && hunt_warp_trigger(18.0f, 4.0f) == 5.5f,
          "triggers for melee and crawler");
    // s343 guard-hunt on 186: warp -> settle=1 -> crawler moved to 7.0 px >
    // trigger 5.5; with snapped=2 left the warp is blocked and the swing fires.
    check(!hunt_may_rewarp(2) && hunt_needs_warp(7.0f, 18.0f, 4.0f), "s343 186 dist 7.0 no re-warp while snapped");
    check(hunt_may_rewarp(0) && hunt_needs_warp(7.0f, 18.0f, 4.0f), "after snap window 7.0 would warp again");
    if (!ok) return 1;
    std::puts("hunt warp: PASS (melee 18/10 -> 11.5, crawler 18/4 -> 5.5, clamp range*0.85 for small range / large standoff, no re-warp while snapped)");
    return 0;
}
