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
