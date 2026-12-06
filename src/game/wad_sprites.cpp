#include "game/wad_sprites.hpp"
#include "diag/logger.hpp"

#include <d3d9.h>
#include <windows.h>
#include <wincodec.h>
#include <shlwapi.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <unordered_map>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")

namespace hm2coop::game {

namespace {

struct WadEntry {
    uint64_t size = 0;
    uint64_t offset = 0;
};

struct SpriteSeq {
    std::vector<SpriteFrame> frames;
};

std::array<CharacterSkin, 4> g_skins;
bool g_wad_loaded = false;

bool parse_agar_wad(FILE* fp, std::unordered_map<std::string, WadEntry>& out_entries, uint64_t& out_data_base) {
    char magic[4]{};
    if (std::fread(magic, 1, 4, fp) != 4 || std::memcmp(magic, "AGAR", 4) != 0) {
        return false;
    }
    uint32_t ver_maj = 0, ver_min = 0, extra = 0, count = 0;
    std::fread(&ver_maj, 4, 1, fp);
    std::fread(&ver_min, 4, 1, fp);
    std::fread(&extra, 4, 1, fp);
    if (extra > 0) std::fseek(fp, static_cast<long>(extra), SEEK_CUR);
    std::fread(&count, 4, 1, fp);
    if (count == 0 || count > 50000) return false;

    for (uint32_t i = 0; i < count; ++i) {
        uint32_t nlen = 0;
        if (std::fread(&nlen, 4, 1, fp) != 1 || nlen > 1024) return false;
        std::string name(nlen, '\0');
        if (std::fread(name.data(), 1, nlen, fp) != nlen) return false;
        uint64_t sz = 0, off = 0;
        std::fread(&sz, 8, 1, fp);
        std::fread(&off, 8, 1, fp);
        out_entries.emplace(std::move(name), WadEntry{sz, off});
    }

    uint32_t dir_count = 0;
    if (std::fread(&dir_count, 4, 1, fp) == 1 && dir_count < 50000) {
        for (uint32_t d = 0; d < dir_count; ++d) {
            uint32_t dlen = 0;
            std::fread(&dlen, 4, 1, fp);
            std::fseek(fp, static_cast<long>(dlen), SEEK_CUR);
            uint32_t fcnt = 0;
            std::fread(&fcnt, 4, 1, fp);
            for (uint32_t j = 0; j < fcnt; ++j) {
                uint32_t flen = 0;
                std::fread(&flen, 4, 1, fp);
                std::fseek(fp, static_cast<long>(flen + 1), SEEK_CUR);
            }
        }
    }
    out_data_base = static_cast<uint64_t>(_ftelli64(fp));
    return true;
}

bool read_wad_blob(FILE* fp, uint64_t data_base, const std::unordered_map<std::string, WadEntry>& entries,
                   const std::string& name, std::vector<uint8_t>& out_buf) {
    auto it = entries.find(name);
    if (it == entries.end() || it->second.size == 0 || it->second.size > 32 * 1024 * 1024) return false;
    out_buf.resize(static_cast<size_t>(it->second.size));
    _fseeki64(fp, static_cast<__int64>(data_base + it->second.offset), SEEK_SET);
    return std::fread(out_buf.data(), 1, out_buf.size(), fp) == out_buf.size();
}

bool parse_ag_meta(const std::vector<uint8_t>& meta, std::unordered_map<std::string, std::vector<SpriteFrame>>& out_spr) {
    if (meta.size() < 16) return false;
    size_t pos = 1 + meta[0];
    if (pos + 8 > meta.size()) return false;
    pos += 8; // skip version + hdr_int
    while (pos < meta.size()) {
        uint8_t slen = meta[pos++];
        if (slen == 0 || pos + slen + 4 > meta.size()) break;
        std::string sname(reinterpret_cast<const char*>(meta.data() + pos), slen);
        pos += slen;
        uint32_t fcnt = 0;
        std::memcpy(&fcnt, meta.data() + pos, 4);
        pos += 4;
        if (fcnt > 4096 || pos + static_cast<size_t>(fcnt) * 36 > meta.size()) break;
        std::vector<SpriteFrame> frames;
        frames.reserve(fcnt);
        for (uint32_t i = 0; i < fcnt; ++i) {
            uint32_t w = 0, h = 0;
            float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
            std::memcpy(&w, meta.data() + pos + 4, 4);
            std::memcpy(&h, meta.data() + pos + 8, 4);
            std::memcpy(&u0, meta.data() + pos + 20, 4);
            std::memcpy(&v0, meta.data() + pos + 24, 4);
            std::memcpy(&u1, meta.data() + pos + 28, 4);
            std::memcpy(&v1, meta.data() + pos + 32, 4);
            pos += 36;
            frames.push_back({w, h, u0, v0, u1, v1});
        }
        out_spr.emplace(std::move(sname), std::move(frames));
    }
    return !out_spr.empty();
}

IDirect3DTexture9* decode_png_to_dx9(IDirect3DDevice9* dev, IWICImagingFactory* wic, const std::vector<uint8_t>& png) {
    if (!dev || !wic || png.empty()) return nullptr;
    IStream* stm = SHCreateMemStream(png.data(), static_cast<UINT>(png.size()));
    if (!stm) return nullptr;

    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    IDirect3DTexture9* tex = nullptr;

    if (SUCCEEDED(wic->CreateDecoderFromStream(stm, nullptr, WICDecodeMetadataCacheOnDemand, &dec)) && dec) {
        if (SUCCEEDED(dec->GetFrame(0, &frame)) && frame) {
            UINT w = 0, h = 0;
            frame->GetSize(&w, &h);
            if (w > 0 && h > 0 && SUCCEEDED(wic->CreateFormatConverter(&conv)) && conv) {
                if (SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppPBGRA,
                                               WICBitmapDitherTypeNone, nullptr, 0.0f, WICBitmapPaletteTypeCustom))) {
                    std::vector<uint8_t> pixels(w * h * 4);
                    if (SUCCEEDED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(pixels.size()), pixels.data()))) {
                        IDirect3DTexture9* sys_tex = nullptr;
                        if (SUCCEEDED(dev->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &sys_tex, nullptr)) && sys_tex) {
                            D3DLOCKED_RECT lr{};
                            if (SUCCEEDED(sys_tex->LockRect(0, &lr, nullptr, 0))) {
                                for (UINT y = 0; y < h; ++y) {
                                    std::memcpy(static_cast<uint8_t*>(lr.pBits) + y * lr.Pitch,
                                                pixels.data() + y * w * 4, w * 4);
                                }
                                sys_tex->UnlockRect(0);
                            }
                            if (SUCCEEDED(dev->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &tex, nullptr)) && tex) {
                                if (FAILED(dev->UpdateTexture(sys_tex, tex))) {
                                    tex->Release();
                                    tex = nullptr;
                                }
                            }
                            sys_tex->Release();
                        }
                    }
                }
                conv->Release();
            }
            frame->Release();
        }
        dec->Release();
    }
    stm->Release();
    return tex;
}

} // namespace

