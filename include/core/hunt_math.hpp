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

// Moving-target guard flow (s351f/s349d/s351g; gate-v4.2). Stationary targets
// die to the blind warp_cursor swing as before (100945 hit at 10.0 with the
// snapshot cursor 239 px off). A guard hunt on a target that displaced more
// than kHuntMoveDist (186: kHuntMoveDistCrawler, 1.0 px) from where the hunt
// first saw it uses the lead flow:
// (1) lead the warp: standoff = D - frames * radial_speed (v + = away from
// the player, px per snapshot). Per object, from the s351g hit/miss table:
//   - 170/183 fleeing/sideways: D 11, 2 frames (settle 1 -> click at F+2 lands
//     at D); approach: D 11.5, 2 frames, capped at gate_max + |v| - 0.2 so the
//     settle-0 click frame (F+1) is 13.0-14.3 px (s351g 101058 v=-3 click
//     13.0 / hit-frame 10.0 HIT; partial 200777 v=-2.5 lagging estimate click
//     12.5 / hit-frame 9.5 MISS).
//   - 184: click window 12.4-14.0 (s351g 101056 click 11.0 MISS, player dead;
//     101057 12.4 / 12.4 fleeing / 13.0 / 13.4 / 14.0 HIT). Standoff is the
//     tighter of the click-frame lead (12.8 - 2v) and the hit-frame ceiling
//     (14.0 - 3v), clamped so a fleeing target keeps click >= 12.5; approach
//     capped at 13.3 + |v| -> click 13.3. Gate clicks below 12.4 are rejected
//     (hunt_gate_min_dist).
//   - 186 (settle 1 always, cursor_snapped 0 always): click_d = clamp(7.5 - v,
//     6.5, 8.0), standoff = click_d - 2v, upper clamp min(10, 8 - 2v) so the
//     click frame F+2 (= click_d) stays <= gate max 8.0. v=+1.5 -> S 3.5
//     (click 6.5, hit 8.0); v=+1.6 -> S 3.3 (6.5 / 8.1); v=0 -> 7.5; v=-0.6 ->
//     9.2 (8.0 / 7.4); v=-1 -> 10 (8.0 / 7.0). Clicks whose hit-frame distance
//     (click + v) leaves [6.5, 8.15] are rejected; 186 is optional.
//   - static 186 warp lands at 7.5 (kHuntStaticStandoffCrawler) instead of the
//     script standoff 4.0: 4.0 was inside the 6.5 too-close floor, so every
//     static warp went backoff -> blind 11.5 whiff (s351g2 101061). Static 186
//     also never swings past the 8.0 moving window; verify window is 8 frames
//     (186 shoots back ~13-14 frames after a close warp; 20 frames = death).
// (2) post-swing grace 2 frames: a hit lands on the next game frame, a
// backoff/warp issued before that cancels the pending hit (s351f 101058 swing
// off 2.8 dist 11.5 killed by backoff 1 frame later).
// (3) cursor gate: approach and 186 get 0 wait frames (blind click on the
// first dist_ok frame); fleeing/sideways melee get kHuntGateFleeingBudget = 2
// wait frames (was 8: 2 wait frames = 62 ms standing next to 184 101056) then
// fall back to the blind click. Gate on-target tolerance is 8 px (s351g 101056
// off 5.2 missed the 5 px tol, servo raw-move threw the cursor to 57 px).
// (4) moving gate targets swing only in hunt_swing_ok (no relaxed floor),
// inside [hunt_gate_min_dist, hunt_moving_max_swing_dist]; approach melee
// clicks below 12.6 are treated as too close (backoff -> click ~14; s351g
// partial 200777 click 12.5 MISS vs 101058 click 13.0 HIT).
// (5) backoffs are not reset by a swing, at most 2 per hunt; an approach
// backoff lands at 14+|v| (cap 22); guard cooldown is 3 frames and is cleared
// by a backoff.
inline constexpr float kHuntMoveDist = 2.5f;
inline constexpr float kHuntMoveDistCrawler = 1.0f;
inline constexpr int kHuntGateFallbackFrames = 8;
inline constexpr int kHuntGateFleeingBudget = 2;
inline constexpr int kHuntPostSwingGrace = 2;
inline constexpr float kHuntLeadFrames = 2.0f;
inline constexpr float kHuntLeadTargetDistMelee = 11.0f;
inline constexpr float kHuntLeadApproachExtra = 0.5f;
inline constexpr float kHuntLeadTargetDist184 = 12.8f;
inline constexpr float kHuntLeadHitTargetDist184 = 14.0f;
inline constexpr float kHuntLeadTargetDistCrawler = 7.5f;
inline constexpr float kHuntLeadMinStandoffMelee = 4.0f;
inline constexpr float kHuntLeadMinStandoffCrawler = 3.0f;
inline constexpr float kHuntLeadMaxStandoff = 20.0f;
inline constexpr float kHuntLeadMaxStandoffCrawler = 10.0f;
inline constexpr float kHuntStaticStandoffCrawler = 7.5f;
inline constexpr int kHuntVerifyFrames = 20;
inline constexpr int kHuntVerifyFramesCrawler = 8;
inline constexpr float kHuntLeadMaxRadialSpeed = 6.0f;
inline constexpr float kHuntMovingMaxSwingDist = 14.5f;
inline constexpr float kHuntMovingMaxSwingDist184 = 13.5f;
inline constexpr float kHuntMovingMaxSwingDistCrawler = 8.0f;
inline constexpr float kHuntGateMinDist = 9.4f;
inline constexpr float kHuntGateMinDist184 = 12.4f;
inline constexpr float kHuntGateMinDistCrawler = 6.5f;
inline constexpr float kHuntGateApproachMinDist = 12.6f;
inline constexpr float kHuntCrawlerHitMin = 6.5f;
inline constexpr float kHuntCrawlerHitMax = 8.15f;
inline constexpr float kHuntGateOnTol = 8.0f;
inline constexpr float kHuntApproachV = -0.5f;
inline constexpr float kHuntBackoffApproachBase = 14.0f;
inline constexpr float kHuntBackoffApproachMax = 22.0f;
inline constexpr float kHuntLeadClickMargin = 0.2f;

