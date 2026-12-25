#include "core/kill_report_policy.hpp"
#include "core/mod_main.hpp"
#include "core/qa_script.hpp"
#include "core/room_flow_policy.hpp"
#include "core/version.hpp"
#include "diag/crash_handler.hpp"
#include "diag/logger.hpp"
#include "game/hm2_state.hpp"
#include "game/knockdown_tracker.hpp"
#include "net/localhost_mode.hpp"
#include "net/udp_socket.hpp"
#include "persist/save_sync.hpp"
#include "persist/vanilla_save_isolation.hpp"
#include "ui/overlay.hpp"

#include "MinHook.h"

#include <d3d9.h>
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace hm2coop::core {

namespace {

loader::ExeInfo g_exe_info{};
net::NetSession g_net_session;
game::GameSnapshot g_latest_gsnap{};
sync::RemoteInterpolator g_interpolator;
std::atomic<bool> g_initialized{false};
std::atomic<bool> g_shutting_down{false};

using fn_Present   = HRESULT(WINAPI*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using fn_PresentEx = HRESULT(WINAPI*)(IDirect3DDevice9Ex*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
using fn_Reset     = HRESULT(WINAPI*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using fn_ResetEx   = HRESULT(WINAPI*)(IDirect3DDevice9Ex*, D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*);

fn_Present   p_orig_present    = nullptr;
fn_PresentEx p_orig_present_ex = nullptr;
fn_Reset     p_orig_reset      = nullptr;
fn_ResetEx   p_orig_reset_ex   = nullptr;
std::string g_shot_path;
std::atomic<bool> g_shot_taken{false};
int32_t g_auto_room = -1;
bool g_autotest = false;
std::atomic<int32_t> g_restart_room{-1};
bool g_menu_demo = false;
bool g_saw_265 = false;

// QA isolation switch: HM2_COOP_CLIENT_SYNC bitmask (or the QA op `syncmask`)
// disables client-side world writes. bit0=skip enemy x/y/angle apply,
// bit1=skip enemy suppression, bit2=skip kill reports, bit3=skip door apply,
// bit4=ignore RoomFlow (follow own natural exits), bit5=force RoomFlow overrides
// even while the local player is active in a gameplay room,
// bit6=host keeps KnockdownTracker revives alive (no deactivate; QA/gate test).
std::atomic<uint32_t> g_client_sync_mask{0};
uint32_t client_sync_mask() {
    static const bool init = [] {
        char b[24]{};
        const DWORD n = GetEnvironmentVariableA("HM2_COOP_CLIENT_SYNC", b, sizeof(b));
        if (n > 0 && n < sizeof(b))
            g_client_sync_mask.store(static_cast<uint32_t>(std::strtoul(b, nullptr, 0)));
        return true;
    }();
    (void)init;
    return g_client_sync_mask.load();
}

uint32_t get_now_ms() {
    using namespace std::chrono;
    return static_cast<uint32_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

std::string get_exe_dir() {
    char buf[MAX_PATH]{};
    GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string s(buf);
    auto pos = s.find_last_of("\\/");
    return pos != std::string::npos ? s.substr(0, pos) : ".";
}

void parse_cli_args() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return;

    const bool local = localhost_only();
    if (local) HM2_LOG_INFO("NET", "Co-op UDP restricted to 127.0.0.1");
    bool want_host = false;
    std::string join_ip;
    uint16_t port = DEFAULT_PORT;

    auto to_utf8 = [](const wchar_t* ws) -> std::string {
        if (!ws) return {};
        int len = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
        std::string out(len > 0 ? len - 1 : 0, '\0');
        if (len > 1) WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), len, nullptr, nullptr);
        return out;
    };

    std::string nick;
    for (int i = 1; i < argc; ++i) {
        std::string arg = to_utf8(argv[i]);
        if (arg == "-coop_host") {
            want_host = true;
        } else if (arg == "-coop_join" && i + 1 < argc) {
            join_ip = to_utf8(argv[++i]);
        } else if (arg == "-coop_nick" && i + 1 < argc) {
            nick = to_utf8(argv[++i]);
        } else if (arg == "-coop_port" && local) {
            if (i + 1 >= argc || !net::parse_localhost_port(to_utf8(argv[++i]), port)) {
                LocalFree(argv);
                HM2_LOG_ERR("NET", "Localhost requires a UDP port from 1024 to 65527");
                return;
            }
        } else if (arg == "-coop_port" && i + 1 < argc) {
            int p = std::atoi(to_utf8(argv[++i]).c_str());
            if (p >= 1024 && p <= 65535) port = static_cast<uint16_t>(p);
        } else if (arg == "-coop_shot" && i + 1 < argc) {
            g_shot_path = to_utf8(argv[++i]);
        } else if (arg == "-coop_room" && i + 1 < argc) {
            g_auto_room = std::atoi(to_utf8(argv[++i]).c_str());
        } else if (arg == "-coop_autotest") {
            g_autotest = true;
        } else if (arg == "-coop_script" && i + 1 < argc) {
            qa_set_script_path(to_utf8(argv[++i]));
        } else if (arg == "-coop_menu_demo") {
            g_menu_demo = true;
        }
    }
    LocalFree(argv);

    if (want_host) {
        g_net_session.start_host(port, nick.empty() ? "HostP1" : nick, g_exe_info.crc32, local);
        if (g_autotest && local) g_net_session.set_level_plan(net::LevelPlan::NativeMenu);
    } else if (!join_ip.empty()) {
        g_net_session.start_client(join_ip, port, nick.empty() ? "ClientP2" : nick, g_exe_info.crc32, local);
    }
}

void save_backbuffer_bmp(IDirect3DDevice9* dev, const std::string& path) {
    IDirect3DSurface9* bb = nullptr;
    if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return;
    D3DSURFACE_DESC desc{};
    bb->GetDesc(&desc);

    IDirect3DSurface9* sys = nullptr;
    if (SUCCEEDED(dev->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format,
                                                   D3DPOOL_SYSTEMMEM, &sys, nullptr)) && sys) {
        if (SUCCEEDED(dev->GetRenderTargetData(bb, sys))) {
            D3DLOCKED_RECT lr{};
            if (SUCCEEDED(sys->LockRect(&lr, nullptr, D3DLOCK_READONLY))) {
                FILE* fp = std::fopen(path.c_str(), "wb");
                if (fp) {
                    uint32_t row_bytes = desc.Width * 4;
                    uint32_t img_bytes = row_bytes * desc.Height;
                    uint32_t file_size = 54 + img_bytes;
                    uint8_t hdr[54]{};
                    hdr[0] = 'B'; hdr[1] = 'M';
                    std::memcpy(hdr + 2, &file_size, 4);
                    uint32_t off = 54;
                    std::memcpy(hdr + 10, &off, 4);
                    uint32_t bi_size = 40;
                    std::memcpy(hdr + 14, &bi_size, 4);
                    int32_t w = static_cast<int32_t>(desc.Width);
                    int32_t h = -static_cast<int32_t>(desc.Height); // top-down
                    std::memcpy(hdr + 18, &w, 4);
                    std::memcpy(hdr + 22, &h, 4);
                    uint16_t planes = 1, bpp = 32;
                    std::memcpy(hdr + 26, &planes, 2);
                    std::memcpy(hdr + 28, &bpp, 2);
                    std::memcpy(hdr + 34, &img_bytes, 4);
                    std::fwrite(hdr, 1, 54, fp);
                    const uint8_t* src = static_cast<const uint8_t*>(lr.pBits);
                    for (UINT y = 0; y < desc.Height; ++y) {
                        std::fwrite(src + y * lr.Pitch, 1, row_bytes, fp);
                    }
                    std::fclose(fp);
                    HM2_LOG_INFO("UI", "Saved DX9 backbuffer screenshot -> " + path);
                }
                sys->UnlockRect();
            }
        }
        sys->Release();
    }
    bb->Release();
}

void process_present_frame(IDirect3DDevice9* dev) {
    if (g_shutting_down.load() || !dev) return;

    static bool overlay_tried = false;
    if (!overlay_tried) {
        D3DDEVICE_CREATION_PARAMETERS params{};
        if (SUCCEEDED(dev->GetCreationParameters(&params)) && params.hFocusWindow) {
            overlay_tried = true;
            ui::init_overlay(params.hFocusWindow, dev);
        }
    }

    static int32_t last_room = -999;
    static int frame_cnt = 0;
    static int room_frames = 0;
    static bool dumped_world = false;
    ++frame_cnt;
    ++room_frames;
    auto gsnap = game::read_game_snapshot();
    if (gsnap.valid && gsnap.room_id != last_room) {
        last_room = gsnap.room_id;
        room_frames = 0;
        dumped_world = false;
        char gbuf[192];
        std::snprintf(gbuf, sizeof(gbuf),
                      "Room changed -> %d | View0=(%.1f,%.1f %.0fx%.0f vis=%d)",
                      gsnap.room_id, gsnap.view0.x, gsnap.view0.y,
                      gsnap.view0.w, gsnap.view0.h, gsnap.view0.visible ? 1 : 0);
        HM2_LOG_INFO("GAME", gbuf);
    }
    static bool saw_265 = false;
    if (gsnap.valid && gsnap.room_id == 265) { saw_265 = true; g_saw_265 = true; }
    if (gsnap.valid && g_menu_demo && saw_265 && gsnap.room_id == 265 && room_frames % 50 == 30) {
        ui::inject_raw_key(VK_RETURN, true);
    } else if (gsnap.valid && g_menu_demo && saw_265 && gsnap.room_id == 265 && room_frames % 50 == 35) {
        ui::inject_raw_key(VK_RETURN, false);
    }
    // Each test process must use its own native campaign initialization.
    // Always release a key even if pressing it changed rooms.
    if (g_autotest && !qa_script_enabled()) {
        static int release_frame = 0;
        if (release_frame && frame_cnt >= release_frame) {
            ui::inject_raw_key(VK_RETURN, false);
            release_frame = 0;
        }
        if (!release_frame && gsnap.valid && saw_265 && !gsnap.local_player.found &&
            room_frames % 60 == 30 && (gsnap.room_id == 265 || gsnap.room_id == 384 ||
            g_net_session.session_started() || !localhost_only())) {
            ui::inject_raw_key(VK_RETURN, true);
            release_frame = frame_cnt + 5;
        }
    }

    g_latest_gsnap = gsnap;

    if (qa_script_enabled()) {
        static bool shot_cb_set = false;
        if (!shot_cb_set) {
            shot_cb_set = true;
            qa_set_shot_callback([dev](const std::string& p) { save_backbuffer_bmp(dev, p); });
        }
        qa_tick(frame_cnt);
    }

    uint32_t now_ms = get_now_ms();
    g_net_session.set_local_mask_choice(ui::get_lobby_mask_choice());
    g_net_session.update(now_ms);

    if ((g_autotest || qa_script_enabled()) && g_net_session.state() == net::ConnectionState::Connected) {
        static bool sent_auto_ready = false;
        if (!sent_auto_ready && g_net_session.has_level_plan()) {
            sent_auto_ready = true;
            g_net_session.set_local_ready(true);
        }
        if (g_net_session.role() == net::Role::Host && !g_net_session.session_started() && (gsnap.local_player.found || localhost_only())) {
            g_net_session.start_session(static_cast<uint32_t>(gsnap.room_id));
        }
    }

    if (g_net_session.state() == net::ConnectionState::Connected) {
        net::PlayerStatePayload pst{};
        pst.tick = static_cast<uint32_t>(frame_cnt);
        pst.room_id = gsnap.room_id >= 0 ? static_cast<uint32_t>(gsnap.room_id) : 0;
        pst.sprite_id = ui::get_selected_skin();
        if (gsnap.local_player.found) {
            static float prev_lx = 0.0f, prev_ly = 0.0f;
            static bool has_prev_l = false;
            // A dead local player keeps its par=36 slot as obj=85 (room 11:
            // alive 185 -> dead 85). Clear the alive bit so the overlay stops
            // drawing that teammate and peers do not count them as present.
            const bool dead = game::is_dead_player_state(gsnap.local_player.object_index,
                                                         gsnap.local_player.parent_index);
            bool moving = !dead && has_prev_l && (std::fabs(gsnap.local_player.x - prev_lx) > 0.05f ||
                                                  std::fabs(gsnap.local_player.y - prev_ly) > 0.05f);
            prev_lx = gsnap.local_player.x;
            prev_ly = gsnap.local_player.y;
            has_prev_l = true;
            pst.flags = static_cast<uint8_t>((dead ? 0 : 1) | (moving ? 8 : 0));
            pst.x = gsnap.local_player.x;
            pst.y = gsnap.local_player.y;
            pst.angle = gsnap.local_player.angle;
            pst.sprite_id = ui::get_selected_skin();
            pst.frame = gsnap.local_player.image_index;
        }
        if (gsnap.room_id == 2 && g_exe_info.crc32 == 0x78060780 && gsnap.local_player.found) {
            if (gsnap.tutorial.down) pst.flags |= net::TUTORIAL_DOWN;
            if (gsnap.tutorial.finished()) pst.flags |= net::TUTORIAL_FINISHED;
        }
        if (local_autotest()) {
            static uint8_t prior = 0;
            const auto outcome = uint8_t(pst.flags & (net::TUTORIAL_DOWN | net::TUTORIAL_FINISHED));
            if (outcome != prior) {
                HM2_LOG_INFO("COMBAT", "Native tutorial state=" + std::to_string(outcome));
                prior = outcome;
            }
        }
        g_net_session.send_local_player_state(pst);

        // Sync doors at ~10Hz when in gameplay room
        static uint32_t last_door_send_ms = 0;
        if (gsnap.local_player.found && now_ms - last_door_send_ms >= 100) {
            last_door_send_ms = now_ms;
            auto doors = game::read_world_doors();
            if (!doors.empty()) {
                net::DoorsPayload dp{};
                dp.room_id = gsnap.room_id;
                dp.count = static_cast<uint32_t>(std::min<size_t>(doors.size(), net::MAX_SYNC_DOORS));
                for (uint32_t i = 0; i < dp.count; ++i) {
                    dp.doors[i].x = doors[i].x;
                    dp.doors[i].y = doors[i].y;
                    dp.doors[i].angle = doors[i].angle;
                    dp.doors[i].object_index = doors[i].object_index;
                }
                g_net_session.send_doors(dp);
                if (g_net_session.role() == net::Role::Host) {
                    static bool logged_open_door = false;
                    if (!logged_open_door) {
                        for (uint32_t i = 0; i < dp.count; ++i) {
                            if (std::fabs(dp.doors[i].angle) > 1.0f) {
                                logged_open_door = true;
                                char dbuf[128];
                                std::snprintf(dbuf, sizeof(dbuf), "Host door moved at (%.1f,%.1f) ang=%.1f",
                                              dp.doors[i].x, dp.doors[i].y, dp.doors[i].angle);
                                HM2_LOG_INFO("DOORS", dbuf);
                                break;
                            }
                        }
                    }
                }
            }
        }

        // Host-authoritative enemy snapshots (10 Hz) and client application.
        if (g_net_session.role() == net::Role::Host && g_net_session.session_started() &&
            gsnap.valid && gsnap.room_id > 0 && gsnap.local_player.found) {
            static game::KnockdownTracker kd_tracker;
            static int32_t kd_room = -1;
            static uint32_t last_enemy_send_ms = 0;
            // Keep host knockdowns permanent for the whole team. A punch drops
            // the enemy from this list and leaves an obj=80 (objKnockedOut)
            // marker; ~7 s later the victim gets up as a fresh instance.
            // Clients already suppressed their local copy when the enemy left
            // the snapshot, so the revived instance is deactivated here.
            // Checked EVERY frame, not on the 10 Hz snapshot tick: in s326 the
            // revived 100781 (id 200935) appeared and killed the player 10 ms
            // before the next 100 ms tick could suppress it.
            // QA sync mask bit6 (64): keep revives alive instead (deactivation
            // is not a native death and does not open clear-gated rooms such
            // as room 11 -> 12; p3/s329). The revive is still logged.
            if (kd_room != gsnap.room_id) {
                kd_room = gsnap.room_id;
                kd_tracker.reset();
            }
            const bool kd_suppress = (client_sync_mask() & 64u) == 0;
            const auto enemies = game::read_world_enemies();
            std::vector<game::KnockdownEnemy> kd_current;
            kd_current.reserve(enemies.size());
            for (const auto& e : enemies)
                kd_current.push_back({e.instance_id, e.object_index, e.x, e.y});
            std::vector<game::KnockdownEnemy> kd_markers;
            for (const auto& m : game::read_world_instances_by_object(80, -1))
                kd_markers.push_back({m.instance_id, m.object_index, m.x, m.y});
            const auto revived = kd_tracker.observe(kd_current, kd_markers, now_ms);
            std::vector<int32_t> kd_suppressed;
            for (const auto& rv : revived) {
                if (!kd_suppress) {
                    kd_tracker.confirm_suppressed(rv.instance_id);
                    char kb[224];
                    std::snprintf(kb, sizeof(kb),
                                  "Host kept revived enemy=%d obj=%d pos=(%.1f,%.1f) alive (syncmask bit6; dropped (%.1f,%.1f) %u ms ago)",
                                  rv.instance_id, rv.object_index, rv.x, rv.y, rv.dropped_x, rv.dropped_y, rv.elapsed_ms);
                    HM2_LOG_INFO("COMBAT", kb);
                    continue;
                }
                if (game::deactivate_world_enemy(rv.instance_id, rv.object_index, rv.x, rv.y) != 1) continue;
                kd_tracker.confirm_suppressed(rv.instance_id);
                kd_suppressed.push_back(rv.instance_id);
                char kb[224];
                std::snprintf(kb, sizeof(kb),
                              "Host suppressed revived enemy=%d obj=%d pos=(%.1f,%.1f) (knockdown kept permanent, dropped (%.1f,%.1f) %u ms ago)",
                              rv.instance_id, rv.object_index, rv.x, rv.y, rv.dropped_x, rv.dropped_y, rv.elapsed_ms);
                HM2_LOG_INFO("COMBAT", kb);
            }
            if (last_enemy_send_ms == 0 || now_ms - last_enemy_send_ms >= 100) {
                last_enemy_send_ms = now_ms;
                net::EnemySyncPayload es{};
                es.room_id = gsnap.room_id;
                es.host_tick = static_cast<uint32_t>(frame_cnt);
                for (size_t i = 0; i < enemies.size() && es.count < net::MAX_SYNC_ENEMIES; ++i) {
                    const auto& e = enemies[i];
                    bool suppressed_now = false;
                    for (int32_t sid : kd_suppressed)
                        if (sid == e.instance_id) { suppressed_now = true; break; }
                    if (suppressed_now) continue;
                    auto& out = es.enemies[es.count++];
                    out.instance_id = e.instance_id;
                    out.object_index = e.object_index;
                    out.x = e.x;
                    out.y = e.y;
                    out.angle = e.angle;
                }
                g_net_session.send_enemy_sync(es);
                static bool logged_host_enemies = false;
                if (!logged_host_enemies && es.count > 0) {
                    logged_host_enemies = true;
                    HM2_LOG_INFO("COMBAT", "Host broadcasting enemies room=" + std::to_string(es.room_id) +
                                 " count=" + std::to_string(es.count));
                }
            }
            // Client-reported engagement removes that host-owned enemy for everyone.
            net::CombatEventPayload ev{};
            while (g_net_session.consume_pending_combat_event(ev)) {
                if (ev.room_id != gsnap.room_id) continue;
                const int down = game::deactivate_world_enemy(ev.instance_id, ev.object_index, ev.x, ev.y);
                if (down == 1) kd_tracker.forget(ev.instance_id);
                HM2_LOG_INFO("COMBAT", "Host applied client event kind=" + std::to_string(ev.kind) +
                             " enemy=" + std::to_string(ev.instance_id) + " room=" + std::to_string(ev.room_id) +
                             (down ? " deactivated=1" : " deactivated=0"));
            }
        } else if (g_net_session.role() == net::Role::Client && g_net_session.session_started()) {
            static uint32_t last_apply_log_ms = 0;
            static int32_t snap_room = -1;
            static uint32_t snap_ms = 0;
            static bool snap_truncated = false;
            static std::vector<game::EnemyState> snap_enemies;
            static std::vector<game::EnemyState> prev_local;
            static int32_t tracked_room = -1;
            struct PendingKillReport {
                int32_t instance_id;
                int32_t object_index;
                float x;
                float y;
                uint32_t started_ms;
                uint32_t last_sent_ms;
            };
            static std::vector<PendingKillReport> pending_reports;
            if (!gsnap.valid || gsnap.room_id <= 0 || !gsnap.local_player.found) {
                prev_local.clear();
                pending_reports.clear();
                tracked_room = gsnap.valid ? gsnap.room_id : -1;
            } else {
                if (tracked_room != gsnap.room_id) {
                    tracked_room = gsnap.room_id;
                    prev_local.clear();
                    pending_reports.clear();
                    snap_enemies.clear();
                    snap_room = -1;
                    snap_ms = 0;
                    snap_truncated = false;
                }
                const auto locals_now = game::read_world_enemies();

                const bool fresh_snapshot = snap_room == gsnap.room_id && snap_ms != 0 &&
                                            now_ms - snap_ms < 1000;

                // 1) Local kill/knockdown detection -> pending report to host.
                if ((client_sync_mask() & 4u) == 0) {
                    for (const auto& prev : prev_local) {
                        bool still_local = false;
                        for (const auto& cur : locals_now)
                            if (cur.instance_id == prev.instance_id) { still_local = true; break; }
                        if (still_local) continue;
                        bool host_alive = false;
                        for (const auto& he : snap_enemies)
                            if (he.instance_id == prev.instance_id) { host_alive = true; break; }
                        bool already = false;
                        for (const auto& pr : pending_reports)
                            if (pr.instance_id == prev.instance_id) { already = true; break; }
                        if (!should_report_client_kill(fresh_snapshot, host_alive, already)) continue;
                        pending_reports.push_back({prev.instance_id, prev.object_index, prev.x, prev.y, now_ms, 0});
                    }
                }

                // 2) Apply the newest host snapshot.
                net::EnemySyncPayload es{};
                if ((client_sync_mask() & 1u) == 0 && g_net_session.consume_pending_enemy_sync(es) && es.room_id == gsnap.room_id) {
                    snap_enemies.clear();
                    for (uint32_t i = 0; i < es.count; ++i) {
                        game::EnemyState st{};
                        st.instance_id = es.enemies[i].instance_id;
                        st.object_index = es.enemies[i].object_index;
                        st.x = es.enemies[i].x;
                        st.y = es.enemies[i].y;
                        st.angle = es.enemies[i].angle;
                        snap_enemies.push_back(st);
                    }
                    snap_room = es.room_id;
                    snap_ms = now_ms;
                    snap_truncated = es.count >= net::MAX_SYNC_ENEMIES;
                    const int updated = game::apply_world_enemies(snap_enemies);
                    if (last_apply_log_ms == 0 || now_ms - last_apply_log_ms >= 1500) {
                        last_apply_log_ms = now_ms;
                        HM2_LOG_INFO("COMBAT", "EnemySync applied " + std::to_string(updated) + "/" +
                                     std::to_string(snap_enemies.size()) + " room=" + std::to_string(es.room_id) +
                                     " seq=" + std::to_string(es.seq));
                    }
                }

                // 3) Retry kill reports until the host snapshot drops that enemy (or 3 s).
                for (auto it = pending_reports.begin(); it != pending_reports.end();) {
                    bool host_has = false;
                    for (const auto& he : snap_enemies)
                        if (he.instance_id == it->instance_id) { host_has = true; break; }
                    if (fresh_snapshot && !host_has) {
                        it = pending_reports.erase(it);
                        continue;
                    }
                    if (now_ms - it->started_ms > 3000) {
                        HM2_LOG_INFO("COMBAT", "Client kill report timed out enemy=" + std::to_string(it->instance_id));
                        it = pending_reports.erase(it);
                        continue;
                    }
                    if (it->last_sent_ms == 0 || now_ms - it->last_sent_ms >= 160) {
                        const bool first_send = it->last_sent_ms == 0;
                        net::CombatEventPayload ce{};
                        ce.room_id = gsnap.room_id;
                        ce.instance_id = it->instance_id;
                        ce.object_index = it->object_index;
                        ce.x = it->x;
                        ce.y = it->y;
                        ce.kind = static_cast<uint8_t>(net::CombatEventType::Kill);
                        g_net_session.send_combat_event(ce);
                        it->last_sent_ms = now_ms;
                        if (first_send) {
                            HM2_LOG_INFO("COMBAT", "Client reported enemy=" + std::to_string(it->instance_id) +
                                         " obj=" + std::to_string(it->object_index) +
                                         " room=" + std::to_string(ce.room_id));
                        }
                    }
                    ++it;
                }

                // 4) Local enemies absent from a fresh host snapshot were removed by host.
                if ((client_sync_mask() & 2u) == 0) {
                    for (const auto& loc : locals_now) {
                        bool listed = false;
                        for (const auto& he : snap_enemies)
                            if (he.instance_id == loc.instance_id) { listed = true; break; }
                        if (listed) continue;
                        bool pending_local = false;
                        for (const auto& pr : pending_reports)
                            if (pr.instance_id == loc.instance_id) { pending_local = true; break; }
                        if (!should_suppress_client_enemy(fresh_snapshot, snap_truncated, pending_local)) continue;
                        const int down = game::deactivate_world_enemy(loc.instance_id, loc.object_index, loc.x, loc.y);
                        if (down) {
                            HM2_LOG_INFO("COMBAT", "Client suppressed enemy=" + std::to_string(loc.instance_id) +
                                         " obj=" + std::to_string(loc.object_index) + " (removed on host)");
                            break;
                        }
                    }
                }
                prev_local = game::read_world_enemies();
            }
        }

        for (const auto& p : g_net_session.peers()) {
            if (p.occupied && p.has_state && p.player_id != g_net_session.local_player_id()) {
                g_interpolator.push_snapshot(p.player_id, now_ms, p.last_state);
            }
        }

        // Sync Pause (Escape) in gameplay rooms + SaveSync on client
        if (g_net_session.role() == net::Role::Host && g_net_session.session_started() &&
            g_net_session.level_plan() == net::LevelPlan::NativeMenu && gsnap.valid &&
            gsnap.room_id > 0 && gsnap.local_player.found && !ui::is_menu_open()) {
            static bool restart_down = false;
            DWORD pid = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &pid);
            const bool down = pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_F6) & 0x8000);
            if (down && !restart_down) g_restart_room.store(gsnap.room_id);
            restart_down = down;
        }
        if (gsnap.local_player.found && g_net_session.role() == net::Role::Host) {
            static bool esc_prev = false;
            bool esc_now = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
            if (esc_now && !esc_prev) {
                net::StoryEventPayload ev{};
                ev.event_type = static_cast<uint8_t>(net::StoryEventType::PauseState);
                ev.room_id = gsnap.room_id;
                ev.arg0 = 1;
                g_net_session.send_story_event(ev);
                HM2_LOG_INFO("FLOW", "Host broadcast StoryEvent::PauseState");
            }
            esc_prev = esc_now;
        }
        if (g_net_session.role() == net::Role::Client) {
            std::vector<uint8_t> sdata;
            uint32_t scrc = 0;
            if (g_net_session.consume_received_save(sdata, scrc)) {
                if (persist::compute_crc32(sdata.data(), sdata.size()) == scrc && persist::write_coop_save(sdata)) {
                    HM2_LOG_INFO("PERSIST", "Client synced isolated coop save (" + std::to_string(sdata.size()) + " bytes)");
                }
            }
        }
    }

    // Only the confirmed tutorial target can receive a shared execution.
    // Repeated snapshots carry the result, never raw key codes or a movement command.
    static game::TutorialAssist assist;
    bool partner_finished = false;
    DWORD foreground_pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foreground_pid);
    const bool active = g_exe_info.crc32 == 0x78060780 && gsnap.valid && gsnap.room_id == 2 &&
        gsnap.local_player.found && g_net_session.state() == net::ConnectionState::Connected &&
        g_net_session.session_started() && g_net_session.level_plan() == net::LevelPlan::NativeMenu &&
        !ui::is_menu_open() && (!qa_script_enabled() || g_autotest) &&
        (local_autotest() || foreground_pid == GetCurrentProcessId());
    if (active) {
        for (const auto& peer : g_net_session.peers()) {
            if (peer.occupied && peer.has_state && peer.player_id != g_net_session.local_player_id() &&
                now_ms - peer.sample_ms < 350 && peer.last_state.room_id == 2 &&
                (peer.last_state.flags & 1) && (peer.last_state.flags & net::TUTORIAL_FINISHED))
                partner_finished = true;
        }
    }
    const auto key = assist.step(active, partner_finished,
        gsnap.tutorial.in_reach(gsnap.local_player.x, gsnap.local_player.y));
    if (key != game::AssistKey::None) {
        ui::inject_raw_key(VK_SPACE, key == game::AssistKey::Press);
        if (key == game::AssistKey::Press) HM2_LOG_INFO("COMBAT", "Applying teammate tutorial finish in reach");
    }

    // Render ImGui directly onto the BackBuffer
    IDirect3DSurface9* old_rt = nullptr;
    IDirect3DSurface9* bb = nullptr;
    dev->GetRenderTarget(0, &old_rt);
    if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) && bb) {
        dev->SetRenderTarget(0, bb);
        if (SUCCEEDED(dev->BeginScene())) {
            ui::render_overlay();
            dev->EndScene();
        }
        bb->Release();
    }
    if (old_rt) {
        dev->SetRenderTarget(0, old_rt);
        old_rt->Release();
    }

    if (gsnap.valid && g_menu_demo && is_in_main_menu()) {
        static int menu_demo_frames = 0;
        ++menu_demo_frames;
        if (menu_demo_frames == 80 && !g_shot_path.empty()) {
            save_backbuffer_bmp(dev, g_shot_path + ".16.bmp");
            ui::set_coop_screen(ui::CoopScreen::Main);
        } else if (menu_demo_frames == 100 && !g_shot_path.empty()) {
            save_backbuffer_bmp(dev, g_shot_path + ".17.bmp");
            ui::set_coop_screen(ui::CoopScreen::CharSelect);
        } else if (menu_demo_frames == 120 && !g_shot_path.empty()) {
            save_backbuffer_bmp(dev, g_shot_path + ".19.bmp");
            ui::set_coop_screen(ui::CoopScreen::Lobby);
        } else if (menu_demo_frames == 140 && !g_shot_path.empty()) {
            save_backbuffer_bmp(dev, g_shot_path + ".18.bmp");
            g_shot_taken.store(true);
        }
    }

    static int gameplay_frames = 0;
    bool together = g_net_session.session_started() && g_net_session.connected_peer_count() >= 2;
    for (const auto& peer : g_net_session.peers()) {
        if (peer.occupied && peer.player_id != g_net_session.local_player_id() &&
            (!peer.has_state || !(peer.last_state.flags & 1) || int32_t(peer.last_state.room_id) != gsnap.room_id))
            together = false;
    }
    if (gsnap.valid && gsnap.local_player.found &&
        (!g_autotest || !localhost_only() || together || gameplay_frames > 0)) {
        ++gameplay_frames;
        if (gameplay_frames == 1) {
            char pbuf[192];
            std::snprintf(pbuf, sizeof(pbuf),
                          "LocalPlayer DETECTED: id=%d obj=%d par=%d pos=(%.1f, %.1f) spr=%d ang=%.1f",
                          gsnap.local_player.instance_id, gsnap.local_player.object_index,
                          gsnap.local_player.parent_index, gsnap.local_player.x, gsnap.local_player.y,
                          gsnap.local_player.sprite_index, gsnap.local_player.angle);
            HM2_LOG_INFO("GAME", pbuf);
            game::dump_world_objects(gsnap.room_id);
        }
        const bool legacy_autotest = g_autotest && !qa_script_enabled();
        // In autotest mode, clients separate in different directions (P2: right+up, P3: left, P4: down)
        if (legacy_autotest && g_net_session.role() == net::Role::Client) {
            uint8_t pid = g_net_session.local_player_id();
            if (pid == 1) {
                if (gameplay_frames == 40) ui::inject_raw_key(0x44, true);   // D
                if (gameplay_frames == 90) ui::inject_raw_key(0x44, false);
                if (gameplay_frames == 95) ui::inject_raw_key(0x57, true);   // W
                if (gameplay_frames == 145) ui::inject_raw_key(0x57, false);
            } else if (pid == 2) {
                if (gameplay_frames == 40) ui::inject_raw_key(0x41, true);   // A
                if (gameplay_frames == 100) ui::inject_raw_key(0x41, false);
            } else if (pid == 3) {
                if (gameplay_frames == 40) ui::inject_raw_key(0x53, true);   // S
                if (gameplay_frames == 95) ui::inject_raw_key(0x53, false);
            }
        }
        // In autotest mode, host walks left to x~192 then up through door (192,452) to test real door physics
        if (legacy_autotest && g_net_session.role() == net::Role::Host) {
            if (gameplay_frames == 10) ui::inject_raw_key(0x41, true);   // A down (left to x~192)
            if (gameplay_frames == 65) ui::inject_raw_key(0x41, false);  // A up
            if (gameplay_frames == 70) ui::inject_raw_key(0x57, true);   // W down (up through door 192,452)
            if (gameplay_frames == 125) ui::inject_raw_key(0x57, false); // W up
            if (gameplay_frames == 150) {
                ui::inject_raw_key(VK_ESCAPE, true);
                ui::inject_raw_key(VK_ESCAPE, false);
                net::StoryEventPayload ev{};
                ev.event_type = static_cast<uint8_t>(net::StoryEventType::PauseState);
                ev.seq = 1;
                ev.room_id = gsnap.room_id;
                ev.arg0 = 1;
                g_net_session.send_story_event(ev);
                HM2_LOG_INFO("FLOW", "Host triggered StoryEvent::PauseState (on)");
            }
            if (gameplay_frames == 170) {
                ui::inject_raw_key(VK_ESCAPE, true);
                ui::inject_raw_key(VK_ESCAPE, false);
                net::StoryEventPayload ev{};
                ev.event_type = static_cast<uint8_t>(net::StoryEventType::PauseState);
                ev.seq = 2;
                ev.room_id = gsnap.room_id;
                ev.arg0 = 0;
                g_net_session.send_story_event(ev);
                HM2_LOG_INFO("FLOW", "Host triggered StoryEvent::PauseState (off)");
            }
            if (gameplay_frames == 195 && localhost_only()) g_restart_room.store(gsnap.room_id);
        }
        if (legacy_autotest && localhost_only() && gsnap.room_id == 2) {
            const bool initiator = g_net_session.role() == net::Role::Host;
            const int n = gameplay_frames - (initiator ? 300 : 550);
            {
                if (n == 10 || n == 60) ui::inject_raw_key('A', n == 10);
                if (n == 70 || n == 109) ui::inject_raw_key('W', n == 70);
                if (initiator && n >= 130 && n < 300 && (n % 20 == 10 || n % 20 == 15))
                    ui::inject_raw_key(VK_SPACE, n % 20 == 10);
                if (initiator && n >= 160 && n < 300 && (n % 14 == 0 || n % 14 == 4))
                    ui::test_click(n % 14 == 0);
            }
            if (n == 129 || n == 165 || n == 310) {
                HM2_LOG_INFO("QA", "Combat frame=" + std::to_string(n));
                game::dump_world_objects(gsnap.room_id);
                if (!g_shot_path.empty()) save_backbuffer_bmp(dev, g_shot_path + "." + std::to_string(n) + ".bmp");
            }
        }
        if (legacy_autotest && gameplay_frames == 260) {
            char line[128];
            std::snprintf(line, sizeof(line), "After restart room=%d position=(%.1f,%.1f)",
                          gsnap.room_id, gsnap.local_player.x, gsnap.local_player.y);
            HM2_LOG_INFO("QA", line);
            if (!g_shot_path.empty()) save_backbuffer_bmp(dev, g_shot_path + ".restart.bmp");
        }
        if (!g_shot_path.empty() && gameplay_frames == 30) {
            save_backbuffer_bmp(dev, g_shot_path + ".early.bmp");
        }
    }

    if (g_autotest && frame_cnt == 1650 && !g_shot_path.empty())
        save_backbuffer_bmp(dev, g_shot_path + ".menu.bmp");
    if (!g_shot_path.empty() && !g_shot_taken.load() && (gameplay_frames >= 130 || frame_cnt >= 3600)) {
        g_shot_taken.store(true);
        save_backbuffer_bmp(dev, g_shot_path);
    }
}

