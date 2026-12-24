#pragma once
#include "game/hm2_state.hpp"
#include "loader/compat.hpp"
#include "net/net_session.hpp"
#include "synchronization/interpolator.hpp"

#include <cstdint>

namespace hm2coop::core {

void initialize_mod();
void shutdown_mod();
void on_frame_render();

bool localhost_only();
const loader::ExeInfo& get_exe_info();
net::NetSession& get_net_session();
const game::GameSnapshot& get_latest_game_snapshot();
const sync::RemoteInterpolator& get_interpolator();
uint32_t get_current_time_ms();
bool local_autotest();
bool is_in_main_menu();
void trigger_campaign_continue();
void set_client_sync_mask(uint32_t mask);

} // namespace hm2coop::core
