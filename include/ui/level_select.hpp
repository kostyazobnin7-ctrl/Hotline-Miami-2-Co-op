#pragma once
#include "net/protocol.hpp"

namespace hm2coop::ui {

struct LevelOption {
    net::LevelPlan plan;
    const char* label;
};

inline constexpr LevelOption level_options[] = {
    {net::LevelPlan::Continue, "Continue / current room"},
    {net::LevelPlan::NativeMenu, "Pick in HM2 menu (manual)"}
};

inline const char* level_plan_label(net::LevelPlan plan) {
    for (const auto& option : level_options)
        if (option.plan == plan) return option.label;
    return "Unavailable";
}

enum class LevelAction { ContinueCampaign, CurrentRoom, ManualMenu, Unavailable };

constexpr LevelAction level_action(net::LevelPlan plan, bool in_main_menu) {
    if (plan == net::LevelPlan::Continue)
        return in_main_menu ? LevelAction::ContinueCampaign : LevelAction::CurrentRoom;
    if (plan == net::LevelPlan::NativeMenu && in_main_menu)
        return LevelAction::ManualMenu;
    return LevelAction::Unavailable;
}

} // namespace hm2coop::ui