HRESULT WINAPI hook_Present(IDirect3DDevice9* dev, const RECT* pSrc, const RECT* pDst,
                            HWND hDest, const RGNDATA* pDirty) {
    static std::atomic<bool> first_call{false};
    if (!first_call.exchange(true)) HM2_LOG_INFO("LOADER", "First IDirect3DDevice9::Present call!");
    process_present_frame(dev);
    return p_orig_present ? p_orig_present(dev, pSrc, pDst, hDest, pDirty) : D3D_OK;
}

HRESULT WINAPI hook_PresentEx(IDirect3DDevice9Ex* dev, const RECT* pSrc, const RECT* pDst,
                              HWND hDest, const RGNDATA* pDirty, DWORD dwFlags) {
    static std::atomic<bool> first_call{false};
    if (!first_call.exchange(true)) HM2_LOG_INFO("LOADER", "First IDirect3DDevice9Ex::PresentEx call!");
    process_present_frame(dev);
    return p_orig_present_ex ? p_orig_present_ex(dev, pSrc, pDst, hDest, pDirty, dwFlags) : D3D_OK;
}

HRESULT WINAPI hook_Reset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pPresentationParameters) {
    ui::on_device_lost();
    HRESULT hr = p_orig_reset ? p_orig_reset(dev, pPresentationParameters) : D3D_OK;
    if (SUCCEEDED(hr)) ui::on_device_reset();
    return hr;
}

