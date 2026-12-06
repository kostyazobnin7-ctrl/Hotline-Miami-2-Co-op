#pragma once
#include <cstdint>
#include <string>

namespace hm2coop::loader {

struct ExeInfo {
    bool     valid = false;
    std::string exe_path;
    uint32_t crc32 = 0;
    uint32_t pe_timestamp = 0;
    uint32_t text_vsize = 0;
    uintptr_t image_base = 0;
};

ExeInfo inspect_current_exe();

} // namespace hm2coop::loader
