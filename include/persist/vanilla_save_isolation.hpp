#pragma once
#include <string>

namespace hm2coop::persist {

// Installs Win32 file-API hooks (kernel32) that transparently map every path
// inside vanilla_root (the Documents HM2 save folder) into redirect_root.
// MinHook must already be initialized (install_dx9_hooks runs first in
// initialize_mod). Idempotent: a second call keeps the first mapping.
bool install_vanilla_save_isolation(const std::wstring& vanilla_root, const std::wstring& redirect_root);

// Production entry: active only when -coop_instance_saves selected a valid
// staged role-local ModSaves root. Outside staged runs it does nothing and
// leaves legacy Documents behavior untouched.
bool install_vanilla_save_isolation_from_config();

bool vanilla_save_isolation_active();

} // namespace hm2coop::persist
