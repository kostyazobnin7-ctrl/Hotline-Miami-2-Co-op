#pragma once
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

} // namespace hm2coop::core