HRESULT WINAPI hook_ResetEx(IDirect3DDevice9Ex* dev, D3DPRESENT_PARAMETERS* pPP, D3DDISPLAYMODEEX* pMode) {
    ui::on_device_lost();
    HRESULT hr = p_orig_reset_ex ? p_orig_reset_ex(dev, pPP, pMode) : D3D_OK;
    if (SUCCEEDED(hr)) ui::on_device_reset();
    return hr;
}

using fn_Direct3DCreate9   = IDirect3D9*(WINAPI*)(UINT);
using fn_Direct3DCreate9Ex = HRESULT(WINAPI*)(UINT, IDirect3D9Ex**);
using fn_CreateDevice      = HRESULT(WINAPI*)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);

fn_Direct3DCreate9   p_orig_d3d9_create   = nullptr;
fn_Direct3DCreate9Ex p_orig_d3d9_createex = nullptr;
fn_CreateDevice      p_orig_create_device = nullptr;

void hook_device_vtable(IDirect3DDevice9* dev, bool is_ex = false) {
    if (!dev || p_orig_present) return;
    void** vtable = *reinterpret_cast<void***>(dev);
    void* reset_addr = vtable[16];
    void* present_addr = vtable[17];

    if (MH_CreateHook(present_addr, reinterpret_cast<void*>(&hook_Present),
                      reinterpret_cast<void**>(&p_orig_present)) == MH_OK) {
        MH_EnableHook(present_addr);
    }
    if (MH_CreateHook(reset_addr, reinterpret_cast<void*>(&hook_Reset),
                      reinterpret_cast<void**>(&p_orig_reset)) == MH_OK) {
        MH_EnableHook(reset_addr);
    }
    if (is_ex) {
        void* present_ex_addr = vtable[121];
        void* reset_ex_addr = vtable[132];
        if (MH_CreateHook(present_ex_addr, reinterpret_cast<void*>(&hook_PresentEx),
                          reinterpret_cast<void**>(&p_orig_present_ex)) == MH_OK) {
            MH_EnableHook(present_ex_addr);
        }
        if (MH_CreateHook(reset_ex_addr, reinterpret_cast<void*>(&hook_ResetEx),
                          reinterpret_cast<void**>(&p_orig_reset_ex)) == MH_OK) {
            MH_EnableHook(reset_ex_addr);
        }
    }
    HM2_LOG_INFO("LOADER", is_ex ? "Hooked IDirect3DDevice9Ex Present/PresentEx + Reset/ResetEx!"
                                 : "Hooked IDirect3DDevice9 Present + Reset!");
}

