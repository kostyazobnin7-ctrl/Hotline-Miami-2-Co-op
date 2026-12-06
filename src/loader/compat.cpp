#include "loader/compat.hpp"
#include "diag/logger.hpp"

#include <windows.h>
#include <fstream>
#include <vector>

namespace hm2coop::loader {

namespace {
uint32_t calc_crc32(const uint8_t* data, size_t len, uint32_t crc = 0xFFFFFFFFu) {
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (~(crc & 1u) + 1u));
        }
    }
    return crc ^ 0xFFFFFFFFu;
}
} // namespace

ExeInfo inspect_current_exe() {
    ExeInfo info{};
    char path_buf[MAX_PATH]{};
    DWORD len = GetModuleFileNameA(nullptr, path_buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return info;
    }
    info.exe_path = path_buf;

    HMODULE base_mod = GetModuleHandleA(nullptr);
    info.image_base = reinterpret_cast<uintptr_t>(base_mod);

    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base_mod);
    if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return info;
    }
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(
        reinterpret_cast<const uint8_t*>(base_mod) + dos->e_lfanew);
    if (!nt || nt->Signature != IMAGE_NT_SIGNATURE) {
        return info;
    }
    info.pe_timestamp = nt->FileHeader.TimeDateStamp;

    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (std::strncmp(reinterpret_cast<const char*>(sec[i].Name), ".text", 5) == 0) {
            info.text_vsize = sec[i].Misc.VirtualSize;
            break;
        }
    }

    std::ifstream f(info.exe_path, std::ios::binary);
    if (f) {
        std::vector<uint8_t> buf(1 << 16);
        uint32_t crc = 0xFFFFFFFFu;
        while (f.read(reinterpret_cast<char*>(buf.data()), buf.size()) || f.gcount() > 0) {
            auto got = static_cast<size_t>(f.gcount());
            for (size_t i = 0; i < got; ++i) {
                crc ^= buf[i];
                for (int b = 0; b < 8; ++b) {
                    crc = (crc >> 1) ^ (0xEDB88320u & (~(crc & 1u) + 1u));
                }
            }
        }
        info.crc32 = crc ^ 0xFFFFFFFFu;
    }

    info.valid = (info.crc32 != 0);
    return info;
}

} // namespace hm2coop::loader
