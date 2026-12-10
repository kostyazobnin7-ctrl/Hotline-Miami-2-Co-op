#include "core/mod_main.hpp"
#include "core/version.hpp"
#include "diag/crash_handler.hpp"
#include "diag/logger.hpp"
#include "game/hm2_state.hpp"
#include "net/udp_socket.hpp"
#include "persist/save_sync.hpp"
#include "ui/overlay.hpp"

#include "MinHook.h"

#include <d3d9.h>
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <atomic>
#include <chrono>
#include <cstdio>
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
bool g_menu_demo = false;
bool g_saw_265 = false;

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
        } else if (arg == "-coop_port" && i + 1 < argc) {
            int p = std::atoi(to_utf8(argv[++i]).c_str());
            if (p >= 1024 && p <= 65535) port = static_cast<uint16_t>(p);
        } else if (arg == "-coop_shot" && i + 1 < argc) {
            g_shot_path = to_utf8(argv[++i]);
        } else if (arg == "-coop_room" && i + 1 < argc) {
            g_auto_room = std::atoi(to_utf8(argv[++i]).c_str());
        } else if (arg == "-coop_autotest") {
            g_autotest = true;
        } else if (arg == "-coop_menu_demo") {
            g_menu_demo = true;
        }
    }
    LocalFree(argv);

    if (want_host) {
        g_net_session.start_host(port, nick.empty() ? "HostP1" : nick, g_exe_info.crc32);
    } else if (!join_ip.empty()) {
        g_net_session.start_client(join_ip, port, nick.empty() ? "ClientP2" : nick, g_exe_info.crc32);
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
    if (gsnap.valid && g_autotest && saw_265 && !gsnap.local_player.found) {
        // Host drives campaign progression; Client only skips intro splash (265) to reach room 0, then waits for RoomFlow!
        bool should_press = (g_net_session.role() == net::Role::Host) || (gsnap.room_id == 265);
        if (should_press) {
            if (room_frames % 50 == 30) {
                ui::inject_raw_key(VK_RETURN, true);
            } else if (room_frames % 50 == 35) {
                ui::inject_raw_key(VK_RETURN, false);
            } else if (room_frames % 50 == 40) {
                ui::inject_raw_key(VK_SPACE, true);
            } else if (room_frames % 50 == 45) {
                ui::inject_raw_key(VK_SPACE, false);
            }
        }
    }
    if (gsnap.valid && g_autotest && gsnap.local_player.found) {
        ui::set_menu_open(true);
    }

    g_latest_gsnap = gsnap;

    uint32_t now_ms = get_now_ms();
    g_net_session.set_local_mask_choice(ui::get_lobby_mask_choice());
    g_net_session.update(now_ms);

    if (g_autotest && g_net_session.state() == net::ConnectionState::Connected) {
        static bool sent_auto_ready = false;
        if (!sent_auto_ready) {
            sent_auto_ready = true;
            g_net_session.set_local_ready(true);
        }
        if (g_net_session.role() == net::Role::Host && !g_net_session.session_started() && gsnap.local_player.found) {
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
            bool moving = has_prev_l && (std::fabs(gsnap.local_player.x - prev_lx) > 0.05f ||
                                         std::fabs(gsnap.local_player.y - prev_ly) > 0.05f);
            prev_lx = gsnap.local_player.x;
            prev_ly = gsnap.local_player.y;
            has_prev_l = true;
            pst.flags = static_cast<uint8_t>(1 | (moving ? 8 : 0));
            pst.x = gsnap.local_player.x;
            pst.y = gsnap.local_player.y;
            pst.angle = gsnap.local_player.angle;
            pst.sprite_id = ui::get_selected_skin();
            pst.frame = gsnap.local_player.image_index;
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
                if (g_net_session.role() == net::Role::Host) {
                    g_net_session.send_doors(dp);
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

        for (const auto& p : g_net_session.peers()) {
            if (p.occupied && p.has_state && p.player_id != g_net_session.local_player_id()) {
                g_interpolator.push_snapshot(p.player_id, now_ms, p.last_state);
            }
        }

        // Sync Pause (Escape) in gameplay rooms + SaveSync on client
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
    if (gsnap.valid && gsnap.local_player.found) {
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
        // In autotest mode, clients separate in different directions (P2: right+up, P3: left, P4: down)
        if (g_autotest && g_net_session.role() == net::Role::Client) {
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
        if (g_autotest && g_net_session.role() == net::Role::Host) {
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
            if (gameplay_frames == 195) {
                net::StoryEventPayload ev{};
                ev.event_type = static_cast<uint8_t>(net::StoryEventType::LevelRestart);
                ev.seq = 3;
                ev.room_id = gsnap.room_id;
                g_net_session.send_story_event(ev);
                HM2_LOG_INFO("FLOW", "Host triggered StoryEvent::LevelRestart room=" + std::to_string(gsnap.room_id));
            }
        }
        if (!g_shot_path.empty() && gameplay_frames == 30) {
            save_backbuffer_bmp(dev, g_shot_path + ".early.bmp");
        }
    }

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

    if (MH_Initialize() != MH_OK) {
        HM2_LOG_ERR("LOADER", "MH_Initialize failed");
        return false;
    }

    void* c9 = reinterpret_cast<void*>(GetProcAddress(d3d9, "Direct3DCreate9"));
    void* c9ex = reinterpret_cast<void*>(GetProcAddress(d3d9, "Direct3DCreate9Ex"));
    if (c9 && MH_CreateHook(c9, reinterpret_cast<void*>(&hook_Direct3DCreate9),
                            reinterpret_cast<void**>(&p_orig_d3d9_create)) == MH_OK) {
        MH_EnableHook(c9);
        HM2_LOG_INFO("LOADER", "Hooked Direct3DCreate9");
    }
    if (c9ex && MH_CreateHook(c9ex, reinterpret_cast<void*>(&hook_Direct3DCreate9Ex),
                              reinterpret_cast<void**>(&p_orig_d3d9_createex)) == MH_OK) {
        MH_EnableHook(c9ex);
        HM2_LOG_INFO("LOADER", "Hooked Direct3DCreate9Ex");
    }
    return true;
}

static constexpr bool can_receive_host_room_actions(int32_t room) {
    return room >= 0 && room != 386 && room != 265;
}

static_assert(!can_receive_host_room_actions(-1) && !can_receive_host_room_actions(386)
              && !can_receive_host_room_actions(265) && can_receive_host_room_actions(0));

void on_room_pre_step(int32_t cur_room, int32_t& out_override_room, bool& out_force_restart) {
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
    net::RoomFlowPayload rf{};
    if (!g_net_session.consume_pending_room_flow(rf)) {
        return;
    }
    if (rf.room_id > 0 && rf.room_id != 386 && rf.room_id != 265) {
        HM2_LOG_INFO("INIT", "Client pre-RoomFlow " + std::to_string(cur_room) + " -> " +
                     std::to_string(rf.room_id) + " seq=" + std::to_string(rf.flow_seq) +
                     " tid=" + std::to_string(GetCurrentThreadId()) + game::describe_campaign_state());
        out_override_room = rf.room_id;
        out_force_restart = (rf.flags & 1) != 0;
        char fbuf[128];
        std::snprintf(fbuf, sizeof(fbuf), "Client applying RoomFlow: %d -> %d (seq=%u)",
                      cur_room, rf.room_id, rf.flow_seq);
        HM2_LOG_INFO("FLOW", fbuf);
    }
}

void on_room_post_step(int32_t new_room, bool transitioned) {
    if (g_net_session.state() == net::ConnectionState::Connected) {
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

bool is_in_main_menu() {
    return g_latest_gsnap.valid && g_latest_gsnap.room_id == 0 && g_saw_265;
}

void trigger_campaign_continue() {
    ui::inject_raw_key(VK_RETURN, true);
    ui::inject_raw_key(VK_RETURN, false);
}

} // namespace hm2coop::core
