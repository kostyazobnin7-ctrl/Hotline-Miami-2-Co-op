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
static_assert(hunt_target_moving(170, 2.6f), "2.6 px displacement -> moving guard flow");
static_assert(!hunt_target_moving(170, 2.4f), "2.4 px displacement -> blind flow");
static_assert(!hunt_target_moving(186, 0.0f), "static 186 100945 stays blind");
// gate-v4.2.2: 186 flips to the moving gate flow after 1.0 px (s351g2 101061
// displaced 1.56 px and was still classified static -> blind swing at 11.5).
static_assert(hunt_move_dist(186) == 1.0f, "186 moving threshold 1.0 px");
static_assert(hunt_target_moving(186, 1.1f) && hunt_target_moving(186, 1.56f),
              "186 1.1/1.56 px displacement -> moving gate flow");
static_assert(!hunt_target_moving(186, 0.9f), "186 0.9 px displacement -> still static");
// gate-v4.2 per-object cursor-gate click windows (s351g hit/miss table):
// 170/183 min 9.4, 184 min 12.4 (click 11.0 fleeing whiffed, 12.3 MISS,
// 12.4-14.0 hit), 186 min 6.5; approach melee floor 12.6 (200777 12.5 MISS);
// moving max 14.5 / 13.5 / 8.0.
static_assert(hunt_gate_min_dist(170) == 9.4f && hunt_gate_min_dist(183) == 9.4f, "melee gate min 9.4");
static_assert(hunt_gate_min_dist(184) == 12.4f, "184 gate min 12.4");
static_assert(hunt_gate_min_dist(186) == 6.5f, "186 gate min 6.5");
static_assert(!hunt_gate_min_dist_ok(11.0f, 184) && !hunt_gate_min_dist_ok(12.3f, 184) &&
              hunt_gate_min_dist_ok(12.4f, 184),
              "s351g 101056 click 11.0 / 12.3 rejected for 184");
static_assert(kHuntGateApproachMinDist == 12.6f, "approach melee click floor 12.6");
static_assert(hunt_gate_approach_too_close(12.5f, 170) && !hunt_gate_approach_too_close(12.6f, 170) &&
              hunt_gate_approach_too_close(12.5f, 183) && hunt_gate_approach_too_close(12.5f, 184),
              "approach melee click 12.5 too close (s351g 200777 MISS)");
static_assert(!hunt_gate_approach_too_close(6.0f, 186), "crawler exempt from approach floor");
static_assert(hunt_gate_approach_too_close(12.0f, 170) && !hunt_gate_approach_too_close(13.0f, 170),
              "s351g 101058 opclick 13.0 passes, 200777 12.5/12.0 rejected");
static_assert(hunt_moving_max_swing_dist(184) == 13.5f, "184 moving swing cap 13.5");
static_assert(hunt_moving_max_swing_dist(183) == 14.5f && hunt_moving_max_swing_dist(170) == 14.5f,
              "other moving guard caps 14.5");
static_assert(hunt_moving_max_swing_dist(186) == 8.0f, "moving 186 swing cap 8.0");
// Gate on-target tolerance 8 px (s351g 101056 off 5.2 was on target, not a wait).
static_assert(hunt_gate_on_target(5.2f) && hunt_gate_on_target(8.0f) && !hunt_gate_on_target(8.01f),
              "gate on-target tolerance 8.0");
static_assert(kHuntGateOnTol == 8.0f, "gate on-target tol constant");
// Lead formulas. 170/183 flee/sideways: D 11, 2 frames -> click F+2 = 11.
// s349c Host 183 201225 fled 2.5 px/f: 11 - 2*2.5 = 6.
static_assert(hunt_lead_standoff(183, 2.5f) > 5.9f && hunt_lead_standoff(183, 2.5f) < 6.1f,
              "fleeing 183 lead standoff ~6");
static_assert(hunt_lead_standoff(170, 0.0f) == 11.0f, "sideways 170 lead 11");
static_assert(hunt_lead_standoff(170, -0.4f) > 11.7f && hunt_lead_standoff(170, -0.4f) < 11.9f,
              "slow approach 170 lead 11.8");
// 170/183 approach (gate-v4.2): D 11.5 - 2v, cap 14.3 + |v|.
// s351g partial 200777: v estimate -2.0 (actual -2.5) -> standoff 15.5 -> click 13.0.
static_assert(hunt_lead_standoff(170, -2.0f) > 15.4f && hunt_lead_standoff(170, -2.0f) < 15.6f,
              "170 approach v=-2 lead 15.5 -> click 13.0 at v=-2.5");
static_assert(hunt_lead_standoff(170, -2.0f) + (-2.5f) > 12.9f &&
              hunt_lead_standoff(170, -2.0f) + (-2.5f) < 13.1f, "s351g 200777 click 13.0");
