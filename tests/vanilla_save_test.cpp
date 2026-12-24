// C++17, vanilla_save_test.cpp, hm2_vanilla_save_test, Windows x86 host test.
// Verifies the pure vanilla save path policy and, in a child probe process,
// that the installed kernel32 file hooks really redirect reads/writes/lists
// from the fake "Documents" folder into the role-local redirect folder.
#include "persist/vanilla_save_policy.hpp"
#include "persist/vanilla_save_isolation.hpp"
#include "persist/save_sync.hpp"
#include "diag/logger.hpp"

#include "MinHook.h"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using namespace hm2coop::persist;

namespace {

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

bool write_via_createfile(const fs::path& path, const std::string& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size();
    CloseHandle(h);
    return ok != FALSE;
}

bool read_via_createfile(const fs::path& path, std::string& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char buf[256]{};
    DWORD got = 0;
    const BOOL ok = ReadFile(h, buf, sizeof(buf), &got, nullptr);
    CloseHandle(h);
    if (!ok) return false;
    out.assign(buf, got);
    return true;
}

bool listing_has(const fs::path& pattern, const wchar_t* name) {
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    do {
        if (wcscmp(fd.cFileName, name) == 0) { found = true; break; }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

// Child process: installs the hooks and exercises the real Win32 file APIs.
int probe(const fs::path& vanilla, const fs::path& redirect, const fs::path& sibling, const fs::path& outside) {
    if (MH_Initialize() != MH_OK) return 30;
    if (!install_vanilla_save_isolation(vanilla.native(), redirect.native())) return 31;
    if (!vanilla_save_isolation_active()) return 32;

    // 1) Write through the vanilla path, read back through the vanilla path.
    if (!write_via_createfile(vanilla / L"savedata.vfs", "redirected-vfs")) return 33;
    std::string text;
    if (!read_via_createfile(vanilla / L"savedata.vfs", text) || text != "redirected-vfs") return 34;
    // 2) Nested path: the redirect parent folders are created on demand.
    if (!write_via_createfile(vanilla / L"sub" / L"nested.dat", "nested")) return 35;
    // 3) Attributes and directory listing resolve inside the redirect folder.
    if (GetFileAttributesW((vanilla / L"savedata.vfs").c_str()) == INVALID_FILE_ATTRIBUTES) return 36;
    if (!listing_has(vanilla / L"*", L"savedata.vfs")) return 37;
    // 4) CreateDirectoryW / RemoveDirectoryW map too.
    const auto created = vanilla / L"created_dir";
    if (!CreateDirectoryW(created.c_str(), nullptr)) return 38;
    if (!fs::is_directory(redirect / L"created_dir")) return 39;
    if (!RemoveDirectoryW(created.c_str())) return 40;
    if (fs::exists(redirect / L"created_dir")) return 41;
    // 5) MoveFileExW maps source and destination.
    if (!MoveFileExW((vanilla / L"savedata.vfs").c_str(), (vanilla / L"moved.vfs").c_str(), MOVEFILE_REPLACE_EXISTING)) return 42;
    if (read_file(redirect / L"moved.vfs") != "redirected-vfs") return 43;
    if (fs::exists(vanilla / L"savedata.vfs")) return 44;
    // 6) DeleteFileW removes the redirected copy, never a real file.
    if (!DeleteFileW((vanilla / L"moved.vfs").c_str())) return 45;
    if (fs::exists(redirect / L"moved.vfs")) return 46;
    if (DeleteFileW((vanilla / L"moved.vfs").c_str())) return 47;
    // 7) A sibling with the same name prefix and an unrelated folder are untouched.
    if (!write_via_createfile(sibling / L"touch.dat", "sibling")) return 48;
    if (!write_via_createfile(outside / L"keep.dat", "outside")) return 49;
    if (fs::exists(redirect / L"touch.dat") || fs::exists(redirect / L"keep.dat")) return 50;
    // 8) Leave one final redirected file for the parent to verify on disk.
    if (!write_via_createfile(vanilla / L"final.vfs", "final-vfs")) return 51;

    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
    return 0;
}

bool wait_child(const fs::path& exe, const std::wstring& args, DWORD& exit_code) {
    std::wstring cmd = L"\"" + exe.native() + L"\" " + args;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &startup, &process)) return false;
    CloseHandle(process.hThread);
    const DWORD wait = WaitForSingleObject(process.hProcess, 15000);
    exit_code = 1;
    bool ok = false;
    if (wait == WAIT_OBJECT_0) ok = GetExitCodeProcess(process.hProcess, &exit_code) != FALSE;
    else TerminateProcess(process.hProcess, 1);
    CloseHandle(process.hProcess);
    return ok;
}

int policy_checks() {
    std::wstring out;
    const std::wstring root = L"C:\\Users\\test\\OneDrive\\Documents\\My Games\\HotlineMiami2";
    const std::wstring redirect = L"D:\\stage\\Host\\ModSaves\\vanilla";
    // Inside the folder, case-insensitively, with either separator style.
    if (!map_vanilla_save_path(L"C:\\Users\\test\\OneDrive\\Documents\\My Games\\HotlineMiami2\\savedata.vfs", root, redirect, out) ||
        out != redirect + L"\\savedata.vfs") return 1;
    if (!map_vanilla_save_path(L"c:\\users\\test\\onedrive\\documents\\my games\\hotlinemiami2\\sub\\window.dat", root, redirect, out) ||
        out != redirect + L"\\sub\\window.dat") return 2;
    if (!map_vanilla_save_path(L"C:/Users/test/OneDrive/Documents/My Games/HotlineMiami2/controls.dat", root, redirect, out) ||
        out != redirect + L"\\controls.dat") return 3;
    if (!map_vanilla_save_path(L"\\\\?\\C:\\Users\\test\\OneDrive\\Documents\\My Games\\HotlineMiami2\\savedata.vfs", root, redirect, out) ||
        out != redirect + L"\\savedata.vfs") return 4;
    // The folder itself maps onto the redirect root.
    if (!map_vanilla_save_path(L"C:\\Users\\test\\OneDrive\\Documents\\My Games\\HotlineMiami2", root, redirect, out) ||
        out != redirect) return 5;
    // Sibling prefix, parent folder, unrelated folder and empty roots never match.
    if (map_vanilla_save_path(L"C:\\Users\\test\\OneDrive\\Documents\\My Games\\HotlineMiami2Extra\\savedata.vfs", root, redirect, out) ||
        !out.empty()) return 6;
    if (map_vanilla_save_path(L"C:\\Users\\test\\OneDrive\\Documents\\My Games\\HotlineMiami2_backup\\savedata.vfs", root, redirect, out)) return 7;
    if (map_vanilla_save_path(L"C:\\Users\\test\\OneDrive\\Documents\\My Games\\other.vfs", root, redirect, out)) return 8;
    if (map_vanilla_save_path(L"", root, redirect, out) || map_vanilla_save_path(nullptr, root, redirect, out)) return 9;
    if (map_vanilla_save_path(L"C:\\x\\savedata.vfs", L"", redirect, out) || map_vanilla_save_path(L"C:\\x\\savedata.vfs", root, L"", out)) return 10;
    // A trailing separator on the configured root is tolerated.
    if (!map_vanilla_save_path(L"C:\\tmp\\hm2\\savedata.vfs", L"C:\\tmp\\hm2\\", L"C:\\red\\", out) || out != L"C:\\red\\savedata.vfs") return 11;
    // Unconfigured process: staged roots stay empty and the production entry
    // is a no-op (no MinHook initialization, no hooks installed).
    std::wstring vanilla_root, redirect_root;
    if (vanilla_save_redirect_roots(vanilla_root, redirect_root) || !vanilla_root.empty() || !redirect_root.empty()) return 12;
    if (install_vanilla_save_isolation_from_config() || vanilla_save_isolation_active()) return 16;
    // Overlapping mappings are rejected even before MinHook is touched.
    if (install_vanilla_save_isolation(L"C:\\tmp\\hm2", L"C:\\tmp\\hm2\\vanilla")) return 13;
    if (install_vanilla_save_isolation(L"C:\\tmp\\hm2", L"C:\\tmp\\hm2")) return 14;
    if (vanilla_save_isolation_active()) return 15;
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 6 && std::wstring(argv[1]) == L"--probe") {
        return probe(argv[2], argv[3], argv[4], argv[5]);
    }
    if (argc != 1) return 20;