HRESULT WINAPI hook_CreateDevice(IDirect3D9* d3d, UINT adapter, D3DDEVTYPE type, HWND hFocus,
                                 DWORD behavior, D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** ppDev) {
    HRESULT hr = p_orig_create_device(d3d, adapter, type, hFocus, behavior, pp, ppDev);
    if (SUCCEEDED(hr) && ppDev && *ppDev) {
        hook_device_vtable(*ppDev, false);
    }
    return hr;
}

using fn_CreateDeviceEx = HRESULT(WINAPI*)(IDirect3D9Ex*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*, IDirect3DDevice9Ex**);
fn_CreateDeviceEx p_orig_create_device_ex = nullptr;

HRESULT WINAPI hook_CreateDeviceEx(IDirect3D9Ex* d3d, UINT adapter, D3DDEVTYPE type, HWND hFocus,
                                   DWORD behavior, D3DPRESENT_PARAMETERS* pp, D3DDISPLAYMODEEX* pFullscreenMode,
                                   IDirect3DDevice9Ex** ppDev) {
    HM2_LOG_INFO("LOADER", "IDirect3D9Ex::CreateDeviceEx called!");
    HRESULT hr = p_orig_create_device_ex(d3d, adapter, type, hFocus, behavior, pp, pFullscreenMode, ppDev);
    if (SUCCEEDED(hr) && ppDev && *ppDev) {
        hook_device_vtable(*ppDev, true);
    }
    return hr;
}