// v=-3: 11.5 + 6 = 17.5 -> cap 17.3 -> click 14.3 (hit-frame 11.3).
static_assert(hunt_lead_standoff(170, -3.0f) == 17.3f || (hunt_lead_standoff(170, -3.0f) > 17.29f &&
              hunt_lead_standoff(170, -3.0f) < 17.31f), "170 approach v=-3 cap 17.3");
static_assert(hunt_lead_standoff(170, -3.0f) + (-3.0f) > 14.29f &&
              hunt_lead_standoff(170, -3.0f) + (-3.0f) < 14.31f, "170 approach v=-3 click 14.3");
static_assert(hunt_lead_standoff(170, -4.5f) + (-4.5f) <= 14.5f, "170 v=-4.5 clicks at <= 14.5");
static_assert(hunt_lead_standoff(170, -4.5f) + (-4.5f) > 14.2f, "170 v=-4.5 clicks at ~14.3");
static_assert(hunt_lead_standoff(170, -6.0f) == 20.0f, "170 v=-6 cap 20 -> click 14.0");
static_assert(hunt_lead_standoff(170, -20.0f) == 20.0f, "radial speed clamps to +-6 -> lead 20");
// 184: standoff = min(12.8 - 2v, 14.0 - 3v) non-approach.
// v=+1.5 -> min(9.8, 9.5) = 9.5 -> click 12.5, hit 14.0 (cap).
// v=+0.64 -> min(11.52, 12.08) = 11.52 -> click 12.8, hit 13.44.
// v=0 -> 12.8. Approach cap 13.3 + |v| -> click 13.3.
static_assert(hunt_lead_standoff(184, 1.5f) > 9.49f && hunt_lead_standoff(184, 1.5f) < 9.51f,
              "184 fleeing +1.5 -> standoff 9.5");
static_assert(hunt_lead_standoff(184, 1.5f) + 3.0f > 12.49f && hunt_lead_standoff(184, 1.5f) + 3.0f < 12.51f,
              "s351g 101056-class 184 fleeing click 12.5");
static_assert(hunt_lead_standoff(184, 1.5f) + 4.5f > 13.99f && hunt_lead_standoff(184, 1.5f) + 4.5f < 14.01f,
              "184 fleeing +1.5 hit-frame 14.0");
static_assert(hunt_lead_standoff(184, 0.64f) > 11.51f && hunt_lead_standoff(184, 0.64f) < 11.53f,
              "s351g 101057 fleeing +0.64 -> standoff 11.52");
static_assert(hunt_lead_standoff(184, 0.64f) + 1.28f > 12.79f && hunt_lead_standoff(184, 0.64f) + 1.28f < 12.81f,
              "s351g 101057 184 fleeing click 12.8");
static_assert(hunt_lead_standoff(184, 0.64f) + 1.92f > 13.43f && hunt_lead_standoff(184, 0.64f) + 1.92f < 13.45f,
              "s351g 101057 184 fleeing hit-frame 13.44");
static_assert(hunt_lead_standoff(184, 0.0f) == 12.8f, "184 sideways lead 12.8");
static_assert(hunt_lead_standoff(184, -3.0f) + (-3.0f) > 13.29f &&
              hunt_lead_standoff(184, -3.0f) + (-3.0f) < 13.31f, "184 approach v=-3 click 13.3");
static_assert(hunt_lead_standoff(184, -0.63f) + (-0.63f) > 13.29f &&
              hunt_lead_standoff(184, -0.63f) + (-0.63f) < 13.31f, "184 approach v=-0.63 click 13.3");
static_assert(hunt_lead_standoff(184, -6.0f) + (-6.0f) <= 13.5f, "184 v=-6 clicks at <= 13.5");
// Fast fleeing 184: click floor holds at 12.5 (gate min 12.4 + 0.1).
static_assert(hunt_lead_standoff(184, 2.4f) + 4.8f > 12.49f && hunt_lead_standoff(184, 2.4f) + 4.8f < 12.51f,
              "184 fleeing 2.4 -> click floor 12.5");