    const int policy = policy_checks();
    if (policy != 0) return 100 + policy;

    wchar_t self[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (!len || len >= MAX_PATH) return 21;
    const auto root = fs::temp_directory_path() /
        (L"hm2-vanilla-save-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    const auto vanilla = root / L"vanilla";
    const auto redirect = root / L"redirect";
    const auto sibling = root / L"vanillaExtra";
    const auto outside = root / L"outside";
    if (!fs::create_directories(vanilla) || !fs::create_directories(redirect) ||
        !fs::create_directories(sibling) || !fs::create_directories(outside)) return 22;

    DWORD exit_code = 1;
    const std::wstring args = L"--probe \"" + vanilla.native() + L"\" \"" + redirect.native() + L"\" \"" +
                              sibling.native() + L"\" \"" + outside.native() + L"\"";
    const bool ran = wait_child(fs::path(self), args, exit_code);

    int result = 0;
    if (!ran || exit_code != 0) result = 23;
    else if (fs::exists(vanilla / L"final.vfs") || fs::exists(vanilla / L"savedata.vfs") || fs::exists(vanilla / L"sub")) result = 24;
    else if (read_file(redirect / L"final.vfs") != "final-vfs") result = 25;
    else if (read_file(redirect / L"sub" / L"nested.dat") != "nested") result = 26;
    else if (fs::exists(redirect / L"created_dir")) result = 27;
    else if (read_file(sibling / L"touch.dat") != "sibling") result = 28;
    else if (read_file(outside / L"keep.dat") != "outside") result = 29;
    else if (fs::exists(redirect / L"touch.dat") || fs::exists(redirect / L"keep.dat")) result = 30;

    fs::remove(redirect / L"final.vfs");
    fs::remove(redirect / L"sub" / L"nested.dat");
    fs::remove(redirect / L"sub");
    fs::remove(sibling / L"touch.dat");
    fs::remove(outside / L"keep.dat");
    fs::remove(redirect);
    fs::remove(sibling);
    fs::remove(outside);
    fs::remove(vanilla);
    fs::remove(root);
    if (result != 0) {
        HM2_LOG_ERR("TEST", "vanilla save isolation failed: result=" + std::to_string(result) +
                    " probe_ran=" + std::to_string(ran ? 1 : 0) + " probe_exit=" + std::to_string(exit_code));
    }
    return result;
}
