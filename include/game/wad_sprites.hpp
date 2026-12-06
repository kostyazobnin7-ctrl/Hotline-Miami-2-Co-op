#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct IDirect3DDevice9;
struct IDirect3DTexture9;

namespace hm2coop::game {

struct SpriteFrame {
    uint32_t w = 0;
    uint32_t h = 0;
    float    u0 = 0.0f;
    float    v0 = 0.0f;
    float    u1 = 0.0f;
    float    v1 = 0.0f;
};

struct CharacterSkin {
    std::string              name;
    IDirect3DTexture9*       torso_tex = nullptr;
    IDirect3DTexture9*       legs_tex = nullptr;
    std::vector<SpriteFrame> walk_frames;
    std::vector<SpriteFrame> legs_frames;
    bool                     loaded = false;
};

// Loads original HM2 character atlases (Jacket, PigButcher, Tiger, Bear) directly
// from hlm2_data_desktop.wad (read-only) into DX9 textures.
bool init_wad_sprites(IDirect3DDevice9* device);
void shutdown_wad_sprites();
const CharacterSkin* get_character_skin(uint8_t skin_id);
uint8_t get_skin_count();

} // namespace hm2coop::game
