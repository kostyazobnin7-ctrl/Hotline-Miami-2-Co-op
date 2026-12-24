#include "ui/overlay.hpp"
#include "core/mod_main.hpp"
#include "core/version.hpp"
#include "diag/logger.hpp"
#include "game/hm2_state.hpp"
#include "game/wad_sprites.hpp"
#include "net/localhost_mode.hpp"
#include "persist/save_sync.hpp"

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx9.h"
#include "MinHook.h"
#include "ui/input_gate.hpp"
#include "ui/level_select.hpp"
#include "ui/room_hud.hpp"
#include <atomic>
#include <algorithm>
#include <array>

#include <d3d9.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace hm2coop::ui {

namespace {
HWND g_hwnd = nullptr;
WNDPROC g_orig_wndproc = nullptr;
bool g_initialized = false;
bool g_menu_open = false; // F8 toggles developer diagnostic overlay
std::atomic<CoopScreen> g_coop_screen{CoopScreen::Closed};
std::atomic<int> g_selected_skin{-1}; // -1 = auto by player_id % 4

using fn_GetRawInputData = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
fn_GetRawInputData p_orig_get_raw_input = nullptr;
HRAWINPUT g_fake_raw_handle = reinterpret_cast<HRAWINPUT>(0x13370001);
RAWINPUT  g_fake_raw_data{};
std::atomic<uint32_t> g_fake_kb_reads{0};
std::atomic<uint32_t> g_fake_mouse_reads{0};

UINT WINAPI hook_GetRawInputData(HRAWINPUT hRawInput, UINT uiCommand, LPVOID pData, PUINT pcbSize, UINT cbSizeHeader) {
    if (hRawInput == g_fake_raw_handle && uiCommand == RID_INPUT && pcbSize) {
        if (!pData) {
            *pcbSize = sizeof(RAWINPUT);
            return 0;
        }
        if (*pcbSize >= sizeof(RAWINPUT)) {
            if (g_fake_raw_data.header.dwType == RIM_TYPEKEYBOARD) ++g_fake_kb_reads;
            else if (g_fake_raw_data.header.dwType == RIM_TYPEMOUSE) ++g_fake_mouse_reads;
            std::memcpy(pData, &g_fake_raw_data, sizeof(RAWINPUT));
            return sizeof(RAWINPUT);
        }
    }
    return p_orig_get_raw_input ? p_orig_get_raw_input(hRawInput, uiCommand, pData, pcbSize, cbSizeHeader) : static_cast<UINT>(-1);
}

char g_nick_buf[24] = "Player";
char g_ip_buf[64] = "127.0.0.1";
int  g_port = DEFAULT_PORT;
const char* g_setup_error = nullptr;

void draw_room_hud(const char* hint) {
    const auto display = ImGui::GetIO().DisplaySize;
    const float wrap_width = std::min(520.0f, display.x - 48.0f);
    if (wrap_width < 64.0f) return;
    const auto size = ImGui::CalcTextSize(hint, nullptr, false, wrap_width);
    if (64.0f + size.y > display.y) return;
    auto* hud = ImGui::GetForegroundDrawList();
    hud->AddRectFilled({12, 48}, {36 + std::min(size.x, wrap_width), 64 + size.y},
                       IM_COL32(19, 9, 36, 225), 4);
    hud->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {24, 56},
                 IM_COL32(100, 245, 236, 255), hint, nullptr, wrap_width);
}

void draw_host_ip() {
    if (core::localhost_only()) ImGui::Text("Host IP: %s (locked)", net::localhost_ip);
    else ImGui::InputText("Host IP", g_ip_buf, sizeof(g_ip_buf));
}

bool try_start_session(net::NetSession& session, bool host, uint32_t exe_crc) {
    g_setup_error = nullptr;
    if (g_port < 1024 || g_port > 65527) {
        g_setup_error = "Choose a UDP port from 1024 to 65527 (the client needs eight fallback ports).";
        return false;
    }
    const auto port = static_cast<uint16_t>(g_port);
    const bool local = core::localhost_only();
    if (host) {
        if (session.start_host(port, g_nick_buf, exe_crc, local)) return true;
        g_setup_error = "Could not open the host UDP port. Check the port or choose another.";
    } else {
        if (session.start_client(local ? net::localhost_ip : g_ip_buf, port, g_nick_buf, exe_crc, local)) return true;
        g_setup_error = "Could not start the client. Check the host IPv4 address and local UDP ports.";
    }
    return false;
}

const char* lobby_start_blocker(const net::NetSession& session) {
    switch (session.lobby_start_status()) {
        case net::LobbyStartStatus::CanStart: return nullptr;
        case net::LobbyStartStatus::AlreadyStarted: return "Session already started.";
        case net::LobbyStartStatus::NoClients: return "Waiting for a client to join.";
        case net::LobbyStartStatus::WaitingForReady: return "Waiting for all connected players to mark Ready.";
        case net::LobbyStartStatus::HostUnavailable: return "Host lobby is not connected.";
    }
    return "Lobby unavailable.";
}

void draw_level_select(net::NetSession& session, bool in_main_menu) {
    ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.8f, 1.0f), "LEVEL SELECT");
    ImGui::SameLine();
    if (!session.has_level_plan()) {
        ImGui::TextDisabled("Waiting for host...");
        return;
    }
    const auto plan = session.level_plan();
    if (session.role() == net::Role::Host) {
        const bool locked = !session.can_change_level_plan();
        ImGui::BeginDisabled(locked);
        ImGui::SetNextItemWidth(290.0f);
        if (ImGui::BeginCombo("##level_plan", level_plan_label(plan))) {
            for (const auto& option : level_options) {
                const bool selected = option.plan == plan;
                ImGui::BeginDisabled(option.plan == net::LevelPlan::NativeMenu && !in_main_menu);
                if (ImGui::Selectable(option.label, selected)) session.set_level_plan(option.plan);
                if (selected) ImGui::SetItemDefaultFocus();
                ImGui::EndDisabled();
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if (locked) {
            ImGui::SameLine();
            ImGui::TextDisabled(session.session_started() ? "Session active" : "Locked while players are Ready");
        }
    } else {
        ImGui::Text("Host: %s", level_plan_label(plan));
    }
    if (session.level_plan() == net::LevelPlan::NativeMenu)
        ImGui::TextWrapped("After Start, everyone selects the same chapter in HM2. Room changes are manual. Host F6 restarts the room.");
}

void show_setup_error() {
    if (g_setup_error) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.35f, 1.0f));
        ImGui::TextWrapped("%s", g_setup_error);
        ImGui::PopStyleColor();
    }
}

UINT g_refresh_input_message = 0;
InputGate g_raw_keys, g_window_keys, g_mouse_buttons, g_window_mouse_buttons;
bool g_keyboard_blocked = false, g_mouse_blocked = false;
bool g_has_focus = true;

void release_game_keyboard() {
    for (unsigned key = 0; key < 256; ++key) {
        if (g_raw_keys.release(key)) inject_raw_key(static_cast<uint16_t>(key), false);
        if (g_window_keys.release(key) && g_orig_wndproc) {
            const LPARAM up = (static_cast<LPARAM>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC)) << 16)
                              | static_cast<LPARAM>(0xC0000001u);
            CallWindowProcW(g_orig_wndproc, g_hwnd, WM_KEYUP, key, up);
        }
    }
}
void release_game_mouse() {
    for (unsigned button = 0; button < 5; ++button) {
        if (!g_mouse_buttons.release(button) || !g_orig_wndproc) continue;
        g_fake_raw_data = {};
        g_fake_raw_data.header.dwType = RIM_TYPEMOUSE;
        g_fake_raw_data.header.dwSize = sizeof(RAWINPUT);
        g_fake_raw_data.data.mouse.usButtonFlags = static_cast<USHORT>(2u << (button * 2));
        CallWindowProcW(g_orig_wndproc, g_hwnd, WM_INPUT, RIM_INPUT,
                        reinterpret_cast<LPARAM>(g_fake_raw_handle));
    }
    const UINT up_messages[] = {WM_LBUTTONUP, WM_RBUTTONUP, WM_MBUTTONUP, WM_XBUTTONUP, WM_XBUTTONUP};
    for (unsigned button = 0; button < 5; ++button) {
        if (g_window_mouse_buttons.release(button) && g_orig_wndproc) {
            const WPARAM button_id = button >= 3 ? MAKEWPARAM(0, button == 3 ? XBUTTON1 : XBUTTON2) : 0;
            CallWindowProcW(g_orig_wndproc, g_hwnd, up_messages[button], button_id, 0);
        }
    }
    if (GetCapture() == g_hwnd) ReleaseCapture();
}
void refresh_input_capture() {
    // QA autotest runs in Sandboxie where the game window may never become the OS
    // foreground window; do not let that gate block synthetic input under test.
    const bool qa_bypass = core::local_autotest();
    bool keyboard = (!g_has_focus && !qa_bypass) || g_coop_screen != CoopScreen::Closed;
    bool mouse = keyboard;
    if (g_initialized && (g_menu_open || core::is_in_main_menu())) {
        keyboard |= ImGui::GetIO().WantCaptureKeyboard;
        mouse |= ImGui::GetIO().WantCaptureMouse;
    }
    if (keyboard && !g_keyboard_blocked) release_game_keyboard();
    if (mouse && !g_mouse_blocked) release_game_mouse();
    if (g_keyboard_blocked && !keyboard && GetForegroundWindow() == g_hwnd) SetFocus(g_hwnd);
    g_keyboard_blocked = keyboard;
    g_mouse_blocked = mouse;
}

