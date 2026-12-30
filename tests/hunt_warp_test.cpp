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
// s344/s346/s348: melee swings whiff closer than ~9.5 px on moving targets;
// hits are confirmed at 9.4-13.0. The hunt must back off (not click) instead.
static_assert(hunt_swing_too_close(7.8f, 170), "s348: 7.8 px whiff");
static_assert(hunt_swing_too_close(6.0f, 170), "s344 client: 6.0 px whiff");
static_assert(hunt_swing_too_close(8.5f, 183), "s346: 8.5 px whiff");
static_assert(!hunt_swing_too_close(9.5f, 170), "9.5 px is in the swing window");
static_assert(hunt_swing_ok(9.4f, 18.0f, 184), "h947 hit at 9.4");
static_assert(hunt_swing_ok(13.0f, 18.0f, 170), "h784 hit at 13.0");
static_assert(!hunt_swing_ok(7.8f, 18.0f, 170), "7.8 must not click");
static_assert(!hunt_swing_ok(19.0f, 18.0f, 170), "outside range must not click");
static_assert(!hunt_needs_warp(7.8f, 18.0f, 10.0f) && hunt_swing_too_close(7.8f, 170),
              "s348: too close without warp trigger -> forced backoff");
static_assert(hunt_backoff_dist(170) == 14.0f && hunt_backoff_dist(184) == 14.0f && hunt_backoff_dist(183) == 14.0f,
              "melee backoff 14");
static_assert(hunt_backoff_dist(186) == 10.0f, "crawler backoff 10");
static_assert(hunt_swing_too_close(5.6f, 186), "s346: 186 whiff at 5.6");
static_assert(!hunt_swing_too_close(6.5f, 186), "6.5 px is the 186 swing floor");
static_assert(hunt_swing_ok(8.5f, 18.0f, 186), "s346: 186 hit at 8.5");
static_assert(!hunt_swing_ok(4.0f, 18.0f, 186), "186 at standoff 4 is too close: back off to 10");
// guard standoff 13 -> trigger 14.5 (warp when farther), 2 frames chase ~ 8.6-10.8.
static_assert(hunt_warp_trigger(18.0f, 13.0f) == 14.5f, "guard standoff 13 trigger");
// s348 swing gate: warp_cursor lives one frame and the engine recomputes the
// world cursor from the screen cursor + camera; click only when the snapshot
// cursor is really on the target (tol 6). Otherwise re-arm up to 2 frames.
static_assert(hunt_cursor_on_target(true, 201.5f, 205.0f, 201.0f, 205.5f, kHuntCursorTol), "cursor in tol");
static_assert(!hunt_cursor_on_target(true, 312.5f, 213.9f, 318.6f, 236.6f, kHuntCursorTol),
              "s348: cursor 22.7 px off -> no swing");
static_assert(!hunt_cursor_on_target(true, 95.5f, 303.3f, 187.0f, 262.0f, kHuntCursorTol),
              "s346 101062: cursor 112 px off -> no swing");
static_assert(!hunt_cursor_on_target(false, 0.0f, 0.0f, 0.0f, 0.0f, kHuntCursorTol), "no cursor -> no swing");
static_assert(hunt_swing_gate_warp(false, 0, kHuntCursorWaitMax), "gate: first arm");
static_assert(hunt_swing_gate_warp(false, 1, kHuntCursorWaitMax), "gate: second arm");
static_assert(!hunt_swing_gate_warp(false, 2, kHuntCursorWaitMax), "gate: limit -> servo aim");
static_assert(!hunt_swing_gate_warp(true, 0, kHuntCursorWaitMax), "cursor ok -> click");
// s351: guard hunts must not burn 45 frames of pre-aim while a 170 closes in.
static_assert(hunt_aim_cap(true) == 2, "guard pre-aim cap 2");
static_assert(hunt_aim_cap(false) == 45, "regular hunt pre-aim cap 45");
static_assert(kHuntAimCapGuard + kHuntAimCapNormal == 47, "pre-aim caps");
// gate-v4 moving guard targets: displacement > 2.5 px from the hunt start
// enables the lead flow; static targets (186 100945, 231 101178, 170 100783
// standing) stay on the blind flow.
static_assert(hunt_target_moving(2.6f), "2.6 px displacement -> moving guard flow");
static_assert(!hunt_target_moving(2.4f), "2.4 px displacement -> blind flow");
static_assert(!hunt_target_moving(0.0f), "static 186 100945 stays blind");
// Lead: standoff = D - 2*v_r (D=11 melee, 7 crawler), v_r + = away from player,
// cap 20 melee / 10 crawler.
// s349c Host 183 201225 fled 2.5 px/f: 13 -> 6 (swing lands ~11, not 17.6).
static_assert(hunt_lead_standoff(183, 2.5f) > 5.9f && hunt_lead_standoff(183, 2.5f) < 6.1f,
              "fleeing 183 lead standoff ~6");