void hook_d3d9_obj(IDirect3D9* d3d, bool is_ex = false) {
    if (!d3d) return;
    void** vtable = *reinterpret_cast<void***>(d3d);
    if (!p_orig_create_device) {
        void* create_dev_addr = vtable[16];
        if (MH_CreateHook(create_dev_addr, reinterpret_cast<void*>(&hook_CreateDevice),
                          reinterpret_cast<void**>(&p_orig_create_device)) == MH_OK) {
            MH_EnableHook(create_dev_addr);
            HM2_LOG_INFO("LOADER", "Hooked IDirect3D9::CreateDevice");
        }
    }
    if (is_ex && !p_orig_create_device_ex) {
        void* create_dev_ex_addr = vtable[20];
        if (MH_CreateHook(create_dev_ex_addr, reinterpret_cast<void*>(&hook_CreateDeviceEx),
                          reinterpret_cast<void**>(&p_orig_create_device_ex)) == MH_OK) {
            MH_EnableHook(create_dev_ex_addr);
            HM2_LOG_INFO("LOADER", "Hooked IDirect3D9Ex::CreateDeviceEx");
        }
    }
}

IDirect3D9* WINAPI hook_Direct3DCreate9(UINT sdk_ver) {
    HM2_LOG_INFO("LOADER", "Direct3DCreate9 called");
    IDirect3D9* d3d = p_orig_d3d9_create ? p_orig_d3d9_create(sdk_ver) : nullptr;
    if (d3d) hook_d3d9_obj(d3d, false);
    return d3d;
}

