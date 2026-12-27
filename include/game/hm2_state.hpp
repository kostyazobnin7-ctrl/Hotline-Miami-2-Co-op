#pragma once
#include <cstdint>
#include "game/tutorial.hpp"
#include <string>
#include <vector>

namespace hm2coop::game {

struct ViewInfo {
    bool  visible = false;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

struct PlayerState {
    bool     found = false;
    int32_t  instance_id = 0;
    int32_t  object_index = -1;
    int32_t  parent_index = -1;
    float    x = 0.0f;
    float    y = 0.0f;
    float    angle = 0.0f;
    int32_t  sprite_index = -1;
    float    image_index = 0.0f;
};

struct DoorState {
    int32_t object_index = -1;
    float   x = 0.0f;
    float   y = 0.0f;
    float   angle = 0.0f;
};

struct EnemyState {
    int32_t instance_id  = 0;
    int32_t object_index = -1;
    float   x = 0.0f;
    float   y = 0.0f;
    float   angle = 0.0f;
};

// The local player's family root is obj=36. The character object differs per
// scene/mask (obj=35 in tutorial room 2, obj=266 in room 15, obj=185 in room
// 11); after death the same par=36 slot switches to obj=85 (live room 11,
// s199-s209: pobj=85 with "PRESS R TO RESTART", while alive reads pobj=185).
inline constexpr int32_t OBJ_PLAYER_FAMILY = 36;
inline constexpr int32_t OBJ_PLAYER_PARENT = 36;
inline constexpr int32_t OBJ_PLAYER_DEFAULT = 35;
inline constexpr int32_t OBJ_PLAYER_DEAD = 85;
inline constexpr bool is_dead_player_state(int32_t object_index, int32_t parent_index) {
    return parent_index == OBJ_PLAYER_FAMILY && object_index == OBJ_PLAYER_DEAD;
}

// The local player is located by its family root (par=36) rather than by the
// live character object: after death the same slot switches to obj=85, and
// local_player.found must stay true so Host EnemySync snapshots and client
// kill reports keep flowing while the host lies dead (s307: player_found=1,
// pobj=85, enemies still broadcast). OBJ_PLAYER_DEFAULT (35) is the room 2 /
// menu slot before the family root appears.
inline constexpr bool is_local_player_candidate(int32_t object_index, int32_t parent_index) noexcept {
    return parent_index == OBJ_PLAYER_PARENT || object_index == OBJ_PLAYER_DEFAULT;
}

struct GameSnapshot {
    bool        valid = false;
    // QA instrumentation: monotonically increasing capture counter (hunt cur
    // probes: "fresh snapshot" after warp_cursor = seq differs from warp frame).
    uint32_t    seq = 0;
    int32_t     room_id = -1;
    int32_t     pending_room_id = -1;
    uint32_t    world_instance_count = 0;
    ViewInfo    view0{};
    PlayerState local_player{};
    TutorialEncounter tutorial{};
    bool        cursor_found = false;
    float       cursor_x = 0.0f;
    float       cursor_y = 0.0f;
    // obj=2300 objPlayerGhost: ghost/follow object anchored at the camera center
    // (view0.x + 240, view0.y + 135 in every live sample; not the SDL mouse).
    bool        player_ghost_found = false;
    float       player_ghost_x = 0.0f;
    float       player_ghost_y = 0.0f;
};

struct ActiveInstance {
    int32_t instance_id = 0;
    int32_t object_index = -1;
    int32_t parent_index = -100;
    float   x = 0.0f;
    float   y = 0.0f;
};

// QA: nearest active world instance matching optional object/parent/id filters
// (negative obj/par = wildcard; id_filter == 0 = any instance id). Returns false
// when nothing matches.
bool find_nearest_active(int32_t obj_filter, int32_t par_filter, float from_x, float from_y,
                         ActiveInstance& out, float max_dist = 1.0e9f, int32_t id_filter = 0);

// QA: move the active instance with instance_id == id_filter (or the first
// matching active instance when id_filter == 0) to (x, y). Writes the native
// position copy only; GML slot writes on enemies are not used (s253/s254).
bool move_active_instance(int32_t obj_filter, int32_t par_filter, int32_t id_filter, float x, float y);

void init_game_offsets(uintptr_t exe_base);
GameSnapshot read_game_snapshot();
bool request_room_change(int32_t target_room_id);
void dump_world_objects(int32_t room_id);
// QA: list every active world instance with raw fields (not grouped).
void dump_world_instances();
// QA: dump raw GML instance variable slots for active instances matching obj/par
// (par == INT32_MIN matches any parent; slots = number of 16-byte GMLValue entries).
void dump_instance_states(int32_t obj_filter, int32_t par_filter, int max_slots);
void dump_instance_states_all(int max_slots);
std::string describe_campaign_state();
std::vector<DoorState> read_world_doors();
int apply_world_doors(const std::vector<DoorState>& remote_doors);
// Combat enemies: active instances matching is_syncable_enemy() (objEnemy 50,
// objVictim 1337, tutorial hostiles 2308/2309 and other enemy family roots).
std::vector<EnemyState> read_world_enemies();
int apply_world_enemies(const std::vector<EnemyState>& remote_enemies);
// 1 = matched active enemy instance and wrote flag slot (0: +0xD4, 1: +0xD5).
int set_world_enemy_flag(int32_t object_index, int slot, uint8_t value);
// Deactivates one active combat enemy matched by instance id (fallback: same
// object type within 48 px). Returns 1 when a flag was written.
int deactivate_world_enemy(int32_t instance_id, int32_t object_index, float x, float y);
// Reads active world instances with the given object index and parent filter
// (-1 = any parent). Used by the host knockdown tracker to locate obj=80
// (objKnockedOut) markers near vanished enemies.
std::vector<ActiveInstance> read_world_instances_by_object(int32_t object_index, int32_t parent_filter);
void dump_world_enemies();
// QA read-only memory inspection (rmem ops): map an exe ImageBase-0x400000 VA
// to the live address, and read raw bytes at an absolute address.
uintptr_t resolve_exe_va(uintptr_t va);
bool read_abs_bytes(uintptr_t addr, void* out, size_t n);
// QA read-only instance resolver probe (@7 ndestroy): find active world node by
// instance id, call the engine id resolver 0x12D7FE0(table, id) and log the
// node/ref fields. Never calls the destroy routine.
void qa_rresolve_instance(int32_t instance_id);
// QA rref: read-only check of the destroy-ref candidate at node[+0x10]
// (dwords +0..+0x18, eq ref[+0xc]==node, ref[+0x10]!=0). No calls, no writes.
void qa_rref_instance(int32_t instance_id);
// QA ndestroy: same lookup, verify ref=[node+0x10] and [ref+0xc]==node, then
// call the engine destroy 0x12AC480(ref, 0); returns 1 on called+verified.
int qa_ndestroy_instance(int32_t instance_id);
// QA: teleport the local player instance by writing its world position.
bool warp_local_player(float x, float y);
// QA: place the in-game aim cursor object (obj=38) at a world position.
bool warp_cursor(float x, float y);

using RoomPreStepCb = void(*)(int32_t cur_room, int32_t& out_override_room, bool& out_force_restart);
using RoomPostStepCb = void(*)(int32_t new_room, bool transitioned);
bool install_room_step_hook(RoomPreStepCb pre_cb, RoomPostStepCb post_cb);

} // namespace hm2coop::game
