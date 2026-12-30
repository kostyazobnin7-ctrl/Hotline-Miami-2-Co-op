// C++17 / Windows x86 - QA script runner for the HM2 co-op mod.
// Executes a small line-based script of synthetic inputs and memory dumps.
// Only enabled by the -coop_script command line flag.
#include "core/qa_script.hpp"
#include "core/hunt_math.hpp"
#include "core/mod_main.hpp"
#include "diag/logger.hpp"
#include "game/hm2_state.hpp"
#include "ui/overlay.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace hm2coop::core {

namespace {

struct Instruction {
    std::string op;
    std::vector<std::string> args;
    std::string raw;
};

struct PendingKeyRelease {
    uint16_t vk = 0;
    int frames_left = 0;
};

std::string g_path;
bool g_loaded = false;
bool g_done = false;
std::vector<Instruction> g_code;
size_t g_pc = 0;
int g_wait_frames = 0;
int g_timer = -1;

// walkto state: drive local player toward a target using WASD.
bool g_walk_active = false;
float g_walk_tx = 0.0f, g_walk_ty = 0.0f;
int g_walk_left = 0;
uint8_t g_walk_held = 0; // bit0=A bit1=D bit2=W bit3=S
std::vector<PendingKeyRelease> g_key_releases;
struct PendingClickRelease {
    int button; int frames_left; bool sdl; int x; int y;
    bool win = false; int wx = 0; int wy = 0;
};
std::vector<PendingClickRelease> g_click_releases;
std::function<void(const std::string&)> g_shot_cb;

// fight state: aim the raw mouse at the nearest matching active instance and
// tap LMB while it is inside `range`.
bool g_fight_active = false;
int32_t g_fight_obj = -1, g_fight_par = -1, g_fight_id = 0;
float g_fight_range = 30.0f;
float g_fight_tol = 5.0f;
int g_fight_left = 0, g_fight_total = 0, g_fight_cooldown = 0, g_fight_swings = 0;
int g_fight_max_swings = 0; // 0 = unlimited; N = finish as soon as N swings were thrown
int g_fight_settle = 0;
bool g_fight_logged_aim = false;

// waitstill state: wait until the nearest matching active instance stops
// moving (position delta <= 0.2 px) for N consecutive frames (QA: knocked
// body obj=80 slides after a punch; starting the Space finisher while it is
// still sliding leaves the finisher stuck for minutes, s265-s277).
bool g_still_active = false;
int32_t g_still_obj = -1, g_still_par = -1, g_still_id = 0;
int g_still_need = 8, g_still_left = 0, g_still_ok = 0, g_still_total = 0;
float g_still_lastx = 0.0f, g_still_lasty = 0.0f;
bool g_still_has = false;

// finisher state: during the Space execution finisher the local player is
// hidden (player_found=0, pobj=-1) and obj=189 par=1071 sits on the marker.
// Each LMB tap on the actor advances its phase slot [47] 4->3->2->1->0; when
// it reaches 0 the actor is removed and the player returns (usually alive,
// corpse obj=51 on the marker). This macro stops clicking the frame the
// player is back, then warps the player to a safe point (s293-s297).
bool g_fin_active = false;
float g_fin_sx = 0.0f, g_fin_sy = 0.0f;
int g_fin_left = 0, g_fin_total = 0, g_fin_period = 20, g_fin_hold = 3;
int g_fin_cd = 0, g_fin_clicks = 0;

// hunt state: sticky melee strike. Same aim/click loop as fight, but instead of
// walking it teleports the player to `standoff` px from the target whenever the
// target drifts out of reach, and waits `settle` frames after every teleport
// before clicking (clicks within ~5 frames of a warp were dropped, >=10 landed).
bool g_hunt_active = false;
int32_t g_hunt_obj = -1, g_hunt_par = -1, g_hunt_id = 0;
float g_hunt_range = 18.0f, g_hunt_tol = 5.0f, g_hunt_standoff = 4.0f;
int g_hunt_left = 0, g_hunt_total = 0, g_hunt_max_swings = 1, g_hunt_swings = 0;
int g_hunt_settle_need = 9, g_hunt_settle_left = 0, g_hunt_cooldown = 0;
int g_hunt_verify_left = 0, g_hunt_aim_settle = 0, g_hunt_warps = 0, g_hunt_aim_wait = 0;
int g_hunt_cursor_snapped = 0; // frames left to trust warp_cursor over the lagging QA snapshot cursor
int g_hunt_backoffs = 0; // backoff budget per hunt (max 2; not reset by a swing)
int g_hunt_post_swing = 0; // post-swing grace frames (a hit lands on the next game frame)
int32_t g_hunt_swung_id = 0; // instance id of the target the last swing was aimed at
int32_t g_hunt_lock_id = 0;  // wildcard hunts lock onto the first matching target until it leaves
bool g_hunt_sub = false;     // hunt launched by finishall as a guard strike (no g_pc advance)
bool g_hunt_beyond = false;  // warp to the far side of the target (guard backstab)
bool g_hunt_last_miss = false; // the last completed hunt ended with "hunt miss"
// QA cur instrumentation (s351c, read-only logging, no behaviour change):
// snapshot seq at the frame of the last warp_cursor call and the snapshot seq
// of the frame right before it. On the next snapshot hunt_step logs
// "hunt cur op=<kind>_next ..." to see whether warp_cursor(tgt) survives one
// engine step or obj=38 is recomputed from OS cursor + camera.
uint32_t g_hunt_warp_snap = 0;      // snap.seq of the last warp_cursor frame
uint32_t g_hunt_cur_probe_snap = 0; // snap.seq before that warp_cursor (pending next-frame log)
int g_hunt_cur_probe_kind = 0;      // 1 warp, 2 backoff, 3 swing
// Moving-target guard flow (gate-v3, s351f; see hunt_math.hpp): a guard hunt
// on a target that displaced > kHuntMoveDist from where the hunt first saw it
// leads the warp by the radial speed, drops the blind cursor_snapped frames
// (servo_aim_once runs on every fresh snapshot), clicks only when the fresh
// snapshot cursor is on the target (hunt_tol) with an 8-frame fallback, and
// re-warps when dist exceeds the per-object moving swing limit.
bool g_hunt_first_seen = false;
float g_hunt_first_tx = 0.0f, g_hunt_first_ty = 0.0f;
bool g_hunt_moving = false;
bool g_hunt_prev_valid = false;
float g_hunt_prev_tx = 0.0f, g_hunt_prev_ty = 0.0f;
uint32_t g_hunt_prev_snap = 0;
float g_hunt_radial_v = 0.0f; // target radial speed px/frame, + = away from player
int g_hunt_gate_used = 0;     // frames spent waiting for the fresh cursor (gate)

// finishall state: compound execution loop. Repeats: pick nearest knocked-down
// marker (obj=80 par=-100), wait until it stops sliding, warp onto it, press
// Space, tap LMB on the execution actor (obj=189 par=1071) until the player is
// back, warp to a safe point, then check for another marker.
bool g_fa_active = false;
float g_fa_sx = 0.0f, g_fa_sy = 0.0f;
int g_fa_rounds = 8, g_fa_pre_wait = 45, g_fa_max_frames = 900, g_fa_period = 20, g_fa_hold = 3;
int g_fa_stage = 0, g_fa_timer = 0, g_fa_left = 0, g_fa_clicks = 0, g_fa_cd = 0;
int g_fa_executed = 0, g_fa_attempts = 0, g_fa_still_ok = 0;
int32_t g_fa_marker_id = 0;
float g_fa_marker_x = 0.0f, g_fa_marker_y = 0.0f, g_fa_lastx = 0.0f, g_fa_lasty = 0.0f;
// Guard: before executing a marker, any awake enemy within guard_radius of it
// is knocked down first (an enemy standing next to the execution interrupts it
// and kills the hidden player, s303). Sleepers 229/230 are ignored until woken.
float g_fa_guard_radius = 100.0f;
int g_fa_guard_count = 0;
// Guard anti-loop: a guard target that ended in "hunt miss" is not re-picked for
// the next few guard dispatches (s338: 100784 at 12.3 px from the safe point
// absorbed 10+ guard rounds with `hunt miss swings=2`, the markers expired).
int32_t g_fa_guard_skip_id = 0;
int g_fa_guard_skip_left = 0;
// Guard alert zone (s347): a 170 runner just outside guard_radius is not
// teleported to (that caused the s344 guard cascade at radius 200); instead the
// execution is held for up to FA_ALERT_MAX frames so the runner enters
// guard_radius and the normal guard hunt knocks it down.
int32_t g_fa_alert_marker_id = 0;
int g_fa_alert_left = 0;
int32_t g_fa_alert_last_id = 0;
float g_fa_alert_last_d = 0.0f;
constexpr int FA_ALERT_MAX = 20;
constexpr float FA_ALERT_PAD = 50.0f;

// aimto / aimenemy state: closed-loop servo of the in-game aim cursor (obj=38).
// The game applies raw mouse deltas with 1-2 frames of latency, so we inject one
// corrected delta, wait for the snapshot cursor to settle, then re-measure.
bool g_aim_active = false;
bool g_aim_track_enemy = false;
int32_t g_aim_obj = -1, g_aim_par = -1, g_aim_id = 0;
float g_aim_tx = 0.0f, g_aim_ty = 0.0f, g_aim_tol = 4.0f;
int g_aim_left = 0, g_aim_total = 0, g_aim_settle = 0, g_aim_on_frames = 0;
float g_aim_last_cx = 0.0f, g_aim_last_cy = 0.0f;

// Raw mouse gain measured on live HotlineMiami2.exe (cursor obj=38 world px per unit).
constexpr double kRawAimXPerUnit = 0.577;
constexpr double kRawAimYPerUnit = 0.562;

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
    return s;
}

void qa_log(const std::string& text) {
    HM2_LOG_INFO("QA", text);
}

uint16_t vk_from_name(const std::string& name) {
    const std::string n = lower(name);
    if (n.size() == 1) {
        const char c = static_cast<char>(::toupper(static_cast<unsigned char>(n[0])));
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return static_cast<uint16_t>(c);
    }
    if (n == "space") return VK_SPACE;
    if (n == "enter" || n == "return") return VK_RETURN;
    if (n == "esc" || n == "escape") return VK_ESCAPE;
    // RawInput delivers generic VK_SHIFT/VK_CONTROL/VK_MENU for modifier keys;
    // the left/right side is encoded in MakeCode (0x2A, 0x1D, 0x38).
    if (n == "shift" || n == "lshift") return VK_SHIFT;
    if (n == "rshift") return VK_SHIFT;
    if (n == "ctrl" || n == "lctrl") return VK_CONTROL;
    if (n == "rctrl") return VK_CONTROL;
    if (n == "alt" || n == "lalt") return VK_MENU;
    if (n == "tab") return VK_TAB;
    if (n == "back" || n == "backspace") return VK_BACK;
    if (n == "up") return VK_UP;
    if (n == "down") return VK_DOWN;
    if (n == "left") return VK_LEFT;
    if (n == "right") return VK_RIGHT;
    if (n == "del" || n == "delete") return VK_DELETE;
    if (n == "ins" || n == "insert") return VK_INSERT;
    if (n == "home") return VK_HOME;
    if (n == "end") return VK_END;
    if (n == "pgup") return VK_PRIOR;
    if (n == "pgdn") return VK_NEXT;
    if (n.size() >= 2 && n[0] == 'f') {
        const int f = std::atoi(n.c_str() + 1);
        if (f >= 1 && f <= 12) return static_cast<uint16_t>(VK_F1 + f - 1);
    }
    return 0;
}

bool load_script() {
    std::ifstream in(g_path);
    if (!in) {
        HM2_LOG_ERR("QA", "Could not open script: " + g_path);
        g_done = true;
        return false;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] == '#') continue;
        Instruction ins;
        ins.raw = line;
        std::istringstream ss(line);
        ss >> ins.op;
        ins.op = lower(ins.op);
        std::string tok;
        while (ss >> tok) ins.args.push_back(tok);
        g_code.push_back(std::move(ins));
    }
    char buf[160];
    std::snprintf(buf, sizeof(buf), "Script loaded: %zu instructions from %s", g_code.size(), g_path.c_str());
    qa_log(buf);
    return true;
}

void walk_set_held(uint8_t want) {
    const uint8_t diff = g_walk_held ^ want;
    if (diff & 1) ui::inject_raw_key('A', (want & 1) != 0);
    if (diff & 2) ui::inject_raw_key('D', (want & 2) != 0);
    if (diff & 4) ui::inject_raw_key('W', (want & 4) != 0);
    if (diff & 8) ui::inject_raw_key('S', (want & 8) != 0);
    g_walk_held = want;
}

void walk_step() {
    if (!g_walk_active) return;
    const auto& snap = get_latest_game_snapshot();
    if (!snap.valid || !snap.local_player.found || g_walk_left <= 0) {
        walk_set_held(0);
        g_walk_active = false;
        ++g_pc;
        return;
    }
    const float dx = g_walk_tx - snap.local_player.x;
    const float dy = g_walk_ty - snap.local_player.y;
    if (std::fabs(dx) <= 6.0f && std::fabs(dy) <= 6.0f) {
        walk_set_held(0);
        g_walk_active = false;
        ++g_pc;
        return;
    }
    --g_walk_left;
    if (g_walk_left <= 0) {
        char b[128];
        std::snprintf(b, sizeof(b), "walkto TIMEOUT player=(%.1f,%.1f) target=(%.1f,%.1f)",
                      snap.local_player.x, snap.local_player.y, g_walk_tx, g_walk_ty);
        qa_log(b);
        walk_set_held(0);
        g_walk_active = false;
        ++g_pc;
        return;
    }
    uint8_t want = 0;
    if (dx < -6.0f) want |= 1; else if (dx > 6.0f) want |= 2;
    if (dy < -6.0f) want |= 4; else if (dy > 6.0f) want |= 8;
    walk_set_held(want);
}

// Inject one corrected raw mouse delta toward (tx, ty). Returns true if the
// cursor was already within tol. Caller must wait a few frames before the next call.
bool servo_aim_once(const game::GameSnapshot& snap, float tx, float ty, float tol, float& out_err) {
    const float cx = snap.cursor_found ? snap.cursor_x : snap.local_player.x + 64.0f;
    const float cy = snap.cursor_found ? snap.cursor_y : snap.local_player.y;
    const float ex = tx - cx, ey = ty - cy;
    out_err = std::sqrt(ex * ex + ey * ey);
    if (std::fabs(ex) <= tol && std::fabs(ey) <= tol) return true;
    int dx = static_cast<int>(std::lround(static_cast<double>(ex) / kRawAimXPerUnit));
    int dy = static_cast<int>(std::lround(static_cast<double>(ey) / kRawAimYPerUnit));
    if (dx > 3000) dx = 3000; else if (dx < -3000) dx = -3000;
    if (dy > 3000) dy = 3000; else if (dy < -3000) dy = -3000;
    if (dx != 0 || dy != 0) ui::inject_raw_mouse_move(dx, dy);
    return false;
}