inline constexpr float hunt_move_dist(int object_index) {
    return object_index == 186 ? kHuntMoveDistCrawler : kHuntMoveDist;
}
inline constexpr bool hunt_target_moving(int object_index, float moved_dist) {
    return moved_dist > hunt_move_dist(object_index);
}
inline constexpr bool hunt_is_approach(float radial_v) {
    return radial_v < kHuntApproachV;
}
inline constexpr float hunt_moving_max_swing_dist(int object_index) {
    if (object_index == 186) return kHuntMovingMaxSwingDistCrawler;
    return object_index == 184 ? kHuntMovingMaxSwingDist184 : kHuntMovingMaxSwingDist;
}
inline constexpr float hunt_gate_min_dist(int object_index) {
    if (object_index == 184) return kHuntGateMinDist184;
    if (object_index == 186) return kHuntGateMinDistCrawler;
    return kHuntGateMinDist;
}
inline constexpr bool hunt_gate_min_dist_ok(float dist, int object_index) {
    return dist >= hunt_gate_min_dist(object_index);
}
inline constexpr bool hunt_gate_on_target(float cursor_off) {
    return cursor_off <= kHuntGateOnTol;
}
// 186 moving: hit-frame distance = click-frame dist + radial_v (the hit lands
// one frame after the click). Confirmed hit-frame hits 8.0; 8.5 whiffed twice.
inline constexpr bool hunt_crawler_hit_ok(float dist, float radial_v) {
    const float hit_d = dist + radial_v;
    return hit_d >= kHuntCrawlerHitMin && hit_d <= kHuntCrawlerHitMax;
}
// Approach melee click floor: a click below 12.6 px is rejected (s351g
// partial 200777 click 12.5 MISS) and handled like too_close -> backoff.
inline constexpr bool hunt_gate_approach_too_close(float dist, int object_index) {
    return object_index != 186 && dist < kHuntGateApproachMinDist;
}
// Static warp standoff: 186 lands at 7.5 (confirmed static hits 7.0-7.5,
// s334/s339); every other object keeps the script standoff.
inline constexpr float hunt_static_standoff(int object_index, float fallback) {
    return object_index == 186 ? kHuntStaticStandoffCrawler : fallback;
}
// Verify window after the last allowed swing (snapshots waiting for the swung
// target to leave the active list).
inline constexpr int hunt_verify_frames(int object_index) {
    return object_index == 186 ? kHuntVerifyFramesCrawler : kHuntVerifyFrames;
}
// 186 moving click-frame distance: clamp(7.5 - v, 6.5, 8.0). v=+1.5 -> 6.5
// (hit-frame 8.0); v=+1.6 -> 6.5 (8.1); v=0 -> 7.5; v=-0.6 -> 8.0 (7.4);
// v=-1 -> 8.0 (7.0).
inline constexpr float hunt_crawler_click_dist(float radial_speed) {
    float v = radial_speed;
    if (v > kHuntLeadMaxRadialSpeed) v = kHuntLeadMaxRadialSpeed;
    if (v < -kHuntLeadMaxRadialSpeed) v = -kHuntLeadMaxRadialSpeed;
    float d = kHuntLeadTargetDistCrawler - v;
    if (d < kHuntGateMinDistCrawler) d = kHuntGateMinDistCrawler;
    if (d > kHuntMovingMaxSwingDistCrawler) d = kHuntMovingMaxSwingDistCrawler;
    return d;
}
inline constexpr float hunt_lead_standoff(int object_index, float radial_speed) {
    float v = radial_speed;
    if (v > kHuntLeadMaxRadialSpeed) v = kHuntLeadMaxRadialSpeed;
    if (v < -kHuntLeadMaxRadialSpeed) v = -kHuntLeadMaxRadialSpeed;
    if (object_index == 186) {
        // settle 1: click frame F+2 = click_d, hit frame F+3 = click_d + v.
        // standoff = click_d - 2v, upper clamp min(10, 8 - 2v) so the click
        // frame stays <= gate max 8.0; floor 3.0 keeps the warp in front of
        // the target for absurd speeds (hit gate rejects those clicks).
        float s = hunt_crawler_click_dist(v) - kHuntLeadFrames * v;
        float hi = kHuntLeadMaxStandoffCrawler;
        const float cap = kHuntMovingMaxSwingDistCrawler - kHuntLeadFrames * v;
        if (cap < hi) hi = cap;
        if (s > hi) s = hi;
        if (s < kHuntLeadMinStandoffCrawler) s = kHuntLeadMinStandoffCrawler;
        return s;
    }
    if (object_index == 184) {
        // settle 1 (non-approach): click F+2 = standoff + 2v <= / = 12.8,
        // hit F+3 = standoff + 3v <= 14.0 -> standoff = min(12.8-2v, 14-3v).
        const float s_click = kHuntLeadTargetDist184 - kHuntLeadFrames * v;
        const float s_hit = kHuntLeadHitTargetDist184 - (kHuntLeadFrames + 1.0f) * v;
        float s = s_click < s_hit ? s_click : s_hit;
        if (hunt_is_approach(v)) {
            // settle 0: click at F+1 = standoff + v; cap at 13.3 + |v| -> 13.3.
            const float cap = kHuntMovingMaxSwingDist184 - v - kHuntLeadClickMargin;
            if (s > cap) s = cap;
        } else if (s + kHuntLeadFrames * v < kHuntGateMinDist184 + 0.1f) {
            // flee faster than the click/hit window allows: hold the click at
            // 12.5 instead of rejecting every warp.
            s = kHuntGateMinDist184 + 0.1f - kHuntLeadFrames * v;
        }
        if (s < kHuntLeadMinStandoffMelee) s = kHuntLeadMinStandoffMelee;
        if (s > kHuntLeadMaxStandoff) s = kHuntLeadMaxStandoff;
        return s;
    }
    if (hunt_is_approach(v)) {
        // 170/183 approach: D 11.5 - 2v, capped at 14.3 + |v| so the settle-0
        // click frame (F+1 = standoff + v) is <= 14.3 and >= ~13.
        float s = kHuntLeadTargetDistMelee + kHuntLeadApproachExtra - kHuntLeadFrames * v;
        const float cap = kHuntMovingMaxSwingDist - v - kHuntLeadClickMargin;
        if (s > cap) s = cap;
        if (s > kHuntLeadMaxStandoff) s = kHuntLeadMaxStandoff;
        if (s < kHuntLeadMinStandoffMelee) s = kHuntLeadMinStandoffMelee;
        return s;
    }
    float s = kHuntLeadTargetDistMelee - kHuntLeadFrames * v;
    if (s < kHuntLeadMinStandoffMelee) s = kHuntLeadMinStandoffMelee;
    if (s > kHuntLeadMaxStandoff) s = kHuntLeadMaxStandoff;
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
// Cursor-gate wait budget (gate-v4.2): 186 always 0 (a fleeing 186 outruns an
// 8-frame wait and re-warped in a loop, s351g 101061), approaching melee 0
// (blind click on the first dist_ok frame), fleeing/sideways melee 2 frames
// (one servo injection + one settle check, then the blind fallback).
inline constexpr int hunt_gate_wait_budget(float radial_v, float dist, int object_index) {
    (void)dist;
    if (object_index == 186) return 0;
    if (radial_v < kHuntApproachV) return 0;
    return kHuntGateFleeingBudget;
}

} // namespace hm2coop::core