HRESULT WINAPI hook_Direct3DCreate9Ex(UINT sdk_ver, IDirect3D9Ex** ppEx) {
    HM2_LOG_INFO("LOADER", "Direct3DCreate9Ex called");
    HRESULT hr = p_orig_d3d9_createex ? p_orig_d3d9_createex(sdk_ver, ppEx) : E_FAIL;
    if (SUCCEEDED(hr) && ppEx && *ppEx) {
        hook_d3d9_obj(*ppEx, true);
    }
    return hr;
}

bool install_dx9_hooks() {
    HMODULE d3d9 = LoadLibraryA("d3d9.dll");
    if (!d3d9) {
        HM2_LOG_ERR("LOADER", "Failed to load d3d9.dll");
        return false;
    }

    // MinHook may already be initialized by the staged save isolation hooks.
    const MH_STATUS mh_init = MH_Initialize();
    if (mh_init != MH_OK && mh_init != MH_ERROR_ALREADY_INITIALIZED) {
        HM2_LOG_ERR("LOADER", "MH_Initialize failed");
        return false;
    }

    void* c9 = reinterpret_cast<void*>(GetProcAddress(d3d9, "Direct3DCreate9"));
    void* c9ex = reinterpret_cast<void*>(GetProcAddress(d3d9, "Direct3DCreate9Ex"));
    // Install both creation hooks in one pass so Ex cannot slip through
    // while MinHook is enabling the legacy entry point.
    const bool ex = c9ex && MH_CreateHook(c9ex, reinterpret_cast<void*>(&hook_Direct3DCreate9Ex),
        reinterpret_cast<void**>(&p_orig_d3d9_createex)) == MH_OK && MH_QueueEnableHook(c9ex) == MH_OK;
    const bool standard = c9 && MH_CreateHook(c9, reinterpret_cast<void*>(&hook_Direct3DCreate9),
        reinterpret_cast<void**>(&p_orig_d3d9_create)) == MH_OK && MH_QueueEnableHook(c9) == MH_OK;
    if ((!ex && !standard) || MH_ApplyQueued() != MH_OK) {
        HM2_LOG_ERR("LOADER", "Could not enable DX9 hooks");
        return false;
    }
    if (ex) HM2_LOG_INFO("LOADER", "Hooked Direct3DCreate9Ex");
    if (standard) HM2_LOG_INFO("LOADER", "Hooked Direct3DCreate9");
    return true;
}