void aim_step() {
    if (!g_aim_active) return;
    const auto& snap = get_latest_game_snapshot();
    if (!snap.valid || !snap.local_player.found || g_aim_left <= 0) {
        char b[192];
        std::snprintf(b, sizeof(b), "aim end mode=%s frames_used=%d cur=(%.1f,%.1f) target=(%.1f,%.1f)",
                      g_aim_track_enemy ? "enemy" : "point", g_aim_total - g_aim_left,
                      snap.cursor_x, snap.cursor_y, g_aim_tx, g_aim_ty);
        qa_log(b);
        g_aim_active = false;
        ++g_pc;
        return;
    }
    --g_aim_left;
    if (g_aim_settle > 0) { --g_aim_settle; return; }
    float tx = g_aim_tx, ty = g_aim_ty;
    if (g_aim_track_enemy) {
        game::ActiveInstance tgt{};
        if (!game::find_nearest_active(g_aim_obj, g_aim_par, snap.local_player.x, snap.local_player.y, tgt,
                                       1.0e9f, g_aim_id)) {
            char b[160];
            std::snprintf(b, sizeof(b), "aim enemy lost frames_used=%d cur=(%.1f,%.1f)",
                          g_aim_total - g_aim_left, snap.cursor_x, snap.cursor_y);
            qa_log(b);
            g_aim_active = false;
            ++g_pc;
            return;
        }
        tx = tgt.x; ty = tgt.y;
        g_aim_tx = tx; g_aim_ty = ty;
    }
    float err = 0.0f;
    const bool on_target = servo_aim_once(snap, tx, ty, g_aim_tol, err);
    g_aim_last_cx = snap.cursor_x;
    g_aim_last_cy = snap.cursor_y;
    const int elapsed = g_aim_total - g_aim_left;
    if (elapsed <= 1 || elapsed % 20 == 0) {
        char tb[192];
        std::snprintf(tb, sizeof(tb), "aim tick=%d cur=(%.1f,%.1f) target=(%.1f,%.1f) err=%.1f on=%d settle=%d",
                      elapsed, snap.cursor_x, snap.cursor_y, tx, ty, err, on_target ? 1 : 0, g_aim_settle);
        qa_log(tb);
    }
    if (on_target) {
        // Stay put for a few frames so the game observes the cursor on target, then finish.
        ++g_aim_on_frames;
        if (g_aim_on_frames >= 6) {
            char b[192];
            std::snprintf(b, sizeof(b), "aim converged mode=%s frames_used=%d cur=(%.1f,%.1f) err=%.1f",
                          g_aim_track_enemy ? "enemy" : "point", elapsed,
                          snap.cursor_x, snap.cursor_y, err);
            qa_log(b);
            g_aim_active = false;
            ++g_pc;
            return;
        }
        g_aim_settle = 1;
    } else {
        g_aim_on_frames = 0;
        g_aim_settle = 3;
    }
}

void still_step() {
    if (!g_still_active) return;
    const auto& snap = get_latest_game_snapshot();
    const float px = snap.local_player.found ? snap.local_player.x : snap.cursor_x;
    const float py = snap.local_player.found ? snap.local_player.y : snap.cursor_y;
    game::ActiveInstance tgt{};
    if (!snap.valid || g_still_left <= 0 ||
        !game::find_nearest_active(g_still_obj, g_still_par, px, py, tgt, 1.0e9f, g_still_id)) {
        char b[192];
        std::snprintf(b, sizeof(b), "waitstill TIMEOUT obj=%d par=%d frames=%d ok=%d",
                      g_still_obj, g_still_par, g_still_total - g_still_left, g_still_ok);
        qa_log(b);
        g_still_active = false;
        return;
    }
    --g_still_left;
    if (!g_still_has) {
        g_still_has = true; g_still_ok = 0; g_still_lastx = tgt.x; g_still_lasty = tgt.y;
    } else if (std::fabs(tgt.x - g_still_lastx) <= 0.2f && std::fabs(tgt.y - g_still_lasty) <= 0.2f) {
        ++g_still_ok;
    } else {
        g_still_ok = 0; g_still_lastx = tgt.x; g_still_lasty = tgt.y;
    }
    if (g_still_ok >= g_still_need) {
        char b[224];
        std::snprintf(b, sizeof(b), "waitstill done tgt(obj=%d,par=%d,id=%d) pos=(%.2f,%.2f) frames=%d",
                      tgt.object_index, tgt.parent_index, tgt.instance_id, tgt.x, tgt.y,
                      g_still_total - g_still_left);
        qa_log(b);
        g_still_active = false;
        return;
    }
}

void finisher_step() {
    if (!g_fin_active) return;
    const auto& snap = get_latest_game_snapshot();
    if (snap.valid && snap.local_player.found) {
        const int used = g_fin_total - g_fin_left;
        const int pobj = snap.local_player.object_index;
        char b[256];
        std::snprintf(b, sizeof(b), "finisher done frames=%d clicks=%d pobj=%d pos=(%.1f,%.1f)",
                      used, g_fin_clicks, pobj, snap.local_player.x, snap.local_player.y);
        qa_log(b);
        if (pobj != game::OBJ_PLAYER_DEAD) {
            const bool ok = game::warp_local_player(g_fin_sx, g_fin_sy);
            std::snprintf(b, sizeof(b), "finisher safe warp -> (%.1f,%.1f) ok=%d", g_fin_sx, g_fin_sy, ok ? 1 : 0);
            qa_log(b);
        }
        g_fin_active = false;
        ++g_pc;
        return;
    }
    if (g_fin_left <= 0) {
        char b[192];
        std::snprintf(b, sizeof(b), "finisher TIMEOUT frames=%d clicks=%d pobj=%d",
                      g_fin_total, g_fin_clicks, snap.local_player.object_index);
        qa_log(b);
        g_fin_active = false;
        ++g_pc;
        return;
    }
    --g_fin_left;
    if (g_fin_cd > 0) { --g_fin_cd; return; }
    game::ActiveInstance actor{};
    const float fx = snap.cursor_found ? snap.cursor_x : 0.0f;
    const float fy = snap.cursor_found ? snap.cursor_y : 0.0f;
    const bool found = game::find_nearest_active(189, 1071, fx, fy, actor, 1.0e9f, 0);
    if (found) game::warp_cursor(actor.x, actor.y);
    ui::inject_raw_mouse_button(0, true);
    g_click_releases.push_back({0, g_fin_hold < 1 ? 1 : g_fin_hold, false, -1, -1});
    ++g_fin_clicks;
    g_fin_cd = g_fin_period > 0 ? g_fin_period : 1;
    char b[224];
    std::snprintf(b, sizeof(b), "finisher click=%d frame=%d actor=%d pos=(%.1f,%.1f) cur=(%.1f,%.1f)",
                  g_fin_clicks, g_fin_total - g_fin_left, found ? 1 : 0,
                  found ? actor.x : 0.0f, found ? actor.y : 0.0f,
                  snap.cursor_x, snap.cursor_y);
    qa_log(b);
}

