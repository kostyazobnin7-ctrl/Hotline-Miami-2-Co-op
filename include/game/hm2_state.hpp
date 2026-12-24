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

struct GameSnapshot {
    bool        valid = false;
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

// QA: nearest active world instance matching optional object/parent filters
// (negative filter = wildcard). Returns false when nothing matches.
bool find_nearest_active(int32_t obj_filter, int32_t par_filter, float from_x, float from_y,
                         ActiveInstance& out, float max_dist = 1.0e9f);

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
void dump_world_enemies();
// QA: teleport the local player instance by writing its world position.
bool warp_local_player(float x, float y);
// QA: place the in-game aim cursor object (obj=38) at a world position.
bool warp_cursor(float x, float y);

using RoomPreStepCb = void(*)(int32_t cur_room, int32_t& out_override_room, bool& out_force_restart);
using RoomPostStepCb = void(*)(int32_t new_room, bool transitioned);
bool install_room_step_hook(RoomPreStepCb pre_cb, RoomPostStepCb post_cb);

} // namespace hm2coop::game