static constexpr bool can_receive_host_room_actions(int32_t room) {
    return room >= 0 && room != 386 && room != 265;
}

static_assert(!can_receive_host_room_actions(-1) && !can_receive_host_room_actions(386)
              && !can_receive_host_room_actions(265) && can_receive_host_room_actions(0));

void on_room_pre_step(int32_t cur_room, int32_t& out_override_room, bool& out_force_restart) {
    const auto requested = g_restart_room.exchange(-1);
    if (requested > 0 && requested == cur_room && g_net_session.role() == net::Role::Host &&
        g_net_session.state() == net::ConnectionState::Connected && g_net_session.session_started() &&
        g_net_session.level_plan() == net::LevelPlan::NativeMenu) {
        out_override_room = cur_room;
        out_force_restart = true;
        net::StoryEventPayload restart{};
        restart.event_type = static_cast<uint8_t>(net::StoryEventType::LevelRestart);
        restart.room_id = cur_room;
        g_net_session.send_story_event(restart);
        HM2_LOG_INFO("FLOW", "Host restarting team in room=" + std::to_string(cur_room));
        return;
    }
    if (g_net_session.role() != net::Role::Client ||
        g_net_session.state() != net::ConnectionState::Connected) {
        return;
    }
    // Keep host actions pending if the engine has not reported a room yet.
    // Room 0 is the main menu, not an unknown room.
    if (!can_receive_host_room_actions(cur_room)) {
        return;
    }
    net::StoryEventPayload ev{};
    if (g_net_session.consume_pending_story_event(ev)) {
        if (ev.room_id != cur_room || cur_room <= 0) return;
        if (ev.event_type == static_cast<uint8_t>(net::StoryEventType::LevelRestart) && ev.room_id > 0) {
            out_override_room = ev.room_id;
            out_force_restart = true;
            HM2_LOG_INFO("FLOW", "Client applying StoryEvent::LevelRestart room=" + std::to_string(ev.room_id));
            return;
        } else if (ev.event_type == static_cast<uint8_t>(net::StoryEventType::PauseState)) {
            ui::inject_raw_key(VK_ESCAPE, true);
            ui::inject_raw_key(VK_ESCAPE, false);
            HM2_LOG_INFO("FLOW", "Client applied StoryEvent::PauseState");
        }
    }
    if ((client_sync_mask() & 16u) != 0) return; // QA: follow own natural room exits
    net::RoomFlowPayload rf{};
    if (!g_net_session.consume_pending_room_flow(rf)) {
        return;
    }
    if (g_net_session.level_plan() == net::LevelPlan::NativeMenu) return;
    if (rf.room_id > 0 && rf.room_id != 386 && rf.room_id != 265) {
        HM2_LOG_INFO("INIT", "Client pre-RoomFlow " + std::to_string(cur_room) + " -> " +
                     std::to_string(rf.room_id) + " seq=" + std::to_string(rf.flow_seq) +
                     " tid=" + std::to_string(GetCurrentThreadId()) + game::describe_campaign_state());
        // Forced loads into gameplay/intro rooms crash the engine in GML
        // Variant copy: 2->8 (0xC0000005 at HM2+0x15192f, even with syncmask
        // 15) and 0->82 (s164, client dies before room 82). Only the front-end
        // Continue chain 0->118->7 is proven safe to force; defer everything
        // else and let the client advance through its own menu/triggers.
        const auto cur_snap = game::read_game_snapshot();
        const bool in_gameplay = cur_snap.valid && cur_snap.room_id == cur_room &&
                                 cur_snap.local_player.found;
        if (should_defer_client_room_flow(cur_room, rf.room_id, in_gameplay, client_sync_mask())) {
            char dbuf[180];
            std::snprintf(dbuf, sizeof(dbuf),
                          "Client deferred RoomFlow: %d -> %d (seq=%u, %s)",
                          cur_room, rf.room_id, rf.flow_seq,
                          in_gameplay ? "local player active" : "native entry required");
            HM2_LOG_INFO("FLOW", dbuf);
            return;
        }
        out_override_room = rf.room_id;
        out_force_restart = (rf.flags & 1) != 0;
        char fbuf[128];
        std::snprintf(fbuf, sizeof(fbuf), "Client applying RoomFlow: %d -> %d (seq=%u)",
                      cur_room, rf.room_id, rf.flow_seq);
        HM2_LOG_INFO("FLOW", fbuf);
    }
}

