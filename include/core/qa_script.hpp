#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace hm2coop::core {

// QA-only scripted input/diagnostic runner, enabled with -coop_script <path>.
// It is never active in normal play (no flag, no file reads).
void qa_set_script_path(const std::string& path);
bool qa_script_enabled();
void qa_set_shot_callback(std::function<void(const std::string&)> cb);
void qa_tick(int frame_counter);

} // namespace hm2coop::core
