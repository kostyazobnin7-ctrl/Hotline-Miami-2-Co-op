// C++17 / Windows x86 - QA script runner for the HM2 co-op mod.
// Executes a small line-based script of synthetic inputs and memory dumps.
// Only enabled by the -coop_script command line flag.
#include "core/qa_script.hpp"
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
int g_fight_left = 0, g_fight_total = 0, g_fight_cooldown = 0, g_fight_swings = 0;
int g_fight_max_swings = 0; // 0 = unlimited; N = finish as soon as N swings were thrown
int g_fight_settle = 0;
bool g_fight_logged_aim = false;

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
        on_target = (std::fabs(tgt.x - cx) <= 6.0f && std::fabs(tgt.y - cy) <= 6.0f);
    } else {
        float err = 0.0f;
        on_target = servo_aim_once(snap, tgt.x, tgt.y, 5.0f, err);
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
                g_timer = -1; ++g_pc; continue;
            }
            if (g_timer < 0) g_timer = maxf;
            if (--g_timer <= 0) { qa_log("waitplayer TIMEOUT"); g_timer = -1; ++g_pc; continue; }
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
            g_fight_left = g_fight_total;
            g_fight_cooldown = 0;
            g_fight_swings = 0;
            g_fight_settle = 0;
            g_fight_active = true;
            char b[160];
            std::snprintf(b, sizeof(b), "fight start obj=%d par=%d range=%.1f frames=%d max_swings=%d id=%d",
                          g_fight_obj, g_fight_par, g_fight_range, g_fight_total, g_fight_max_swings, g_fight_id);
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