void on_room_post_step(int32_t new_room, bool transitioned) {
    if (g_net_session.state() == net::ConnectionState::Connected && (client_sync_mask() & 8u) == 0) {
        net::DoorsPayload dp{};
        if (g_net_session.consume_pending_doors(dp) && dp.room_id == new_room && dp.count > 0) {
            std::vector<game::DoorState> rdoors;
            rdoors.reserve(dp.count);
            for (uint32_t i = 0; i < dp.count && i < net::MAX_SYNC_DOORS; ++i) {
                rdoors.push_back({dp.doors[i].object_index, dp.doors[i].x, dp.doors[i].y, dp.doors[i].angle});
            }
            int upd = game::apply_world_doors(rdoors);
            static bool logged_c_door = false;
            if (!logged_c_door && upd > 0) {
                for (const auto& d : rdoors) {
                    if (std::fabs(d.angle) > 1.0f) {
                        logged_c_door = true;
                        char dbuf[128];
                        std::snprintf(dbuf, sizeof(dbuf), "Client synced door at (%.1f,%.1f) ang=%.1f (upd=%d)",
                                      d.x, d.y, d.angle, upd);
                        HM2_LOG_INFO("DOORS", dbuf);
                        break;
                    }
                }
            }
        }
    }

    if (g_net_session.role() != net::Role::Host ||
        g_net_session.state() != net::ConnectionState::Connected) {
        return;
    }
    if (!transitioned || new_room < 0 || new_room == 386 || new_room == 265) {
        return;
    }
    static uint32_t host_flow_seq = 0;
    static int32_t prev_host_room = -1;
    ++host_flow_seq;
    net::RoomFlowPayload rf{};
    rf.room_id = new_room;
    rf.flow_seq = host_flow_seq;
    rf.paused = 0;
    rf.flags = (new_room == prev_host_room) ? 1 : 0; // bit0=1 only on same-room restart
    prev_host_room = new_room;
    if (g_net_session.level_plan() == net::LevelPlan::NativeMenu) return;
    g_net_session.send_room_flow(rf);
    char fbuf[128];
    std::snprintf(fbuf, sizeof(fbuf), "Host broadcast RoomFlow: room=%d (seq=%u)", new_room, host_flow_seq);
    HM2_LOG_INFO("FLOW", fbuf);

    if (new_room > 0) {
        std::vector<uint8_t> prog(8);
        std::memcpy(prog.data(), &new_room, 4);
        std::memcpy(prog.data() + 4, &host_flow_seq, 4);
        persist::write_coop_save(prog);
        g_net_session.send_save_sync(prog, persist::compute_crc32(prog.data(), prog.size()));
    }
}

} // namespace

void set_client_sync_mask(uint32_t mask) {
    g_client_sync_mask.store(mask);
}

void initialize_mod() {
    bool expected = false;
    if (!g_initialized.compare_exchange_strong(expected, true)) {
        return;
    }

    std::string dir = get_exe_dir();
    diag::Logger::instance().init(dir + "\\coop.log");
    diag::install_crash_handler(dir + "\\coop_crash_log.txt");

    persist::configure_instance_saves_from_command_line();

    // Install DX9 hooks immediately before slow file hashing so we catch Direct3DCreate9
    install_dx9_hooks();
    // Staged runs (-coop_instance_saves) also redirect the game's own Documents
    // saves (savedata.vfs, window.dat, controls.dat) into the role-local
    // ModSaves\vanilla folder, so nothing touches the real profile.
    // MinHook is already initialized by install_dx9_hooks; the file hooks are
    // enabled in one pass.
    persist::install_vanilla_save_isolation_from_config();

    g_exe_info = loader::inspect_current_exe();
    game::init_game_offsets(g_exe_info.image_base);
    if (g_exe_info.crc32 == 0x78060780) {
        game::install_room_step_hook(&on_room_pre_step, &on_room_post_step);
    }
    char info_buf[256];
    std::snprintf(info_buf, sizeof(info_buf),
                  "EXE: %s | CRC32=0x%08X | Base=0x%08X | .text=0x%08X",
                  g_exe_info.exe_path.c_str(), g_exe_info.crc32,
                  static_cast<unsigned int>(g_exe_info.image_base), g_exe_info.text_vsize);
    HM2_LOG_INFO("CORE", info_buf);

    net::UdpSocket::init_network_subsystem();
    persist::backup_local_saves();
    parse_cli_args();
}

void shutdown_mod() {
    if (!g_initialized.load()) return;
    g_shutting_down.store(true);
    g_net_session.stop();
    ui::shutdown_overlay();
    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
    net::UdpSocket::shutdown_network_subsystem();
    diag::uninstall_crash_handler();
    diag::Logger::instance().shutdown();
}

void on_frame_render() {
    // Handled inside hook_EndScene
}

bool localhost_only() {
    // The overlay can draw before parse_cli_args runs. Resolve once for all entry points.
    static const bool local = [] {
        int argc = 0;
        auto** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!argv) return true; // Never fall back to a wildcard bind on argument read failure.
        const bool requested = net::localhost_only_requested(argc, argv);
        LocalFree(argv);
        return requested;
    }();
    return local;
}

const loader::ExeInfo& get_exe_info() {
    return g_exe_info;
}

net::NetSession& get_net_session() {
    return g_net_session;
}

const game::GameSnapshot& get_latest_game_snapshot() {
    return g_latest_gsnap;
}

const sync::RemoteInterpolator& get_interpolator() {
    return g_interpolator;
}

uint32_t get_current_time_ms() {
    return get_now_ms();
}

bool local_autotest() { return (g_autotest || qa_script_enabled()) && localhost_only(); }

bool is_in_main_menu() {
    return g_latest_gsnap.valid && g_latest_gsnap.room_id == 0 && g_saw_265;
}

void trigger_campaign_continue() {
    ui::inject_raw_key(VK_RETURN, true);
    ui::inject_raw_key(VK_RETURN, false);
}

} // namespace hm2coop::core