LRESULT CALLBACK hook_wndproc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && !wParam)) {
        g_has_focus = false;
        release_game_keyboard(); release_game_mouse();
        if (g_initialized) ImGui::GetIO().AddFocusEvent(false);
    } else if (msg == WM_SETFOCUS || (msg == WM_ACTIVATEAPP && wParam)) {
        g_has_focus = true;
        if (g_initialized) ImGui::GetIO().AddFocusEvent(true);
    }
    refresh_input_capture();
    if (g_refresh_input_message && msg == g_refresh_input_message) return 0;
    if (msg == WM_INPUT && p_orig_get_raw_input) {
        RAWINPUT raw{}; UINT size = sizeof(raw);
        const UINT got = p_orig_get_raw_input(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT,
                                              &raw, &size, sizeof(RAWINPUTHEADER));
        bool forward = true;
        if (got != static_cast<UINT>(-1) && got >= sizeof(RAWINPUTHEADER)) {
            if (raw.header.dwType == RIM_TYPEKEYBOARD) {
                forward = g_raw_keys.forward(raw.data.keyboard.VKey,
                            (raw.data.keyboard.Flags & RI_KEY_BREAK) == 0, g_keyboard_blocked);
            } else if (raw.header.dwType == RIM_TYPEMOUSE) {
                forward = !g_mouse_blocked;
                if (forward) for (unsigned b = 0; b < 5; ++b) {
                    if (raw.data.mouse.usButtonFlags & (1u << (b * 2)))
                        g_mouse_buttons.forward(b, true, false);
                    if (raw.data.mouse.usButtonFlags & (2u << (b * 2)))
                        g_mouse_buttons.forward(b, false, false);
                }
            }
        }
        if (!forward) return DefWindowProcW(hWnd, msg, wParam, lParam);
    }
    if (msg == WM_KEYDOWN && wParam == VK_F8 && !(lParam & (1L << 30))) {
        g_menu_open = !g_menu_open;
        refresh_input_capture();
        return 0;
    }
    if (msg == WM_KEYDOWN && (wParam == 'C' || wParam == VK_TAB) &&
        core::is_in_main_menu() && g_coop_screen == CoopScreen::Closed) {
        g_coop_screen = CoopScreen::Main;
        refresh_input_capture();
        return 0;
    }
    if (msg == WM_KEYDOWN && wParam == VK_ESCAPE && g_coop_screen != CoopScreen::Closed) {
        if (g_coop_screen == CoopScreen::Main) {
            g_coop_screen = CoopScreen::Closed;
        } else {
            g_coop_screen = CoopScreen::Main;
        }
        refresh_input_capture();
        return 0;
    }
    bool suppress_game_message = false;
    if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) {
        const bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
        const bool system = msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP;
        const bool delivered = g_window_keys.forward(static_cast<unsigned>(wParam), down,
                                                     g_keyboard_blocked && !system);
        suppress_game_message = !delivered;
        // Captured events must still feed ImGui; releases belonging to the game bypass capture.
        if (delivered && (!down || system)) return CallWindowProcW(g_orig_wndproc, hWnd, msg, wParam, lParam);
    }
    unsigned button = 5; bool button_down = false;
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: button = 0; button_down = true; break;
    case WM_LBUTTONUP: button = 0; break;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: button = 1; button_down = true; break;
    case WM_RBUTTONUP: button = 1; break;
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: button = 2; button_down = true; break;
    case WM_MBUTTONUP: button = 2; break;
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK:
        button_down = true; [[fallthrough]];
    case WM_XBUTTONUP: button = GET_XBUTTON_WPARAM(wParam) == XBUTTON1 ? 3 : 4; break;
    }
    if (button < 5) {
        const bool delivered = g_window_mouse_buttons.forward(button, button_down, g_mouse_blocked);
        if (!button_down && delivered) return CallWindowProcW(g_orig_wndproc, hWnd, msg, wParam, lParam);
        suppress_game_message = !delivered;
        // Captured button messages still feed ImGui below.
    }
    bool ui_active = g_initialized && (g_menu_open || g_coop_screen != CoopScreen::Closed || core::is_in_main_menu());
    if (ui_active) {
        if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) {
            return 1;
        }
        const ImGuiIO& io = ImGui::GetIO();
        if (g_coop_screen != CoopScreen::Closed &&
            ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || (msg >= WM_KEYFIRST && msg <= WM_KEYLAST))) {
            return 0;
        }
        if (io.WantCaptureMouse && (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST)) {
            return 0;
        }
        if (io.WantCaptureKeyboard && (msg >= WM_KEYFIRST && msg <= WM_KEYLAST)) {
            return 0;
        }
    }
    if (suppress_game_message) return 0;
    return CallWindowProcW(g_orig_wndproc, hWnd, msg, wParam, lParam);
}
} // namespace

bool init_overlay(HWND hwnd, IDirect3DDevice9* device) {
    if (g_initialized || !hwnd || !device) return g_initialized;
    g_hwnd = hwnd;
    g_has_focus = GetForegroundWindow() == hwnd;
    g_refresh_input_message = RegisterWindowMessageW(L"HM2Coop.InputCapture.Refresh.v1");

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ImGui::StyleColorsDark();

    if (!ImGui_ImplWin32_Init(hwnd)) {
        HM2_LOG_ERR("UI", "ImGui_ImplWin32_Init failed");
        return false;
    }
    if (!ImGui_ImplDX9_Init(device)) {
        HM2_LOG_ERR("UI", "ImGui_ImplDX9_Init failed");
        ImGui_ImplWin32_Shutdown();
        return false;
    }

    g_orig_wndproc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hook_wndproc)));
    if (void* raw_fn = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("user32.dll"), "GetRawInputData"))) {
        if (MH_CreateHook(raw_fn, reinterpret_cast<void*>(&hook_GetRawInputData),
                          reinterpret_cast<void**>(&p_orig_get_raw_input)) == MH_OK) {
            MH_EnableHook(raw_fn);
        }
    }
    g_initialized = true;
    game::init_wad_sprites(device);
    HM2_LOG_INFO("UI", "ImGui DX9 overlay initialized (F8 to toggle)");
    return true;
}

void shutdown_overlay() {
    if (!g_initialized) return;
    game::shutdown_wad_sprites();
    if (g_hwnd && g_orig_wndproc) {
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_orig_wndproc));
        g_orig_wndproc = nullptr;
    }
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    g_initialized = false;
}

void on_device_lost() {
    if (g_initialized) {
        game::shutdown_wad_sprites();
        ImGui_ImplDX9_InvalidateDeviceObjects();
    }
}

void on_device_reset() {
    if (g_initialized) {
        ImGui_ImplDX9_CreateDeviceObjects();
    }
}

bool is_menu_open() {
    return g_menu_open;
}

void set_menu_open(bool open) {
    g_menu_open = open;
}

uint8_t get_selected_skin() {
    const int choice = g_selected_skin.load();
    if (choice >= 0 && choice < 4) return static_cast<uint8_t>(choice);
    return static_cast<uint8_t>(core::get_net_session().local_player_id() % 4);
}

uint8_t get_lobby_mask_choice() {
    const int choice = g_selected_skin.load();
    return choice >= 0 && choice < 4 ? static_cast<uint8_t>(choice + 1) : 0;
}

CoopScreen get_coop_screen() {
    return g_coop_screen;
}

void set_coop_screen(CoopScreen scr) {
    g_coop_screen = scr;
}

void get_focus_debug(int& has_focus, int& foreground, int& mouse_blocked, int& kb_blocked,
                     int& cursor_x, int& cursor_y) {
    has_focus = g_has_focus ? 1 : 0;
    foreground = (g_hwnd && GetForegroundWindow() == g_hwnd) ? 1 : 0;
    mouse_blocked = g_mouse_blocked ? 1 : 0;
    kb_blocked = g_keyboard_blocked ? 1 : 0;
    POINT pt{};
    GetCursorPos(&pt);
    if (g_hwnd) ScreenToClient(g_hwnd, &pt);
    cursor_x = pt.x;
    cursor_y = pt.y;
}