// 186 (gate-v4.2.2, settle 1): click_d = clamp(7.5 - v, 6.5, 8.0),
// standoff S = click_d - 2v, upper clamp min(10, 8 - 2v), floor 3.0.
static_assert(hunt_crawler_click_dist(1.5f) == 6.5f, "click_d(1.5) = 6.5");
static_assert(hunt_crawler_click_dist(1.6f) == 6.5f, "click_d(1.6) = 6.5");
static_assert(hunt_crawler_click_dist(1.0f) == 6.5f, "click_d(1.0) = 6.5");
static_assert(hunt_crawler_click_dist(0.5f) == 7.0f, "click_d(0.5) = 7.0");
static_assert(hunt_crawler_click_dist(0.0f) == 7.5f, "click_d(0) = 7.5");
static_assert(hunt_crawler_click_dist(-0.6f) == 8.0f, "click_d(-0.6) = 8.0");
static_assert(hunt_crawler_click_dist(-1.0f) == 8.0f, "click_d(-1.0) = 8.0");
// v=+1.5: S 3.5 -> click 6.5, hit 8.0. v=+1.6: S 3.3 -> click 6.5, hit 8.1.
static_assert(hunt_lead_standoff(186, 1.5f) == 3.5f, "186 fleeing +1.5 -> standoff 3.5");
static_assert(hunt_lead_standoff(186, 1.5f) + 3.0f > 6.49f && hunt_lead_standoff(186, 1.5f) + 3.0f < 6.51f,
              "186 fleeing +1.5 click 6.5");
static_assert(hunt_lead_standoff(186, 1.5f) + 4.5f > 7.99f && hunt_lead_standoff(186, 1.5f) + 4.5f < 8.01f,
              "186 fleeing +1.5 hit-frame 8.0");
static_assert(hunt_lead_standoff(186, 1.6f) > 3.29f && hunt_lead_standoff(186, 1.6f) < 3.31f,
              "186 fleeing +1.6 -> standoff 3.3");
static_assert(hunt_lead_standoff(186, 1.6f) + 3.2f > 6.49f && hunt_lead_standoff(186, 1.6f) + 3.2f < 6.51f,
              "186 fleeing +1.6 click 6.5");
static_assert(hunt_lead_standoff(186, 1.6f) + 4.8f > 8.09f && hunt_lead_standoff(186, 1.6f) + 4.8f < 8.11f,
              "186 fleeing +1.6 hit-frame 8.1");
static_assert(hunt_lead_standoff(186, 1.0f) > 4.49f && hunt_lead_standoff(186, 1.0f) < 4.51f,
              "186 fleeing +1 -> 4.5");
static_assert(hunt_lead_standoff(186, 0.0f) == 7.5f, "186 sideways -> 7.5");
static_assert(hunt_lead_standoff(186, -1.0f) == 10.0f, "186 approach -1 -> 10");
static_assert(hunt_lead_standoff(186, -1.5f) == 10.0f, "186 approach -1.5 clamps to 10");
static_assert(hunt_lead_standoff(186, -3.0f) == 10.0f, "186 approach -3 clamps to 10");
// @7 review abf9eef: 186 approach v in (-1, -0.5) must cap the standoff so the
// click frame (F+2 = S + 2v) stays <= gate max 8.0, else need_warp loops.
// v=-0.6 -> S 9.2 -> click 8.0, hit-frame 7.4; v=-0.8 -> S 9.6 -> click 8.0.
static_assert(hunt_lead_standoff(186, -0.6f) > 9.19f && hunt_lead_standoff(186, -0.6f) < 9.21f,
              "186 approach -0.6 -> standoff 9.2 (click cap)");
static_assert(hunt_lead_standoff(186, -0.6f) + 2.0f * (-0.6f) > 7.99f &&
              hunt_lead_standoff(186, -0.6f) + 2.0f * (-0.6f) < 8.01f,
              "186 approach -0.6 click frame 8.0");
static_assert(hunt_lead_standoff(186, -0.6f) + 3.0f * (-0.6f) > 7.39f &&
              hunt_lead_standoff(186, -0.6f) + 3.0f * (-0.6f) < 7.41f,
              "186 approach -0.6 hit-frame 7.4");
static_assert(hunt_lead_standoff(186, -0.5f) + 2.0f * (-0.5f) <= 8.01f &&
              hunt_lead_standoff(186, -0.5f) + 2.0f * (-0.5f) > 7.9f,
              "186 at approach threshold -0.5 clicks at 8.0");
static_assert(hunt_lead_standoff(186, -0.8f) + 2.0f * (-0.8f) <= 8.01f &&
              hunt_lead_standoff(186, -0.8f) + 2.0f * (-0.8f) > 7.99f,
              "186 approach -0.8 click frame 8.0");
static_assert(hunt_lead_standoff(186, -1.0f) + 2.0f * (-1.0f) <= 8.01f &&
              hunt_lead_standoff(186, -1.0f) + 2.0f * (-1.0f) > 7.99f,
              "186 approach -1 click frame 8.0 (standoff 10)");
static_assert(hunt_lead_standoff(186, -0.99f) + 2.0f * (-0.99f) <= 8.01f,
              "186 approach -0.99 click frame 8.0");
static_assert(hunt_lead_standoff(186, -0.51f) + 2.0f * (-0.51f) <= 8.01f,
              "186 approach -0.51 click frame 8.0");
