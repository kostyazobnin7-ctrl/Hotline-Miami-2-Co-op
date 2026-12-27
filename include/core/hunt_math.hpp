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

// Moving-crawler swing gate (s351d experiment): a stationary 186 (100945,
// room 11) dies to a blind warp_cursor swing like any melee target (hits at
// 10.0 with snapshot cursor 239 px off), but the crawling 186 (101061, room
// 12) whiffed every swing thrown while it fled: 11.6-11.7 px (cursor 73-84 px
// off) and 7.0-8.5 px (off 9.6-11.8); the only hits on the moving crawler
// (s346 8.5 px, off 1.5) and the second-swing hit on 100781 (off 2.8) had
// the snapshot cursor really on the target. Guard hunts on an obj=186 that
// displaced more than kHuntCrawlerMoveDist from where the hunt first saw it:
// hold ~10 px (standoff 10 +/- 2), call warp_cursor(tgt) + servo_aim_once
// every frame, and click only when the fresh snapshot cursor is within
// kHuntCursorTol of the target; after kHuntCrawlerGateFrames frames or
// kHuntCrawlerGateMs ms fall back to the old blind flow.
inline constexpr float kHuntCrawlerMoveDist = 2.5f;
inline constexpr int kHuntCrawlerGateFrames = 10;
inline constexpr uint32_t kHuntCrawlerGateMs = 320;
inline constexpr float kHuntCrawlerGateStandoff = 10.0f;
inline constexpr float kHuntCrawlerGateBand = 2.0f;
inline constexpr bool hunt_crawler_moving(float moved_dist) {
    return moved_dist > kHuntCrawlerMoveDist;
}
inline constexpr bool hunt_crawler_gate_upkeep(float dist) {
    return dist < kHuntCrawlerGateStandoff - kHuntCrawlerGateBand ||
           dist > kHuntCrawlerGateStandoff + kHuntCrawlerGateBand;
}
inline constexpr bool hunt_crawler_gate_wait(int frames_left, uint32_t elapsed_ms) {
    return frames_left > 0 && elapsed_ms < kHuntCrawlerGateMs;
}

} // namespace hm2coop::core