void hunt_step() {
    if (!g_hunt_active) return;
    auto end_hunt = [&]() {
        g_hunt_active = false;
        g_hunt_backoffs = 0;
        g_hunt_warp_snap = 0;
        g_hunt_cur_probe_snap = 0;
        g_hunt_cur_probe_kind = 0;
        g_hunt_first_seen = false;
        g_hunt_moving = false;
        g_hunt_prev_valid = false;
        g_hunt_prev_snap = 0;
        g_hunt_radial_v = 0.0f;
        g_hunt_gate_used = 0;
        g_hunt_post_swing = 0;
        if (g_hunt_sub) {
            g_hunt_sub = false;
            if (g_hunt_last_miss) {
                g_fa_guard_skip_id = g_hunt_swung_id;
                g_fa_guard_skip_left = 3;
            }
            g_hunt_last_miss = false;
            g_fa_stage = 0;
            g_fa_timer = 6;
        } else {
            g_hunt_last_miss = false;
            ++g_pc;
        }
    };
    const auto& snap = get_latest_game_snapshot();
    const int elapsed = g_hunt_total - g_hunt_left;
    if (!snap.valid || !snap.local_player.found) {
        char b[192];
        std::snprintf(b, sizeof(b), "hunt end player_absent swings=%d frames=%d", g_hunt_swings, elapsed);
        qa_log(b);
        end_hunt();
        return;
    }
    if (snap.local_player.object_index == game::OBJ_PLAYER_DEAD) {
        char b[192];
        std::snprintf(b, sizeof(b), "hunt end player_dead swings=%d frames=%d pos=(%.1f,%.1f)",
                      g_hunt_swings, elapsed, snap.local_player.x, snap.local_player.y);
        qa_log(b);
        end_hunt();
        return;
    }
    if (g_hunt_left <= 0) {
        char b[192];
        std::snprintf(b, sizeof(b), "hunt TIMEOUT swings=%d warps=%d frames=%d", g_hunt_swings, g_hunt_warps, elapsed);
        qa_log(b);
        end_hunt();
        return;
    }
    --g_hunt_left;
    if (g_hunt_cooldown > 0) --g_hunt_cooldown;
    game::ActiveInstance tgt{};
    const int32_t want_id = (g_hunt_id != 0) ? g_hunt_id : g_hunt_lock_id;
    if (!game::find_nearest_active(g_hunt_obj, g_hunt_par, snap.local_player.x, snap.local_player.y, tgt,
                                   1.0e9f, want_id)) {
        char b[224];
        std::snprintf(b, sizeof(b), "hunt done hit=%d swings=%d warps=%d frames_used=%d",
                      (g_hunt_swings > 0 || g_hunt_verify_left > 0) ? 1 : 0, g_hunt_swings, g_hunt_warps, elapsed);
        qa_log(b);
        end_hunt();
        return;
    }
    if (g_hunt_id == 0 && g_hunt_lock_id == 0) g_hunt_lock_id = tgt.instance_id;
    // QA cur probes (s351c, logging only): on the first snapshot taken after a
    // warp_cursor() frame, log where the engine-side obj=38 cursor ended up.
    // warp_cursor writes the node directly; whether the next GML step keeps it
    // or recomputes world cursor from OS cursor + camera decides if a fresh
    // snapshot cursor gate is usable at all.
    if (g_hunt_cur_probe_snap != 0 && snap.seq != g_hunt_cur_probe_snap) {
        const float ocx = snap.cursor_found ? snap.cursor_x : 0.0f;
        const float ocy = snap.cursor_found ? snap.cursor_y : 0.0f;
        const float odx = tgt.x - ocx, ody = tgt.y - ocy;
        char pb[288];
        std::snprintf(pb, sizeof(pb),
                      "hunt cur op=%s_next warp_snap=%u snap=%u ds=%u found=%d cur=(%.1f,%.1f) tgt=(%.1f,%.1f) off=%.1f ppos=(%.1f,%.1f)",
                      g_hunt_cur_probe_kind == 1 ? "warp" : g_hunt_cur_probe_kind == 2 ? "backoff" : "swing",
                      g_hunt_cur_probe_snap, snap.seq, snap.seq - g_hunt_cur_probe_snap,
                      snap.cursor_found ? 1 : 0, ocx, ocy, tgt.x, tgt.y, std::sqrt(odx * odx + ody * ody),
                      snap.local_player.x, snap.local_player.y);
        qa_log(pb);
        g_hunt_cur_probe_snap = 0;
        g_hunt_cur_probe_kind = 0;
    }
    // Log the cursor state (from the current snapshot, i.e. BEFORE this
    // frame's warp_cursor takes effect) and arm the next-frame probe.
    auto log_cur_op = [&](const char* kind, int kind_id) {
        const float ocx = snap.cursor_found ? snap.cursor_x : 0.0f;
        const float ocy = snap.cursor_found ? snap.cursor_y : 0.0f;
        const float odx = tgt.x - ocx, ody = tgt.y - ocy;
        const uint32_t since = (g_hunt_warp_snap != 0 && snap.seq >= g_hunt_warp_snap)
                                   ? snap.seq - g_hunt_warp_snap : 0;
        char pb[288];
        std::snprintf(pb, sizeof(pb),
                      "hunt cur op=%s snap=%u prev_warp_snap=%u since_prev=%u found=%d cur=(%.1f,%.1f) tgt=(%.1f,%.1f) off=%.1f ppos=(%.1f,%.1f)",
                      kind, snap.seq, g_hunt_warp_snap, since, snap.cursor_found ? 1 : 0,
                      ocx, ocy, tgt.x, tgt.y, std::sqrt(odx * odx + ody * ody),
                      snap.local_player.x, snap.local_player.y);
        qa_log(pb);
        g_hunt_warp_snap = snap.seq;
        g_hunt_cur_probe_snap = snap.seq;
        g_hunt_cur_probe_kind = kind_id;
    };
    if (g_hunt_verify_left > 0) {
        // A swing was thrown; verify THE swung target (not just "any target
        // matching the wildcard filter") left the active list.
        game::ActiveInstance v{};
        if (!game::find_nearest_active(g_hunt_obj, g_hunt_par, snap.local_player.x, snap.local_player.y, v,
                                       1.0e9f, g_hunt_swung_id)) {
            char b[224];
            std::snprintf(b, sizeof(b), "hunt hit=1 swings=%d swung_id=%d warps=%d frames_used=%d",
                          g_hunt_swings, g_hunt_swung_id, g_hunt_warps, elapsed);
            qa_log(b);
            end_hunt();
            return;
        }
        --g_hunt_verify_left;
        if (g_hunt_verify_left <= 0) {
            char b[224];
            std::snprintf(b, sizeof(b), "hunt miss swings=%d tgt(obj=%d,par=%d,id=%d) pos=(%.1f,%.1f)",
                          g_hunt_swings, v.object_index, v.parent_index, v.instance_id, v.x, v.y);
            qa_log(b);
            g_hunt_last_miss = true;
            end_hunt();
            return;
        }
        return;
    }
    const float cx = snap.cursor_found ? snap.cursor_x : snap.local_player.x + 64.0f;
    const float cy = snap.cursor_found ? snap.cursor_y : snap.local_player.y;
    const float ddx = tgt.x - snap.local_player.x;
    const float ddy = tgt.y - snap.local_player.y;
    const float dist = std::sqrt(ddx * ddx + ddy * ddy);
    // Moving-target tracker (gate-v4, s351g): displacement from the first
    // position the hunt saw (any obj) enables the guard lead flow; radial
    // speed (px/frame, + = away from the player) feeds the lead and selects
    // the blind path for approaching targets.
    if (!g_hunt_first_seen) {
        g_hunt_first_seen = true;
        g_hunt_first_tx = tgt.x;
        g_hunt_first_ty = tgt.y;
    } else if (!g_hunt_moving) {
        const float mdx = tgt.x - g_hunt_first_tx, mdy = tgt.y - g_hunt_first_ty;
        // 186 flips to the gate flow after 1.0 px (kHuntMoveDistCrawler):
        // s351g2 101061 displaced 1.56 px and was still classified static.
        if (hunt_target_moving(tgt.object_index, std::sqrt(mdx * mdx + mdy * mdy))) {
            g_hunt_moving = true;
            // The warp that ran while it still looked static set snapped=4
            // (s349d client 186 101061: blind swing at 7.0, off 64.9). Once
            // moving, the cursor is judged fresh.
            g_hunt_cursor_snapped = 0;
        }
    }
    if (g_hunt_prev_valid) {
        const uint32_t ps = (snap.seq >= g_hunt_prev_snap) ? snap.seq - g_hunt_prev_snap : 0;
        if (ps >= 1 && ps <= 4 && dist > 0.5f) {
            const float prx = (tgt.x - g_hunt_prev_tx) * ddx / dist + (tgt.y - g_hunt_prev_ty) * ddy / dist;
            g_hunt_radial_v = prx / static_cast<float>(ps);
        }
    }
    g_hunt_prev_valid = true;
    g_hunt_prev_tx = tgt.x;
    g_hunt_prev_ty = tgt.y;
    g_hunt_prev_snap = snap.seq;
    if (g_hunt_post_swing > 0) {
        // Post-swing grace: the hit lands on the next game frame; a backoff or
        // re-warp before that cancels the pending hit (s351f 101058 swing
        // dist 11.5 off 2.8 -> backoff 1 frame later -> whiff). The target-gone
        // check at the top of the next step still reports "hunt done hit=1".
        // No servo inject here either: the snapshot cursor is not driving
        // this swing.
        --g_hunt_post_swing;
        return;
    }
    if (g_hunt_settle_left > 0) {
        // Warp settle frames: skip the cursor/servo block entirely (gate-v4.2.2).
        // servo_aim_once on a settle frame injected a raw-move from the stale
        // post-warp cursor while the step returned anyway.
        --g_hunt_settle_left;
        if (elapsed == 1 || elapsed % 8 == 0) {
            char tb[224];
            std::snprintf(tb, sizeof(tb), "hunt tick=%d tgt(id=%d) pos=(%.1f,%.1f) dist=%.1f ppos=(%.1f,%.1f) settle=%d on=%d",
                          elapsed, tgt.instance_id, tgt.x, tgt.y, dist, snap.local_player.x, snap.local_player.y,
                          g_hunt_settle_left, 0);
            qa_log(tb);
        }
        return;
    }
    // Moving guard targets (gate-v4.2.2; see hunt_math.hpp): lead the warp by
    // the radial speed per object; approaching targets click blind on the first
    // dist_ok frame (settle 0, no cursor wait, no servo raw-move inject);
    // fleeing/sideways melee targets get kHuntGateFleeingBudget wait frames and
    // an 8 px on-target tolerance (s351g 184 101056: off 5.2 missed the 5 px
    // tol, servo then threw the cursor to 57 px and the click landed 62 ms
    // late); 186 waits 0 frames and clicks blind on the first dist_ok frame
    // with click_d = clamp(7.5 - v, 6.5, 8.0).
    const bool gate_tgt = g_hunt_sub && g_hunt_moving;
    const bool gate_approach = gate_tgt && hunt_is_approach(g_hunt_radial_v);
    const float gate_max_dist = hunt_moving_max_swing_dist(tgt.object_index);
    bool on_target = false;
    bool blind_now = false;
    if (gate_approach) {
        // Blind: warp_cursor(tgt) + click in the same frame; servo_aim_once is
        // not called (its raw-move inject on the click frame was the off<=5
        // whiff class) and cursor_snapped is not needed.
        on_target = true;
        blind_now = true;
    } else if (gate_tgt) {
        const float off_cur = std::sqrt((tgt.x - cx) * (tgt.x - cx) + (tgt.y - cy) * (tgt.y - cy));
        const int gate_budget_pre = hunt_gate_wait_budget(g_hunt_radial_v, dist, tgt.object_index);
        if (hunt_gate_on_target(off_cur)) {
            on_target = true;
            g_hunt_aim_settle = 0;
        } else if (g_hunt_aim_settle > 0) {
            --g_hunt_aim_settle;
            on_target = hunt_gate_on_target(off_cur);
        } else if (gate_budget_pre > 0 && g_hunt_gate_used < gate_budget_pre) {
            float err = 0.0f;
            on_target = servo_aim_once(snap, tgt.x, tgt.y, kHuntGateOnTol, err);
            if (!on_target) g_hunt_aim_settle = 1;
        } else {
            on_target = false;
        }
    } else if (g_hunt_cursor_snapped > 0) {
        // warp_cursor() put the cursor exactly on the target; the QA snapshot
        // cursor lags behind, so do not let servo_aim_once misread it (s322:
        // 186 outran the stale on_target check for 12 frames and killed us).
        --g_hunt_cursor_snapped;
        on_target = true;
        blind_now = true;
    } else if (g_hunt_aim_settle > 0) {
        --g_hunt_aim_settle;
        on_target = (std::fabs(tgt.x - cx) <= g_hunt_tol && std::fabs(tgt.y - cy) <= g_hunt_tol);
    } else {
        float err = 0.0f;
        on_target = servo_aim_once(snap, tgt.x, tgt.y, g_hunt_tol, err);
        if (!on_target) g_hunt_aim_settle = 1;
    }
    // Do not warp again while the cursor is still snapped onto the target from
    // the previous warp (g_hunt_cursor_snapped > 0): the settle is already
    // running and the swing fires on settle+1. Without this guard a fast target
    // that stays just outside hunt_warp_trigger (s343 guard-hunt on 186: dist
    // 7.0 > trigger 5.5 for standoff 4) re-warps every ~2 frames forever and
    // never reaches the swing branch.
    // Static 186 warps land at 7.5 (kHuntStaticStandoffCrawler) instead of the
    // script standoff 4.0; the trigger must use the same standoff or the warp
    // re-fires every settle (7.5 > 4.0 + 1.5 trigger).
    const float static_standoff = hunt_static_standoff(tgt.object_index, g_hunt_standoff);
    const bool need_warp = gate_tgt ? (dist > gate_max_dist)
                                    : hunt_needs_warp(dist, g_hunt_range, static_standoff);
    if (hunt_may_rewarp(g_hunt_cursor_snapped) && need_warp) {
        // Pre-aim before committing to the teleport: the click fires right after
        // the settle window, so the cursor must already sit on the target (a dog
        // kills the player about 16 frames after a close warp, s303).
        // Guard hunts cap it at 2 frames (s351: f947 guard=2 on the woken 230
        // at 85 px, 142 px/s, spent 30 frames here, never warped and died;
        // guard=1 burned 45 frames while the 170 closed in). warp_cursor on
        // the warp frame lands the hit without pre-aim (backoff branch).
        // Moving guard targets skip the pre-aim wait entirely (gate-v4): the
        // lead was computed for the current radial speed, 2 extra frames make
        // it stale (s351f 101058 warp1 waited 2 frames before teleporting).
        if (!gate_tgt && !on_target && g_hunt_aim_wait < hunt_aim_cap(g_hunt_sub)) {
            ++g_hunt_aim_wait;
            return;
        }
        float ux = g_hunt_beyond ? (tgt.x - snap.local_player.x) : (snap.local_player.x - tgt.x);
        float uy = g_hunt_beyond ? (tgt.y - snap.local_player.y) : (snap.local_player.y - tgt.y);
        const float ul = std::sqrt(ux * ux + uy * uy);
        if (ul < 0.5f) { ux = -1.0f; uy = 0.0f; } else { ux /= ul; uy /= ul; }
        const float dest_standoff = gate_tgt ? hunt_lead_standoff(tgt.object_index, g_hunt_radial_v)
                                             : static_standoff;
        const float nx = tgt.x + ux * dest_standoff;
        const float ny = tgt.y + uy * dest_standoff;
        const bool ok = game::warp_local_player(nx, ny);
        // The camera jump after the warp displaces the world cursor (s318:
        // cur=(507.6,342.5) while the target was at (507.5,399.6)), so the
        // servo aim needed ~8 extra frames and the enemy's swing landed first.
        // Put the cursor straight back on the target to swing at settle+1.
        game::warp_cursor(tgt.x, tgt.y);
        log_cur_op("warp", 1);
        ++g_hunt_warps;
        // The crawler 186 shoots back within ~5 frames of a close warp (s320:
        // warp2 at frame 64, player_dead at frame 69 before the 9-frame settle
        // ended), and 186 always keeps settle 1 while moving. An approaching
        // gate melee target (radial_v < -0.5) settles 0: warp at F, blind click
        // at F+1 (~13-14 px), hit at F+2 (~10-11 px). With settle 1 the click
        // lands at F+2 at ~10 and the hit frame at ~7 (whiff; s349d Host 200653
        // 9.5 -> 6.7, client 101058 10.0 -> dead one frame later).
        int settle = g_hunt_settle_need;
        if (tgt.object_index == 186 && g_hunt_settle_need > 1) settle = 1;
        if (gate_approach && tgt.object_index != 186) settle = 0;
        g_hunt_settle_left = settle;
        g_hunt_aim_settle = 0;
        g_hunt_aim_wait = 0;
        // Moving guard targets: do not force on_target through the blind
        // cursor_snapped window (the OS cursor is 30-80 px off after the warp);
        // servo_aim_once on the fresh snapshots drives the cursor onto the
        // target and the swing waits for on_target. Approaching ones go blind
        // (gate_approach), so the flag is irrelevant for them. 186 is never
        // blind-snapped (gate-v4.2.2): s351g2 101061 was static on the warp
        // frame, snapped=2 blocked the re-warp and forced a blind swing at
        // 11.5 px after it started to flee (moving flag flips only after
        // > 2.5 px of displacement).
        g_hunt_cursor_snapped = (gate_tgt || tgt.object_index == 186) ? 0 : 4;
        g_hunt_gate_used = 0;
        // g_hunt_backoffs is a per-hunt budget (max 2) and is not reset here.
        char b[256];
        std::snprintf(b, sizeof(b), "hunt warp=%d tgt(obj=%d,par=%d,id=%d) pos=(%.1f,%.1f) -> (%.1f,%.1f) dist=%.1f settle=%d ok=%d",
                      g_hunt_warps, tgt.object_index, tgt.parent_index, tgt.instance_id, tgt.x, tgt.y, nx, ny, dist,
                      settle, ok ? 1 : 0);
        qa_log(b);
        return;
    }
    // Approach melee clicks under 12.6 px whiff (s351g partial 200777 click
    // 12.5 MISS vs 101058 click 13.0 HIT): treat as too close -> backoff to
    // 14+|v| (the next frame starts ~14 px out) and click there.
    const bool too_close = hunt_swing_too_close(dist, tgt.object_index) ||
        (gate_approach && hunt_gate_approach_too_close(dist, tgt.object_index));
    const bool backoff_allowed = too_close &&
        (g_hunt_backoffs < 1 ||
         (g_hunt_backoffs < 2 &&
          (gate_tgt || (g_hunt_sub && dist < hunt_relaxed_floor(true, tgt.object_index)))));
    if (backoff_allowed) {
        // Too close: a melee swing whiffs under ~9.4 px on a moving target
        // (s344 6.0, s346 5.6, s348 7.8, s349d 8.2; hits land at 9.4-13.0).
        // The regular warp trigger does not fire here because the target is
        // already inside it, so back off to a safe standoff and click next
        // frame. An approaching moving target backs off to 14+|v| (cap 22):
        // s349d Host 200653 backed off to 14 at v=-2.7 and was at 5.7-5.8 on
        // the next frames; at 17 the next frame starts ~14 px out. Crawler
        // 186 backs off to 10 px (confirmed hit at 8.5, whiff 5.6; 10 leaves
        // room for its ~1.5 px/frame crawl).
        float ux = snap.local_player.x - tgt.x;
        float uy = snap.local_player.y - tgt.y;
        const float ul = std::sqrt(ux * ux + uy * uy);
        if (ul < 0.5f) { ux = 1.0f; uy = 0.0f; } else { ux /= ul; uy /= ul; }
        const float back = hunt_backoff_dist_for(tgt.object_index, g_hunt_radial_v, gate_tgt);
        const float nx = tgt.x + ux * back;
        const float ny = tgt.y + uy * back;
        const bool ok = game::warp_local_player(nx, ny);
        game::warp_cursor(tgt.x, tgt.y);
        log_cur_op("backoff", 2);
        ++g_hunt_warps;
        // 186 never blind-snaps after a backoff either (gate-v4.2.2): it aims
        // through the snapshot cursor / gate flow like a moving gate target.
        g_hunt_cursor_snapped = (gate_tgt || tgt.object_index == 186) ? 0 : 2;
        g_hunt_aim_settle = 0;
        g_hunt_gate_used = 0;
        // gate-v4.2: after a backoff the next frame must be able to click
        // (s351g 200777: the 8-frame guard cooldown burned the post-backoff
        // window 13.5/13.7 px and the click landed at 10.8 -> whiff). Guard
        // holds are 3 frames, so the button release lands on the backoff frame
        // or earlier.
        g_hunt_cooldown = 0;
        ++g_hunt_backoffs;
        char b[256];
        std::snprintf(b, sizeof(b), "hunt backoff=%d tgt(obj=%d,par=%d,id=%d) pos=(%.1f,%.1f) -> (%.1f,%.1f) dist=%.1f back=%.1f ok=%d",
                      g_hunt_warps, tgt.object_index, tgt.parent_index, tgt.instance_id, tgt.x, tgt.y, nx, ny, dist,
                      back, ok ? 1 : 0);
        qa_log(b);
        return;
    }
    // Note: a swing gate on the current snapshot cursor (cx,cy) is WRONG for
    // static targets: in the swing frame it is the cursor from before
    // warp_cursor (1-2 frames of lag): 26/29 hits in s344/s346/s348 had cur_off
    // 39-302 px. It applies only to moving guard targets (gate_tgt), where
    // the snapshot cursor is fresh (cursor_snapped=0, servo on every snapshot).
    // Static guard targets: after a backoff the floor is relaxed (guard melee
    // 6.0, regular 9.0, crawler 5.0) so a slow target sitting just under 9.4
    // does not stall the swing; the relaxed swing is still capped at range.
    // Moving gate targets never swing relaxed (s349d Host 200653 clicked at
    // 8.2 under floor 6.0 and whiffed at 5.8): hunt_swing_ok only, capped at
    // gate_max_dist.
    const bool relaxed_ok = g_hunt_backoffs > 0 && !gate_tgt &&
        dist >= hunt_relaxed_floor(g_hunt_sub, tgt.object_index) && dist <= g_hunt_range;
    const float gate_off = std::sqrt((tgt.x - cx) * (tgt.x - cx) + (tgt.y - cy) * (tgt.y - cy));
    bool dist_ok = hunt_swing_ok(dist, g_hunt_range, tgt.object_index) || relaxed_ok;
    if (tgt.object_index == 186 && !gate_tgt && dist > hunt_moving_max_swing_dist(186)) {
        // 186 that already drifted past the 8.0 moving window but is still
        // classified static (displacement <= 2.5 px): no blind swing at 11.5
        // (s351g2 101061) before the moving flag flips.
        dist_ok = false;
    }
    if (gate_tgt) {
        // gate-v4.2 per-object click window: min 9.4 general, 12.4 for 184
        // (s351g 101056 clicked at 11.0 and whiffed; hits 12.4-14.0; 12.3
        // was a miss), 6.5 for 186; approach melee floor 12.6 (200777 12.5
        // MISS); moving cap 14.5 / 13.5 / 8.0. For 186 the hit-frame distance
        // (click + radial_v: the hit lands one frame after the click, s351g
        // fleeing v=+1.5 click 7.0 -> hit-frame 8.5 whiffed twice) must stay
        // in [6.5, 8.15].
        if (dist > gate_max_dist) dist_ok = false;
        if (!hunt_gate_min_dist_ok(dist, tgt.object_index)) dist_ok = false;
        if (gate_approach && hunt_gate_approach_too_close(dist, tgt.object_index)) dist_ok = false;
        if (tgt.object_index == 186 && !hunt_crawler_hit_ok(dist, g_hunt_radial_v)) dist_ok = false;
    }
    bool gate_fallback = false;
    if (gate_tgt && dist_ok && g_hunt_cooldown <= 0 && !on_target) {
        // Wait for the servo to bring the fresh snapshot cursor onto the
        // target: fleeing/sideways melee targets get kHuntGateFleeingBudget = 2
        // frames, then fall back to the blind click; approaching targets and
        // 186 get 0 wait frames (click blind on the first dist_ok frame).
        const int gate_budget = hunt_gate_wait_budget(g_hunt_radial_v, dist, tgt.object_index);
        if (g_hunt_gate_used < gate_budget) {
            ++g_hunt_gate_used;
            char gb[288];
            std::snprintf(gb, sizeof(gb),
                          "hunt gate wait=%d off=%.1f dist=%.1f cur=(%.1f,%.1f) tgt=(%.1f,%.1f) ppos=(%.1f,%.1f) v=%.2f budget=%d",
                          g_hunt_gate_used, gate_off, dist, cx, cy, tgt.x, tgt.y,
                          snap.local_player.x, snap.local_player.y, g_hunt_radial_v, gate_budget);
            qa_log(gb);
        } else {
            gate_fallback = true;
            char gb[288];
            std::snprintf(gb, sizeof(gb),
                          "hunt gate fallback=%d off=%.1f dist=%.1f cur=(%.1f,%.1f) tgt=(%.1f,%.1f) ppos=(%.1f,%.1f) v=%.2f budget=%d",
                          g_hunt_gate_used, gate_off, dist, cx, cy, tgt.x, tgt.y,
                          snap.local_player.x, snap.local_player.y, g_hunt_radial_v, gate_budget);
            qa_log(gb);
        }
    }
    const bool swing_ready = g_hunt_cooldown <= 0 && dist_ok &&
        (gate_tgt ? (on_target || gate_fallback) : on_target);
    if (swing_ready) {
        if (gate_tgt) {
            char gb[320];
            std::snprintf(gb, sizeof(gb),
                          "hunt gate click wait=%d off=%.1f dist=%.1f cur=(%.1f,%.1f) tgt=(%.1f,%.1f) ppos=(%.1f,%.1f) v=%.2f blind=%d on=%d%s",
                          g_hunt_gate_used, gate_off, dist, cx, cy, tgt.x, tgt.y,
                          snap.local_player.x, snap.local_player.y, g_hunt_radial_v,
                          (blind_now || gate_fallback) ? 1 : 0, on_target ? 1 : 0,
                          gate_fallback ? " fallback=1" : "");
            qa_log(gb);
        }
        g_hunt_cursor_snapped = 0;
        g_hunt_gate_used = 0;
        const uint32_t prev_warp_snap = g_hunt_warp_snap;
        const uint32_t warp_delta = (prev_warp_snap != 0 && snap.seq >= prev_warp_snap)
                                        ? snap.seq - prev_warp_snap : 0;
        game::warp_cursor(tgt.x, tgt.y);
        log_cur_op("swing", 3);
        ui::inject_raw_mouse_button(0, true);
        // Guard hunts hold 3 frames (2 grace frames + release on the backoff
        // frame) and cool down 3 frames (was 8: 133 ms in solo, the whole
        // post-backoff window; s351g 200777).
        g_click_releases.push_back({0, g_hunt_sub ? 3 : 5, false, -1, -1});
        g_hunt_cooldown = g_hunt_sub ? 3 : 16;
        g_hunt_post_swing = kHuntPostSwingGrace;
        ++g_hunt_swings;
        g_hunt_swung_id = tgt.instance_id;
        char b[320];
        std::snprintf(b, sizeof(b), "hunt swing=%d tgt(obj=%d,par=%d,id=%d) pos=(%.1f,%.1f) dist=%.1f cur=(%.1f,%.1f) ppos=(%.1f,%.1f) snap=%u prev_warp_snap=%u wd=%u",
                      g_hunt_swings, tgt.object_index, tgt.parent_index, tgt.instance_id, tgt.x, tgt.y, dist, cx, cy,
                      snap.local_player.x, snap.local_player.y, snap.seq, prev_warp_snap, warp_delta);
        qa_log(b);
        // Verify window after the last allowed swing: 186 gets 8 frames instead
        // of 20 (186 shoots back from ~28 px ~13-14 frames after a close warp;
        // s351g2 101061 miss at 09.434 -> player_dead at 09.769 = 20 frames).
        if (g_hunt_max_swings > 0 && g_hunt_swings >= g_hunt_max_swings)
            g_hunt_verify_left = hunt_verify_frames(tgt.object_index);
    }
    if (elapsed == 1 || elapsed % 8 == 0) {
        char tb[256];
        std::snprintf(tb, sizeof(tb), "hunt tick=%d tgt(id=%d) pos=(%.1f,%.1f) dist=%.1f ppos=(%.1f,%.1f) cur=(%.1f,%.1f) on=%d sw=%d",
                      elapsed, tgt.instance_id, tgt.x, tgt.y, dist, snap.local_player.x, snap.local_player.y, cx, cy,
                      on_target ? 1 : 0, g_hunt_swings);
        qa_log(tb);
    }
}