namespace {
using fn_SDL_PushEvent = int(__cdecl*)(void*);
using fn_SDL_GetFocus = void*(__cdecl*)();
using fn_SDL_GetWindowID = uint32_t(__cdecl*)(void*);
using fn_SDL_GetWindowFromID = void*(__cdecl*)(uint32_t);
using fn_SDL_GetWindowWMInfo = int(__cdecl*)(void*, void*);
using fn_SDL_GetVersion = void(__cdecl*)(void*);
fn_SDL_PushEvent get_sdl_push_event() {
    static fn_SDL_PushEvent fn = []() -> fn_SDL_PushEvent {
        HMODULE sdl = GetModuleHandleA("SDL2.dll");
        return sdl ? reinterpret_cast<fn_SDL_PushEvent>(GetProcAddress(sdl, "SDL_PushEvent")) : nullptr;
    }();
    return fn;
}
template <typename T> T sdl_proc(const char* name) {
    HMODULE sdl = GetModuleHandleA("SDL2.dll");
    return sdl ? reinterpret_cast<T>(GetProcAddress(sdl, name)) : nullptr;
}
uint32_t get_sdl_window_id() {
    static fn_SDL_GetFocus get_mouse = sdl_proc<fn_SDL_GetFocus>("SDL_GetMouseFocus");
    static fn_SDL_GetFocus get_kb = sdl_proc<fn_SDL_GetFocus>("SDL_GetKeyboardFocus");
    static fn_SDL_GetWindowID get_id = sdl_proc<fn_SDL_GetWindowID>("SDL_GetWindowID");
    static fn_SDL_GetWindowFromID from_id = sdl_proc<fn_SDL_GetWindowFromID>("SDL_GetWindowFromID");
    static fn_SDL_GetWindowWMInfo wm_info = sdl_proc<fn_SDL_GetWindowWMInfo>("SDL_GetWindowWMInfo");
    static fn_SDL_GetVersion get_ver = sdl_proc<fn_SDL_GetVersion>("SDL_GetVersion");
    if (!get_id) return 0;
    void* w = get_mouse ? get_mouse() : nullptr;
    if (!w && get_kb) w = get_kb();
    if (w) return get_id(w);
    static std::atomic<int> probes{0};
    const bool log_probe = probes.fetch_add(1) < 2;
    if (from_id && wm_info && get_ver && g_hwnd) {
        struct SdlVersion { uint8_t major, minor, patch; } ver{};
        get_ver(&ver);
        std::string detail;
        int seen = 0;
        uint32_t result = 0;
        for (uint32_t id = 1; id <= 64; ++id) {
            void* win = from_id(id);
            if (!win) continue;
            ++seen;
            uint8_t buf[160]{};
            buf[0] = ver.major; buf[1] = ver.minor; buf[2] = ver.patch;
            const int ok = wm_info(win, buf);
            void* hwnd = nullptr;
            uint32_t subsys = 0;
            std::memcpy(&subsys, buf + 4, 4);
            std::memcpy(&hwnd, buf + 8, sizeof(hwnd));
            if (log_probe && detail.size() < 300) {
                char d[96];
                std::snprintf(d, sizeof(d), " [id=%u ok=%d sub=%u hwnd=%p]", id, ok, subsys, hwnd);
                detail += d;
            }
            if (ok && subsys == 2 && hwnd == g_hwnd && result == 0) result = id;
        }
        if (log_probe) {
            char hb[64];
            std::snprintf(hb, sizeof(hb), "SDL window probe ver=%u.%u.%u g_hwnd=%p seen=%d found=%u",
                          ver.major, ver.minor, ver.patch, g_hwnd, seen, result);
            HM2_LOG_INFO("UI", std::string(hb) + detail);
        }
        if (result) return result;
    }
    return 0;
}

// SDL2 SDL_Event is a 56-byte union. Common fields start at 0 (type u32) and
// 4 (timestamp u32); event-specific fields follow in the first union member.
struct SdlEventBytes {
    uint8_t b[56];
    template <typename T> void put(size_t off, T v) { std::memcpy(b + off, &v, sizeof(T)); }
};

void push_sdl_mouse_button(int button, bool down, int x, int y) {
    fn_SDL_PushEvent push = get_sdl_push_event();
    if (!push) return;
    SdlEventBytes ev{};
    const uint32_t win_id = get_sdl_window_id();
    ev.put<uint32_t>(0, down ? 0x401u : 0x402u); // SDL_MOUSEBUTTONDOWN / UP
    ev.put<uint32_t>(4, static_cast<uint32_t>(GetTickCount64()));
    ev.put<uint32_t>(8, win_id);  // windowID
    ev.put<uint32_t>(12, 0); // which (mouse instance)
    const uint8_t sdl_button = button == 0 ? 1 : (button == 2 ? 2 : 3);
    ev.b[16] = sdl_button;       // button
    ev.b[17] = down ? 1 : 0;     // state (SDL_PRESSED=1, SDL_RELEASED=0)
    ev.b[18] = down ? 1 : 0;     // clicks
    if (x < 0 || y < 0) {
        x = 416; y = 240;
        if (g_hwnd) {
            POINT pt{};
            if (GetCursorPos(&pt) && ScreenToClient(g_hwnd, &pt)) { x = pt.x; y = pt.y; }
        }
    }
    ev.put<int32_t>(20, x); // x
    ev.put<int32_t>(24, y); // y
    const int ret = push(ev.b);
    static std::atomic<int> first_logged{0};
    if (first_logged.fetch_add(1) == 0) {
        HM2_LOG_INFO("UI", "SDL_PushEvent mouse button ret=" + std::to_string(ret) +
                     " win=" + std::to_string(win_id) + " btn=" + std::to_string(sdl_button) +
                     " down=" + (down ? "1" : "0") + " at=(" + std::to_string(x) + "," + std::to_string(y) + ")");
    }
}

// SDL_MouseMotionEvent: type 0, ts 4, windowID 8, which 12, state 16, x 20, y 24, xrel 28, yrel 32.
void push_sdl_mouse_move(int dx, int dy, int x, int y) {
    fn_SDL_PushEvent push = get_sdl_push_event();
    if (!push) return;
    SdlEventBytes ev{};
    const uint32_t win_id = get_sdl_window_id();
    ev.put<uint32_t>(0, 0x400u); // SDL_MOUSEMOTION
    ev.put<uint32_t>(4, static_cast<uint32_t>(GetTickCount64()));
    ev.put<uint32_t>(8, win_id);
    ev.put<uint32_t>(12, 0);
    ev.put<uint32_t>(16, 0); // state
    if (x < 0 || y < 0) {
        x = 416; y = 240;
        if (g_hwnd) {
            POINT pt{};
            if (GetCursorPos(&pt) && ScreenToClient(g_hwnd, &pt)) { x = pt.x; y = pt.y; }
        }
    }
    ev.put<int32_t>(20, x);
    ev.put<int32_t>(24, y);
    ev.put<int32_t>(28, dx);
    ev.put<int32_t>(32, dy);
    push(ev.b);
}
} // namespace

void inject_sdl_mouse_button(int button, bool down) {
    if (!core::local_autotest() || !g_hwnd || button < 0 || button > 2) return;
    push_sdl_mouse_button(button, down, -1, -1);
}

void inject_sdl_mouse_button_at(int button, bool down, int x, int y) {
    if (!core::local_autotest() || !g_hwnd || button < 0 || button > 2) return;
    push_sdl_mouse_button(button, down, x, y);
}

void inject_sdl_mouse_move(int dx, int dy) {
    if (!core::local_autotest() || !g_hwnd) return;
    push_sdl_mouse_move(dx, dy, -1, -1);
}

void inject_sdl_mouse_move_to(int x, int y) {
    if (!core::local_autotest() || !g_hwnd) return;
    push_sdl_mouse_move(0, 0, x, y);
}

