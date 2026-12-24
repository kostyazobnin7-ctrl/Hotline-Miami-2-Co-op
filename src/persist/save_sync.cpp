#include "persist/save_sync.hpp"
#include "diag/logger.hpp"

#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <cwchar>
#include <filesystem>

namespace fs = std::filesystem;

namespace hm2coop::persist {
namespace {
bool instance_requested = false;
fs::path instance_root;

// Reject redirected ancestors and files. Optional absent components are checked again after mkdir.
bool plain_path(const fs::path& path, bool optional, bool leaf_is_directory) {
    if (!path.is_absolute() || path != path.lexically_normal() || path.root_name().native().size() != 2) return false;
    bool directory = leaf_is_directory;
    for (auto part = path; !part.empty();) {
        const auto attr = GetFileAttributesW(part.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) {
            const auto code = GetLastError();
            if (!optional || (code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND)) return false;
        } else {
            if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) ||
                ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0) != directory) return false;
            if (!directory) {
                HANDLE f = CreateFileW(part.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
                if (f == INVALID_HANDLE_VALUE) return false;
                BY_HANDLE_FILE_INFORMATION info{};
                const bool ok = GetFileInformationByHandle(f, &info) && info.nNumberOfLinks == 1 &&
                                !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
                CloseHandle(f);
                if (!ok) return false;
            }
        }
        directory = true;
        const auto parent = part.parent_path();
        if (parent == part) break;
        part = parent;
    }
    return true;
}

fs::path save_root() {
    if (instance_requested) return instance_root;
    wchar_t doc[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, doc))) return {};
    return fs::path(doc) / L"My Games" / L"HotlineMiami2";
}

fs::path profile_path() {
    const auto root = save_root();
    if (root.empty()) return {};
    const auto path = root / L"coop_profile" / L"coop_progress.dat";
    if (instance_requested && !plain_path(path, true, false)) return {};
    return path;
}
}

bool configure_instance_saves(const wchar_t* exe_path) {
    // A requested but invalid route is sticky until reconfiguration, not legacy Documents.
    instance_requested = true;
    instance_root.clear();
    if (!exe_path || !*exe_path) return false;
    const fs::path exe(exe_path);
    const auto game = exe.parent_path();
    const auto role = game.parent_path();
    const auto run = role.parent_path();
    if (exe.filename() != L"HotlineMiami2.exe" || game.filename() != L"Game" ||
        (role.filename() != L"Host" && role.filename() != L"Client") ||
        run.filename().native().rfind(L"dual-", 0) != 0 ||
        run.parent_path().filename() != L"HM2-Coop-Diagnostics" ||
        !plain_path(exe, false, false) || !plain_path(run / L"receipt.json", false, false)) return false;
    auto root = role / L"ModSaves";
    if (!plain_path(root, true, true)) return false;
    instance_root = std::move(root);
    return true;
}

void configure_instance_saves_from_command_line() {
    int argc = 0;
    auto** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        configure_instance_saves(nullptr);
        HM2_LOG_WARN("PERSIST", "Cannot read arguments; cooperative persistence disabled");
        return;
    }
    bool requested = false;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-coop_instance_saves") == 0) requested = true;
    }
    LocalFree(argv);
    if (!requested) return;

    wchar_t exe[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (!configure_instance_saves(len && len < MAX_PATH ? exe : nullptr)) {
        HM2_LOG_WARN("PERSIST", "Instance save route rejected; cooperative persistence disabled");
    } else {
        HM2_LOG_INFO("PERSIST", "Mod saves use staged role-local ModSaves; vanilla saves are redirected after hook install");
    }
}

std::string get_save_directory() {
    return save_root().u8string();
}

bool vanilla_save_redirect_roots(std::wstring& out_vanilla_root, std::wstring& out_redirect_root) {
    out_vanilla_root.clear();
    out_redirect_root.clear();
    if (!instance_requested || instance_root.empty()) return false;
    wchar_t doc[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, doc))) return false;
    // Same Documents folder the game resolves through SHGetFolderPathW
    // (including OneDrive-redirected profiles).
    out_vanilla_root = (fs::path(doc) / L"My Games" / L"HotlineMiami2").native();
    out_redirect_root = (instance_root / L"vanilla").native();
    return !out_vanilla_root.empty() && !out_redirect_root.empty();
}

bool backup_local_saves() {
    const auto save_dir = save_root();
    if (save_dir.empty()) return false;
    std::error_code ec;
    if (instance_requested) {
        const auto source = profile_path();
        const auto dest = save_dir / L"coop_backups" / L"coop_progress.dat";
        if (source.empty() || !plain_path(source, false, false) || !plain_path(dest, true, false)) return false;
        if (fs::exists(dest, ec)) return !ec; // retain the first mod-only backup
        fs::create_directories(dest.parent_path(), ec);
        if (ec || !plain_path(dest, true, false)) return false;
        return fs::copy_file(source, dest, fs::copy_options::none, ec);
    }
    if (!fs::exists(save_dir, ec) || !fs::is_directory(save_dir, ec)) {
        HM2_LOG_INFO("PERSIST", "No existing save directory to backup at: " + save_dir.u8string());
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
    return profile_path().u8string();
}

bool load_coop_save(std::vector<uint8_t>& out_data) {
    out_data.clear();
    const auto path = profile_path();
    if (path.empty()) return false;
    FILE* fp = _wfopen(path.c_str(), L"rb");
    if (!fp) return false;
    std::fseek(fp, 0, SEEK_END);
    long sz = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    if (sz > 0 && sz < 1024 * 1024) {
        out_data.resize(static_cast<size_t>(sz));
        if (std::fread(out_data.data(), 1, out_data.size(), fp) != out_data.size()) out_data.clear();
    }
    std::fclose(fp);
    return !out_data.empty();
}

bool write_coop_save(const std::vector<uint8_t>& data) {
    const auto path = profile_path();
    if (path.empty() || data.empty()) return false;
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    if (ec || (instance_requested && !plain_path(path, true, false))) return false;
    FILE* fp = _wfopen(path.c_str(), L"wb");
    if (!fp) return false;
    size_t written = std::fwrite(data.data(), 1, data.size(), fp);
    const bool closed = std::fclose(fp) == 0;
    return written == data.size() && closed;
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