void finishall_step() {
    if (!g_fa_active) return;
    const auto& snap = get_latest_game_snapshot();
    auto finish = [&](const char* why) {
        char b[192];
        std::snprintf(b, sizeof(b), "finishall done reason=%s executed=%d attempts=%d", why, g_fa_executed, g_fa_attempts);
        qa_log(b);
        g_fa_active = false;
        ++g_pc;
    };
    auto after_exec = [&](int pobj, const char* how) {
        char b[224];
        std::snprintf(b, sizeof(b), "finishall exec round=%d frames=%d clicks=%d pobj=%d how=%s",
                      g_fa_executed + 1, g_fa_max_frames - g_fa_left, g_fa_clicks, pobj, how);
        qa_log(b);
        if (pobj == game::OBJ_PLAYER_DEAD) { finish("player_dead"); return; }
        const bool ok = game::warp_local_player(g_fa_sx, g_fa_sy);
        char wb[160];
        std::snprintf(wb, sizeof(wb), "finishall safe warp -> (%.1f,%.1f) ok=%d", g_fa_sx, g_fa_sy, ok ? 1 : 0);
        qa_log(wb);
        ++g_fa_executed;
        if (g_fa_executed >= g_fa_rounds) { finish("rounds"); return; }
        g_fa_stage = 0;
        g_fa_timer = 10;
        g_fa_alert_marker_id = 0;
        g_fa_alert_left = 0;
        g_fa_alert_last_id = 0;
        g_fa_alert_last_d = 0.0f;
    };
    if (g_fa_stage == 5) {
        // EXEC: player hidden while the Space actor plays; tap LMB on the actor.
        if (!snap.valid) return;
        if (snap.local_player.found) {
            after_exec(snap.local_player.object_index, "clicks");
            return;
        }
        if (g_fa_left <= 0) {
            char b[192];
            std::snprintf(b, sizeof(b), "finishall TIMEOUT frames=%d clicks=%d executed=%d", g_fa_max_frames, g_fa_clicks, g_fa_executed);
            qa_log(b);
            g_fa_active = false;
            ++g_pc;
            return;
        }
        --g_fa_left;
        if (g_fa_cd > 0) { --g_fa_cd; return; }
        game::ActiveInstance actor{};
        const float fx = snap.cursor_found ? snap.cursor_x : 0.0f;
        const float fy = snap.cursor_found ? snap.cursor_y : 0.0f;
        const bool foundActor = game::find_nearest_active(189, 1071, fx, fy, actor, 1.0e9f, 0);
        if (foundActor) game::warp_cursor(actor.x, actor.y);
        ui::inject_raw_mouse_button(0, true);
        g_click_releases.push_back({0, g_fa_hold < 1 ? 1 : g_fa_hold, false, -1, -1});
        ++g_fa_clicks;
        g_fa_cd = g_fa_period > 0 ? g_fa_period : 1;
        char b[256];
        std::snprintf(b, sizeof(b), "finishall click=%d round=%d frame=%d actor=%d pos=(%.1f,%.1f) cur=(%.1f,%.1f)",
                      g_fa_clicks, g_fa_executed + 1, g_fa_max_frames - g_fa_left, foundActor ? 1 : 0,
                      foundActor ? actor.x : 0.0f, foundActor ? actor.y : 0.0f, snap.cursor_x, snap.cursor_y);
        qa_log(b);
        return;
    }
    if (g_fa_stage == 4) {
        // EXEC_WAIT: after Space the player either goes hidden (execution runs)
        // or stays put (no target / marker already gone). Do not require the
        // player here: found=0 is the normal execution state.
        if (g_fa_timer > 0) { --g_fa_timer; return; }
        if (!snap.valid) return;
        if (!snap.local_player.found) {
            g_fa_left = g_fa_max_frames > 0 ? g_fa_max_frames : 900;
            g_fa_clicks = 0;
            g_fa_cd = 0;
            g_fa_stage = 5;
            return;
        }
        // Player still present: either Space did nothing (marker still there) or
        // the execution already finished during the short wait (marker gone).
        game::ActiveInstance m{};
        const bool markerThere = game::find_nearest_active(80, -100, g_fa_marker_x, g_fa_marker_y, m, 64.0f, g_fa_marker_id);
        if (markerThere) {
            char b[192];
            std::snprintf(b, sizeof(b), "finishall space_noop round=%d pobj=%d pos=(%.1f,%.1f)",
                          g_fa_executed + 1, snap.local_player.object_index, snap.local_player.x, snap.local_player.y);
            qa_log(b);
            // A roll left us off the marker; if an awake enemy is close,
            // retreat to the safe point instead of retrying under fire.
            bool enemyNear = false;
            for (const auto& e : game::read_world_enemies()) {
                if (e.object_index == 229 || e.object_index == 230) continue;
                const float dx = e.x - snap.local_player.x, dy = e.y - snap.local_player.y;
                if (dx * dx + dy * dy <= 70.0f * 70.0f) { enemyNear = true; break; }
            }
            if (enemyNear) {
                const bool wok = game::warp_local_player(g_fa_sx, g_fa_sy);
                char wb[160];
                std::snprintf(wb, sizeof(wb), "finishall noop safe warp -> (%.1f,%.1f) ok=%d",
                              g_fa_sx, g_fa_sy, wok ? 1 : 0);
                qa_log(wb);
            }
            g_fa_stage = 0;
            g_fa_timer = 10;
            return;
        }
        after_exec(snap.local_player.object_index, "fast");
        return;
    }
    if (g_fa_stage == 0) {
        // PRE: let the knocked-down marker appear / finish sliding. Break early
        // when an awake enemy is closing in on the player and a marker already
        // exists: the guard in CHECK knocks the chaser down first (s308: 100784
        // followed the player to the safe point and killed him during pre_wait).
        if (g_fa_timer > 0) {
            if (g_fa_guard_radius > 0.0f && snap.valid && snap.local_player.found) {
                game::ActiveInstance m0{};
                if (game::find_nearest_active(80, -100, snap.local_player.x, snap.local_player.y, m0, 1.0e9f, 0)) {
                    const auto enemies = game::read_world_enemies();
                    const float r2 = g_fa_guard_radius * g_fa_guard_radius;
                    for (const auto& e : enemies) {
                        if (e.object_index == 229 || e.object_index == 230) continue;
                        const float dx = e.x - snap.local_player.x, dy = e.y - snap.local_player.y;
                        if (dx * dx + dy * dy < r2) { g_fa_timer = 0; break; }
                    }
                }
            }
            if (g_fa_timer > 0) { --g_fa_timer; return; }
        }
        g_fa_stage = 1;
        return;
    }
    if (!snap.valid || !snap.local_player.found) return;
    if (snap.local_player.object_index == game::OBJ_PLAYER_DEAD) { finish("player_dead"); return; }
    if (g_fa_stage == 1) {
        // CHECK: pick the nearest knocked-down marker.
        game::ActiveInstance m{};
        if (!game::find_nearest_active(80, -100, snap.local_player.x, snap.local_player.y, m, 1.0e9f, 0)) {
            finish("no_markers");
            return;
        }
        if (g_fa_attempts >= g_fa_max_frames / 100 + g_fa_rounds * 3) { finish("attempt_limit"); return; }
        // Guard: awake enemies near the marker walk in and interrupt the
        // execution (killing the hidden player, s303); awake enemies near the
        // player kill him at the safe point (s308). Knock the nearest one down.
        if (g_fa_guard_radius > 0.0f && g_fa_guard_count < 12) {
            const auto enemies = game::read_world_enemies();
            int32_t tid = 0, tobj = 0;
            float tx = 0.0f, ty = 0.0f, best = g_fa_guard_radius * g_fa_guard_radius;
            for (const auto& e : enemies) {
                if (e.object_index == 229 || e.object_index == 230) {
                    // Sleepers stay passive unless they lie next to the
                    // execution point: warping onto a marker ~29 px from a
                    // sleeping 230 wakes it and it interrupts the execution
                    // (s326 f_s1b: frames=10 pobj=85).
                    const float sx = e.x - m.x, sy = e.y - m.y;
                    if (sx * sx + sy * sy > 64.0f * 64.0f) continue;
                }
                if (e.object_index == 183) {
                    // A rising body next to a knocked-down marker is not a new
                    // aggressor: execute the marker first (s311 guard-hunt on
                    // the reviving 183 lost the race and died).
                    game::ActiveInstance mm{};
                    if (game::find_nearest_active(80, -100, e.x, e.y, mm, 64.0f, 0)) continue;
                }
                if (g_fa_guard_skip_left > 0 && e.instance_id == g_fa_guard_skip_id) continue;
                const float dx = e.x - m.x, dy = e.y - m.y;
                const float d2 = dx * dx + dy * dy;
                const float px = e.x - snap.local_player.x, py = e.y - snap.local_player.y;
                const float p2 = px * px + py * py;
                const float d = (d2 < p2) ? d2 : p2;
                if (d < best) { best = d; tid = e.instance_id; tobj = e.object_index; tx = e.x; ty = e.y; }
            }
            if (tid != 0) {
                ++g_fa_guard_count;
                if (g_fa_guard_skip_left > 0 && tid != g_fa_guard_skip_id) --g_fa_guard_skip_left;
                g_hunt_obj = -1; g_hunt_par = -1; g_hunt_id = tid;
                g_hunt_range = 18.0f; g_hunt_total = 200; g_hunt_max_swings = 2;
                // Guard strikes always land on the player's side and swing on
                // the 2nd frame after the warp:
                //  - standoff 10 was too close for a melee 170/183 that is
                //    already running at the player: 2 frames of settle land the
                //    swing at dist 5.6-8.5, and moving melee targets are only
                //    hit at dist >= 9.4 (s344 client 101058 6.0; s346 186 5.6
                //    and 101062 8.5; s348 100781 7.8 - all misses, player dead
                //    in the verify window). 13 px is a confirmed hit (h784,
                //    201206) and leaves ~8.6-10.8 px after two frames of chase
                //    (hunt_swing_too_close backs off to 13 for the rest).
                //    186 static warps land at 7.5 px (hunt_static_standoff;
                //    confirmed static hits 7.0-7.5, s334/s339; 4.0 was inside
                //    the 6.5 too-close floor and went backoff -> blind 11.5);
                //  - backstab (beyond) is wrong for a guard: a 170 running at
                //    the player runs straight into the landing spot (s323:
                //    201049 at 3 px, swing lost; s324: 100784 at 6.7 px, the
                //    guard's swing missed and the player died on frame 11);
                //  - settle=1: the swing must beat the target's own hit
                //    (186 proved it: hit on the 2nd frame, dist 4-5.5).
                g_hunt_tol = 5.0f; g_hunt_standoff = (tobj == 186) ? 7.5f : 13.0f;
                g_hunt_settle_need = 1;
                g_hunt_left = 200; g_hunt_swings = 0; g_hunt_settle_left = 0; g_hunt_cooldown = 0;
                g_hunt_verify_left = 0; g_hunt_aim_settle = 0; g_hunt_warps = 0; g_hunt_aim_wait = 0;
                g_hunt_cursor_snapped = 0;
                g_hunt_backoffs = 0;
                g_hunt_warp_snap = 0;
                g_hunt_cur_probe_snap = 0;
                g_hunt_cur_probe_kind = 0;
                g_hunt_first_seen = false;
                g_hunt_moving = false;
                g_hunt_prev_valid = false;
                g_hunt_prev_snap = 0;
                g_hunt_radial_v = 0.0f;
                g_hunt_gate_used = 0;
                g_hunt_post_swing = 0;
                g_hunt_swung_id = 0;
                g_hunt_lock_id = 0;
                g_hunt_beyond = false;
                g_hunt_last_miss = false;
                g_hunt_sub = true;
                g_hunt_active = true;
                g_fa_stage = 7;
                char b[224];
                std::snprintf(b, sizeof(b), "finishall guard=%d round=%d threat(obj=%d,id=%d) pos=(%.1f,%.1f) marker=(%.1f,%.1f) dist=%.1f",
                              g_fa_guard_count, g_fa_executed + 1, tobj, tid, tx, ty, m.x, m.y, std::sqrt(best));
                qa_log(b);
                return;
            }
        }
        // Alert zone: hold the execution while an awake enemy is already
        // closing on guard_radius from outside (s347: 100784 (170) at ~130 px
        // stood still till the warp, then reached the marker in 0.75 s and
        // killed the player on round=2; s351d: 184 101057 patrol at ~110-125 px
        // from the player at CHECK, outside guard=120, walked to 53 px during
        // the 1.19 s execution and killed the player on marker 201128). Any
        // non-sleeping target qualifies (sleepers 229/230 are ignored; a 183
        // next to its own marker is a reviving body, same skip as the guard
        // loop). A standing enemy does not spend the wait budget: after the
        // warp the pre-space check catches it closing.
        if (g_fa_guard_radius > 0.0f && g_fa_guard_count < 12 && g_fa_alert_left < FA_ALERT_MAX) {
            if (m.instance_id != g_fa_alert_marker_id) {
                g_fa_alert_marker_id = m.instance_id;
                g_fa_alert_left = 0;
                g_fa_alert_last_id = 0;
                g_fa_alert_last_d = 0.0f;
            }
            const float ar = g_fa_guard_radius + FA_ALERT_PAD;
            const float gr2 = g_fa_guard_radius * g_fa_guard_radius;
            int32_t aid = 0, aobj = 0;
            float ax = 0.0f, ay = 0.0f, ad2 = ar * ar;
            for (const auto& e : game::read_world_enemies()) {
                if (e.object_index == 229 || e.object_index == 230) continue;
                if (e.object_index == 183) {
                    game::ActiveInstance mm{};
                    if (game::find_nearest_active(80, -100, e.x, e.y, mm, 64.0f, 0)) continue;
                }
                const float dx = e.x - m.x, dy = e.y - m.y;
                const float d2m = dx * dx + dy * dy;
                const float px = e.x - snap.local_player.x, py = e.y - snap.local_player.y;
                const float d2p = px * px + py * py;
                const float d2 = (d2m < d2p) ? d2m : d2p;
                if (d2 > gr2 && d2 < ad2) { ad2 = d2; aid = e.instance_id; aobj = e.object_index; ax = e.x; ay = e.y; }
            }
            const float ad = (aid != 0) ? std::sqrt(ad2) : 0.0f;
            const bool closing = (aid != 0 && aid == g_fa_alert_last_id && ad < g_fa_alert_last_d - 0.2f);
            g_fa_alert_last_id = aid;
            g_fa_alert_last_d = ad;
            if (closing) {
                ++g_fa_alert_left;
                if (g_fa_alert_left == 1 || g_fa_alert_left % 5 == 0) {
                    char b[240];
                    std::snprintf(b, sizeof(b), "finishall hold round=%d threat(obj=%d,id=%d) pos=(%.1f,%.1f) marker=(%.1f,%.1f) dist=%.1f wait=%d",
                                  g_fa_executed + 1, aobj, aid, ax, ay, m.x, m.y, ad, g_fa_alert_left);
                    qa_log(b);
                }
                return;
            }
        }
        g_fa_marker_id = m.instance_id;
        g_fa_marker_x = m.x; g_fa_marker_y = m.y;
        g_fa_lastx = m.x; g_fa_lasty = m.y;
        g_fa_still_ok = 0;
        g_fa_timer = 120;
        g_fa_stage = 2;
        return;
    }
    if (g_fa_stage == 2) {
        // STILL: wait for the chosen marker to stop sliding (starting Space on a
        // sliding body stalls the execution for minutes, s265-s277).
        game::ActiveInstance m{};
        if (!game::find_nearest_active(80, -100, snap.local_player.x, snap.local_player.y, m, 1.0e9f, g_fa_marker_id)) {
            char b[160];
            std::snprintf(b, sizeof(b), "finishall marker gone id=%d", g_fa_marker_id);
            qa_log(b);
            ++g_fa_attempts;
            g_fa_stage = 0;
            g_fa_timer = 8;
            return;
        }
        --g_fa_timer;
        if (std::fabs(m.x - g_fa_lastx) <= 0.2f && std::fabs(m.y - g_fa_lasty) <= 0.2f) ++g_fa_still_ok;
        else { g_fa_still_ok = 0; g_fa_lastx = m.x; g_fa_lasty = m.y; }
        if (g_fa_still_ok < 4 && g_fa_timer > 0) return;
        // Warp onto the marker (the game only lets us finish when standing on it).
        const bool ok = game::warp_local_player(m.x, m.y);
        char b[224];
        std::snprintf(b, sizeof(b), "finishall round=%d marker=(id=%d,%.2f,%.2f) still=%d warp_ok=%d player=(%.1f,%.1f)",
                      g_fa_executed + 1, m.instance_id, m.x, m.y, g_fa_still_ok, ok ? 1 : 0,
                      snap.local_player.x, snap.local_player.y);
        qa_log(b);
        ++g_fa_attempts;
        // Let the warp settle before Space: pressing it 2 frames after the
        // warp often rolls the player +21/+31 px off the marker (s304/s311),
        // wasting an attempt while a downed enemy gets back up.
        g_fa_timer = 6;
        g_fa_stage = 3;
        return;
    }
    if (g_fa_stage == 3) {
        if (g_fa_timer > 0) { --g_fa_timer; return; }
        // An awake enemy can cross guard_radius during the Space settle and
        // interrupt the execution (s325: 100784 was 100-105 px at CHECK, ran
        // to the marker in 0.8 s, frames=27 pobj=85). Re-check right before
        // Space and go back to CHECK so the guard knocks it down first.
        // Use the same radius as CHECK: a fixed 120 px with guard_radius=110
        // (s330) would bounce a threat at 110-120 px between CHECK and here
        // forever (CHECK only takes <= guard_radius, guard_count never grows).
        if (g_fa_guard_radius > 0.0f && g_fa_guard_count < 12) {
            const float ar = g_fa_guard_radius + FA_ALERT_PAD;
            const float gr2 = g_fa_guard_radius * g_fa_guard_radius;
            for (const auto& e : game::read_world_enemies()) {
                if (e.object_index == 229 || e.object_index == 230) {
                    const float sx = e.x - g_fa_marker_x, sy = e.y - g_fa_marker_y;
                    if (sx * sx + sy * sy > 64.0f * 64.0f) continue;
                }
                if (e.object_index == 183) {
                    game::ActiveInstance mm{};
                    if (game::find_nearest_active(80, -100, e.x, e.y, mm, 64.0f, 0)) continue;
                }
                const float dx = e.x - g_fa_marker_x, dy = e.y - g_fa_marker_y;
                const float d2 = dx * dx + dy * dy;
                if (d2 <= gr2) {
                    char b[224];
                    std::snprintf(b, sizeof(b), "finishall pre-space guard round=%d threat(obj=%d,id=%d) pos=(%.1f,%.1f) dist=%.1f",
                                  g_fa_executed + 1, e.object_index, e.instance_id, e.x, e.y,
                                  std::sqrt(dx * dx + dy * dy));
                    qa_log(b);
                    g_fa_stage = 1;
                    return;
                }
                const float dd = std::sqrt(d2);
                if (e.object_index != 229 && e.object_index != 230 && d2 <= ar * ar &&
                    g_fa_alert_left < FA_ALERT_MAX &&
                    g_fa_marker_id == g_fa_alert_marker_id &&
                    e.instance_id == g_fa_alert_last_id && dd < g_fa_alert_last_d - 0.2f) {
                    char b[224];
                    std::snprintf(b, sizeof(b), "finishall pre-space hold round=%d threat(obj=%d,id=%d) pos=(%.1f,%.1f) dist=%.1f",
                                  g_fa_executed + 1, e.object_index, e.instance_id, e.x, e.y, std::sqrt(d2));
                    qa_log(b);
                    g_fa_stage = 1;
                    return;
                }
            }
        }
        ui::inject_raw_key(VK_SPACE, true);
        g_key_releases.push_back({VK_SPACE, 3});
        char b[192];
        std::snprintf(b, sizeof(b), "finishall space round=%d marker_id=%d player=(%.1f,%.1f)",
                      g_fa_executed + 1, g_fa_marker_id, snap.local_player.x, snap.local_player.y);
        qa_log(b);
        g_fa_timer = 8;
        g_fa_stage = 4;
        return;
    }
    if (g_fa_stage == 4) {
        if (g_fa_timer > 0) { --g_fa_timer; return; }
        if (snap.local_player.found) {
            char b[192];
            std::snprintf(b, sizeof(b), "finishall space_noop round=%d pobj=%d pos=(%.1f,%.1f)",
                          g_fa_executed + 1, snap.local_player.object_index, snap.local_player.x, snap.local_player.y);
            qa_log(b);
            g_fa_stage = 0;
            g_fa_timer = 10;
            return;
        }
        g_fa_left = g_fa_max_frames > 0 ? g_fa_max_frames : 900;
        g_fa_clicks = 0;
        g_fa_cd = 0;
        g_fa_stage = 5;
        return;
    }
}