void inject_win_click(int client_x, int client_y, int button, bool down) {
    if (!core::local_autotest() || !g_hwnd || !g_orig_wndproc || button < 0 || button > 2) return;
    RECT rc{};
    GetClientRect(g_hwnd, &rc);
    if (client_x < 0) client_x = 0;
    if (client_y < 0) client_y = 0;
    if (client_x >= rc.right - rc.left) client_x = rc.right - rc.left - 1;
    if (client_y >= rc.bottom - rc.top) client_y = rc.bottom - rc.top - 1;
    POINT pt{client_x, client_y};
    ClientToScreen(g_hwnd, &pt);
    SetCursorPos(pt.x, pt.y);
    const LPARAM lp = MAKELPARAM(client_x, client_y);
    const WPARAM move_wp = static_cast<WPARAM>((button == 0 ? MK_LBUTTON : (button == 1 ? MK_RBUTTON : MK_MBUTTON)));
    static constexpr UINT kDownMsg[3] = {WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN};
    static constexpr UINT kUpMsg[3] = {WM_LBUTTONUP, WM_RBUTTONUP, WM_MBUTTONUP};
    CallWindowProcW(g_orig_wndproc, g_hwnd, WM_MOUSEMOVE, down ? 0 : move_wp, lp);
    CallWindowProcW(g_orig_wndproc, g_hwnd, down ? kDownMsg[button] : kUpMsg[button],
                    down ? move_wp : 0, lp);
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) < 4) {
        HM2_LOG_INFO("UI", std::string("winclick ") + (down ? "down" : "up") +
                    " button=" + std::to_string(button) + " client=(" + std::to_string(client_x) +
                    "," + std::to_string(client_y) + ")");
    }
}

void inject_os_click(int client_x, int client_y, int button, int hold_frames) {
    if (!core::local_autotest() || !g_hwnd || button < 0 || button > 2) return;
    static constexpr DWORD kOsDown[3] = {MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_RIGHTDOWN,
                                         MOUSEEVENTF_MIDDLEDOWN};
    static constexpr DWORD kOsUp[3] = {MOUSEEVENTF_LEFTUP, MOUSEEVENTF_RIGHTUP,
                                       MOUSEEVENTF_MIDDLEUP};
    POINT pt{client_x, client_y};
    ClientToScreen(g_hwnd, &pt);
    SetCursorPos(pt.x, pt.y);
    INPUT down{};
    down.type = INPUT_MOUSE;
    down.mi.dwFlags = kOsDown[button];
    SendInput(1, &down, sizeof(down));
    (void)hold_frames;
    INPUT up{};
    up.type = INPUT_MOUSE;
    up.mi.dwFlags = kOsUp[button];
    SendInput(1, &up, sizeof(up));
}

