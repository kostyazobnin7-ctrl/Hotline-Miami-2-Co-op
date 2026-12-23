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
struct PendingClickRelease { int button; int frames_left; bool sdl; int x; int y; };
std::vector<PendingClickRelease> g_click_releases;
std::function<void(const std::string&)> g_shot_cb;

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
            if (g_click_releases[i].sdl) {
                if (g_click_releases[i].x >= 0)
                    ui::inject_sdl_mouse_button_at(g_click_releases[i].button, false, g_click_releases[i].x, g_click_releases[i].y);
                else
                    ui::inject_sdl_mouse_button(g_click_releases[i].button, false);
            } else {
                ui::inject_raw_mouse_button(g_click_releases[i].button, false);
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
                if (g_click_releases[i].sdl) {
                    if (g_click_releases[i].x >= 0)
                        ui::inject_sdl_mouse_button_at(g_click_releases[i].button, false, g_click_releases[i].x, g_click_releases[i].y);
                    else
                        ui::inject_sdl_mouse_button(g_click_releases[i].button, false);
                } else {
                    ui::inject_raw_mouse_button(g_click_releases[i].button, false);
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
        } else if (op == "dumpworld") {
            game::dump_world_objects(snap.room_id);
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
            char b[420];
            int d_has_focus = 0, d_fg = 0, d_mblk = 0, d_kblk = 0, d_cx = 0, d_cy = 0;
            ui::get_focus_debug(d_has_focus, d_fg, d_mblk, d_kblk, d_cx, d_cy);
            char fbuf[96];
            std::snprintf(fbuf, sizeof(fbuf), " focus=%d fg=%d mblk=%d kblk=%d cur=(%d,%d)",
                          d_has_focus, d_fg, d_mblk, d_kblk, d_cx, d_cy);
            std::snprintf(b, sizeof(b),
                          "status room=%d valid=%d player_found=%d pos=(%.1f,%.1f) tut(st=%d down=%d body=%d fx=%d) at=(%.1f,%.1f) peers=%d started=%d esync=%u raw(kb=%u mouse=%u)%s",
                          snap.room_id, snap.valid ? 1 : 0, snap.local_player.found ? 1 : 0,
                          snap.local_player.x, snap.local_player.y,
                          snap.tutorial.standing ? 1 : 0, snap.tutorial.down ? 1 : 0,
                          snap.tutorial.body ? 1 : 0, snap.tutorial.effect ? 1 : 0,
                          snap.tutorial.x, snap.tutorial.y,
                          sess.connected_peer_count(), sess.session_started() ? 1 : 0,
                          sess.enemy_sync_recv_count(), kb_reads, mouse_reads, fbuf);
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