void fight_step() {
    if (!g_fight_active) return;
    const auto& snap = get_latest_game_snapshot();
    if (!snap.valid || !snap.local_player.found || g_fight_left <= 0 ||
        (g_fight_max_swings > 0 && g_fight_swings >= g_fight_max_swings)) {
        walk_set_held(0);
        char b[160];
        std::snprintf(b, sizeof(b), "fight end frames_left=%d swings=%d", g_fight_left, g_fight_swings);
        qa_log(b);
        g_fight_active = false;
        ++g_pc;
        return;
    }
    --g_fight_left;
    if (g_fight_cooldown > 0) --g_fight_cooldown;
    game::ActiveInstance tgt{};
    if (!game::find_nearest_active(g_fight_obj, g_fight_par, snap.local_player.x, snap.local_player.y, tgt,
                                   1.0e9f, g_fight_id)) {
        walk_set_held(0);
        char b[160];
        std::snprintf(b, sizeof(b), "fight cleared swings=%d frames_used=%d",
                      g_fight_swings, g_fight_total - g_fight_left);
        qa_log(b);
        g_fight_active = false;
        ++g_pc;
        return;
    }
    const float cx = snap.cursor_found ? snap.cursor_x : snap.local_player.x + 64.0f;
    const float cy = snap.cursor_found ? snap.cursor_y : snap.local_player.y;
    bool on_target = false;
    if (g_fight_settle > 0) {
        --g_fight_settle;
        on_target = (std::fabs(tgt.x - cx) <= g_fight_tol && std::fabs(tgt.y - cy) <= g_fight_tol);
    } else {
        float err = 0.0f;
        on_target = servo_aim_once(snap, tgt.x, tgt.y, g_fight_tol, err);
        if (!on_target) g_fight_settle = 1;
    }
    const float ddx = tgt.x - snap.local_player.x;
    const float ddy = tgt.y - snap.local_player.y;
    const float dist = std::sqrt(ddx * ddx + ddy * ddy);
    const int elapsed = g_fight_total - g_fight_left;
    // Close the distance with WASD while the target is outside strike range.
    // Do not walk in the near band (range..range+8): a charging enemy closes it
    // on its own, and walking there overshoots through the target (s256 k4).
    // The fallback keeps slow targets (obj=186 slides away) reachable.
    uint8_t move = 0;
    const bool need_close = (dist > g_fight_range + 8.0f) ||
                            (elapsed > 24 && dist > g_fight_range * 0.9f);
    if (need_close) {
        if (ddx < -4.0f) move |= 1; else if (ddx > 4.0f) move |= 2;
        if (ddy < -4.0f) move |= 4; else if (ddy > 4.0f) move |= 8;
    }
    walk_set_held(move);
    if (elapsed == 1 || elapsed % 8 == 0) {
        char tb[256];
        std::snprintf(tb, sizeof(tb), "fight tick=%d tgt(obj=%d,par=%d,id=%d) pos=(%.1f,%.1f) dist=%.1f cur=(%.1f,%.1f) on=%d move=%u ppos=(%.1f,%.1f)",
                      elapsed, tgt.object_index, tgt.parent_index, tgt.instance_id,
                      tgt.x, tgt.y, dist, cx, cy, on_target ? 1 : 0, static_cast<unsigned>(move),
                      snap.local_player.x, snap.local_player.y);
        qa_log(tb);
    }
    if (on_target && dist <= g_fight_range && g_fight_cooldown <= 0) {
        ui::inject_raw_mouse_button(0, true);
        g_click_releases.push_back({0, 5, false, -1, -1});
        g_fight_cooldown = 16;
        ++g_fight_swings;
        char b[224];
        std::snprintf(b, sizeof(b), "fight swing=%d tgt(obj=%d,par=%d,id=%d) pos=(%.1f,%.1f) dist=%.1f cur=(%.1f,%.1f)",
                      g_fight_swings, tgt.object_index, tgt.parent_index, tgt.instance_id,
                      tgt.x, tgt.y, dist, cx, cy);
        qa_log(b);
    }
}