static_assert(hunt_lead_standoff(186, -1.2f) + 2.0f * (-1.2f) <= 8.01f &&
              hunt_lead_standoff(186, -1.2f) == 10.0f,
              "186 approach -1.2 standoff 10, click <= 8.0");
static_assert(hunt_lead_standoff(186, 2.4f) == 3.0f, "186 fast flee clamps to floor 3.0");
static_assert(hunt_lead_standoff(186, 20.0f) == 3.0f, "absurd radial speed clamps to min standoff 3.0");
// 186 hit-frame distance = click + radial_v must stay in [6.5, 8.15].
// v=+1.5 standoff 3.5 -> click 6.5 -> hit-frame 8.0; v=+1.6 click 6.5 -> 8.1.
static_assert(hunt_crawler_hit_ok(6.5f, 1.5f) && hunt_crawler_hit_ok(6.5f, 1.6f),
              "186 fleeing click 6.5 -> hit-frame 8.0/8.1 ok");
static_assert(!hunt_crawler_hit_ok(7.0f, 1.5f), "s351g 101061 click 7.0 -> hit-frame 8.5 rejected");
// Static 186 warp standoff 7.5; other objects keep the script standoff.
static_assert(hunt_static_standoff(186, 4.0f) == 7.5f, "static 186 standoff 7.5");
static_assert(hunt_static_standoff(186, 13.0f) == 7.5f, "static 186 standoff 7.5 (guard)");
static_assert(hunt_static_standoff(170, 10.0f) == 10.0f, "static 170 keeps script standoff");
static_assert(hunt_static_standoff(184, 13.0f) == 13.0f, "static 184 keeps script standoff");
// Verify window: 186 8 frames (<= 8), everything else 20.
static_assert(hunt_verify_frames(186) == 8 && hunt_verify_frames(186) <= 8, "186 verify window 8");
static_assert(hunt_verify_frames(170) == 20 && hunt_verify_frames(184) == 20,
              "melee verify window 20");
static_assert(hunt_crawler_hit_ok(8.0f, -1.0f), "186 click 8.0 -> hit-frame 7.0 ok");
static_assert(!hunt_crawler_hit_ok(7.0f, -1.5f), "186 click 7.0 v=-1.5 -> hit-frame 5.5 rejected (hit-frame gate)");
static_assert(!hunt_crawler_hit_ok(5.0f, 0.0f), "186 hit-frame below 6.5 rejected");
// Relaxed floor after backoff (static targets only): guard melee 6.0, regular
// 9.0, crawler 5.0.
static_assert(hunt_relaxed_floor(true, 170) == 6.0f, "guard relaxed floor 6.0");
static_assert(hunt_relaxed_floor(true, 186) == 5.0f && hunt_relaxed_floor(false, 186) == 5.0f,
              "crawler relaxed floor 5.0");
static_assert(hunt_relaxed_floor(false, 183) == 9.0f, "regular relaxed floor 9.0");
static_assert(kHuntGateFallbackFrames == 8, "legacy cursor gate fallback constant");
static_assert(kHuntGateFleeingBudget == 2 && kHuntGateFleeingBudget < kHuntGateFallbackFrames,
              "fleeing/sideways melee wait budget 2 frames");
static_assert(kHuntPostSwingGrace == 2, "post-swing grace 2 frames");
// Gate wait budget: 186 always 0; approach 0; fleeing/sideways melee 2.
static_assert(hunt_is_approach(-0.6f) && !hunt_is_approach(-0.4f) && !hunt_is_approach(2.5f),
              "approach threshold -0.5 px/frame");
static_assert(hunt_gate_wait_budget(2.5f, 8.0f, 170) == 2, "fleeing 170: 2-frame budget");
static_assert(hunt_gate_wait_budget(0.0f, 10.0f, 183) == 2, "sideways 183: 2-frame budget");
static_assert(hunt_gate_wait_budget(-0.4f, 10.0f, 170) == 2, "slow approach 170: 2-frame budget");
static_assert(hunt_gate_wait_budget(2.5f, 7.0f, 184) == 2, "fleeing 184: 2-frame budget");
static_assert(hunt_gate_wait_budget(-2.8f, 8.3f, 170) == 0, "s349c 200868: no cursor wait");
static_assert(hunt_gate_wait_budget(-2.0f, 14.0f, 170) == 0, "approach at 14 px: blind click");
static_assert(hunt_gate_wait_budget(-6.0f, 15.0f, 183) == 0, "fast approach: blind click");
static_assert(hunt_gate_wait_budget(1.5f, 7.0f, 186) == 0, "s351g 186 fleeing: budget 0");
static_assert(hunt_gate_wait_budget(0.0f, 6.5f, 186) == 0, "sideways 186: budget 0");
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
