#include "game/hm2_state.hpp"
#include "game/door_filter.hpp"
#include "game/enemy_filter.hpp"
#include "diag/logger.hpp"

#include <MinHook.h>
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace hm2coop::game {

namespace {
uintptr_t g_exe_base = 0;

// Verified RVAs for HotlineMiami2.exe (CRC32 0x78060780, ImageBase 0x400000)
constexpr uintptr_t RVA_ROOM_MANAGER_PTR = 0x15BA374; // 0x19BA374 - 0x400000
constexpr uintptr_t RVA_GLOBAL_ROOM_ID   = 0x15B98D4; // 0x19B98D4 - 0x400000
constexpr uintptr_t RVA_WORLD_PTR        = 0x15B9870; // 0x19B9870 - 0x400000
constexpr uintptr_t RVA_ROOM_MGR_STEP    = 0x0ECD610; // 0x12CD610 - 0x400000

using RoomManagerStepFn = uint8_t(__fastcall*)(void* this_rm, void* edx);
RoomManagerStepFn g_orig_room_step = nullptr;
RoomPreStepCb g_pre_step_cb = nullptr;
RoomPostStepCb g_post_step_cb = nullptr;

// Verified object indices from Room 2 differential movement test:
// Player: obj=35, par=36 (objPlayer family); Cursor: obj=38 (objEffector);
// obj=2300 is /Player/objPlayerGhost: live samples place it at exactly
// view0 + (240,135) (camera center), so it is NOT the SDL mouse and not the camera.
// OBJ_PLAYER_PARENT / OBJ_PLAYER_DEFAULT / is_local_player_candidate come from hm2_state.hpp.
constexpr int32_t OBJ_PLAYER_GHOST = 2300;

constexpr int32_t ROOM_SPLASH = 386;
constexpr int32_t ROOM_MENU   = 265;

bool is_readable(const void* ptr, size_t bytes) {
    if (!ptr) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(ptr, &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    uintptr_t start = reinterpret_cast<uintptr_t>(ptr);
    uintptr_t region_end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return (start + bytes) <= region_end;
}
bool is_writable(const void* ptr, size_t bytes) {
    if (!ptr || bytes == 0) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(ptr, &mbi, sizeof(mbi)) == 0 || mbi.State != MEM_COMMIT ||
        (mbi.Protect & PAGE_GUARD)) return false;
    const DWORD access = mbi.Protect & 0xFFu;
    if (access != PAGE_READWRITE && access != PAGE_WRITECOPY &&
        access != PAGE_EXECUTE_READWRITE && access != PAGE_EXECUTE_WRITECOPY) return false;
    const auto start = reinterpret_cast<uintptr_t>(ptr);
    const auto base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
    return start >= base && bytes <= mbi.RegionSize && start - base <= mbi.RegionSize - bytes;
}


template <typename T>
bool safe_read(uintptr_t addr, T& out) {
    const void* p = reinterpret_cast<const void*>(addr);
    if (!is_readable(p, sizeof(T))) return false;
    out = *reinterpret_cast<const T*>(p);
    return true;
}

double read_gml_real(uintptr_t state_ptr, size_t offset) {
    int32_t typ = 0;
    if (!safe_read(state_ptr + offset + 8, typ)) return 0.0;
    if (typ == 3) {
        uintptr_t p1 = 0, p2 = 0, p3 = 0, p4 = 0;
        if (safe_read(state_ptr + offset, p1) && safe_read(p1, p2) &&
            safe_read(p2, p3) && safe_read(p3, p4)) {
            double v = 0.0;
            safe_read(p4, v);
            return v;
        }
        return 0.0;
    }
    double v = 0.0;
    safe_read(state_ptr + offset, v);
    return v;
}

bool write_gml_real(uintptr_t state_ptr, size_t offset, double val) {
    int32_t typ = 0;
    if (!safe_read(state_ptr + offset + 8, typ)) return false;
    if (typ == 3) {
        uintptr_t p1 = 0, p2 = 0, p3 = 0, p4 = 0;
        if (safe_read(state_ptr + offset, p1) && safe_read(p1, p2) &&
            safe_read(p2, p3) && safe_read(p3, p4) &&
            is_readable(reinterpret_cast<void*>(p4), sizeof(double))) {
            *reinterpret_cast<double*>(p4) = val;
            return true;
        }
        return false;
    }
    if (is_readable(reinterpret_cast<void*>(state_ptr + offset), sizeof(double))) {
        *reinterpret_cast<double*>(state_ptr + offset) = val;
        return true;
    }
    return false;
}
} // namespace

void init_game_offsets(uintptr_t exe_base) {
    g_exe_base = exe_base;
    char buf[128];
    std::snprintf(buf, sizeof(buf), "Game offsets bound to exe_base=0x%08X", static_cast<unsigned int>(g_exe_base));
    HM2_LOG_INFO("GAME", buf);
}

GameSnapshot read_game_snapshot() {
    static uint32_t s_snap_seq = 0;
    GameSnapshot snap{};
    snap.seq = ++s_snap_seq;
    if (!g_exe_base) return snap;

    uintptr_t rm_ptr = 0;
    if (!safe_read(g_exe_base + RVA_ROOM_MANAGER_PTR, rm_ptr) || !rm_ptr) {
        return snap;
    }

    uint8_t vis = 0;
    safe_read(rm_ptr + 0x04, vis);
    snap.view0.visible = (vis != 0);
    safe_read(rm_ptr + 0x14, snap.view0.x);
    safe_read(rm_ptr + 0x18, snap.view0.y);
    safe_read(rm_ptr + 0x34, snap.view0.w);
    safe_read(rm_ptr + 0x38, snap.view0.h);

    uintptr_t cur_room_ptr = 0;
    if (safe_read(rm_ptr + 0x2E0, cur_room_ptr) && cur_room_ptr) {
        safe_read(cur_room_ptr + 0x04, snap.room_id);
    } else {
        safe_read(g_exe_base + RVA_GLOBAL_ROOM_ID, snap.room_id);
    }
    safe_read(rm_ptr + 0x2EC, snap.pending_room_id);

    // Walk World intrusive list (+0xFAC head -> +0xD8 next, +0xFA8 end)
    uintptr_t world = 0;
    bool has_ghost_obj = false, has_cursor = false, has_player_ghost = false;
    float ghost_cx = 0.0f, ghost_cy = 0.0f;
    float cur_x = 0.0f, cur_y = 0.0f;
    float pg_x = 0.0f, pg_y = 0.0f;

    if (safe_read(g_exe_base + RVA_WORLD_PTR, world) && world) {
        uintptr_t end_node = 0, cur = 0;
        safe_read(world + 0xFA8, end_node);
        safe_read(world + 0xFAC, cur);

        uint32_t count = 0;
        while (cur && cur != end_node && count < 4096) {
            ++count;
            uint8_t d4 = 1, d5 = 1;
            safe_read(cur + 0xD4, d4);
            safe_read(cur + 0xD5, d5);
            if (d4 == 0 && d5 == 0) {
                int32_t obj18 = -1, par1c = -100;
                safe_read(cur + 0x18, obj18);
                safe_read(cur + 0x1C, par1c);

                double dx = 0.0, dy = 0.0;
                safe_read(cur + 0x60, dx);
                safe_read(cur + 0x68, dy);

                if (snap.room_id == 2) snap.tutorial.observe(obj18, par1c, dx, dy);
                if (obj18 == OBJ_PLAYER_GHOST) { // /Player/objPlayerGhost (camera-anchored ghost)
                    has_player_ghost = true;
                    has_ghost_obj = true;
                    pg_x = static_cast<float>(dx);
                    pg_y = static_cast<float>(dy);
                    ghost_cx = static_cast<float>(dx);
                    ghost_cy = static_cast<float>(dy);
                } else if (obj18 == 38) { // objEffector (aim crosshair / cursor world point)
                    has_cursor = true;
                    cur_x = static_cast<float>(dx);
                    cur_y = static_cast<float>(dy);
                }

                if (snap.room_id > 0 && snap.room_id != ROOM_SPLASH && snap.room_id != ROOM_MENU &&
                    !snap.local_player.found && is_local_player_candidate(obj18, par1c)) {
                    uintptr_t st = 0;
                    safe_read(cur + 0x10, st);
                    snap.local_player.found = true;
                    safe_read(cur + 0x14, snap.local_player.instance_id);
                    snap.local_player.object_index = obj18;
                    snap.local_player.parent_index = par1c;
                    snap.local_player.x = static_cast<float>(dx);
                    snap.local_player.y = static_cast<float>(dy);
                    snap.local_player.sprite_index = st ? static_cast<int32_t>(read_gml_real(st, 0x1A8)) : -1;
                    snap.local_player.image_index  = st ? static_cast<float>(read_gml_real(st, 0x1C8)) : 0.0f;
                    snap.local_player.angle        = st ? static_cast<float>(read_gml_real(st, 0x28 + 9 * 16)) : 0.0f;
                }
            }
            uintptr_t nxt = 0;
            if (!safe_read(cur + 0xD8, nxt)) break;
            cur = nxt;
        }
        snap.world_instance_count = count;
    }

    if (has_cursor) {
        snap.cursor_found = true;
        snap.cursor_x = cur_x;
        snap.cursor_y = cur_y;
    }
    if (has_player_ghost) {
        snap.player_ghost_found = true;
        snap.player_ghost_x = pg_x;
        snap.player_ghost_y = pg_y;
    }
    if (snap.local_player.found && has_cursor) {
        float dx = cur_x - snap.local_player.x;
        float dy = snap.local_player.y - cur_y;
        if (dx * dx + dy * dy > 4.0f) {
            snap.local_player.angle = std::atan2(dy, dx) * 180.0f / 3.14159265f;
        }
    }

    // Derive standard 480x270 16:9 base camera from objPlayerGhost only if RoomManager view0
    // is unpopulated. Note: view0 excludes the look-ahead shift toward the aim cursor.
    if (snap.view0.w <= 0.0f && has_ghost_obj) {
        snap.view0.visible = true;
        snap.view0.w = 480.0f;
        snap.view0.h = 270.0f;
        snap.view0.x = ghost_cx - 240.0f;
        snap.view0.y = ghost_cy - 135.0f;
    } else if (snap.view0.w <= 0.0f && snap.local_player.found) {
        snap.view0.visible = true;
        snap.view0.w = 480.0f;
        snap.view0.h = 270.0f;
        snap.view0.x = snap.local_player.x - 240.0f;
        snap.view0.y = snap.local_player.y - 135.0f;
    }

    snap.valid = true;
    return snap;
}

bool request_room_change(int32_t target_room_id) {
    if (!g_exe_base || target_room_id < 0) return false;
    auto* global_room = reinterpret_cast<int32_t*>(g_exe_base + RVA_GLOBAL_ROOM_ID);
    if (!is_writable(global_room, sizeof(*global_room))) return false;
    *global_room = target_room_id;
    return true;
}

static int32_t read_rm_room_id(uintptr_t rm_addr) {
    uintptr_t cur_room_ptr = 0;
    int32_t rid = -1;
    if (safe_read(rm_addr + 0x2E0, cur_room_ptr) && cur_room_ptr) {
        safe_read(cur_room_ptr + 0x04, rid);
    } else if (g_exe_base) {
        safe_read(g_exe_base + RVA_GLOBAL_ROOM_ID, rid);
    }
    return rid;
}

static uint8_t __fastcall hook_RoomManager_Step(void* this_rm, void* edx) {
    uintptr_t rm_addr = reinterpret_cast<uintptr_t>(this_rm);
    uintptr_t prev_room_ptr = 0;
    safe_read(rm_addr + 0x2E0, prev_room_ptr);
    int32_t pre_room = read_rm_room_id(rm_addr);
    int32_t pre_pending = -1;
    safe_read(rm_addr + 0x2EC, pre_pending);
    int32_t pre_global = -1;
    if (g_exe_base) safe_read(g_exe_base + RVA_GLOBAL_ROOM_ID, pre_global);

    int32_t applied_override = -1;
    if (g_pre_step_cb) {
        int32_t override_room = -1;
        bool force_restart = false;
        g_pre_step_cb(pre_room, override_room, force_restart);
        if (override_room >= 0 && (override_room != pre_room || force_restart)) {
            auto* global_room = g_exe_base
                ? reinterpret_cast<int32_t*>(g_exe_base + RVA_GLOBAL_ROOM_ID) : nullptr;
            auto* pending_ptr = reinterpret_cast<int32_t*>(rm_addr + 0x2EC);
            // Do not partially update the engine's room state.
            if (is_writable(global_room, sizeof(*global_room)) &&
                is_writable(pending_ptr, sizeof(*pending_ptr))) {
                HM2_LOG_INFO("ROOM_TRACE", "override before engine step current=" + std::to_string(pre_room) +
                             " global=" + std::to_string(pre_global) + " pending=" + std::to_string(pre_pending) +
                             " target=" + std::to_string(override_room) +
                             " restart=" + std::to_string(force_restart));
                applied_override = override_room;
                *global_room = override_room;
                *pending_ptr = override_room;
                pre_pending = override_room;
            } else {
                HM2_LOG_WARN("GAME", "Skipped room override: engine room state is not writable");
            }
        }
    }

    const uint8_t original_result = g_orig_room_step ? g_orig_room_step(this_rm, edx) : 0;

    uintptr_t new_room_ptr = 0;
    safe_read(rm_addr + 0x2E0, new_room_ptr);
    int32_t new_room = read_rm_room_id(rm_addr);
    if (applied_override >= 0) {
        HM2_LOG_INFO("ROOM_TRACE", "engine step returned target=" + std::to_string(applied_override) +
                     " current=" + std::to_string(new_room));
    }
    bool transitioned = (new_room != pre_room) || (new_room_ptr != prev_room_ptr) ||
                        (pre_pending != -1) || (pre_global != pre_room && pre_global >= 0);
    // mod_main's "Room changed" only fires when the numeric room id changes in
    // Present. A same-id room swap (next floor) or a pending request leaves no
    // trace in a solo log, so record every distinct transition verdict here.
    if (transitioned) {
        const int32_t ptr_changed = (new_room_ptr != prev_room_ptr) ? 1 : 0;
        static int32_t last_pre = -99999, last_new = -99999, last_ptr = -1,
                       last_pending = -99999, last_global = -99999, last_override = -99999;
        if (pre_room != last_pre || new_room != last_new || ptr_changed != last_ptr ||
            pre_pending != last_pending || pre_global != last_global ||
            applied_override != last_override) {
            HM2_LOG_INFO("ROOM_TRACE", "transitioned pre=" + std::to_string(pre_room) +
                         " new=" + std::to_string(new_room) +
                         " ptr_changed=" + std::to_string(ptr_changed) +
                         " pending=" + std::to_string(pre_pending) +
                         " global=" + std::to_string(pre_global) +
                         " override=" + std::to_string(applied_override));
            last_pre = pre_room;
            last_new = new_room;
            last_ptr = ptr_changed;
            last_pending = pre_pending;
            last_global = pre_global;
            last_override = applied_override;
        }
    }
    if (g_post_step_cb) {
        g_post_step_cb(new_room, transitioned);
    }
    return original_result;
}

bool install_room_step_hook(RoomPreStepCb pre_cb, RoomPostStepCb post_cb) {
    if (!g_exe_base) return false;
    g_pre_step_cb = pre_cb;
    g_post_step_cb = post_cb;
    void* target = reinterpret_cast<void*>(g_exe_base + RVA_ROOM_MGR_STEP);
    if (MH_CreateHook(target, reinterpret_cast<void*>(&hook_RoomManager_Step),
                      reinterpret_cast<void**>(&g_orig_room_step)) != MH_OK) {
        HM2_LOG_ERR("GAME", "MH_CreateHook(RoomManager_Step) failed");
        return false;
    }
    if (MH_EnableHook(target) != MH_OK) {
        HM2_LOG_ERR("GAME", "MH_EnableHook(RoomManager_Step) failed");
        return false;
    }
    HM2_LOG_INFO("GAME", "RoomManager::Step hook installed!");
    return true;
}

std::string describe_campaign_state() {
    uintptr_t globals = 0;
    if (!g_exe_base || !safe_read(g_exe_base + 0x15B99D8, globals) || !globals)
        return "campaign globals unavailable";
    // Capture raw Variants without resolving references or invoking game code.
    static constexpr size_t fields[] = {0x4F60, 0xAA0, 0x530, 0x6D0, 0x660,
                                       0x4FB0, 0x5040, 0x4FE0, 0x54A0};
    std::string result;
    for (size_t offset : fields) {
        uint64_t value = 0;
        int32_t type = -1;
        char part[128];
        if (safe_read(globals + offset, value) && safe_read(globals + offset + 8, type)) {
            std::snprintf(part, sizeof(part), " G+%04X{tag=%d,bits=%016llX}",
                          static_cast<unsigned>(offset), type,
                          static_cast<unsigned long long>(value));
        } else {
            std::snprintf(part, sizeof(part), " G+%04X{unreadable}", static_cast<unsigned>(offset));
        }
        result += part;
    }
    return result;
}

void dump_world_objects(int32_t room_id) {
    if (!g_exe_base) return;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);

    struct ObjStat { int32_t obj; int32_t par; int count; double sx; double sy; int32_t spr; double ang; };
    std::vector<ObjStat> stats;
    uint32_t total = 0;
    while (cur && cur != end_node && total < 4096) {
        ++total;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            double dx = 0.0, dy = 0.0;
            safe_read(cur + 0x60, dx);
            safe_read(cur + 0x68, dy);
            uintptr_t st = 0;
            safe_read(cur + 0x10, st);
            int32_t spr = st ? static_cast<int32_t>(read_gml_real(st, 0x1A8)) : -1;
            double ang = st ? read_gml_real(st, 0x28 + 9 * 16) : 0.0;

            bool found = false;
            for (auto& s : stats) {
                if (s.obj == obj18 && s.par == par1c) {
                    ++s.count;
                    found = true;
                    break;
                }
            }
            if (!found) {
                stats.push_back({obj18, par1c, 1, dx, dy, spr, ang});
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    char hdr[128];
    std::snprintf(hdr, sizeof(hdr), "World dump room=%d total=%u unique=%zu", room_id, total, stats.size());
    HM2_LOG_INFO("DUMP", hdr);
    for (const auto& s : stats) {
        char line[160];
        std::snprintf(line, sizeof(line), "  obj=%d par=%d cnt=%d sample=(%.1f,%.1f) spr=%d ang=%.1f",
                      s.obj, s.par, s.count, s.sx, s.sy, s.spr, s.ang);
        HM2_LOG_INFO("DUMP", line);
    }
}

void dump_world_instances() {
    if (!g_exe_base) return;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    uint32_t total = 0, active = 0;
    while (cur && cur != end_node && total < 4096) {
        ++total;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            ++active;
            int32_t obj18 = -1, par1c = -100, id = 0;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            safe_read(cur + 0x14, id);
            double dx = 0.0, dy = 0.0;
            safe_read(cur + 0x60, dx);
            safe_read(cur + 0x68, dy);
            uintptr_t st = 0;
            safe_read(cur + 0x10, st);
            int32_t spr = st ? static_cast<int32_t>(read_gml_real(st, 0x1A8)) : -1;
            double ang = st ? read_gml_real(st, 0x28 + 13 * 16) : 0.0;
            char line[200];
            std::snprintf(line, sizeof(line), "INST node=0x%llX id=%d obj=%d par=%d pos=(%.2f,%.2f) spr=%d ang=%.1f",
                          static_cast<unsigned long long>(cur), id, obj18, par1c, dx, dy, spr, ang);
            HM2_LOG_INFO("DUMP", line);
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    char tail[96];
    std::snprintf(tail, sizeof(tail), "INST dump done total=%u active=%u", total, active);
    HM2_LOG_INFO("DUMP", tail);
}

namespace {
// Resolve a GML value stored at a 16-byte slot; mirrors read_gml_real without logging.
void describe_gml_slot(uintptr_t st, int idx, double& out_num, int32_t& out_type, bool& out_ref) {
    const size_t off = 0x28 + static_cast<size_t>(idx) * 16;
    int32_t typ = -1;
    out_ref = false;
    out_num = 0.0;
    out_type = -1;
    if (!safe_read(st + off + 8, typ)) return;
    out_type = typ;
    if (typ == 3) {
        uintptr_t p1 = 0, p2 = 0, p3 = 0, p4 = 0;
        if (safe_read(st + off, p1) && safe_read(p1, p2) && safe_read(p2, p3) && safe_read(p3, p4)) {
            double v = 0.0;
            if (safe_read(p4, v)) { out_num = v; out_ref = true; }
        }
    } else {
        double v = 0.0;
        if (safe_read(st + off, v)) out_num = v;
    }
}

void log_instance_state(uintptr_t cur, int32_t obj18, int32_t par1c, int max_slots) {
    uintptr_t st = 0;
    safe_read(cur + 0x10, st);
    int32_t inst_id = 0;
    safe_read(cur + 0x14, inst_id);
    double dx = 0.0, dy = 0.0;
    safe_read(cur + 0x60, dx);
    safe_read(cur + 0x68, dy);
    char hdr[160];
    std::snprintf(hdr, sizeof(hdr), "STATE obj=%d par=%d id=%d pos=(%.1f,%.1f) st=0x%08X",
                  obj18, par1c, inst_id, dx, dy, static_cast<unsigned>(st));
    HM2_LOG_INFO("STATE", hdr);
    if (!st) return;
    std::string line;
    for (int i = 0; i < max_slots; ++i) {
        double num = 0.0;
        int32_t typ = -1;
        bool ref = false;
        describe_gml_slot(st, i, num, typ, ref);
        if (typ == -1) break;
        char part[96];
        // Many slots are empty (type 0, value 0.0); still print so indices stay aligned.
        std::snprintf(part, sizeof(part), " [%d]t%d%s=%.4g", i, typ, ref ? "*" : "", num);
        line += part;
        if (line.size() > 240) { HM2_LOG_INFO("STATE", line); line.clear(); }
    }
    if (!line.empty()) HM2_LOG_INFO("STATE", line);
}
} // namespace

void dump_instance_states(int32_t obj_filter, int32_t par_filter, int max_slots) {
    if (!g_exe_base || max_slots <= 0) return;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    uint32_t walked = 0;
    int matched = 0;
    while (cur && cur != end_node && walked < 4096) {
        ++walked;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            if ((obj_filter < 0 || obj18 == obj_filter) &&
                (par_filter == INT32_MIN || par1c == par_filter)) {
                log_instance_state(cur, obj18, par1c, max_slots > 160 ? 160 : max_slots);
                ++matched;
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    char tail[96];
    std::snprintf(tail, sizeof(tail), "STATE dump done matches=%d", matched);
    HM2_LOG_INFO("STATE", tail);
}

void dump_instance_states_all(int max_slots) {
    if (!g_exe_base || max_slots <= 0) return;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    uint32_t walked = 0;
    while (cur && cur != end_node && walked < 4096) {
        ++walked;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            log_instance_state(cur, obj18, par1c, max_slots > 160 ? 160 : max_slots);
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
}

std::vector<DoorState> read_world_doors() {
    std::vector<DoorState> doors;
    if (!g_exe_base) return doors;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return doors;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);

    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            if (is_syncable_door(obj18, par1c)) {
                double dx = 0.0, dy = 0.0;
                safe_read(cur + 0x60, dx);
                safe_read(cur + 0x68, dy);
                uintptr_t st = 0;
                safe_read(cur + 0x10, st);
                double img_ang = st ? read_gml_real(st, 0x28 + 13 * 16) : 0.0;
                doors.push_back({obj18, static_cast<float>(dx), static_cast<float>(dy), static_cast<float>(img_ang)});
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    return doors;
}

int apply_world_doors(const std::vector<DoorState>& remote_doors) {
    if (!g_exe_base || remote_doors.empty()) return 0;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return 0;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);

    int updated = 0;
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            if (is_syncable_door(obj18, par1c)) {
                double dx = 0.0, dy = 0.0;
                safe_read(cur + 0x60, dx);
                safe_read(cur + 0x68, dy);
                for (const auto& rd : remote_doors) {
                    if (obj18 == rd.object_index && std::fabs(dx - rd.x) < 0.5 && std::fabs(dy - rd.y) < 0.5) {
                        uintptr_t st = 0;
                        safe_read(cur + 0x10, st);
                        if (st && write_gml_real(st, 0x28 + 13 * 16, static_cast<double>(rd.angle))) {
                            ++updated;
                        }
                        break;
                    }
                }
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    return updated;
}

std::vector<EnemyState> read_world_enemies() {
    std::vector<EnemyState> enemies;
    if (!g_exe_base) return enemies;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return enemies;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            if (is_syncable_enemy(obj18, par1c)) {
                EnemyState e{};
                safe_read(cur + 0x14, e.instance_id);
                e.object_index = obj18;
                double dx = 0.0, dy = 0.0;
                safe_read(cur + 0x60, dx);
                safe_read(cur + 0x68, dy);
                e.x = static_cast<float>(dx);
                e.y = static_cast<float>(dy);
                uintptr_t st = 0;
                safe_read(cur + 0x10, st);
                e.angle = st ? static_cast<float>(read_gml_real(st, 0x28 + 13 * 16)) : 0.0f;
                enemies.push_back(e);
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    return enemies;
}

int apply_world_enemies(const std::vector<EnemyState>& remote_enemies) {
    if (!g_exe_base || remote_enemies.empty()) return 0;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return 0;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);

    struct LocalEnemy {
        uintptr_t node;
        uintptr_t st;
        int32_t id;
        int32_t obj;
        float x, y;
        bool matched;
    };
    std::vector<LocalEnemy> locals;
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            if (is_syncable_enemy(obj18, par1c)) {
                LocalEnemy le{};
                le.node = cur;
                safe_read(cur + 0x10, le.st);
                safe_read(cur + 0x14, le.id);
                le.obj = obj18;
                double dx = 0.0, dy = 0.0;
                safe_read(cur + 0x60, dx);
                safe_read(cur + 0x68, dy);
                le.x = static_cast<float>(dx);
                le.y = static_cast<float>(dy);
                locals.push_back(le);
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }

    int updated = 0;
    for (const auto& re : remote_enemies) {
        if (!std::isfinite(re.x) || !std::isfinite(re.y) || !std::isfinite(re.angle)) continue;
        LocalEnemy* target = nullptr;
        for (auto& le : locals) {
            if (!le.matched && le.id == re.instance_id) { target = &le; break; }
        }
        if (!target) {
            // Fallback when instance IDs differ: same object type and near the
            // last known position.
            for (auto& le : locals) {
                if (le.matched || le.obj != re.object_index) continue;
                const float ddx = le.x - re.x, ddy = le.y - re.y;
                if (ddx * ddx + ddy * ddy <= 48.0f * 48.0f) { target = &le; break; }
            }
        }
        if (!target) continue;
        target->matched = true;
        bool wrote = false;
        if (is_writable(reinterpret_cast<void*>(target->node + 0x60), sizeof(double))) {
            *reinterpret_cast<double*>(target->node + 0x60) = static_cast<double>(re.x);
            wrote = true;
        }
        if (is_writable(reinterpret_cast<void*>(target->node + 0x68), sizeof(double))) {
            *reinterpret_cast<double*>(target->node + 0x68) = static_cast<double>(re.y);
            wrote = true;
        }
        if (target->st) {
            write_gml_real(target->st, 0x28 + 41 * 16, static_cast<double>(re.x));
            write_gml_real(target->st, 0x28 + 44 * 16, static_cast<double>(re.y));
            write_gml_real(target->st, 0x28 + 13 * 16, static_cast<double>(re.angle));
        }
        if (wrote) ++updated;
    }
    return updated;
}

int set_world_enemy_flag(int32_t object_index, int slot, uint8_t value) {
    if (!g_exe_base) return 0;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return 0;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    const size_t flag_off = slot == 1 ? 0xD5 : 0xD4;
    int changed = 0;
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            const bool enemy = is_syncable_enemy(obj18, par1c);
            if (enemy && (object_index < 0 || obj18 == object_index)) {
                if (is_writable(reinterpret_cast<void*>(cur + flag_off), 1)) {
                    *reinterpret_cast<uint8_t*>(cur + flag_off) = value;
                    ++changed;
                }
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    return changed;
}

// Native destroy for a world node: 0x12AC480(ref,0), ref = node[+0x10].
// Verified read-only in s352 (rref: ref[+0xc]==node, ref[+0x10]!=0) and in
// s354/s355 (6/6 targets: node d4=1, leaves the active list in ~0.3 s, no
// crash, no extra instances; s355 the 11->12 exit opens on walk-through).
// The wrapper ref[+0x10] is shared per object (e.g. 0x1688BF10 for obj 170):
// 0x12EA720 unlinks the element whose pointer equals ref, while the anti-dup
// check keys on ref[+4] (GML instance id). Never call the destroy fn on an
// unverified ref - fall back to the old raw active-flag write instead.
static bool native_destroy_world_node(uintptr_t node) {
    if (!node || !g_exe_base) return false;
    uint32_t ref = 0, ref_node = 0, ref_wrap = 0;
    if (!read_abs_bytes(node + 0x10, &ref, 4) || !ref) return false;
    if (!is_readable(reinterpret_cast<const void*>(static_cast<uintptr_t>(ref)), 0x20)) return false;
    if (!read_abs_bytes(static_cast<uintptr_t>(ref) + 0xc, &ref_node, 4) ||
        ref_node != static_cast<uint32_t>(node))
        return false;
    if (!read_abs_bytes(static_cast<uintptr_t>(ref) + 0x10, &ref_wrap, 4) || !ref_wrap) return false;
    const uintptr_t fn_va = resolve_exe_va(0x12AC480);
    if (!fn_va || !is_readable(reinterpret_cast<const void*>(fn_va), 8)) return false;
    using DestroyFn = void(__cdecl*)(void*, uint32_t);
    reinterpret_cast<DestroyFn>(fn_va)(reinterpret_cast<void*>(static_cast<uintptr_t>(ref)), 0);
    return true;
}

int deactivate_world_enemy(int32_t instance_id, int32_t object_index, float x, float y) {
    if (!g_exe_base) return 0;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return 0;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    uintptr_t fallback = 0;
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100, id14 = 0;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            safe_read(cur + 0x14, id14);
            if (is_syncable_enemy(obj18, par1c)) {
                if (instance_id > 0 && id14 == instance_id) {
                    // Branch B: native destroy (same end state as an execution)
                    // when the ref verifies; raw flag write is the fallback.
                    if (native_destroy_world_node(cur)) return 1;
                    if (is_writable(reinterpret_cast<void*>(cur + 0xD4), 1)) {
                        *reinterpret_cast<uint8_t*>(cur + 0xD4) = 1;
                        return 1;
                    }
                    return 0;
                }
                if (!fallback && obj18 == object_index) {
                    double dx = 0.0, dy = 0.0;
                    safe_read(cur + 0x60, dx);
                    safe_read(cur + 0x68, dy);
                    const float ddx = static_cast<float>(dx) - x;
                    const float ddy = static_cast<float>(dy) - y;
                    if (ddx * ddx + ddy * ddy <= 48.0f * 48.0f) fallback = cur;
                }
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    if (fallback) {
        if (native_destroy_world_node(fallback)) return 1;
        if (is_writable(reinterpret_cast<void*>(fallback + 0xD4), 1)) {
            *reinterpret_cast<uint8_t*>(fallback + 0xD4) = 1;
            return 1;
        }
    }
    return 0;
}

std::vector<ActiveInstance> read_world_instances_by_object(int32_t object_index, int32_t parent_filter) {
    std::vector<ActiveInstance> out;
    if (!g_exe_base) return out;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return out;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            if (obj18 == object_index && (parent_filter < 0 || par1c == parent_filter)) {
                ActiveInstance inst{};
                safe_read(cur + 0x14, inst.instance_id);
                inst.object_index = obj18;
                inst.parent_index = par1c;
                double dx = 0.0, dy = 0.0;
                safe_read(cur + 0x60, dx);
                safe_read(cur + 0x68, dy);
                inst.x = static_cast<float>(dx);
                inst.y = static_cast<float>(dy);
                out.push_back(inst);
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    return out;
}

void dump_world_enemies() {
    const auto enemies = read_world_enemies();
    char hdr[96];
    std::snprintf(hdr, sizeof(hdr), "Enemies active=%zu", enemies.size());
    HM2_LOG_INFO("ENEMY", hdr);
    for (const auto& e : enemies) {
        char line[128];
        std::snprintf(line, sizeof(line), " id=%d obj=%d pos=(%.1f,%.1f) ang=%.1f",
                      e.instance_id, e.object_index, e.x, e.y, e.angle);
        HM2_LOG_INFO("ENEMY", line);
    }
}

namespace {

bool write_native_xy(uintptr_t node, float x, float y) {
    if (!is_writable(reinterpret_cast<void*>(node + 0x60), sizeof(double)) ||
        !is_writable(reinterpret_cast<void*>(node + 0x68), sizeof(double))) return false;
    *reinterpret_cast<double*>(node + 0x60) = static_cast<double>(x);
    *reinterpret_cast<double*>(node + 0x68) = static_cast<double>(y);
    return true;
}

bool write_instance_xy(uintptr_t node, float x, float y) {
    if (!is_writable(reinterpret_cast<void*>(node + 0x60), sizeof(double)) ||
        !is_writable(reinterpret_cast<void*>(node + 0x68), sizeof(double))) return false;
    *reinterpret_cast<double*>(node + 0x60) = static_cast<double>(x);
    *reinterpret_cast<double*>(node + 0x68) = static_cast<double>(y);
    uintptr_t st = 0;
    safe_read(node + 0x10, st);
    if (st) {
        // GML instance variables: x at slot 41 (copies 42, 63), y at slot 44 (copies 45, 64).
        const int x_slots[] = {41, 42, 63};
        const int y_slots[] = {44, 45, 64};
        for (int s : x_slots) write_gml_real(st, 0x28 + s * 16, static_cast<double>(x));
        for (int s : y_slots) write_gml_real(st, 0x28 + s * 16, static_cast<double>(y));
    }
    return true;
}

} // namespace

bool warp_local_player(float x, float y) {
    if (!g_exe_base) return false;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return false;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    uintptr_t inactive_player = 0;
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        const bool active = (d4 == 0 && d5 == 0);
        int32_t obj18 = -1, par1c = -100;
        safe_read(cur + 0x18, obj18);
        safe_read(cur + 0x1C, par1c);
        if (is_local_player_candidate(obj18, par1c)) {
            if (active) return write_instance_xy(cur, x, y);
            // During an execution finisher the player slot is deactivated
            // (status shows player_found=0, pobj=-1). Remember it so a warp
            // issued mid-finisher still moves the character when it returns.
            if (!inactive_player) inactive_player = cur;
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    if (inactive_player) return write_instance_xy(inactive_player, x, y);
    return false;
}

bool warp_cursor(float x, float y) {
    if (!g_exe_base) return false;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return false;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1;
            safe_read(cur + 0x18, obj18);
            if (obj18 == 38) {
                if (!is_writable(reinterpret_cast<void*>(cur + 0x60), sizeof(double)) ||
                    !is_writable(reinterpret_cast<void*>(cur + 0x68), sizeof(double))) return false;
                *reinterpret_cast<double*>(cur + 0x60) = static_cast<double>(x);
                *reinterpret_cast<double*>(cur + 0x68) = static_cast<double>(y);
                return true;
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    return false;
}

bool move_active_instance(int32_t obj_filter, int32_t par_filter, int32_t id_filter, float x, float y) {
    if (!g_exe_base) return false;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return false;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100, id14 = 0;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            safe_read(cur + 0x14, id14);
            if ((obj_filter < 0 || obj18 == obj_filter) &&
                (par_filter < 0 || par1c == par_filter) &&
                (id_filter == 0 || id14 == id_filter)) {
                // Only the native position: GML slot 42/63/45/64 semantics for
                // arbitrary objects are unverified, and writing them on an enemy
                // stopped the game from registering hits in s253.
                return write_native_xy(cur, x, y);
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    return false;
}

bool find_nearest_active(int32_t obj_filter, int32_t par_filter, float from_x, float from_y,
                         ActiveInstance& out, float max_dist, int32_t id_filter) {
    if (!g_exe_base) return false;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return false;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    bool found = false;
    float best_sq = max_dist * max_dist;
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        if (d4 == 0 && d5 == 0) {
            int32_t obj18 = -1, par1c = -100, id14 = 0;
            safe_read(cur + 0x18, obj18);
            safe_read(cur + 0x1C, par1c);
            safe_read(cur + 0x14, id14);
            if ((obj_filter < 0 || obj18 == obj_filter) &&
                (par_filter < 0 || par1c == par_filter) &&
                (id_filter == 0 || id14 == id_filter)) {
                double dx = 0.0, dy = 0.0;
                safe_read(cur + 0x60, dx);
                safe_read(cur + 0x68, dy);
                const float fx = static_cast<float>(dx);
                const float fy = static_cast<float>(dy);
                const float ddx = fx - from_x, ddy = fy - from_y;
                const float dsq = ddx * ddx + ddy * ddy;
                if (dsq <= best_sq) {
                    best_sq = dsq;
                    found = true;
                    safe_read(cur + 0x14, out.instance_id);
                    out.object_index = obj18;
                    out.parent_index = par1c;
                    out.x = fx;
                    out.y = fy;
                }
            }
        }
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    return found;
}

// QA read-only memory inspection (rmem ops). Static RE addresses are given as
// VAs with the preferred ImageBase 0x400000; map them into the live module
// window only (exe ~26 MB, globals live around +0x15B...); anything else is
// treated as a raw absolute address (heap pointers).
uintptr_t resolve_exe_va(uintptr_t va) {
    if (!g_exe_base) return 0;
    if (va >= 0x400000u && va < 0x400000u + 0x1C00000u) {
        return g_exe_base + (va - 0x400000u);
    }
    return va;
}

bool read_abs_bytes(uintptr_t addr, void* out, size_t n) {
    if (!addr || !out || n == 0) return false;
    if (!is_readable(reinterpret_cast<const void*>(addr), n)) return false;
    std::memcpy(out, reinterpret_cast<const void*>(addr), n);
    return true;
}

// ---- QA read-only / ndestroy probes (@7 0x12D7FE0 / 0x12AC480) ----
// Locate the first active world node with node+0x14 == id (dummy obj=7 head is
// skipped: only d4==0 && d5==0 nodes are live instances).
static uintptr_t find_active_node_by_id(int32_t instance_id) {
    if (!g_exe_base || instance_id <= 0) return 0;
    uintptr_t world = 0;
    if (!safe_read(g_exe_base + RVA_WORLD_PTR, world) || !world) return 0;
    uintptr_t end_node = 0, cur = 0;
    safe_read(world + 0xFA8, end_node);
    safe_read(world + 0xFAC, cur);
    uint32_t count = 0;
    while (cur && cur != end_node && count < 4096) {
        ++count;
        uint8_t d4 = 1, d5 = 1;
        safe_read(cur + 0xD4, d4);
        safe_read(cur + 0xD5, d5);
        int32_t id14 = 0;
        safe_read(cur + 0x14, id14);
        if (d4 == 0 && d5 == 0 && id14 == instance_id) return cur;
        uintptr_t nxt = 0;
        if (!safe_read(cur + 0xD8, nxt)) break;
        cur = nxt;
    }
    return 0;
}

void qa_rresolve_instance(int32_t instance_id) {
    char b[384];
    if (!g_exe_base) { HM2_LOG_WARN("QA", "rresolve: no exe base"); return; }
    const uintptr_t node = find_active_node_by_id(instance_id);
    if (!node) {
        std::snprintf(b, sizeof(b), "rresolve id=%d: no active world node (resolver NOT called)", instance_id);
        HM2_LOG_INFO("QA", b);
        return;
    }
    uint32_t node10 = 0, node4c = 0, node18 = 0;
    uint8_t d4 = 0, d5 = 0;
    read_abs_bytes(node + 0x10, &node10, 4);
    read_abs_bytes(node + 0x4c, &node4c, 4);
    read_abs_bytes(node + 0x18, &node18, 4);
    read_abs_bytes(node + 0xD4, &d4, 1);
    read_abs_bytes(node + 0xD5, &d5, 1);
    uint32_t table = 0;
    if (!read_abs_bytes(resolve_exe_va(0x19BA408), &table, 4)) table = 0;
    const uintptr_t fn_va = resolve_exe_va(0x12D7FE0);
    uintptr_t r = 0;
    bool called = false;
    if (fn_va && is_readable(reinterpret_cast<const void*>(fn_va), 8)) {
        using ResolveFn = uintptr_t(__thiscall*)(void*, int32_t);
        ResolveFn fn = reinterpret_cast<ResolveFn>(fn_va);
        r = fn(reinterpret_cast<void*>(static_cast<uintptr_t>(table)), instance_id);
        called = true;
    }
    uint32_t r4 = 0, rc = 0, r10 = 0, r4c = 0;
    if (r && is_readable(reinterpret_cast<const void*>(r), 0x50)) {
        read_abs_bytes(r + 0x4, &r4, 4);
        read_abs_bytes(r + 0xc, &rc, 4);
        read_abs_bytes(r + 0x10, &r10, 4);
        read_abs_bytes(r + 0x4c, &r4c, 4);
    }
    std::snprintf(b, sizeof(b),
        "rresolve id=%d table=0x%08X called=%d node=0x%08X node[+4c]=0x%X node[+18]=%u d4=%u d5=%u node[+10]=0x%08X | r=0x%08X r[+4]=0x%X r[+c]=0x%08X r[+10]=0x%08X r[+4c]=0x%X | eq: r==node:%d r==node[+10]:%d r[+c]==node:%d r[+4c]==id:%d r[+4]==id:%d",
        instance_id, table, called ? 1 : 0, static_cast<unsigned int>(node), node4c, node18,
        static_cast<unsigned>(d4), static_cast<unsigned>(d5), node10,
        static_cast<unsigned int>(r), r4, rc, r10, r4c,
        (r == node) ? 1 : 0, (r == static_cast<uintptr_t>(node10)) ? 1 : 0,
        (rc == static_cast<uint32_t>(node)) ? 1 : 0, (r4c == static_cast<uint32_t>(instance_id)) ? 1 : 0,
        (r4 == static_cast<uint32_t>(instance_id)) ? 1 : 0);
    HM2_LOG_INFO("QA", b);
}

void qa_rref_instance(int32_t instance_id) {
    char b[512];
    if (!g_exe_base) { HM2_LOG_WARN("QA", "rref: no exe base"); return; }
    const uintptr_t node = find_active_node_by_id(instance_id);
    if (!node) {
        std::snprintf(b, sizeof(b), "rref id=%d: no active world node", instance_id);
        HM2_LOG_INFO("QA", b);
        return;
    }
    uint32_t ref = 0;
    read_abs_bytes(node + 0x10, &ref, 4);
    uint32_t d[8] = {0};
    const bool readable = ref && is_readable(reinterpret_cast<const void*>(static_cast<uintptr_t>(ref)), 0x20);
    if (readable) read_abs_bytes(static_cast<uintptr_t>(ref), d, sizeof(d));
    uint32_t node0 = 0, node4 = 0, node8 = 0, nodec = 0, node14 = 0, node18 = 0;
    read_abs_bytes(node + 0x0, &node0, 4);
    read_abs_bytes(node + 0x4, &node4, 4);
    read_abs_bytes(node + 0x8, &node8, 4);
    read_abs_bytes(node + 0xc, &nodec, 4);
    read_abs_bytes(node + 0x14, &node14, 4);
    read_abs_bytes(node + 0x18, &node18, 4);
    // d[k] = ref[+4*k]: d[0]=+0, d[1]=+4, d[2]=+8, d[3]=+c, d[4]=+10, d[5]=+14, d[6]=+18, d[7]=+1c.
    const int eq_c = (d[3] == static_cast<uint32_t>(node)) ? 1 : 0;
    const int eq_10 = (d[4] == static_cast<uint32_t>(node)) ? 1 : 0;
    const int eq_14 = (d[5] == static_cast<uint32_t>(node)) ? 1 : 0;
    const int eq_4 = (d[1] == static_cast<uint32_t>(node)) ? 1 : 0;
    std::snprintf(b, sizeof(b),
        "rref id=%d node=0x%08X node[+0..+18]=%08X,%08X,%08X,%08X,%08X,%08X | ref=node[+10]=0x%08X readable=%d ref[+0]=0x%08X [+4]=0x%08X [+8]=0x%08X [+c]=0x%08X [+10]=0x%08X [+14]=0x%08X [+18]=0x%08X [+1c]=0x%08X | eq ref[+c]==node:%d ref[+10]==node:%d ref[+14]==node:%d ref[+4]==node:%d ref[+10]!=0:%d",
        instance_id, static_cast<unsigned int>(node), node0, node4, node8, nodec, node14, node18,
        ref, readable ? 1 : 0, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7],
        eq_c, eq_10, eq_14, eq_4, (d[4] != 0) ? 1 : 0);
    HM2_LOG_INFO("QA", b);
}

int qa_ndestroy_instance(int32_t instance_id) {
    char b[320];
    if (!g_exe_base) return 0;
    const uintptr_t node = find_active_node_by_id(instance_id);
    if (!node) {
        std::snprintf(b, sizeof(b), "ndestroy id=%d: no active world node (not called)", instance_id);
        HM2_LOG_INFO("QA", b);
        return 0;
    }
    uint32_t ref = 0, ref_node = 0;
    if (!read_abs_bytes(node + 0x10, &ref, 4) || !ref ||
        !read_abs_bytes(static_cast<uintptr_t>(ref) + 0xc, &ref_node, 4) ||
        ref_node != static_cast<uint32_t>(node)) {
        std::snprintf(b, sizeof(b), "ndestroy id=%d: ref check failed node=0x%08X ref=0x%08X ref[+c]=0x%08X (not called)",
                      instance_id, static_cast<unsigned int>(node), ref, ref_node);
        HM2_LOG_INFO("QA", b);
        return 0;
    }
    const uintptr_t fn_va = resolve_exe_va(0x12AC480);
    if (!fn_va || !is_readable(reinterpret_cast<const void*>(fn_va), 8)) {
        std::snprintf(b, sizeof(b), "ndestroy id=%d: destroy fn unreadable", instance_id);
        HM2_LOG_INFO("QA", b);
        return 0;
    }
    using DestroyFn = void(__cdecl*)(void*, uint32_t);
    DestroyFn fn = reinterpret_cast<DestroyFn>(fn_va);
    fn(reinterpret_cast<void*>(static_cast<uintptr_t>(ref)), 0);
    uint8_t d4 = 0, d5 = 0;
    const bool alive = is_readable(reinterpret_cast<const void*>(node), 0xE0);
    if (alive) {
        read_abs_bytes(node + 0xD4, &d4, 1);
        read_abs_bytes(node + 0xD5, &d5, 1);
    }
    std::snprintf(b, sizeof(b), "ndestroy id=%d node=0x%08X ref=0x%08X -> called 0x12AC480(ref,0); node readable=%d d4=%u d5=%u after",
                  instance_id, static_cast<unsigned int>(node), ref, alive ? 1 : 0,
                  static_cast<unsigned>(d4), static_cast<unsigned>(d5));
    HM2_LOG_INFO("QA", b);
    return 1;
}

} // namespace hm2coop::game