void process_timed_releases() {
    for (size_t i = 0; i < g_key_releases.size();) {
        if (--g_key_releases[i].frames_left <= 0) {
            ui::inject_raw_key(g_key_releases[i].vk, false);
            g_key_releases.erase(g_key_releases.begin() + static_cast<long>(i));
        } else {
            ++i;
        }
    }
    for (size_t i = 0; i < g_click_releases.size();) {
        if (--g_click_releases[i].frames_left <= 0) {
            const PendingClickRelease pr = g_click_releases[i];
            if (pr.sdl) {
                if (pr.x >= 0)
                    ui::inject_sdl_mouse_button_at(pr.button, false, pr.x, pr.y);
                else
                    ui::inject_sdl_mouse_button(pr.button, false);
            } else if (pr.win) {
                ui::inject_win_click(pr.wx, pr.wy, pr.button, false);
            } else {
                ui::inject_raw_mouse_button(pr.button, false);
            }
            g_click_releases.erase(g_click_releases.begin() + static_cast<long>(i));
        } else {
            ++i;
        }
    }
}

// QA read-only dword dump (rmem ops): hex + unsigned/signed/float per dword,
// plus double interpretation at 16-byte GMLValue slots (offsets 0, 16, ...).
void qa_dump_dwords(uintptr_t addr, int n) {
    char b[192];
    for (int i = 0; i < n; ++i) {
        uint32_t v = 0;
        if (!game::read_abs_bytes(addr + static_cast<uintptr_t>(i) * 4, &v, sizeof(v))) {
            std::snprintf(b, sizeof(b), "rmem +%02X unreadable", i * 4);
            qa_log(b);
            return;
        }
        float f = 0.0f;
        std::memcpy(&f, &v, sizeof(f));
        std::snprintf(b, sizeof(b), "rmem +%02X = 0x%08X u=%u i=%d f=%.6g",
                      i * 4, v, v, static_cast<int32_t>(v), static_cast<double>(f));
        qa_log(b);
    }
    for (int i = 0; i + 1 < n; i += 4) {
        double d = 0.0;
        if (!game::read_abs_bytes(addr + static_cast<uintptr_t>(i) * 4, &d, sizeof(d))) break;
        std::snprintf(b, sizeof(b), "rmem dbl +%02X = %.6f", i * 4, d);
        qa_log(b);
    }
}

