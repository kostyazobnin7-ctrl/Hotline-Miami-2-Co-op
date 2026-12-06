#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace hm2coop::persist {

// Returns path to HM2 save directory (Documents\My Games\HotlineMiami2) or empty if unavailable.
std::string get_save_directory();

// Creates a backup copy of local save files under <save_dir>/coop_backups/
// without modifying or deleting any original save files.
bool backup_local_saves();

// Isolated cooperative save profile (<save_dir>/coop_profile/coop_progress.dat).
// Never touches or overwrites original game saves.
std::string get_coop_save_path();
bool load_coop_save(std::vector<uint8_t>& out_data);
bool write_coop_save(const std::vector<uint8_t>& data);
uint32_t compute_crc32(const uint8_t* data, size_t len);

} // namespace hm2coop::persist
