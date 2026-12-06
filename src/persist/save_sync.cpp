#include "persist/save_sync.hpp"
#include "diag/logger.hpp"

#include <windows.h>
#include <shlobj.h>
#include <filesystem>

namespace fs = std::filesystem;

namespace hm2coop::persist {

std::string get_save_directory() {
    wchar_t doc_path[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, doc_path))) {
        return {};
    }
    fs::path p = fs::path(doc_path) / L"My Games" / L"HotlineMiami2";
    return p.string();
}

bool backup_local_saves() {
    std::string dir_str = get_save_directory();
    if (dir_str.empty()) return false;

    std::error_code ec;
    fs::path save_dir(dir_str);
    if (!fs::exists(save_dir, ec) || !fs::is_directory(save_dir, ec)) {
        HM2_LOG_INFO("PERSIST", "No existing save directory to backup at: " + dir_str);
        return false;
    }

    fs::path backup_root = save_dir / "coop_backups";
    if (fs::exists(backup_root, ec)) {
        // Backup already created in a prior session or exists; keep original safe
        return true;
    }

    fs::create_directories(backup_root, ec);
    if (ec) {
        HM2_LOG_WARN("PERSIST", "Failed to create coop_backups directory");
        return false;
    }

    int copied = 0;
    for (const auto& entry : fs::directory_iterator(save_dir, ec)) {
        if (entry.is_regular_file(ec)) {
            fs::copy_file(entry.path(), backup_root / entry.path().filename(),
                          fs::copy_options::overwrite_existing, ec);
            if (!ec) ++copied;
        }
    }
    HM2_LOG_INFO("PERSIST", "Backed up " + std::to_string(copied) + " save file(s) to " + backup_root.string());
    return copied > 0;
}

std::string get_coop_save_path() {
    std::string dir_str = get_save_directory();
    if (dir_str.empty()) return {};
    fs::path p = fs::path(dir_str) / "coop_profile" / "coop_progress.dat";
    return p.string();
}

bool load_coop_save(std::vector<uint8_t>& out_data) {
    out_data.clear();
    std::string path = get_coop_save_path();
    if (path.empty()) return false;
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    std::fseek(fp, 0, SEEK_END);
    long sz = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    if (sz > 0 && sz < 1024 * 1024) {
        out_data.resize(static_cast<size_t>(sz));
        std::fread(out_data.data(), 1, out_data.size(), fp);
    }
    std::fclose(fp);
    return !out_data.empty();
}

bool write_coop_save(const std::vector<uint8_t>& data) {
    std::string path = get_coop_save_path();
    if (path.empty() || data.empty()) return false;
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    size_t written = std::fwrite(data.data(), 1, data.size(), fp);
    std::fclose(fp);
    return written == data.size();
}

uint32_t compute_crc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (~(crc & 1u) + 1u));
        }
    }
    return ~crc;
}

} // namespace hm2coop::persist