bool init_wad_sprites(IDirect3DDevice9* device) {
    if (g_wad_loaded) return true;
    if (!device) return false;

    wchar_t exe_path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring wad_wpath(exe_path);
    auto slash = wad_wpath.find_last_of(L"\\/");
    wad_wpath = (slash != std::wstring::npos ? wad_wpath.substr(0, slash + 1) : L"") + L"hlm2_data_desktop.wad";

    FILE* fp = _wfopen(wad_wpath.c_str(), L"rb");
    if (!fp) {
        HM2_LOG_WARN("WAD", "hlm2_data_desktop.wad not found for original sprite loading");
        return false;
    }

    std::unordered_map<std::string, WadEntry> entries;
    uint64_t data_base = 0;
    if (!parse_agar_wad(fp, entries, data_base)) {
        std::fclose(fp);
        HM2_LOG_ERR("WAD", "Failed to parse AGAR WAD directory");
        return false;
    }

    HRESULT hr_com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic) {
        std::fclose(fp);
        if (SUCCEEDED(hr_com)) CoUninitialize();
        HM2_LOG_ERR("WAD", "CoCreateInstance(CLSID_WICImagingFactory) failed");
        return false;
    }

    struct SkinSpec {
        const char* display_name;
        const char* torso_atlas;
        const char* walk_sprite;
        const char* legs_atlas;
        const char* legs_sprite;
    };
    static const SkinSpec kSpecs[4] = {
        {"Jacket",     "Player_Jacket",     "sprJacketWalkUnarmed", "Player_Cop",        "sprCopLegs"},
        {"PigButcher", "Player_PigButcher", "sprPigWalkUnarmed",    "Player_PigButcher", "sprPigLegs"},
        {"Tiger",      "Player_Tiger",      "sprTigerWalkUnarmed",  "Player_Tiger",      "sprTigerLegs"},
        {"Bear",       "Player_Bear",       "sprBearWalkUnarmed",   "Player_Bear",       "sprFatSoldierLegs"}
    };

    std::unordered_map<std::string, IDirect3DTexture9*> tex_cache;
    std::unordered_map<std::string, std::unordered_map<std::string, std::vector<SpriteFrame>>> meta_cache;

    auto ensure_atlas = [&](const std::string& atlas) -> bool {
        if (tex_cache.count(atlas)) return tex_cache[atlas] != nullptr;
        std::vector<uint8_t> png_buf, meta_buf;
        if (!read_wad_blob(fp, data_base, entries, "Atlases/" + atlas + ".png", png_buf) ||
            !read_wad_blob(fp, data_base, entries, "Atlases/" + atlas + ".meta", meta_buf)) {
            tex_cache[atlas] = nullptr;
            return false;
        }
        IDirect3DTexture9* tex = decode_png_to_dx9(device, wic, png_buf);
        std::unordered_map<std::string, std::vector<SpriteFrame>> sprs;
        parse_ag_meta(meta_buf, sprs);
        tex_cache[atlas] = tex;
        meta_cache[atlas] = std::move(sprs);
        return tex != nullptr;
    };

    int ok_cnt = 0;
    for (int i = 0; i < 4; ++i) {
        const auto& sp = kSpecs[i];
        g_skins[i].name = sp.display_name;
        if (ensure_atlas(sp.torso_atlas) && ensure_atlas(sp.legs_atlas)) {
            g_skins[i].torso_tex = tex_cache[sp.torso_atlas];
            g_skins[i].legs_tex = tex_cache[sp.legs_atlas];
            g_skins[i].walk_frames = meta_cache[sp.torso_atlas][sp.walk_sprite];
            g_skins[i].legs_frames = meta_cache[sp.legs_atlas][sp.legs_sprite];
            g_skins[i].loaded = (g_skins[i].torso_tex && !g_skins[i].walk_frames.empty() &&
                                 g_skins[i].legs_tex && !g_skins[i].legs_frames.empty());
            if (g_skins[i].loaded) ++ok_cnt;
        }
    }

    wic->Release();
    std::fclose(fp);
    if (SUCCEEDED(hr_com)) CoUninitialize();

    g_wad_loaded = (ok_cnt > 0);
    HM2_LOG_INFO("WAD", "Loaded " + std::to_string(ok_cnt) + "/4 original HM2 character atlases from WAD");
    return g_wad_loaded;
}

void shutdown_wad_sprites() {
    std::vector<IDirect3DTexture9*> released;
    for (auto& s : g_skins) {
        auto release_unique = [&](IDirect3DTexture9* t) {
            if (!t) return;
            for (auto* r : released) {
                if (r == t) return;
            }
            t->Release();
            released.push_back(t);
        };
        release_unique(s.torso_tex);
        release_unique(s.legs_tex);
        s = CharacterSkin{};
    }
    g_wad_loaded = false;
}

const CharacterSkin* get_character_skin(uint8_t skin_id) {
    if (skin_id >= g_skins.size() || !g_skins[skin_id].loaded) return nullptr;
    return &g_skins[skin_id];
}

uint8_t get_skin_count() {
    return static_cast<uint8_t>(g_skins.size());
}

} // namespace hm2coop::game