void run_script_tick(int frame_counter) {
    (void)frame_counter;
    if (!g_loaded) {
        g_loaded = true;
        if (!load_script()) return;
    }
    if (g_done) return;

    process_timed_releases();

    // A plain frame wait consumes frames and resumes later.
    if (g_wait_frames > 0) {
        --g_wait_frames;
        if (g_wait_frames > 0) return;
    }
    if (g_walk_active) { walk_step(); return; }
    if (g_still_active) { still_step(); return; }
    if (g_fin_active) { finisher_step(); return; }
    if (g_hunt_active) { hunt_step(); return; }
    if (g_fa_active) { finishall_step(); return; }
    if (g_aim_active) { aim_step(); return; }
    if (g_fight_active) { fight_step(); return; }

    const auto& snap = get_latest_game_snapshot();
    const auto& sess = get_net_session();
    int executed = 0;
    while (g_pc < g_code.size() && executed < 32) {
        ++executed;
        const Instruction& ins = g_code[g_pc];
        const std::string& op = ins.op;

        if (op == "wait") {
            const int n = ins.args.empty() ? 1 : std::atoi(ins.args[0].c_str());
            ++g_pc;
            if (n > 0) { g_wait_frames = n; return; }
        } else if (op == "waitroom") {
            const int room = ins.args.empty() ? 0 : std::atoi(ins.args[0].c_str());
            const int maxf = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : 3600;
            if (snap.valid && snap.room_id == room) {
                g_timer = -1; ++g_pc; continue;
            }
            if (g_timer < 0) g_timer = maxf;
            if (--g_timer <= 0) {
                char b[128];
                std::snprintf(b, sizeof(b), "waitroom %d TIMEOUT room=%d", room, snap.room_id);
                qa_log(b);
                g_timer = -1; ++g_pc; continue;
            }
            return;
        } else if (op == "waitroomnot") {
            const int room = ins.args.empty() ? 0 : std::atoi(ins.args[0].c_str());
            const int maxf = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : 600;
            if (snap.valid && snap.room_id != room) {
                g_timer = -1; ++g_pc; continue;
            }
            if (g_timer < 0) g_timer = maxf;
            if (--g_timer <= 0) {
                char b[128];
                std::snprintf(b, sizeof(b), "waitroomnot %d TIMEOUT room=%d", room, snap.room_id);
                qa_log(b);
                g_timer = -1; ++g_pc; continue;
            }
            return;
        } else if (op == "waitplayer") {
            const int maxf = ins.args.empty() ? 3600 : std::atoi(ins.args[0].c_str());
            if (snap.valid && snap.local_player.found) {
                if (g_timer >= 0) {
                    char b[96];
                    std::snprintf(b, sizeof(b), "waitplayer ok frames=%d pobj=%d",
                                  maxf - g_timer, snap.local_player.object_index);
                    qa_log(b);
                }
                g_timer = -1; ++g_pc; continue;
            }
            if (g_timer < 0) g_timer = maxf;
            if (--g_timer <= 0) { qa_log("waitplayer TIMEOUT"); g_timer = -1; ++g_pc; continue; }
            return;
        } else if (op == "waitalive") {
            // Wait until the local player exists and is not the dead obj=85
            // (pobj=-1 during the Space finisher, pobj=85 after death).
            const int maxf = ins.args.empty() ? 3600 : std::atoi(ins.args[0].c_str());
            const bool alive = snap.valid && snap.local_player.found &&
                               snap.local_player.object_index != game::OBJ_PLAYER_DEAD;
            if (alive) {
                if (g_timer >= 0) {
                    char b[112];
                    std::snprintf(b, sizeof(b), "waitalive ok frames=%d pobj=%d",
                                  maxf - g_timer, snap.local_player.object_index);
                    qa_log(b);
                }
                g_timer = -1; ++g_pc; continue;
            }
            if (g_timer < 0) g_timer = maxf;
            if (--g_timer <= 0) {
                char b[128];
                std::snprintf(b, sizeof(b), "waitalive TIMEOUT pobj=%d", snap.local_player.object_index);
                qa_log(b);
                g_timer = -1; ++g_pc; continue;
            }
            return;
        } else if (op == "waitstill") {
            g_still_obj = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : -1;
            g_still_par = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : -1;
            g_still_need = ins.args.size() > 2 ? std::atoi(ins.args[2].c_str()) : 8;
            g_still_total = ins.args.size() > 3 ? std::atoi(ins.args[3].c_str()) : 240;
            g_still_id = ins.args.size() > 4 ? std::atoi(ins.args[4].c_str()) : 0;
            if (g_still_need < 1) g_still_need = 1;
            g_still_left = g_still_total > 0 ? g_still_total : 240;
            g_still_ok = 0;
            g_still_has = false;
            g_still_active = true;
            ++g_pc;
            return;
        } else if (op == "finisher") {
            // finisher <safe_x> <safe_y> [max_frames=900] [period=20] [hold=3]
            g_fin_sx = ins.args.size() > 0 ? static_cast<float>(std::atof(ins.args[0].c_str())) : 0.0f;
            g_fin_sy = ins.args.size() > 1 ? static_cast<float>(std::atof(ins.args[1].c_str())) : 0.0f;
            g_fin_total = ins.args.size() > 2 ? std::atoi(ins.args[2].c_str()) : 900;
            g_fin_period = ins.args.size() > 3 ? std::atoi(ins.args[3].c_str()) : 20;
            g_fin_hold = ins.args.size() > 4 ? std::atoi(ins.args[4].c_str()) : 3;
            if (g_fin_total < 1) g_fin_total = 900;
            if (g_fin_period < 1) g_fin_period = 20;
            g_fin_left = g_fin_total;
            g_fin_cd = 0;
            g_fin_clicks = 0;
            g_fin_active = true;
            qa_log("finisher start");
            ++g_pc;
            return;
        } else if (op == "hunt") {
            // hunt <obj> <par> <id> <range> <frames> <max_swings> [tol=5] [standoff=4] [settle=9]
            g_hunt_obj = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : -1;
            g_hunt_par = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : -1;
            g_hunt_id = ins.args.size() > 2 ? std::atoi(ins.args[2].c_str()) : 0;
            g_hunt_range = ins.args.size() > 3 ? static_cast<float>(std::atof(ins.args[3].c_str())) : 18.0f;
            g_hunt_total = ins.args.size() > 4 ? std::atoi(ins.args[4].c_str()) : 180;
            g_hunt_max_swings = ins.args.size() > 5 ? std::atoi(ins.args[5].c_str()) : 1;
            g_hunt_tol = ins.args.size() > 6 ? static_cast<float>(std::atof(ins.args[6].c_str())) : 5.0f;
            g_hunt_standoff = ins.args.size() > 7 ? static_cast<float>(std::atof(ins.args[7].c_str())) : 4.0f;
            g_hunt_settle_need = ins.args.size() > 8 ? std::atoi(ins.args[8].c_str()) : 9;
            if (g_hunt_total < 1) g_hunt_total = 180;
            if (g_hunt_tol < 0.5f) g_hunt_tol = 0.5f;
            if (g_hunt_settle_need < 0) g_hunt_settle_need = 0;
            g_hunt_left = g_hunt_total;
            g_hunt_swings = 0;
            g_hunt_settle_left = 0;
            g_hunt_cooldown = 0;
            g_hunt_verify_left = 0;
            g_hunt_aim_settle = 0;
            g_hunt_warps = 0;
            g_hunt_aim_wait = 0;
            g_hunt_cursor_snapped = 0;
            g_hunt_backoffs = 0;
            g_hunt_warp_snap = 0;
            g_hunt_cur_probe_snap = 0;
            g_hunt_cur_probe_kind = 0;
            g_hunt_first_seen = false;
            g_hunt_moving = false;
            g_hunt_prev_valid = false;
            g_hunt_prev_snap = 0;
            g_hunt_radial_v = 0.0f;
            g_hunt_gate_used = 0;
            g_hunt_post_swing = 0;
            g_hunt_swung_id = 0;
            g_hunt_lock_id = 0;
            g_hunt_beyond = false;
            g_hunt_last_miss = false;
            g_hunt_sub = false;
            g_hunt_active = true;
            {
                char b[256];
                std::snprintf(b, sizeof(b), "hunt start obj=%d par=%d id=%d range=%.1f frames=%d max_swings=%d tol=%.1f standoff=%.1f settle=%d",
                              g_hunt_obj, g_hunt_par, g_hunt_id, g_hunt_range, g_hunt_total, g_hunt_max_swings,
                              g_hunt_tol, g_hunt_standoff, g_hunt_settle_need);
                qa_log(b);
            }
            ++g_pc;
            return;
        } else if (op == "finishall") {
            // finishall <safe_x> <safe_y> [rounds=8] [pre_wait=45] [max_frames=900] [period=20] [hold=3]
            g_fa_sx = ins.args.size() > 0 ? static_cast<float>(std::atof(ins.args[0].c_str())) : 0.0f;
            g_fa_sy = ins.args.size() > 1 ? static_cast<float>(std::atof(ins.args[1].c_str())) : 0.0f;
            g_fa_rounds = ins.args.size() > 2 ? std::atoi(ins.args[2].c_str()) : 8;
            g_fa_pre_wait = ins.args.size() > 3 ? std::atoi(ins.args[3].c_str()) : 45;
            g_fa_max_frames = ins.args.size() > 4 ? std::atoi(ins.args[4].c_str()) : 900;
            g_fa_period = ins.args.size() > 5 ? std::atoi(ins.args[5].c_str()) : 20;
            g_fa_hold = ins.args.size() > 6 ? std::atoi(ins.args[6].c_str()) : 3;
            g_fa_guard_radius = ins.args.size() > 7 ? static_cast<float>(std::atof(ins.args[7].c_str())) : 100.0f;
            if (g_fa_rounds < 1) g_fa_rounds = 1;
            if (g_fa_pre_wait < 0) g_fa_pre_wait = 0;
            if (g_fa_max_frames < 30) g_fa_max_frames = 900;
            if (g_fa_period < 1) g_fa_period = 20;
            if (g_fa_hold < 1) g_fa_hold = 3;
            if (g_fa_guard_radius < 0.0f) g_fa_guard_radius = 0.0f;
            g_fa_stage = 0;
            g_fa_timer = g_fa_pre_wait;
            g_fa_left = g_fa_max_frames;
            g_fa_clicks = 0;
            g_fa_cd = 0;
            g_fa_executed = 0;
            g_fa_attempts = 0;
            g_fa_still_ok = 0;
            g_fa_marker_id = 0;
            g_fa_guard_count = 0;
            g_fa_guard_skip_id = 0;
            g_fa_guard_skip_left = 0;
            g_fa_alert_marker_id = 0;
            g_fa_alert_left = 0;
            g_fa_active = true;
            {
                char b[256];
                std::snprintf(b, sizeof(b), "finishall start safe=(%.1f,%.1f) rounds=%d pre_wait=%d max_frames=%d period=%d hold=%d guard=%.1f",
                              g_fa_sx, g_fa_sy, g_fa_rounds, g_fa_pre_wait, g_fa_max_frames, g_fa_period, g_fa_hold, g_fa_guard_radius);
                qa_log(b);
            }
            ++g_pc;
            return;
        } else if (op == "waitconnect") {
            const int maxf = ins.args.empty() ? 1200 : std::atoi(ins.args[0].c_str());
            if (sess.state() == net::ConnectionState::Connected) {
                g_timer = -1; ++g_pc; continue;
            }
            if (g_timer < 0) g_timer = maxf;
            if (--g_timer <= 0) { qa_log("waitconnect TIMEOUT"); g_timer = -1; ++g_pc; continue; }
            return;
        } else if (op == "waitstarted") {
            const int maxf = ins.args.empty() ? 1200 : std::atoi(ins.args[0].c_str());
            if (sess.session_started()) {
                g_timer = -1; ++g_pc; continue;
            }
            if (g_timer < 0) g_timer = maxf;
            if (--g_timer <= 0) { qa_log("waitstarted TIMEOUT"); g_timer = -1; ++g_pc; continue; }
            return;
        } else if (op == "waitpeer") {
            const int maxf = ins.args.empty() ? 1200 : std::atoi(ins.args[0].c_str());
            if (sess.connected_peer_count() >= 2) {
                g_timer = -1; ++g_pc; continue;
            }
            if (g_timer < 0) g_timer = maxf;
            if (--g_timer <= 0) { qa_log("waitpeer TIMEOUT"); g_timer = -1; ++g_pc; continue; }
            return;
        } else if (op == "key") {
            if (ins.args.size() >= 2) {
                const uint16_t vk = vk_from_name(ins.args[0]);
                const bool down = lower(ins.args[1]) == "down";
                if (vk) ui::inject_raw_key(vk, down);
                else qa_log("key: unknown name " + ins.args[0]);
            }
            ++g_pc;
        } else if (op == "keytap" || op == "hold") {
            if (!ins.args.empty()) {
                const uint16_t vk = vk_from_name(ins.args[0]);
                const int hold = (op == "keytap" || ins.args.size() < 2) ? (ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : 3) : std::atoi(ins.args[1].c_str());
                if (vk) {
                    ui::inject_raw_key(vk, true);
                    g_key_releases.push_back({vk, hold < 1 ? 1 : hold});
                } else {
                    qa_log(op + ": unknown name " + ins.args[0]);
                }
            }
            ++g_pc;
        } else if (op == "syskey") {
            // Real OS-level key event (keybd_event) for keys the game reads via
            // system keyboard state instead of RawInput (e.g. Shift).
            if (ins.args.size() >= 2) {
                const std::string n = lower(ins.args[0]);
                uint16_t vk = 0;
                if (n == "shift" || n == "lshift") vk = VK_LSHIFT;
                else if (n == "rshift") vk = VK_RSHIFT;
                else if (n == "ctrl" || n == "lctrl") vk = VK_LCONTROL;
                else if (n == "alt" || n == "lalt") vk = VK_LMENU;
                else vk = vk_from_name(n);
                if (vk) {
                    const bool down = lower(ins.args[1]) == "down";
                    const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) & 0xFF;
                    keybd_event(static_cast<BYTE>(vk), static_cast<BYTE>(scan),
                                down ? 0 : KEYEVENTF_KEYUP, 0);
                } else {
                    qa_log("syskey: unknown name " + ins.args[0]);
                }
            }
            ++g_pc;
        } else if (op == "releaseall") {
            for (const auto& r : g_key_releases) ui::inject_raw_key(r.vk, false);
            g_key_releases.clear();
            for (size_t i = 0; i < g_click_releases.size(); ++i) {
                const PendingClickRelease& pr = g_click_releases[i];
                if (pr.sdl) {
                    if (pr.x >= 0)
                        ui::inject_sdl_mouse_button_at(pr.button, false, pr.x, pr.y);
                    else
                        ui::inject_sdl_mouse_button(pr.button, false);
                } else if (pr.win) {
                    ui::inject_win_click(pr.wx, pr.wy, pr.button, false);
                } else {
                    ui::inject_raw_mouse_button(pr.button, false);
                }
            }
            g_click_releases.clear();
            ++g_pc;
        } else if (op == "click" || op == "rclick" || op == "mclick") {
            if (!ins.args.empty()) {
                const int button = op == "rclick" ? 1 : (op == "mclick" ? 2 : 0);
                ui::inject_raw_mouse_button(button, lower(ins.args[0]) == "down");
            }
            ++g_pc;
        } else if (op == "clicktap" || op == "rclicktap" || op == "mclicktap") {
            const int hold = ins.args.empty() ? 2 : std::atoi(ins.args[0].c_str());
            const int button = op == "rclicktap" ? 1 : (op == "mclicktap" ? 2 : 0);
            ui::inject_raw_mouse_button(button, true);
            g_click_releases.push_back({button, hold < 1 ? 1 : hold, false, -1, -1});
            ++g_pc;
        } else if (op == "sdlclicktap" || op == "sdlrclicktap" || op == "sdlmclicktap") {
            const int hold = ins.args.empty() ? 2 : std::atoi(ins.args[0].c_str());
            const int button = op == "sdlrclicktap" ? 1 : (op == "sdlmclicktap" ? 2 : 0);
            ui::inject_sdl_mouse_button(button, true);
            g_click_releases.push_back({button, hold < 1 ? 1 : hold, true, -1, -1});
            ++g_pc;
        } else if (op == "sdlclickat") {
            if (ins.args.size() >= 2) {
                const int x = std::atoi(ins.args[0].c_str());
                const int y = std::atoi(ins.args[1].c_str());
                const int button = (ins.args.size() > 2 && lower(ins.args[2]) == "right") ? 1 : 0;
                const int hold = ins.args.size() > 3 ? std::atoi(ins.args[3].c_str()) : 2;
                ui::inject_sdl_mouse_move_to(x, y);
                ui::inject_sdl_mouse_button_at(button, true, x, y);
                g_click_releases.push_back({button, hold < 1 ? 1 : hold, true, x, y});
                char b[96];
                std::snprintf(b, sizeof(b), "sdlclickat (%d,%d) %s", x, y, button ? "right" : "left");
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "sdlmclickat") {
            if (ins.args.size() >= 2) {
                const int x = std::atoi(ins.args[0].c_str());
                const int y = std::atoi(ins.args[1].c_str());
                const int hold = ins.args.size() > 2 ? std::atoi(ins.args[2].c_str()) : 2;
                ui::inject_sdl_mouse_move_to(x, y);
                ui::inject_sdl_mouse_button_at(2, true, x, y);
                g_click_releases.push_back({2, hold < 1 ? 1 : hold, true, x, y});
                char b[96];
                std::snprintf(b, sizeof(b), "sdlmclickat (%d,%d) middle", x, y);
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "winclick") {
            if (ins.args.size() >= 2) {
                const int x = std::atoi(ins.args[0].c_str());
                const int y = std::atoi(ins.args[1].c_str());
                const std::string btn = ins.args.size() > 2 ? lower(ins.args[2]) : "left";
                const int button = btn == "right" ? 1 : (btn == "middle" ? 2 : 0);
                const int hold = ins.args.size() > 3 ? std::atoi(ins.args[3].c_str()) : 4;
                ui::inject_win_click(x, y, button, true);
                g_click_releases.push_back({button, hold < 1 ? 1 : hold, false, -1, -1, true, x, y});
                char b[96];
                std::snprintf(b, sizeof(b), "winclick (%d,%d) %s", x, y, btn.c_str());
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "sdlmousemove_at") {
            if (ins.args.size() >= 2) {
                ui::inject_sdl_mouse_move_to(std::atoi(ins.args[0].c_str()), std::atoi(ins.args[1].c_str()));
            }
            ++g_pc;
        } else if (op == "sdlmousemove") {
            const int dx = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : 0;
            const int dy = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : 0;
            ui::inject_sdl_mouse_move(dx, dy);
            ++g_pc;
        } else if (op == "wheel") {
            if (!ins.args.empty()) {
                const int count = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : 1;
                const int dir = lower(ins.args[0]) == "down" ? -1 : 1;
                ui::inject_raw_mouse_wheel(dir * count);
            }
            ++g_pc;
        } else if (op == "mousemove") {
            const int dx = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : 0;
            const int dy = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : 0;
            ui::inject_raw_mouse_move(dx, dy);
            ++g_pc;
        } else if (op == "aimat") {
            if (ins.args.size() >= 2) {
                const float tx = static_cast<float>(std::atof(ins.args[0].c_str()));
                const float ty = static_cast<float>(std::atof(ins.args[1].c_str()));
                const float cx = snap.cursor_found ? snap.cursor_x : snap.local_player.x + 64.0f;
                const float cy = snap.cursor_found ? snap.cursor_y : snap.local_player.y;
                const int dx = static_cast<int>(std::lround((tx - cx) / kRawAimXPerUnit));
                const int dy = static_cast<int>(std::lround((ty - cy) / kRawAimYPerUnit));
                ui::inject_raw_mouse_move(dx, dy);
                char b[128];
                std::snprintf(b, sizeof(b), "aimat (%.1f,%.1f) raw=(%d,%d) cursor_from=(%.1f,%.1f)",
                              tx, ty, dx, dy, cx, cy);
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "warp") {
            if (ins.args.size() >= 2) {
                const float wx = static_cast<float>(std::atof(ins.args[0].c_str()));
                const float wy = static_cast<float>(std::atof(ins.args[1].c_str()));
                const bool ok = game::warp_local_player(wx, wy);
                char b[128];
                std::snprintf(b, sizeof(b), "warp -> (%.1f,%.1f) ok=%d", wx, wy, ok ? 1 : 0);
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "setcursor") {
            if (ins.args.size() >= 2) {
                const float wx = static_cast<float>(std::atof(ins.args[0].c_str()));
                const float wy = static_cast<float>(std::atof(ins.args[1].c_str()));
                const bool ok = game::warp_cursor(wx, wy);
                char b[128];
                std::snprintf(b, sizeof(b), "setcursor -> (%.1f,%.1f) ok=%d", wx, wy, ok ? 1 : 0);
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "warpent" || op == "cursorent") {
            // Teleport the local player (warpent) or aim cursor (cursorent) to the
            // nearest active instance matching optional obj/parent filters, plus offset.
            const int32_t wo = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : -1;
            const int32_t wp = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : -1;
            const float ox = ins.args.size() > 2 ? static_cast<float>(std::atof(ins.args[2].c_str())) : 0.0f;
            const float oy = ins.args.size() > 3 ? static_cast<float>(std::atof(ins.args[3].c_str())) : 0.0f;
            const int32_t wid = ins.args.size() > 4 ? std::atoi(ins.args[4].c_str()) : 0;
            const bool is_cursor = (op == "cursorent");
            const float fx = is_cursor ? snap.cursor_x : snap.local_player.x;
            const float fy = is_cursor ? snap.cursor_y : snap.local_player.y;
            game::ActiveInstance tgt{};
            if (game::find_nearest_active(wo, wp, snap.local_player.found ? snap.local_player.x : fx,
                                          snap.local_player.found ? snap.local_player.y : fy, tgt, 1.0e9f, wid)) {
                const float nx = tgt.x + ox, ny = tgt.y + oy;
                const bool ok = is_cursor ? game::warp_cursor(nx, ny) : game::warp_local_player(nx, ny);
                char b[192];
                std::snprintf(b, sizeof(b), "%s tgt(obj=%d,par=%d,id=%d) pos=(%.1f,%.1f) -> (%.1f,%.1f) ok=%d",
                              is_cursor ? "cursorent" : "warpent", tgt.object_index, tgt.parent_index,
                              tgt.instance_id, tgt.x, tgt.y, nx, ny, ok ? 1 : 0);
                qa_log(b);
            } else {
                char b[128];
                std::snprintf(b, sizeof(b), "%s no match obj=%d par=%d", op.c_str(), wo, wp);
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "moveent") {
            // QA: teleport an active instance (e.g. an enemy) to an absolute world point.
            const int32_t wo = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : -1;
            const int32_t wp = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : -1;
            const float wx = ins.args.size() > 2 ? static_cast<float>(std::atof(ins.args[2].c_str())) : 0.0f;
            const float wy = ins.args.size() > 3 ? static_cast<float>(std::atof(ins.args[3].c_str())) : 0.0f;
            const int32_t wid = ins.args.size() > 4 ? std::atoi(ins.args[4].c_str()) : 0;
            const bool ok = game::move_active_instance(wo, wp, wid, wx, wy);
            char b[160];
            std::snprintf(b, sizeof(b), "moveent tgt(obj=%d,par=%d,id=%d) -> (%.1f,%.1f) ok=%d",
                          wo, wp, wid, wx, wy, ok ? 1 : 0);
            qa_log(b);
            ++g_pc;
        } else if (op == "walkent") {
            // Natural WASD walk to the nearest active instance matching optional
            // obj/parent filters, plus offset (execution approach without teleport).
            const int32_t wo = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : -1;
            const int32_t wp = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : -1;
            const float ox = ins.args.size() > 2 ? static_cast<float>(std::atof(ins.args[2].c_str())) : 0.0f;
            const float oy = ins.args.size() > 3 ? static_cast<float>(std::atof(ins.args[3].c_str())) : 0.0f;
            const int frames = ins.args.size() > 4 ? std::atoi(ins.args[4].c_str()) : 40;
            const int32_t wid = ins.args.size() > 5 ? std::atoi(ins.args[5].c_str()) : 0;
            game::ActiveInstance tgt{};
            if (game::find_nearest_active(wo, wp, snap.local_player.x, snap.local_player.y, tgt, 1.0e9f, wid)) {
                g_walk_tx = tgt.x + ox;
                g_walk_ty = tgt.y + oy;
                g_walk_left = frames > 0 ? frames : 40;
                g_walk_active = true;
                g_walk_held = 0;
                char b[192];
                std::snprintf(b, sizeof(b), "walkent tgt(obj=%d,par=%d,id=%d) pos=(%.1f,%.1f) -> target=(%.1f,%.1f)",
                              tgt.object_index, tgt.parent_index, tgt.instance_id, tgt.x, tgt.y, g_walk_tx, g_walk_ty);
                qa_log(b);
                return;
            }
            qa_log("walkent no match");
            ++g_pc;
        } else if (op == "aimto") {
            if (ins.args.size() >= 2) {
                g_aim_track_enemy = false;
                g_aim_tx = static_cast<float>(std::atof(ins.args[0].c_str()));
                g_aim_ty = static_cast<float>(std::atof(ins.args[1].c_str()));
                g_aim_total = ins.args.size() > 2 ? std::atoi(ins.args[2].c_str()) : 120;
                g_aim_tol = ins.args.size() > 3 ? static_cast<float>(std::atof(ins.args[3].c_str())) : 4.0f;
                g_aim_left = g_aim_total;
                g_aim_settle = 0;
                g_aim_on_frames = 0;
                g_aim_active = true;
                char b[128];
                std::snprintf(b, sizeof(b), "aimto start target=(%.1f,%.1f) frames=%d tol=%.1f",
                              g_aim_tx, g_aim_ty, g_aim_total, g_aim_tol);
                qa_log(b);
                return;
            }
            ++g_pc;
        } else if (op == "aimenemy") {
            g_aim_track_enemy = true;
            g_aim_obj = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : -1;
            g_aim_par = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : -1;
            g_aim_total = ins.args.size() > 2 ? std::atoi(ins.args[2].c_str()) : 180;
            g_aim_tol = ins.args.size() > 3 ? static_cast<float>(std::atof(ins.args[3].c_str())) : 5.0f;
            g_aim_id = ins.args.size() > 4 ? std::atoi(ins.args[4].c_str()) : 0;
            g_aim_left = g_aim_total;
            g_aim_settle = 0;
            g_aim_on_frames = 0;
            g_aim_active = true;
            char b[128];
            std::snprintf(b, sizeof(b), "aimenemy start obj=%d par=%d frames=%d tol=%.1f",
                          g_aim_obj, g_aim_par, g_aim_total, g_aim_tol);
            qa_log(b);
            return;
        } else if (op == "fight") {
            g_fight_obj = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : -1;
            g_fight_par = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : -1;
            g_fight_range = ins.args.size() > 2 ? static_cast<float>(std::atof(ins.args[2].c_str())) : 30.0f;
            g_fight_total = ins.args.size() > 3 ? std::atoi(ins.args[3].c_str()) : 240;
            g_fight_max_swings = ins.args.size() > 4 ? std::atoi(ins.args[4].c_str()) : 0;
            g_fight_id = ins.args.size() > 5 ? std::atoi(ins.args[5].c_str()) : 0;
            g_fight_tol = ins.args.size() > 6 ? static_cast<float>(std::atof(ins.args[6].c_str())) : 5.0f;
            if (g_fight_tol < 0.5f) g_fight_tol = 0.5f;
            g_fight_left = g_fight_total;
            g_fight_cooldown = 0;
            g_fight_swings = 0;
            g_fight_settle = 0;
            g_fight_active = true;
            char b[160];
            std::snprintf(b, sizeof(b), "fight start obj=%d par=%d range=%.1f tol=%.1f frames=%d max_swings=%d id=%d",
                          g_fight_obj, g_fight_par, g_fight_range, g_fight_tol, g_fight_total, g_fight_max_swings, g_fight_id);
            qa_log(b);
            return;
        } else if (op == "forcefocus") {
            ui::force_foreground();
            qa_log("forcefocus requested");
            ++g_pc;
        } else if (op == "wakewindow") {
            ui::wake_window_focus();
            qa_log("wakewindow requested");
            ++g_pc;
        } else if (op == "cursorat") {
            if (ins.args.size() >= 2) {
                const int x = std::atoi(ins.args[0].c_str());
                const int y = std::atoi(ins.args[1].c_str());
                ui::inject_cursor_at(x, y);
                char b[64];
                std::snprintf(b, sizeof(b), "cursorat (%d,%d)", x, y);
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "cursorworld") {
            // Move the window-level (SDL) mouse so obj=2300 maps onto a world point,
            // using the game's own view0 mapping: world = view0 + client * (480/832, 270/480).
            if (ins.args.size() >= 2) {
                const float wx = static_cast<float>(std::atof(ins.args[0].c_str()));
                const float wy = static_cast<float>(std::atof(ins.args[1].c_str()));
                const float vw = snap.view0.w > 1.0f ? snap.view0.w : 480.0f;
                const float vh = snap.view0.h > 1.0f ? snap.view0.h : 270.0f;
                const int cx = static_cast<int>(std::lround((wx - snap.view0.x) * 832.0f / vw));
                const int cy = static_cast<int>(std::lround((wy - snap.view0.y) * 480.0f / vh));
                ui::inject_cursor_at(cx, cy);
                char b[160];
                std::snprintf(b, sizeof(b), "cursorworld (%.1f,%.1f) -> client (%d,%d) view=(%.1f,%.1f)",
                              wx, wy, cx, cy, snap.view0.x, snap.view0.y);
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "clickat") {
            if (ins.args.size() >= 2) {
                const int x = std::atoi(ins.args[0].c_str());
                const int y = std::atoi(ins.args[1].c_str());
                const int button = (ins.args.size() > 2 && lower(ins.args[2]) == "right") ? 1 : 0;
                ui::inject_os_click(x, y, button, 0);
                char b[96];
                std::snprintf(b, sizeof(b), "clickat (%d,%d) %s", x, y, button ? "right" : "left");
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "room") {
            if (!ins.args.empty()) {
                const int target = std::atoi(ins.args[0].c_str());
                const bool ok = game::request_room_change(target);
                char b[96];
                std::snprintf(b, sizeof(b), "room -> %d (%s)", target, ok ? "written" : "failed");
                qa_log(b);
            }
            ++g_pc;
        } else if (op == "shot") {
            if (!ins.args.empty() && g_shot_cb) {
                char b[256];
                std::snprintf(b, sizeof(b), "shot -> %s", ins.args[0].c_str());
                qa_log(b);
                g_shot_cb(ins.args[0]);
            }
            ++g_pc;
        } else if (op == "syncmask") {
            const uint32_t m = ins.args.empty() ? 0u : static_cast<uint32_t>(std::strtoul(ins.args[0].c_str(), nullptr, 0));
            set_client_sync_mask(m);
            char b[64];
            std::snprintf(b, sizeof(b), "syncmask=%u", m);
            qa_log(b);
            ++g_pc;
        } else if (op == "dumpworld") {
            game::dump_world_objects(snap.room_id);
            ++g_pc;
        } else if (op == "instances") {
            game::dump_world_instances();
            ++g_pc;
        } else if (op == "state") {
            const int obj = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : -1;
            int par = INT32_MIN;
            int slots = 64;
            if (ins.args.size() > 1 && ins.args[1] != "*") par = std::atoi(ins.args[1].c_str());
            if (ins.args.size() > 2) slots = std::atoi(ins.args[2].c_str());
            game::dump_instance_states(obj, par, slots);
            ++g_pc;
        } else if (op == "stateall") {
            const int slots = ins.args.empty() ? 40 : std::atoi(ins.args[0].c_str());
            game::dump_instance_states_all(slots);
            ++g_pc;
        } else if (op == "walkto") {
            if (ins.args.size() >= 2) {
                g_walk_tx = static_cast<float>(std::atof(ins.args[0].c_str()));
                g_walk_ty = static_cast<float>(std::atof(ins.args[1].c_str()));
                g_walk_left = ins.args.size() > 2 ? std::atoi(ins.args[2].c_str()) : 300;
                g_walk_active = true;
                g_walk_held = 0;
                return;
            }
            ++g_pc;
        } else if (op == "enemies") {
            game::dump_world_enemies();
            ++g_pc;
        } else if (op == "rmem" || op == "rmem_abs") {
            // rmem <va> <n>: read-only dword dump at exe VA (ImageBase 0x400000).
            // rmem_abs <addr> <n>: same at a raw absolute address (heap pointers).
            const uintptr_t va = ins.args.size() > 0 ? static_cast<uintptr_t>(std::strtoull(ins.args[0].c_str(), nullptr, 0)) : 0;
            const int n = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : 1;
            const uintptr_t addr = (op == "rmem") ? game::resolve_exe_va(va) : va;
            if (!addr) {
                qa_log("rmem: unresolved address");
            } else {
                char b[192];
                std::snprintf(b, sizeof(b), "rmem %s=0x%08X (va=0x%08X) n=%d:",
                              op == "rmem" ? "va" : "abs", static_cast<unsigned int>(addr),
                              static_cast<unsigned int>(va), n);
                qa_log(b);
                qa_dump_dwords(addr, n);
            }
            ++g_pc;
        } else if (op == "rmem_ptr") {
            // rmem_ptr <va> <disp> <n>: read the 32-bit pointer stored at exe VA
            // (ImageBase 0x400000), then dump n dwords read-only at ptr+disp.
            const uintptr_t va = ins.args.size() > 0 ? static_cast<uintptr_t>(std::strtoull(ins.args[0].c_str(), nullptr, 0)) : 0;
            const int32_t disp = ins.args.size() > 1 ? static_cast<int32_t>(std::strtol(ins.args[1].c_str(), nullptr, 0)) : 0;
            const int n = ins.args.size() > 2 ? std::atoi(ins.args[2].c_str()) : 4;
            const uintptr_t slot = game::resolve_exe_va(va);
            uint32_t ptr = 0;
            char b[192];
            if (!slot || !game::read_abs_bytes(slot, &ptr, sizeof(ptr)) || !ptr) {
                std::snprintf(b, sizeof(b), "rmem_ptr va=0x%08X: ptr unreadable/null", static_cast<unsigned int>(va));
                qa_log(b);
            } else {
                const uintptr_t addr = static_cast<uintptr_t>(ptr) + static_cast<uintptr_t>(static_cast<uint32_t>(disp));
                std::snprintf(b, sizeof(b), "rmem_ptr va=0x%08X -> ptr=0x%08X +0x%X = 0x%08X n=%d:",
                              static_cast<unsigned int>(va), ptr, static_cast<unsigned int>(disp),
                              static_cast<unsigned int>(addr), n);
                qa_log(b);
                qa_dump_dwords(addr, n);
            }
            ++g_pc;
        } else if (op == "rmem_ptr2") {
            // rmem_ptr2 <va> <off_ptr> <off_dump> <n>: read the 32-bit pointer P
            // stored at exe VA (ImageBase 0x400000), read the 32-bit node pointer
            // N stored at P+off_ptr, then dump n read-only dwords at N+off_dump.
            const uintptr_t va = ins.args.size() > 0 ? static_cast<uintptr_t>(std::strtoull(ins.args[0].c_str(), nullptr, 0)) : 0;
            const int32_t off_ptr = ins.args.size() > 1 ? static_cast<int32_t>(std::strtol(ins.args[1].c_str(), nullptr, 0)) : 0;
            const int32_t off_dump = ins.args.size() > 2 ? static_cast<int32_t>(std::strtol(ins.args[2].c_str(), nullptr, 0)) : 0;
            const int n = ins.args.size() > 3 ? std::atoi(ins.args[3].c_str()) : 4;
            const uintptr_t slot = game::resolve_exe_va(va);
            uint32_t ptr = 0, node = 0;
            char b[224];
            if (!slot || !game::read_abs_bytes(slot, &ptr, sizeof(ptr)) || !ptr) {
                std::snprintf(b, sizeof(b), "rmem_ptr2 va=0x%08X: ptr unreadable/null", static_cast<unsigned int>(va));
                qa_log(b);
            } else if (!game::read_abs_bytes(static_cast<uintptr_t>(ptr) + static_cast<uint32_t>(off_ptr), &node, sizeof(node)) || !node) {
                std::snprintf(b, sizeof(b), "rmem_ptr2 va=0x%08X ptr=0x%08X +0x%X: node unreadable/null",
                              static_cast<unsigned int>(va), ptr, static_cast<unsigned int>(off_ptr));
                qa_log(b);
            } else {
                const uintptr_t addr = static_cast<uintptr_t>(node) + static_cast<uintptr_t>(static_cast<uint32_t>(off_dump));
                std::snprintf(b, sizeof(b), "rmem_ptr2 va=0x%08X -> ptr=0x%08X -> node=[ptr+0x%X]=0x%08X dump at 0x%08X (off 0x%X) n=%d:",
                              static_cast<unsigned int>(va), ptr, static_cast<unsigned int>(off_ptr), node,
                              static_cast<unsigned int>(addr), static_cast<unsigned int>(off_dump), n);
                qa_log(b);
                qa_dump_dwords(addr, n);
            }
            ++g_pc;
        } else if (op == "rresolve") {
            // rresolve <id>: read-only probe of engine id resolver 0x12D7FE0
            // (node/ref field comparison; never calls the destroy routine).
            const int32_t id = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : 0;
            game::qa_rresolve_instance(id);
            ++g_pc;
        } else if (op == "rref") {
            // rref <id>: read-only probe of the destroy-ref candidate
            // node[+0x10] (dwords +0..+1c, eq ref[+0xc]==node). No calls.
            const int32_t id = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : 0;
            game::qa_rref_instance(id);
            ++g_pc;
        } else if (op == "ndestroy") {
            // ndestroy <id>: native destroy experiment 0x12AC480(ref,0) after
            // verifying ref=[node+0x10] and [ref+0xc]==node.
            const int32_t id = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : 0;
            char b[160];
            const int r = game::qa_ndestroy_instance(id);
            std::snprintf(b, sizeof(b), "ndestroy id=%d called=%d", id, r);
            qa_log(b);
            ++g_pc;
        } else if (op == "deact") {
            // QA experiment: write active-flag slot on enemy instances of obj.
            const int obj = ins.args.size() > 0 ? std::atoi(ins.args[0].c_str()) : -1;
            const int slot = ins.args.size() > 1 ? std::atoi(ins.args[1].c_str()) : 0;
            const int val = ins.args.size() > 2 ? std::atoi(ins.args[2].c_str()) : 1;
            const int n = game::set_world_enemy_flag(obj, slot, static_cast<uint8_t>(val));
            char b[96];
            std::snprintf(b, sizeof(b), "deact obj=%d slot=%d val=%d changed=%d", obj, slot, val, n);
            qa_log(b);
            ++g_pc;
        } else if (op == "status") {
            uint32_t kb_reads = 0, mouse_reads = 0;
            ui::get_fake_raw_stats(kb_reads, mouse_reads);
            char b[640];
            int d_has_focus = 0, d_fg = 0, d_mblk = 0, d_kblk = 0, d_cx = 0, d_cy = 0;
            ui::get_focus_debug(d_has_focus, d_fg, d_mblk, d_kblk, d_cx, d_cy);
            char fbuf[96];
            std::snprintf(fbuf, sizeof(fbuf), " focus=%d fg=%d mblk=%d kblk=%d cur=(%d,%d)",
                          d_has_focus, d_fg, d_mblk, d_kblk, d_cx, d_cy);
            char vbuf[220];
            std::snprintf(vbuf, sizeof(vbuf), " view=(%.1f,%.1f %.0fx%.0f vis=%d) csr=(%.1f,%.1f found=%d) ghost=(%.1f,%.1f found=%d)",
                          snap.view0.x, snap.view0.y, snap.view0.w, snap.view0.h,
                          snap.view0.visible ? 1 : 0, snap.cursor_x, snap.cursor_y,
                          snap.cursor_found ? 1 : 0, snap.player_ghost_x, snap.player_ghost_y,
                          snap.player_ghost_found ? 1 : 0);
            std::snprintf(b, sizeof(b),
                          "status room=%d valid=%d player_found=%d pobj=%d pos=(%.1f,%.1f) tut(st=%d down=%d body=%d fx=%d) at=(%.1f,%.1f) peers=%d started=%d esync=%u raw(kb=%u mouse=%u)%s%s",
                          snap.room_id, snap.valid ? 1 : 0, snap.local_player.found ? 1 : 0,
                          snap.local_player.object_index,
                          snap.local_player.x, snap.local_player.y,
                          snap.tutorial.standing ? 1 : 0, snap.tutorial.down ? 1 : 0,
                          snap.tutorial.body ? 1 : 0, snap.tutorial.effect ? 1 : 0,
                          snap.tutorial.x, snap.tutorial.y,
                          sess.connected_peer_count(), sess.session_started() ? 1 : 0,
                          sess.enemy_sync_recv_count(), kb_reads, mouse_reads, fbuf, vbuf);
            qa_log(b);
            ++g_pc;
        } else if (op == "log") {
            std::string text = ins.raw;
            const size_t p = text.find_first_of(" \t");
            text = p == std::string::npos ? std::string() : text.substr(p + 1);
            qa_log(text);
            ++g_pc;
        } else if (op == "end") {
            qa_log("Script end");
            g_done = true;
            return;
        } else {
            qa_log("Unknown script op: " + op);
            ++g_pc;
        }
    }
}

} // namespace

void qa_set_script_path(const std::string& path) {
    g_path = path;
    g_loaded = false;
    g_done = false;
    g_code.clear();
    g_pc = 0;
    g_timer = -1;
    g_wait_frames = 0;
    g_walk_active = false;
    g_walk_left = 0;
    g_walk_held = 0;
    g_still_active = false;
    g_still_has = false;
    g_still_ok = 0;
    g_fin_active = false;
    g_fin_left = 0;
    g_fin_cd = 0;
    g_fin_clicks = 0;
    g_fight_active = false;
    g_fight_settle = 0;
    g_aim_active = false;
    g_aim_settle = 0;
    g_aim_on_frames = 0;
    g_key_releases.clear();
    g_click_releases.clear();
}

bool qa_script_enabled() {
    return !g_path.empty();
}

void qa_set_shot_callback(std::function<void(const std::string&)> cb) {
    g_shot_cb = std::move(cb);
}

void qa_tick(int frame_counter) {
    if (g_path.empty()) return;
    run_script_tick(frame_counter);
}

} // namespace hm2coop::core
