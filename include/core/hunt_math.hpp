#pragma once
#include <cstdint>
// Pure geometry for the QA hunt warp trigger (no Win32 dependencies, unit-tested).
//
// hunt_step() teleports the player to `standoff` px from the target whenever the
// target is farther than a trigger distance. That trigger used to be just
// range * 0.85 (15.3 px for range 18), which is farther than a melee swing can
// reach: with standoff 10 px a target standing 12-13 px away was never warped
// to, every swing missed, and the guard looped on it until the knocked-down
// markers expired (s338: 100784 camped 12.3 px from the safe point, 10+ guard
// rounds, `hunt miss swings=2` repeated, `finishall done reason=no_markers`).
//
// The trigger is min(range * 0.85, standoff + margin): with the usual range 18
// melee (standoff 10) warps once the target is farther than 11.5 px and lands
// at 10 px; the crawler 186 (standoff 4) warps from > 5.5 px. range * 0.85
// still wins for small ranges or a large standoff (18 / 14 -> 15.3).

namespace hm2coop::core {

inline constexpr float kHuntWarpMargin = 1.5f;

inline constexpr float hunt_warp_trigger(float range, float standoff) {
    const float far_trigger = range * 0.85f;
    const float near_trigger = standoff + kHuntWarpMargin;
    return near_trigger < far_trigger ? near_trigger : far_trigger;
}

inline constexpr bool hunt_needs_warp(float dist, float range, float standoff) {
    return dist > hunt_warp_trigger(range, standoff);
}

// hunt_step() snaps the world cursor onto the target right after a warp and
// keeps on_target forced for a few frames (g_hunt_cursor_snapped > 0). A moving
// target can drift back outside hunt_warp_trigger before the settle ends: the
// s343 guard-hunt on 186 landed at standoff 4 (trigger 5.5), two frames later
// the crawler was 7.0 px away, so hunt_step re-warped every ~2 frames and never
// reached the swing branch (0 swings, player dead). While that snap window is
// still open the swing must win over a second warp.
inline constexpr bool hunt_may_rewarp(int cursor_snapped_left) {
    return cursor_snapped_left <= 0;
}

// Swing window: a melee swing whiffs when the target is too close. Hits are
// confirmed at 9.4-13.0 px; whiffs at 5.6-8.5 px on moving targets (s344 6.0,
// s346 5.6/8.5, s348 7.8). When the target is inside the minimum (and the
// regular warp trigger does not fire because it is already close) hunt_step()
// must back off to a safe standoff and click on the next frame. The crawler
// 186 sits at standoff 4 and is confirmed at 8.5, whiffed at 5.6 (s346).
inline constexpr float kHuntMinSwingDist = 9.4f;
inline constexpr float kHuntMinSwingDistCrawler = 6.5f;
inline constexpr float kHuntBackoffDist = 14.0f;
inline constexpr float kHuntBackoffDistCrawler = 10.0f;

inline constexpr float hunt_min_swing_dist(int object_index) {
    return object_index == 186 ? kHuntMinSwingDistCrawler : kHuntMinSwingDist;
}
inline constexpr float hunt_backoff_dist(int object_index) {
    return object_index == 186 ? kHuntBackoffDistCrawler : kHuntBackoffDist;
}
inline constexpr bool hunt_swing_too_close(float dist, int object_index) {
    return dist < hunt_min_swing_dist(object_index);
}
inline constexpr bool hunt_swing_ok(float dist, float range, int object_index) {
    return dist >= hunt_min_swing_dist(object_index) && dist <= range;
}

// Cursor gate: warp_cursor() (a direct write to the obj=38 world node) lives
// for one frame; the engine then recomputes the world cursor from the screen
// cursor and the camera after the teleport (s348: cur=(312.5,213.9) against
// tgt (318.6,236.6), two frames later (318.8,179.3) - 57 px away; the swing
// whiffed). A click is allowed only when the snapshot cursor is really on
// the target (within kHuntCursorTol). Otherwise hunt_step() re-arms
// warp_cursor for up to kHuntCursorWaitMax frames and then falls back to
// servo_aim_once (snapped=0) until the cursor settles in the tolerance.
inline constexpr float kHuntCursorTol = 6.0f;
inline constexpr int kHuntCursorWaitMax = 2;

inline constexpr bool hunt_cursor_on_target(bool found, float cx, float cy, float tx, float ty, float tol) {
    return found && (tx - cx <= tol && cx - tx <= tol && ty - cy <= tol && cy - ty <= tol);
}

inline constexpr bool hunt_swing_gate_warp(bool cursor_ok, int wait_used, int wait_max) {
    return !cursor_ok && wait_used < wait_max;
}

// Pre-aim cap: the warp branch waits for servo_aim_once to converge before
// teleporting (up to 45 frames). That is dead time: in s348b every hunt
// warped on frame 45-46 (0.75-0.96 s), and in s351 f947 guard=2 on the woken
// 230 (85 px, 142 px/s) spent 30 frames in pre-aim, never warped, and died;
// guard=1 burned 45 frames (0.78 s) while the 170 closed in. warp_cursor()
// on the warp frame plus the swing-frame warp_cursor already land hits
// without pre-aim (the backoff branch warps with no pre-aim: s348b h784
// 13.0 hit, h186 10.0 hit; s349 client 186 100945 4.0 -> 10 -> hit).
// Guard hunts (g_hunt_sub) wait at most 2 frames; regular hunts keep 45.
inline constexpr int kHuntAimCapNormal = 45;
inline constexpr int kHuntAimCapGuard = 2;
inline constexpr int hunt_aim_cap(bool is_guard) {
    return is_guard ? kHuntAimCapGuard : kHuntAimCapNormal;
}

// Moving-target guard flow (s351f/s349d; gate-v4). Stationary targets die to
// the blind warp_cursor swing as before (100945 hit at 10.0 with the snapshot
// cursor 239 px off). A guard hunt on a target that displaced more than
// kHuntMoveDist from where the hunt first saw it failed three ways:
//  - standoff 13 + 2 frames of target motion = swing at 14.9-17.6 px
//    (s349c Host 183 201225 fleeing 2.5 px/f: 17.6/17.1 whiff; s351e f783 184
//    100947 1.2-2.4 px/f: 14.9/16.0 whiff; hits are confirmed at <= 14.5 and
//    for 184 only <= 13.9);
//  - the blind warp_cursor swing relies on the OS cursor, which after a warp
//    is 30-80 px off (s349c client 170 200868 swing at 11.0 with off 32.7;
//    s351e off 80/83);
//  - after a backoff the relaxed floor 9.0 deadlocked a target sitting at
//    8.3 px (no swing, no second backoff -> player dead).
// gate-v4: (1) lead the warp: standoff = D - kHuntLeadFrames * radial_speed
// (D melee 11 / crawler 7, max 20 / 10); (2) post-swing grace: a hit lands on
// the next game frame, a backoff/warp issued before that cancels the pending
// hit (s351f 101058 swing off 2.8 dist 11.5 killed by backoff 1 frame later);
// (3) approaching targets (radial_v < -0.5) get NO cursor wait and NO servo
// raw-move inject: blind warp_cursor+click on the first dist_ok frame, warp
// settle 0 (F warp -> F+1 click ~14 px -> F+2 hit ~11 px; s349d client 101058
// v=-3 was dead 2 frames after a settle-1 warp), backoff distance 14+|v|;
// (4) fleeing/sideways gate targets wait for the fresh snapshot cursor up to
// kHuntGateFallbackFrames then fall back to the blind click; (5) moving gate
// targets swing only in hunt_swing_ok (no relaxed floor) and at dist <=
// per-object moving max (14.5; 184 13.5; 186 8.0); (6) backoffs are not reset
// by a swing, at most 2 per hunt.
inline constexpr float kHuntMoveDist = 2.5f;
inline constexpr int kHuntGateFallbackFrames = 8;
inline constexpr int kHuntPostSwingGrace = 2;
inline constexpr float kHuntLeadFrames = 2.0f;
inline constexpr float kHuntLeadTargetDistMelee = 11.0f;
inline constexpr float kHuntLeadTargetDistCrawler = 7.0f;
inline constexpr float kHuntLeadMinStandoffMelee = 4.0f;
inline constexpr float kHuntLeadMinStandoffCrawler = 2.0f;
inline constexpr float kHuntLeadMaxStandoff = 20.0f;
inline constexpr float kHuntLeadMaxStandoffCrawler = 10.0f;
inline constexpr float kHuntLeadMaxRadialSpeed = 6.0f;
inline constexpr float kHuntMovingMaxSwingDist = 14.5f;
inline constexpr float kHuntMovingMaxSwingDist184 = 13.5f;
inline constexpr float kHuntMovingMaxSwingDistCrawler = 8.0f;
inline constexpr float kHuntApproachV = -0.5f;
inline constexpr float kHuntBackoffApproachBase = 14.0f;
inline constexpr float kHuntBackoffApproachMax = 22.0f;
inline constexpr float kHuntLeadClickMargin = 0.2f;

inline constexpr bool hunt_target_moving(float moved_dist) {
    return moved_dist > kHuntMoveDist;
}
inline constexpr bool hunt_is_approach(float radial_v) {
    return radial_v < kHuntApproachV;
}
inline constexpr float hunt_moving_max_swing_dist(int object_index) {
    if (object_index == 186) return kHuntMovingMaxSwingDistCrawler;
    return object_index == 184 ? kHuntMovingMaxSwingDist184 : kHuntMovingMaxSwingDist;
}
inline constexpr float hunt_lead_standoff(int object_index, float radial_speed) {
    float v = radial_speed;
    if (v > kHuntLeadMaxRadialSpeed) v = kHuntLeadMaxRadialSpeed;
    if (v < -kHuntLeadMaxRadialSpeed) v = -kHuntLeadMaxRadialSpeed;
    const bool crawler = object_index == 186;
    const float target = crawler ? kHuntLeadTargetDistCrawler : kHuntLeadTargetDistMelee;
    float hi = crawler ? kHuntLeadMaxStandoffCrawler : kHuntLeadMaxStandoff;
    if (!crawler && hunt_is_approach(v)) {
        // Approach melee target settles 0: the blind click fires one frame
        // after the warp at dist = standoff + v. Cap the standoff so that
        // frame stays inside the moving swing window; otherwise need_warp
        // (dist > gate_max_dist) re-wires the warp every frame at steady
        // approach speed (s349d 100784 v=-4.49: 19.98 -> 15.49 > 14.5).
        const float cap = hunt_moving_max_swing_dist(object_index) - v - kHuntLeadClickMargin;
        if (cap < hi) hi = cap;
    }
    const float lo = crawler ? kHuntLeadMinStandoffCrawler : kHuntLeadMinStandoffMelee;
    float s = target - kHuntLeadFrames * v;
    if (s < lo) s = lo;
    if (s > hi) s = hi;
    return s;
}
inline constexpr float hunt_relaxed_floor(bool is_guard, int object_index) {
    if (object_index == 186) return 5.0f;
    return is_guard ? 6.0f : 9.0f;
}
// Backoff distance: the static value, extended for an approaching moving melee
// target to 14+|v| (capped at 22) so the next frame starts ~14 px out, not 8.
inline constexpr float hunt_backoff_dist_for(int object_index, float radial_v, bool moving) {
    const float base = hunt_backoff_dist(object_index);
    if (!moving || object_index == 186 || radial_v >= kHuntApproachV) return base;
    float a = kHuntBackoffApproachBase - radial_v;
    if (a > kHuntBackoffApproachMax) a = kHuntBackoffApproachMax;
    return a > base ? a : base;
}
// Cursor-gate wait budget: approaching targets (radial_v < -0.5) get 0 wait
// frames (blind click on the first dist_ok frame; s349d Host 200653 v=-3 lost
// its 9.5 px window to wait=1, s349d client 101058 was dead on the wait=1
// frame); fleeing/sideways targets keep kHuntGateFallbackFrames, then fall
// back to the blind click.
inline constexpr int hunt_gate_wait_budget(float radial_v, float dist) {
    (void)dist;
    if (radial_v < kHuntApproachV) return 0;
    return kHuntGateFallbackFrames;
}

} // namespace hm2coop::core