// s349d Host 200653 v=-3: 11 + 6 = 17; v=-6 clamps to 20.
static_assert(hunt_lead_standoff(170, -3.0f) == 17.0f, "s349d 200653 v=-3 -> lead 17");
static_assert(hunt_lead_standoff(170, -6.0f) == 20.0f, "v=-6 -> lead 20");
static_assert(hunt_lead_standoff(170, -20.0f) == 20.0f, "radial speed clamps to +-6 -> lead 20");
// Approach lead cap: click frame dist = standoff + v must stay <= moving max,
// else need_warp re-fires every frame (s349d 100784 v=-4.49, 184 v=-3).
static_assert(hunt_lead_standoff(170, -4.5f) + (-4.5f) <= 14.5f, "170 v=-4.5 clicks at <= 14.5");
static_assert(hunt_lead_standoff(170, -4.5f) + (-4.5f) > 14.0f, "170 v=-4.5 lead stays near the cap");
static_assert(hunt_lead_standoff(184, -3.0f) + (-3.0f) <= 13.5f, "184 v=-3 clicks at <= 13.5");
static_assert(hunt_lead_standoff(184, -3.0f) + (-3.0f) > 13.0f, "184 v=-3 lead stays near the cap");
static_assert(hunt_lead_standoff(184, -6.0f) + (-6.0f) <= 13.5f, "184 v=-6 clicks at <= 13.5");
static_assert(hunt_lead_standoff(170, -3.0f) + (-3.0f) <= 14.5f, "170 v=-3 unchanged lead 17 -> 14");
static_assert(hunt_lead_standoff(186, -3.0f) == 10.0f, "crawler approach cap untouched");
// s351e f783 184 100947 moved 1.2-2.4 px/f away: 11 - 2*2.4 = 6.2.
static_assert(hunt_lead_standoff(184, 2.4f) > 6.1f && hunt_lead_standoff(184, 2.4f) < 6.3f,
              "184 lead standoff ~6.2");
// Crawler: D 7, clamp 2..10. Fleeing 1.5 -> 4; approaching 1.5 -> 10.
static_assert(hunt_lead_standoff(186, 1.5f) > 3.9f && hunt_lead_standoff(186, 1.5f) < 4.1f,
              "186 fleeing lead standoff ~4");
static_assert(hunt_lead_standoff(186, -1.5f) == 10.0f, "186 approaching lead standoff 10");
static_assert(hunt_lead_standoff(186, -3.0f) == 10.0f, "186 approaching lead clamps to 10");
static_assert(hunt_lead_standoff(186, 20.0f) == 2.0f, "absurd radial speed clamps to min standoff");
// Moving swing limit: 14.5 general, 13.5 for 184 (no confirmed hits > 13.9),
// 8.0 for 186 (hit 7.0, 8.5; 9.5 and 11.6-11.7 whiffed).
static_assert(hunt_moving_max_swing_dist(184) == 13.5f, "184 moving swing cap 13.5");
static_assert(hunt_moving_max_swing_dist(183) == 14.5f && hunt_moving_max_swing_dist(170) == 14.5f,
              "other moving guard caps 14.5");
static_assert(hunt_moving_max_swing_dist(186) == 8.0f, "moving 186 swing cap 8.0");
// Relaxed floor after backoff (static targets only): guard melee 6.0, regular
// 9.0, crawler 5.0.
static_assert(hunt_relaxed_floor(true, 170) == 6.0f, "guard relaxed floor 6.0");
static_assert(hunt_relaxed_floor(true, 186) == 5.0f && hunt_relaxed_floor(false, 186) == 5.0f,
              "crawler relaxed floor 5.0");
static_assert(hunt_relaxed_floor(false, 183) == 9.0f, "regular relaxed floor 9.0");
static_assert(kHuntGateFallbackFrames == 8, "cursor gate fallback after 8 frames");
static_assert(kHuntPostSwingGrace == 2, "post-swing grace 2 frames");
// Gate wait budget: approaching targets (radial_v < -0.5) get 0 wait frames
// (blind click on the first dist_ok frame: s349d Host 200653 lost its 9.5 px
// window to wait=1, client 101058 died on the wait=1 frame; s349c 200868
// closed 2.8 px/f). Fleeing/sideways targets keep the 8-frame budget.
static_assert(hunt_is_approach(-0.6f) && !hunt_is_approach(-0.4f) && !hunt_is_approach(2.5f),
              "approach threshold -0.5 px/frame");
static_assert(hunt_gate_wait_budget(2.5f, 8.0f) == 8, "fleeing keeps the 8-frame budget");
static_assert(hunt_gate_wait_budget(0.0f, 10.0f) == 8, "sideways keeps the 8-frame budget");
static_assert(hunt_gate_wait_budget(-0.4f, 10.0f) == 8, "slow approach keeps the 8-frame budget");
static_assert(hunt_gate_wait_budget(-2.8f, 8.3f) == 0, "s349c 200868: no cursor wait");
static_assert(hunt_gate_wait_budget(-2.0f, 14.0f) == 0, "approach at 14 px: blind click");
static_assert(hunt_gate_wait_budget(-6.0f, 15.0f) == 0, "fast approach: blind click");
// Approach backoff distance: 14+|v| capped at 22 (melee moving only).
static_assert(hunt_backoff_dist_for(170, -3.0f, true) == 17.0f, "v=-3 backoff 17");
static_assert(hunt_backoff_dist_for(170, -6.0f, true) == 20.0f, "v=-6 backoff 20");
static_assert(hunt_backoff_dist_for(170, -9.0f, true) == 22.0f, "v=-9 backoff clamps to 22");
static_assert(hunt_backoff_dist_for(170, 0.0f, true) == 14.0f, "sideways backoff 14");
static_assert(hunt_backoff_dist_for(170, -3.0f, false) == 14.0f, "static backoff 14");
static_assert(hunt_backoff_dist_for(186, -3.0f, true) == 10.0f, "crawler backoff 10");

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
    check(hunt_aim_cap(true) == 2 && hunt_aim_cap(false) == 45, "s351 guard pre-aim cap 2, regular 45");
    if (!ok) return 1;
    std::puts("hunt warp: PASS (melee 18/10 -> 11.5, crawler 18/4 -> 5.5, clamp range*0.85 for small range / large standoff, no re-warp while snapped)");
    return 0;
}