void force_foreground() {
    if (!g_hwnd) return;
    HWND h = g_hwnd;
    std::thread([h]() {
        const HWND fg = GetForegroundWindow();
        const DWORD fg_tid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
        const DWORD self_tid = GetCurrentThreadId();
        if (fg_tid && fg_tid != self_tid) AttachThreadInput(self_tid, fg_tid, TRUE);
        ShowWindow(h, SW_SHOW);
        SetWindowPos(h, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        BringWindowToTop(h);
        const BOOL ok = SetForegroundWindow(h);
        SetFocus(h);
        if (fg_tid && fg_tid != self_tid) AttachThreadInput(self_tid, fg_tid, FALSE);
        HM2_LOG_INFO("UI", std::string("force_foreground ok=") + (ok ? "1" : "0") +
                               " fg_match=" + (GetForegroundWindow() == h ? "1" : "0"));
    }).detach();
}

void wake_window_focus() {
    if (!g_hwnd || !core::local_autotest()) return;
    // Sandboxie may never hand the window OS focus; replay the activation messages
    // so the game's own window proc marks itself active/focused. Post (never Send):
    // synchronous activation messages can deadlock the Present thread.
    PostMessageW(g_hwnd, WM_ACTIVATEAPP, TRUE, 0);
    PostMessageW(g_hwnd, WM_NCACTIVATE, TRUE, 0);
    PostMessageW(g_hwnd, WM_ACTIVATE, MAKEWPARAM(WA_ACTIVE, 0), 0);
    PostMessageW(g_hwnd, WM_SETFOCUS, 0, 0);
    HM2_LOG_INFO("UI", "wake_window_focus posted");
}

void get_fake_raw_stats(uint32_t& kb_reads, uint32_t& mouse_reads) {
    kb_reads = g_fake_kb_reads.load();
    mouse_reads = g_fake_mouse_reads.load();
}

void inject_raw_mouse_button(int button, bool down) {
    if (!core::local_autotest() || !g_hwnd || !g_orig_wndproc) return;
    if (button < 0 || button > 2) return;
    static constexpr USHORT kRawDown[3] = {RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_DOWN,
                                           RI_MOUSE_MIDDLE_BUTTON_DOWN};
    static constexpr USHORT kRawUp[3] = {RI_MOUSE_LEFT_BUTTON_UP, RI_MOUSE_RIGHT_BUTTON_UP,
                                         RI_MOUSE_MIDDLE_BUTTON_UP};
    static constexpr DWORD kOsDown[3] = {MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_RIGHTDOWN,
                                         MOUSEEVENTF_MIDDLEDOWN};
    static constexpr DWORD kOsUp[3] = {MOUSEEVENTF_LEFTUP, MOUSEEVENTF_RIGHTUP,
                                       MOUSEEVENTF_MIDDLEUP};
    g_fake_raw_data = {};
    g_fake_raw_data.header.dwType = RIM_TYPEMOUSE;
    g_fake_raw_data.header.dwSize = sizeof(RAWINPUT);
    g_fake_raw_data.data.mouse.usButtonFlags = down ? kRawDown[button] : kRawUp[button];
    CallWindowProcW(g_orig_wndproc, g_hwnd, WM_INPUT, RIM_INPUT, reinterpret_cast<LPARAM>(g_fake_raw_handle));
    // SDL2 drops window-level mouse buttons until the window really has mouse focus
    // and OS input, so also synthesize a genuine OS mouse event.
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = down ? kOsDown[button] : kOsUp[button];
    SendInput(1, &in, sizeof(in));
}

void inject_cursor_at(int client_x, int client_y) {
    if (!core::local_autotest() || !g_hwnd) return;
    RECT rc{}, wr{};
    GetClientRect(g_hwnd, &rc);
    GetWindowRect(g_hwnd, &wr);
    POINT pt{client_x, client_y};
    ClientToScreen(g_hwnd, &pt);
    SetCursorPos(pt.x, pt.y);
    POINT cur{};
    GetCursorPos(&cur);
    HM2_LOG_INFO("UI", "cursorat client=(" + std::to_string(client_x) + "," + std::to_string(client_y) +
                       ") screen=(" + std::to_string(pt.x) + "," + std::to_string(pt.y) +
                       ") cur=(" + std::to_string(cur.x) + "," + std::to_string(cur.y) +
                       ") clientrect=(" + std::to_string(rc.right - rc.left) + "x" + std::to_string(rc.bottom - rc.top) +
                       ") winrect=(" + std::to_string(wr.left) + "," + std::to_string(wr.top) + "," +
                       std::to_string(wr.right) + "," + std::to_string(wr.bottom) + ")");
    // Feed the window proc a real mouse-move message at the new client position so
    // SDL2's mouse state updates even without OS mouse focus (same path as raw move).
    if (g_orig_wndproc) {
        RECT rc{};
        GetClientRect(g_hwnd, &rc);
        if (client_x < 0) client_x = 0;
        if (client_y < 0) client_y = 0;
        if (client_x >= rc.right - rc.left) client_x = rc.right - rc.left - 1;
        if (client_y >= rc.bottom - rc.top) client_y = rc.bottom - rc.top - 1;
        CallWindowProcW(g_orig_wndproc, g_hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(client_x, client_y));
    }
}

void test_click(bool down) {
    inject_raw_mouse_button(0, down);
}

void inject_raw_mouse_wheel(int notches) {
    if (!core::local_autotest() || !g_hwnd || !g_orig_wndproc || notches == 0) return;
    if (notches > 10) notches = 10;
    if (notches < -10) notches = -10;
    g_fake_raw_data = {};
    g_fake_raw_data.header.dwType = RIM_TYPEMOUSE;
    g_fake_raw_data.header.dwSize = sizeof(RAWINPUT);
    g_fake_raw_data.data.mouse.usButtonFlags = RI_MOUSE_WHEEL;
    g_fake_raw_data.data.mouse.usButtonData = static_cast<USHORT>(static_cast<SHORT>(notches * WHEEL_DELTA));
    CallWindowProcW(g_orig_wndproc, g_hwnd, WM_INPUT, RIM_INPUT, reinterpret_cast<LPARAM>(g_fake_raw_handle));
}

void inject_raw_mouse_move(int dx, int dy) {
    if (!g_hwnd || !g_orig_wndproc) return;
    std::memset(&g_fake_raw_data, 0, sizeof(g_fake_raw_data));
    g_fake_raw_data.header.dwType = RIM_TYPEMOUSE;
    g_fake_raw_data.header.dwSize = sizeof(RAWINPUT);
    g_fake_raw_data.data.mouse.usFlags = MOUSE_MOVE_RELATIVE;
    g_fake_raw_data.data.mouse.lLastX = dx;
    g_fake_raw_data.data.mouse.lLastY = dy;
    CallWindowProcW(g_orig_wndproc, g_hwnd, WM_INPUT, RIM_INPUT, reinterpret_cast<LPARAM>(g_fake_raw_handle));
    // Give SDL2 a window-level mouse sample so its mouse focus follows the client area.
    RECT rc{};
    GetClientRect(g_hwnd, &rc);
    const LPARAM mv = MAKELPARAM((rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2);
    CallWindowProcW(g_orig_wndproc, g_hwnd, WM_MOUSEMOVE, 0, mv);
}

void inject_raw_key(uint16_t vk, bool down) {
    if (!g_hwnd || !g_orig_wndproc) return;
    std::memset(&g_fake_raw_data, 0, sizeof(g_fake_raw_data));
    g_fake_raw_data.header.dwType = RIM_TYPEKEYBOARD;
    g_fake_raw_data.header.dwSize = sizeof(RAWINPUT);
    g_fake_raw_data.data.keyboard.MakeCode = static_cast<USHORT>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    g_fake_raw_data.data.keyboard.Flags = down ? RI_KEY_MAKE : RI_KEY_BREAK;
    g_fake_raw_data.data.keyboard.VKey = vk;
    g_fake_raw_data.data.keyboard.Message = down ? WM_KEYDOWN : WM_KEYUP;
    CallWindowProcW(g_orig_wndproc, g_hwnd, WM_INPUT, RIM_INPUT, reinterpret_cast<LPARAM>(g_fake_raw_handle));
}

void render_overlay() {
    if (!g_initialized) return;

    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    auto& sess = core::get_net_session();
    static SessionStartEdge client_start;
    const bool client_started = sess.role() == net::Role::Client &&
        sess.state() == net::ConnectionState::Connected && sess.session_started();
    if (client_start.update(client_started)) {
        g_coop_screen = CoopScreen::Closed;
        g_menu_open = false;
        ImGui::GetIO().ClearInputKeys();
        HM2_LOG_INFO("INPUT", "Client session started: released Co-op menu input capture");
    }
    if (g_refresh_input_message) PostMessageW(g_hwnd, g_refresh_input_message, 0, 0);

    const auto& exe = core::get_exe_info();
    const auto& gsnap = core::get_latest_game_snapshot();
    // Notify the hidden QA window on its own message thread, never synchronously
    // inside Present. This does not change the desktop foreground window.
    static bool qa_activated = false;
    if (core::local_autotest() && !qa_activated && core::is_in_main_menu() && !IsWindowVisible(g_hwnd)) {
        qa_activated = true;
        PostMessageW(g_hwnd, WM_ACTIVATEAPP, TRUE, 0);
        PostMessageW(g_hwnd, WM_SETFOCUS, 0, 0);
    }
    const auto& interp = core::get_interpolator();
    uint32_t now_ms = core::get_current_time_ms();

    if (sess.state() == net::ConnectionState::Connected && sess.session_started() &&
        sess.level_plan() == net::LevelPlan::NativeMenu && !g_menu_open &&
        g_coop_screen == CoopScreen::Closed) {
        // NativeMenu deliberately does not follow RoomFlow; only report recent
        // PlayerState accepted by this session. This HUD never moves the player.
        std::array<RoomHudPeer, MAX_PLAYERS> room_peers{};
        for (std::size_t slot = 0; slot < room_peers.size(); ++slot) {
            const auto& peer = sess.peers()[slot];
            const auto& state = peer.last_state;
            room_peers[slot] = {state.room_id, peer.sample_ms, peer.player_id, state.player_id,
                                peer.occupied && peer.has_state, (state.flags & 3u) == 1u};
        }
        const auto room = summarize_room_hud(room_peers, sess.local_player_id(), gsnap.valid,
                                             gsnap.local_player.found, gsnap.room_id, now_ms);
        const int total = sess.connected_peer_count();
        char hint[160]{};
        if (sess.role() == net::Role::Client && room.host_room_elsewhere) {
            std::snprintf(hint, sizeof(hint), "CO-OP   /   Host in room %u; you in room %u.\n"
                          "Continue through the game's normal exit.", room.host_room_elsewhere, room.local_room);
        } else if (!room.local_room) {
            const char* text = nullptr;
            switch (select_room_hud_hint(room, gsnap.valid, gsnap.local_player.found, gsnap.room_id)) {
            case RoomHudHint::None: break;
            case RoomHudHint::WaitingForRoom: text = "CO-OP   /   Waiting for your room"; break;
            case RoomHudHint::UseChapterMenu:
                text = "CO-OP   /   Choose the same chapter in the game menus on each PC";
                break;
            case RoomHudHint::WaitingForControl: text = "CO-OP   /   Waiting for player control"; break;
            case RoomHudHint::Paused: text = "CO-OP   /   Game paused"; break;
            }
            if (text) std::snprintf(hint, sizeof(hint), "%s", text);
        } else if (room.players_here != total) {
            std::snprintf(hint, sizeof(hint), "CO-OP   /   Room %u    %d of %d players",
                          room.local_room, room.players_here, total);
        }
        if (hint[0]) draw_room_hud(hint);
    }

    // World-space remote player rendering onto BackgroundDrawList
    if (sess.state() == net::ConnectionState::Connected && gsnap.valid &&
        gsnap.view0.visible && gsnap.view0.w > 0.0f && gsnap.view0.h > 0.0f) {
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        ImVec2 disp = ImGui::GetIO().DisplaySize;
        float sx_scale = disp.x / gsnap.view0.w;
        float sy_scale = disp.y / gsnap.view0.h;

        struct WalkAnimState { float prev_x = 0.0f; float prev_y = 0.0f; float phase = 0.0f; bool init = false; };
        static WalkAnimState walk_states[MAX_PLAYERS];

        auto draw_rotated_frame = [&](IDirect3DTexture9* tex, const game::SpriteFrame& fr,
                                      float cx, float cy, float scale_x, float scale_y, float angle_deg) {
            if (!tex || fr.w == 0 || fr.h == 0) return;
            float hw = fr.w * 0.5f * scale_x;
            float hh = fr.h * 0.5f * scale_y;
            float rad = -angle_deg * 3.14159265f / 180.0f;
            float c = std::cos(rad), s = std::sin(rad);
            auto rot = [&](float lx, float ly) -> ImVec2 {
                return ImVec2(cx + lx * c - ly * s, cy + lx * s + ly * c);
            };
            bg->AddImageQuad(
                reinterpret_cast<ImTextureID>(tex),
                rot(-hw, -hh), rot(+hw, -hh), rot(+hw, +hh), rot(-hw, +hh),
                ImVec2(fr.u0, fr.v0), ImVec2(fr.u1, fr.v0), ImVec2(fr.u1, fr.v1), ImVec2(fr.u0, fr.v1),
                IM_COL32(255, 255, 255, 255));
        };

        for (const auto& p : sess.peers()) {
            if (!p.occupied || p.player_id == sess.local_player_id()) continue;
            auto ip = interp.sample(p.player_id, now_ms);
            if (!p.has_state || !(p.last_state.flags & 1) || !ip.active || static_cast<int32_t>(ip.room_id) != gsnap.room_id) continue;

            auto& ws = walk_states[p.player_id % MAX_PLAYERS];
            float dx = ws.init ? (ip.x - ws.prev_x) : 0.0f;
            float dy = ws.init ? (ip.y - ws.prev_y) : 0.0f;
            float dist = std::sqrt(dx * dx + dy * dy);
            ws.prev_x = ip.x;
            ws.prev_y = ip.y;
            ws.init = true;
            if (dist > 0.05f && dist < 50.0f) {
                ws.phase += dist * 0.35f;
            }

            float sx = (ip.x - gsnap.view0.x) * sx_scale;
            float sy = (ip.y - gsnap.view0.y) * sy_scale;
            float unit = sx_scale;

            uint8_t skin_id = (p.last_state.sprite_id < 4) ? static_cast<uint8_t>(p.last_state.sprite_id)
                                                           : static_cast<uint8_t>(p.player_id % 4);
            const auto* skin = game::get_character_skin(skin_id);
            if (skin && skin->loaded) {
                bool moving = (dist > 0.05f) || ((p.last_state.flags & 8) != 0);
                size_t leg_idx = moving ? (static_cast<size_t>(ws.phase) % skin->legs_frames.size()) : 0;
                size_t walk_idx = moving ? (static_cast<size_t>(ws.phase * 0.5f) % skin->walk_frames.size()) : 0;
                float move_ang = (dist > 0.1f) ? (std::atan2(-dy, dx) * 180.0f / 3.14159265f) : ip.angle;

                draw_rotated_frame(skin->legs_tex, skin->legs_frames[leg_idx], sx, sy, sx_scale, sy_scale, move_ang);
                draw_rotated_frame(skin->torso_tex, skin->walk_frames[walk_idx], sx, sy, sx_scale, sy_scale, ip.angle);
            }

            static const ImU32 kTagColors[4] = {
                IM_COL32(120, 235, 255, 255), // P1
                IM_COL32(255, 130, 210, 255), // P2
                IM_COL32(140, 255, 160, 255), // P3
                IM_COL32(255, 225, 110, 255)  // P4
            };
            char lbl[48];
            std::snprintf(lbl, sizeof(lbl), "[P%u] %s", p.player_id + 1, p.nick.c_str());
            const float cx = disp.x * 0.5f, cy = disp.y * 0.5f;
            if (cx > 50 && cy > 50 && (sx < 0 || sy < 0 || sx > disp.x || sy > disp.y)) {
                const float vx = sx - cx, vy = sy - cy;
                const float scale = 1.f / (std::max)(std::fabs(vx) / (cx - 34), std::fabs(vy) / (cy - 34));
                const float x = cx + vx * scale, y = cy + vy * scale;
                const float len = std::hypot(vx, vy);
                const float ux = vx / len, uy = vy / len;
                const auto color = kTagColors[p.player_id % 4];
                bg->AddTriangleFilled({x + 23*ux, y + 23*uy}, {x + 12*ux - 6*uy, y + 12*uy + 6*ux},
                                      {x + 12*ux + 6*uy, y + 12*uy - 6*ux}, color);
                bg->AddCircleFilled({x,y}, 12, IM_COL32(19,9,36,220));
                char id[] = {'P', char('1' + p.player_id), 0};
                const auto size = ImGui::CalcTextSize(id);
                bg->AddText({x - size.x/2, y - size.y/2}, color, id);
                continue;
            }
            bg->AddText(ImVec2(sx - 26.0f, sy - 14.0f * unit), kTagColors[p.player_id % 4], lbl);
        }
    }

    // Native Main Menu CO-OP entry & Co-op Submenus (Main, Join, 4P Lobby, Character Select, Settings)
    {
        ImVec2 disp = ImGui::GetIO().DisplaySize;
        float t_sec = static_cast<float>(now_ms) * 0.001f;
        float pulse = 0.5f + 0.5f * std::sin(t_sec * 4.5f);

        auto draw_sprite_to = [&](ImDrawList* dl, IDirect3DTexture9* tex, const game::SpriteFrame& fr,
                                  float cx, float cy, float scale, float angle_deg) {
            if (!dl || !tex || fr.w == 0 || fr.h == 0) return;
            float hw = fr.w * 0.5f * scale;
            float hh = fr.h * 0.5f * scale;
            float rad = -angle_deg * 3.14159265f / 180.0f;
            float c = std::cos(rad), s = std::sin(rad);
            auto rot = [&](float lx, float ly) -> ImVec2 {
                return ImVec2(cx + lx * c - ly * s, cy + lx * s + ly * c);
            };
            dl->AddImageQuad(
                reinterpret_cast<ImTextureID>(tex),
                rot(-hw, -hh), rot(+hw, -hh), rot(+hw, +hh), rot(-hw, +hh),
                ImVec2(fr.u0, fr.v0), ImVec2(fr.u1, fr.v0), ImVec2(fr.u1, fr.v1), ImVec2(fr.u0, fr.v1),
                IM_COL32(255, 255, 255, 255));
        };

        // 1. Entry button directly inside the original HM2 main menu (centered below QUIT GAME)
        if (core::is_in_main_menu() && g_coop_screen == CoopScreen::Closed) {
            ImVec2 entry_pos((disp.x - 280.0f) * 0.5f, disp.y * 0.905f);
            ImGui::SetNextWindowPos(entry_pos, ImGuiCond_Always);
            ImGui::SetNextWindowBgAlpha(0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
            if (ImGui::Begin("##hm2_native_coop_entry", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
                ImU32 neon_pink = IM_COL32(255, 45, 145, 255);
                ImU32 neon_cyan = IM_COL32(0, 230, 255, 255);
                ImVec4 col_btn(0.10f, 0.03f, 0.18f, 0.85f);
                ImVec4 col_hov(0.95f, 0.15f, 0.55f, 0.92f);
                ImGui::PushStyleColor(ImGuiCol_Button, col_btn);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col_hov);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.0f, 0.85f, 0.95f, 0.95f));
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.90f, 1.0f, 0.7f + 0.3f * pulse));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 2.5f);
                ImGui::SetWindowFontScale(1.85f);
                if (ImGui::Button("  CO-OP  [C]  ", ImVec2(280.0f, 54.0f))) {
                    g_coop_screen = CoopScreen::Main;
                }
                ImGui::SetWindowFontScale(1.0f);
                ImGui::PopStyleVar();
                ImGui::PopStyleColor(4);

                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 pmin = ImGui::GetItemRectMin();
                ImVec2 pmax = ImGui::GetItemRectMax();
                dl->AddRect(ImVec2(pmin.x - 3, pmin.y - 3), ImVec2(pmax.x + 3, pmax.y + 3),
                            pulse > 0.5f ? neon_pink : neon_cyan, 0.0f, 0, 2.0f);
            }
            ImGui::End();
            ImGui::PopStyleVar();
        }

        // 2. Fullscreen Hotline Miami 2 styled Co-op Submenus
        if (g_coop_screen != CoopScreen::Closed) {
            ImVec2 win_sz(disp.x * 0.72f, disp.y * 0.76f);
            ImGui::SetNextWindowPos(ImVec2((disp.x - win_sz.x) * 0.5f, (disp.y - win_sz.y) * 0.5f), ImGuiCond_Always);
            ImGui::SetNextWindowSize(win_sz, ImGuiCond_Always);

            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.055f, 0.024f, 0.125f, 0.93f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 0.18f, 0.57f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.06f, 0.28f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.16f, 0.55f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.0f, 0.85f, 0.95f, 0.95f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 3.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.5f);

            if (ImGui::Begin("##hm2_coop_native_screen", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
                ImGui::SetWindowFontScale(2.0f);
                ImGui::TextColored(ImVec4(0.0f, 0.92f, 1.0f, 1.0f), "HOTLINE MIAMI 2 // CO-OP");
                ImGui::SetWindowFontScale(1.1f);
                ImGui::TextColored(ImVec4(1.0f, 0.25f, 0.65f, 1.0f), core::localhost_only() ?
                    "v%s  |  LOCALHOST ONLY  |  127.0.0.1" : "v%s  |  ORIGINAL WAD ASSETS  |  UP TO 4 PLAYERS", MOD_VERSION);
                ImGui::Separator();
                ImGui::Spacing();

                if (g_coop_screen == CoopScreen::Main) {
                    ImGui::SetWindowFontScale(1.45f);
                    float bw = 340.0f, bh = 52.0f;
                    float cx = (win_sz.x - bw) * 0.5f;
                    ImGui::SetCursorPosY(win_sz.y * 0.24f);

                    ImGui::SetCursorPosX(cx);
                    if (ImGui::Button("HOST GAME", ImVec2(bw, bh))) {
                        if (try_start_session(sess, true, exe.crc32)) g_coop_screen = CoopScreen::Lobby;
                    }
                    ImGui::Spacing();
                    ImGui::SetCursorPosX(cx);
                    if (ImGui::Button("JOIN GAME", ImVec2(bw, bh))) {
                        g_setup_error = nullptr;
                        g_coop_screen = CoopScreen::Join;
                    }
                    ImGui::Spacing();
                    ImGui::SetCursorPosX(cx);
                    if (ImGui::Button("CHARACTER SELECT", ImVec2(bw, bh))) {
                        g_coop_screen = CoopScreen::CharSelect;
                    }
                    ImGui::Spacing();
                    ImGui::SetCursorPosX(cx);
                    if (ImGui::Button("SETTINGS", ImVec2(bw, bh))) {
                        g_coop_screen = CoopScreen::Settings;
                    }
                    ImGui::Spacing();
                    ImGui::SetCursorPosX(cx);
                    if (ImGui::Button("BACK", ImVec2(bw, bh))) {
                        g_coop_screen = CoopScreen::Closed;
                    }
                    ImGui::SetWindowFontScale(1.0f);
                    show_setup_error();
                } else if (g_coop_screen == CoopScreen::Join) {
                    ImGui::SetWindowFontScale(1.3f);
                    ImGui::TextColored(ImVec4(0.0f, 0.92f, 1.0f, 1.0f), "JOIN CO-OP SESSION");
                    ImGui::Spacing();
                    ImGui::PushItemWidth(320.0f);
                    ImGui::InputText("Nickname", g_nick_buf, sizeof(g_nick_buf));
                    draw_host_ip();
                    ImGui::InputInt("Port", &g_port);
                    ImGui::PopItemWidth();
                    ImGui::Spacing();

                    if (sess.role() == net::Role::None) {
                        if (ImGui::Button("CONNECT TO HOST", ImVec2(240, 44))) {
                            try_start_session(sess, false, exe.crc32);
                        }
                        show_setup_error();
                    } else if (sess.state() == net::ConnectionState::Connecting) {
                        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.2f, 1.0f), "Connecting to %s:%d ...",
                                           core::localhost_only() ? net::localhost_ip : g_ip_buf, g_port);
                        if (ImGui::Button("CANCEL", ImVec2(180, 40))) {
                            sess.stop();
                        }
                    } else if (sess.state() == net::ConnectionState::Connected) {
                        g_coop_screen = CoopScreen::Lobby;
                    } else if (sess.state() == net::ConnectionState::Rejected) {
                        ImGui::TextColored(ImVec4(1.0f, 0.25f, 0.25f, 1.0f),
                                           "Rejected (reason=%u). Check mod version / EXE CRC32.",
                                           static_cast<unsigned>(sess.reject_reason()));
                        if (ImGui::Button("RETRY", ImVec2(160, 40))) {
                            sess.stop();
                        }
                    }
                    ImGui::Spacing();
                    if (ImGui::Button("BACK", ImVec2(180, 40))) {
                        if (sess.state() != net::ConnectionState::Connected) sess.stop();
                        g_coop_screen = CoopScreen::Main;
                    }
                    ImGui::SetWindowFontScale(1.0f);
                } else if (g_coop_screen == CoopScreen::Lobby) {
                    ImGui::SetWindowFontScale(1.25f);
                    ImGui::TextColored(ImVec4(0.0f, 0.92f, 1.0f, 1.0f),
                                       "FOUR-PLAYER LOBBY  |  PORT: %u  |  PLAYERS: %d / 4",
                                       sess.local_port(), sess.connected_peer_count());
                    const bool in_main_menu = core::is_in_main_menu();
                    draw_level_select(sess, in_main_menu);
                    ImGui::Spacing();

                    float card_w = (win_sz.x - 70.0f) * 0.25f;
                    float card_h = win_sz.y * 0.48f;
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    for (uint8_t i = 0; i < 4; ++i) {
                        if (i > 0) ImGui::SameLine();
                        const auto& p = sess.peers()[i];
                        ImGui::BeginChild(static_cast<ImGuiID>(100 + i), ImVec2(card_w, card_h), true);
                        if (p.occupied) {
                            ImGui::TextColored(i == 0 ? ImVec4(1.0f, 0.85f, 0.2f, 1.0f) : ImVec4(0.0f, 0.92f, 1.0f, 1.0f),
                                               "SLOT P%u %s", i + 1, i == 0 ? "[HOST]" : "");
                            ImGui::Text("%s", p.nick.c_str());

                            // Gameplay snapshots are not an authoritative lobby selection.
                            const bool is_local = p.player_id == sess.local_player_id();
                            const auto* sk = is_local ? game::get_character_skin(get_selected_skin()) :
                                (p.mask_choice ? game::get_character_skin(p.mask_choice - 1) : nullptr);
                            if (is_local) {
                                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.8f, 1.0f), "Local mask: %s%s", sk ? sk->name.c_str() : "Default", g_selected_skin < 0 ? " (Auto)" : "");
                            } else {
                                if (p.mask_choice) ImGui::Text("Mask: %s", sk ? sk->name.c_str() : "Unavailable");
                                else ImGui::TextDisabled("Mask: Auto or not selected");
                            }

                            ImVec2 cpos = ImGui::GetCursorScreenPos();
                            float cx = cpos.x + card_w * 0.45f;
                            float cy = cpos.y + card_h * 0.34f;
                            if (sk && sk->loaded) {
                                size_t li = static_cast<size_t>(t_sec * 10.0f) % sk->legs_frames.size();
                                size_t wi = static_cast<size_t>(t_sec * 8.0f) % sk->walk_frames.size();
                                draw_sprite_to(dl, sk->legs_tex, sk->legs_frames[li], cx, cy, 3.2f, 0.0f);
                                draw_sprite_to(dl, sk->torso_tex, sk->walk_frames[wi], cx, cy, 3.2f, std::sin(t_sec * 1.5f) * 20.0f);
                            }
                            ImGui::SetCursorPosY(card_h - 62.0f);
                            ImGui::Text("RTT: %u ms", p.rtt_ms);
                            ImGui::TextColored(p.ready ? ImVec4(0.3f, 1.0f, 0.4f, 1.0f) : ImVec4(0.8f, 0.6f, 0.2f, 1.0f),
                                               "%s", p.ready ? "READY" : "NOT READY");
                        } else {
                            ImGui::TextDisabled("SLOT P%u", i + 1);
                            ImGui::TextDisabled("< WAITING FOR PLAYER >");
                        }
                        ImGui::EndChild();
                    }

                    ImGui::Spacing();
                    if (sess.role() == net::Role::Host) {
                        const auto action = level_action(sess.level_plan(), in_main_menu);
                        const char* blocker = lobby_start_blocker(sess);
                        if (action == LevelAction::Unavailable) blocker = "Return to the HM2 main menu to choose a level.";
                        ImGui::TextUnformatted(blocker ? blocker : "Lobby ready (campaign loading is not verified).");
                        const char* start_label = action == LevelAction::ContinueCampaign ? "CONTINUE CAMPAIGN" :
                            (action == LevelAction::CurrentRoom ? "START IN CURRENT ROOM" : "START + PICK IN HM2");
                        ImGui::BeginDisabled(blocker != nullptr);
                        if (ImGui::Button(start_label, ImVec2(235, 40))) {
                            sess.start_session(static_cast<uint32_t>(gsnap.valid ? gsnap.room_id : 0));
                            if (sess.session_started()) {
                                g_coop_screen = CoopScreen::Closed;
                                if (action == LevelAction::ContinueCampaign) {
                                    core::trigger_campaign_continue();
                                } else if (action == LevelAction::ManualMenu) {
                                    // Each player uses their native menu. Never force a room ID.
                                    g_menu_open = false;
                                    ImGui::GetIO().ClearInputKeys();
                                }
                            }
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                    } else {
                        bool lr = (sess.local_player_id() < MAX_PLAYERS) && sess.peers()[sess.local_player_id()].ready;
                        ImGui::BeginDisabled(!sess.has_level_plan());
                        if (ImGui::Button(lr ? "SET NOT READY" : "SET READY", ImVec2(180, 40))) {
                            sess.set_local_ready(!lr);
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                    }
                    if (ImGui::Button("CHARACTER SELECT", ImVec2(200, 40))) {
                        g_coop_screen = CoopScreen::CharSelect;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("LEAVE LOBBY", ImVec2(170, 40))) {
                        sess.stop();
                        g_coop_screen = CoopScreen::Closed;
                    }
                    ImGui::SetWindowFontScale(1.0f);
                } else if (g_coop_screen == CoopScreen::CharSelect) {
                    ImGui::SetWindowFontScale(1.3f);
                    ImGui::TextColored(ImVec4(0.0f, 0.92f, 1.0f, 1.0f), "CHARACTER SELECT (ORIGINAL HM2 SPRITES)");
                    ImGui::Spacing();

                    float card_w = (win_sz.x - 70.0f) * 0.25f;
                    float card_h = win_sz.y * 0.56f;
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    uint8_t cur_sk = get_selected_skin();
                    for (uint8_t i = 0; i < 4; ++i) {
                        if (i > 0) ImGui::SameLine();
                        const auto* sk = game::get_character_skin(i);
                        const bool explicit_choice = (g_selected_skin == i);
                        const bool automatic_preview = (g_selected_skin < 0 && cur_sk == i);
                        const bool sel = explicit_choice || automatic_preview;
                        if (sel) ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 1.0f, 0.9f, 1.0f));
                        ImGui::BeginChild(static_cast<ImGuiID>(200 + i), ImVec2(card_w, card_h), true);
                        ImGui::TextColored(sel ? ImVec4(0.0f, 1.0f, 0.8f, 1.0f) : ImVec4(1.0f, 1.0f, 1.0f, 1.0f),
                                           "%s%s", sk ? sk->name.c_str() : "Skin", explicit_choice ? " [SELECTED]" : (automatic_preview ? " [AUTO]" : ""));
                        ImVec2 cpos = ImGui::GetCursorScreenPos();
                        float cx = cpos.x + card_w * 0.45f;
                        float cy = cpos.y + card_h * 0.36f;
                        if (sk && sk->loaded) {
                            size_t li = static_cast<size_t>(t_sec * 12.0f) % sk->legs_frames.size();
                            size_t wi = static_cast<size_t>(t_sec * 9.0f) % sk->walk_frames.size();
                            float spin = std::fmod(t_sec * 45.0f, 360.0f);
                            draw_sprite_to(dl, sk->legs_tex, sk->legs_frames[li], cx, cy, 4.0f, spin);
                            draw_sprite_to(dl, sk->torso_tex, sk->walk_frames[wi], cx, cy, 4.0f, spin);
                        }
                        ImGui::SetCursorPosY(card_h - 52.0f);
                        if (ImGui::Button("SELECT", ImVec2(card_w - 20.0f, 38.0f))) {
                            g_selected_skin = i;
                        }
                        ImGui::EndChild();
                        if (sel) ImGui::PopStyleColor();
                    }
                    ImGui::Spacing();
                    ImGui::BeginDisabled(g_selected_skin < 0);
                    if (ImGui::Button("USE SLOT DEFAULT (AUTO)", ImVec2(250, 42))) {
                        g_selected_skin = -1;
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (ImGui::Button(sess.role() != net::Role::None ? "BACK TO LOBBY" : "BACK", ImVec2(220, 42))) {
                        g_coop_screen = (sess.role() != net::Role::None) ? CoopScreen::Lobby : CoopScreen::Main;
                    }
                    ImGui::SetWindowFontScale(1.0f);
                } else if (g_coop_screen == CoopScreen::Settings) {
                    ImGui::SetWindowFontScale(1.25f);
                    ImGui::TextColored(ImVec4(0.0f, 0.92f, 1.0f, 1.0f), "CO-OP SETTINGS");
                    ImGui::Spacing();
                    ImGui::PushItemWidth(320.0f);
                    ImGui::InputText("Player Nickname", g_nick_buf, sizeof(g_nick_buf));
                    ImGui::InputInt("UDP Port", &g_port);
                    ImGui::PopItemWidth();
                    ImGui::Spacing();
                    ImGui::Text("EXE CRC32: 0x%08X", exe.crc32);
                    ImGui::Text("Mod save path (not vanilla or Steam Cloud): %s", persist::get_coop_save_path().c_str());
                    ImGui::Spacing();
                    if (ImGui::Button("BACK", ImVec2(180, 40))) {
                        g_coop_screen = CoopScreen::Main;
                    }
                    ImGui::SetWindowFontScale(1.0f);
                }
            }
            ImGui::End();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(5);
        }
    }

    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.60f);
    if (ImGui::Begin("##hm2_badge", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        const char* role_s = sess.role() == net::Role::Host ? "HOST" :
                             (sess.role() == net::Role::Client ? "CLIENT" : "OFFLINE");
        ImGui::Text("%s %s | %s | F8: Menu", MOD_NAME, MOD_VERSION, role_s);
        if (sess.state() == net::ConnectionState::Connected) {
            ImGui::SameLine();
            ImGui::Text("| Peers: %d", sess.connected_peer_count());
        }
    }
    ImGui::End();

    if (g_menu_open) {
        ImGui::SetNextWindowSize(ImVec2(490.0f, 340.0f), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("HM2 Co-op Lobby (F8)", &g_menu_open)) {
            if (core::localhost_only()) ImGui::TextUnformatted("LOCALHOST ONLY  |  127.0.0.1");
            ImGui::Text("Mod: %s (proto %u) | CRC32: 0x%08X", MOD_VERSION, NET_PROTO_VERSION, exe.crc32);
            if (gsnap.valid) {
                ImGui::Text("Room: %d | View: (%.0f, %.0f) %.0fx%.0f | World: %u",
                            gsnap.room_id, gsnap.view0.x, gsnap.view0.y,
                            gsnap.view0.w, gsnap.view0.h,
                            gsnap.world_instance_count);
                if (gsnap.local_player.found) {
                    ImGui::Text("Local [P%u]: pos=(%.1f, %.1f) ang=%.1f",
                                sess.local_player_id() + 1,
                                gsnap.local_player.x, gsnap.local_player.y,
                                gsnap.local_player.angle);
                    ImGui::Text("  obj=%d spr=%d img=%.1f",
                                gsnap.local_player.object_index, gsnap.local_player.sprite_index,
                                gsnap.local_player.image_index);
                } else {
                    ImGui::Text("Local Player: not in gameplay room");
                }
            }
            ImGui::Separator();

            if (sess.role() == net::Role::None) {
                ImGui::InputText("Nick", g_nick_buf, sizeof(g_nick_buf));
                draw_host_ip();
                ImGui::InputInt("Port", &g_port);

                if (ImGui::Button("Host Game", ImVec2(150, 0))) {
                    try_start_session(sess, true, exe.crc32);
                }
                ImGui::SameLine();
                if (ImGui::Button("Join Game", ImVec2(150, 0))) {
                    try_start_session(sess, false, exe.crc32);
                }
                show_setup_error();
            } else {
                const char* st_str = "Disconnected";
                switch (sess.state()) {
                    case net::ConnectionState::Connecting: st_str = "Connecting..."; break;
                    case net::ConnectionState::Connected:  st_str = "Connected"; break;
                    case net::ConnectionState::Rejected:   st_str = "Rejected"; break;
                    default: break;
                }
                ImGui::Text("State: %s%s (Port: %u)", st_str,
                            sess.session_started() ? " [ACTIVE]" : " [LOBBY]", sess.local_port());
                ImGui::Text("Packets Sent: %u | Recv: %u", sess.packets_sent(), sess.packets_recv());
                ImGui::Separator();
                ImGui::Text("Players:");
                for (const auto& p : sess.peers()) {
                    if (!p.occupied) continue;
                    const char* role_tag = (p.player_id == 0) ? "[HOST]" : (p.ready ? "[READY]" : "[WAIT]");
                    if (p.player_id != sess.local_player_id() && p.has_state) {
                        auto ip = interp.sample(p.player_id, now_ms);
                        ImGui::Text("  [P%u] %s %s | RTT:%ums | rm=%u (%.1f,%.1f) b=%u",
                                    p.player_id + 1, p.nick.c_str(), role_tag, p.rtt_ms,
                                    ip.room_id, ip.x, ip.y, ip.buffer_depth);
                    } else {
                        ImGui::Text("  [P%u] %s %s | RTT: %ums", p.player_id + 1, p.nick.c_str(), role_tag, p.rtt_ms);
                    }
                }
                ImGui::Separator();
                if (sess.state() == net::ConnectionState::Connected) {
                    bool local_ready = (sess.local_player_id() < MAX_PLAYERS) && sess.peers()[sess.local_player_id()].ready;
                    if (ImGui::Button(local_ready ? "Set Unready" : "Set Ready", ImVec2(130, 0))) {
                        sess.set_local_ready(!local_ready);
                    }
                    if (sess.role() == net::Role::Host && !sess.session_started()) {
                        ImGui::SameLine();
                        const char* blocker = lobby_start_blocker(sess);
                        ImGui::BeginDisabled(blocker != nullptr);
                        if (ImGui::Button("Start Session (network only)", ImVec2(220, 0))) {
                            sess.start_session(static_cast<uint32_t>(gsnap.valid ? gsnap.room_id : 0));
                        }
                        ImGui::EndDisabled();
                        if (blocker && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", blocker);
                    }
                    ImGui::SameLine();
                }
                if (ImGui::Button("Disconnect / Stop", ImVec2(150, 0))) {
                    sess.stop();
                }
                {
                    uint8_t cur_sk = get_selected_skin();
                    const auto* sk = game::get_character_skin(cur_sk);
                    std::string sk_lbl = std::string("Local mask: ") + (sk ? sk->name : "Default") + (g_selected_skin < 0 ? " (Auto; Cycle)" : " (Cycle)");
                    if (ImGui::Button(sk_lbl.c_str(), ImVec2(240, 0))) {
                        g_selected_skin = (cur_sk + 1) % 4;
                    }
                }
                if (sess.role() == net::Role::Host) {
                    static int32_t cached_saved_room = -1;
                    static uint32_t last_save_check_ms = 0;
                    if (last_save_check_ms == 0 || now_ms - last_save_check_ms >= 1000) {
                        last_save_check_ms = now_ms;
                        std::vector<uint8_t> sdata;
                        if (persist::load_coop_save(sdata) && sdata.size() >= 4) {
                            std::memcpy(&cached_saved_room, sdata.data(), 4);
                        }
                    }
                    if (cached_saved_room > 0) {
                        ImGui::Text("Co-op Save: room=%d", cached_saved_room);
                        if (gsnap.valid && gsnap.room_id > 0 && gsnap.room_id != 386 && gsnap.room_id != 265) {
                            ImGui::SameLine();
                            if (ImGui::Button("Resume Saved Room")) {
                                game::request_room_change(cached_saved_room);
                            }
                        }
                    }
                }
            }
        }
        ImGui::End();
    }

    ImGui::EndFrame();
    ImGui::Render();
    ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
}

} // namespace hm2coop::ui
