#pragma once
#include <string>

namespace hm2coop::diag {

void install_crash_handler(const std::string& crash_log_path);
void uninstall_crash_handler();

} // namespace hm2coop::diag
