#pragma once
#include <windows.h>
#include <cstdint>

struct IDirect3DDevice9;

namespace hm2coop::ui {

bool init_overlay(HWND hwnd, IDirect3DDevice9* device);
void shutdown_overlay();
void on_device_lost();
void on_device_reset();
void render_overlay();
bool is_menu_open();
void set_menu_open(bool open);
void test_click(bool down);
void inject_raw_mouse_button(int button, bool down); // 0=left, 1=right, 2=middle
void inject_cursor_at(int client_x, int client_y);    // move OS cursor to client px (QA)
void inject_sdl_mouse_button(int button, bool down); // enqueue SDL2 mouse button event (QA)
void inject_sdl_mouse_button_at(int button, bool down, int x, int y); // absolute client coords
void inject_sdl_mouse_move(int dx, int dy);          // enqueue SDL2 relative mouse motion (QA)
void inject_sdl_mouse_move_to(int x, int y);         // enqueue SDL2 absolute mouse motion (QA)
void inject_os_click(int client_x, int client_y, int button, int hold_frames); // real OS click at client px
// QA: position OS cursor at client px and feed SDL's window proc real WM_MOUSE* button messages.
void inject_win_click(int client_x, int client_y, int button, bool down); // 0=left, 1=right, 2=middle
void get_focus_debug(int& has_focus, int& foreground, int& mouse_blocked, int& kb_blocked, int& cursor_x, int& cursor_y);
void force_foreground();
void wake_window_focus();                            // QA: replay activation messages // async: bring game window to foreground from a worker thread
void inject_raw_mouse_wheel(int notches); // +up / -down, each notch 120
void get_fake_raw_stats(uint32_t& kb_reads, uint32_t& mouse_reads);
void inject_raw_key(uint16_t vk, bool down);
void inject_raw_mouse_move(int dx, int dy);
uint8_t get_selected_skin();
uint8_t get_lobby_mask_choice();

enum class CoopScreen : uint8_t {
    Closed     = 0,
    Main       = 1,
    Join       = 2,
    Lobby      = 3,
    CharSelect = 4,
    Settings   = 5
};

CoopScreen get_coop_screen();
void set_coop_screen(CoopScreen scr);

} // namespace hm2coop::ui
