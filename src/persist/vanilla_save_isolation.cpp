// C++17, vanilla_save_isolation.cpp, winmm.dll (in-game), Windows x86.
// Redirects HM2's vanilla Documents save files (savedata.vfs and friends) into
// a staged role-local folder when -coop_instance_saves is active, so the game
// never reads or writes the real Documents profile (the copies Steam Auto-Cloud
// would sync).
#include "persist/vanilla_save_isolation.hpp"
#include "persist/save_sync.hpp"
#include "persist/vanilla_save_policy.hpp"
#include "diag/logger.hpp"

#include "MinHook.h"
#include <windows.h>

#include <atomic>
#include <string>

namespace hm2coop::persist {
namespace {

std::wstring g_vanilla_root;
std::wstring g_redirect_root;
std::atomic<bool> g_active{false};
thread_local int t_hook_depth = 0;

struct Reentry {
    Reentry() { ++t_hook_depth; }
    ~Reentry() { --t_hook_depth; }
};

using CreateFileWFn = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
using GetFileAttributesWFn = DWORD(WINAPI*)(LPCWSTR);
using GetFileAttributesExWFn = BOOL(WINAPI*)(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID);
using FindFirstFileWFn = HANDLE(WINAPI*)(LPCWSTR, LPWIN32_FIND_DATAW);
using FindFirstFileExWFn = HANDLE(WINAPI*)(LPCWSTR, FINDEX_INFO_LEVELS, LPVOID, FINDEX_SEARCH_OPS, LPVOID, DWORD);
using CreateDirectoryWFn = BOOL(WINAPI*)(LPCWSTR, LPSECURITY_ATTRIBUTES);
using DeleteFileWFn = BOOL(WINAPI*)(LPCWSTR);
using MoveFileExWFn = BOOL(WINAPI*)(LPCWSTR, LPCWSTR, DWORD);
using RemoveDirectoryWFn = BOOL(WINAPI*)(LPCWSTR);

CreateFileWFn g_orig_create_file_w = nullptr;
GetFileAttributesWFn g_orig_get_attributes_w = nullptr;
GetFileAttributesExWFn g_orig_get_attributes_ex_w = nullptr;
FindFirstFileWFn g_orig_find_first_file_w = nullptr;
FindFirstFileExWFn g_orig_find_first_file_ex_w = nullptr;
CreateDirectoryWFn g_orig_create_directory_w = nullptr;
DeleteFileWFn g_orig_delete_file_w = nullptr;
MoveFileExWFn g_orig_move_file_ex_w = nullptr;
RemoveDirectoryWFn g_orig_remove_directory_w = nullptr;

std::string narrow_utf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

// Creates every missing directory component of an already-mapped redirect
// path, using the original CreateDirectoryW so the hook itself is never
// re-entered. Failures (already exists) are intentionally ignored.
void ensure_dirs(const std::wstring& dir) {
    if (dir.size() < 4) return;
    const auto create = [](const std::wstring& part) {
        if (g_orig_create_directory_w) g_orig_create_directory_w(part.c_str(), nullptr);
        else CreateDirectoryW(part.c_str(), nullptr);
    };
    for (size_t i = 2; i < dir.size(); ++i) {
        if (dir[i] == L'\\' && i + 1 < dir.size()) create(dir.substr(0, i));
    }
    create(dir);
}

void ensure_parent(const std::wstring& mapped_path) {
    const size_t slash = mapped_path.find_last_of(L'\\');
    if (slash != std::wstring::npos && slash >= 3) ensure_dirs(mapped_path.substr(0, slash));
}

bool map_path(LPCWSTR raw, std::wstring& out) {
    return map_vanilla_save_path(raw, g_vanilla_root, g_redirect_root, out);
}

HANDLE WINAPI hook_CreateFileW(LPCWSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode,
                               LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition,
                               DWORD dwFlagsAndAttributes, HANDLE hTemplateFile) {
    if (t_hook_depth || !g_active || !g_orig_create_file_w) {
        return g_orig_create_file_w ? g_orig_create_file_w(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
                                                           dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile) : INVALID_HANDLE_VALUE;
    }
    Reentry guard;
    std::wstring mapped;
    if (map_path(lpFileName, mapped)) {
        ensure_parent(mapped);
        return g_orig_create_file_w(mapped.c_str(), dwDesiredAccess, dwShareMode, lpSecurityAttributes,
                                    dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    }
    return g_orig_create_file_w(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
                                dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
}

DWORD WINAPI hook_GetFileAttributesW(LPCWSTR lpFileName) {
    if (t_hook_depth || !g_active || !g_orig_get_attributes_w) {
        return g_orig_get_attributes_w ? g_orig_get_attributes_w(lpFileName) : INVALID_FILE_ATTRIBUTES;
    }
    Reentry guard;
    std::wstring mapped;
    if (map_path(lpFileName, mapped)) return g_orig_get_attributes_w(mapped.c_str());
    return g_orig_get_attributes_w(lpFileName);
}

BOOL WINAPI hook_GetFileAttributesExW(LPCWSTR lpFileName, GET_FILEEX_INFO_LEVELS level, LPVOID info) {
    if (t_hook_depth || !g_active || !g_orig_get_attributes_ex_w) {
        return g_orig_get_attributes_ex_w ? g_orig_get_attributes_ex_w(lpFileName, level, info) : FALSE;
    }
    Reentry guard;
    std::wstring mapped;
    if (map_path(lpFileName, mapped)) return g_orig_get_attributes_ex_w(mapped.c_str(), level, info);
    return g_orig_get_attributes_ex_w(lpFileName, level, info);
}

HANDLE WINAPI hook_FindFirstFileW(LPCWSTR lpFileName, LPWIN32_FIND_DATAW data) {
    if (t_hook_depth || !g_active || !g_orig_find_first_file_w) {
        return g_orig_find_first_file_w ? g_orig_find_first_file_w(lpFileName, data) : INVALID_HANDLE_VALUE;
    }
    Reentry guard;
    std::wstring mapped;
    if (map_path(lpFileName, mapped)) return g_orig_find_first_file_w(mapped.c_str(), data);
    return g_orig_find_first_file_w(lpFileName, data);
}

HANDLE WINAPI hook_FindFirstFileExW(LPCWSTR lpFileName, FINDEX_INFO_LEVELS level, LPVOID data,
                                    FINDEX_SEARCH_OPS search_op, LPVOID filter, DWORD flags) {
    if (t_hook_depth || !g_active || !g_orig_find_first_file_ex_w) {
        return g_orig_find_first_file_ex_w
            ? g_orig_find_first_file_ex_w(lpFileName, level, data, search_op, filter, flags) : INVALID_HANDLE_VALUE;
    }
    Reentry guard;
    std::wstring mapped;
    if (map_path(lpFileName, mapped)) return g_orig_find_first_file_ex_w(mapped.c_str(), level, data, search_op, filter, flags);
    return g_orig_find_first_file_ex_w(lpFileName, level, data, search_op, filter, flags);
}

BOOL WINAPI hook_CreateDirectoryW(LPCWSTR lpPathName, LPSECURITY_ATTRIBUTES attrs) {
    if (t_hook_depth || !g_active || !g_orig_create_directory_w) {
        return g_orig_create_directory_w ? g_orig_create_directory_w(lpPathName, attrs) : FALSE;
    }
    Reentry guard;
    std::wstring mapped;
    if (map_path(lpPathName, mapped)) {
        ensure_parent(mapped);
        return g_orig_create_directory_w(mapped.c_str(), attrs);
    }
    return g_orig_create_directory_w(lpPathName, attrs);
}

BOOL WINAPI hook_DeleteFileW(LPCWSTR lpFileName) {
    if (t_hook_depth || !g_active || !g_orig_delete_file_w) {
        return g_orig_delete_file_w ? g_orig_delete_file_w(lpFileName) : FALSE;
    }
    Reentry guard;
    std::wstring mapped;
    if (map_path(lpFileName, mapped)) return g_orig_delete_file_w(mapped.c_str());
    return g_orig_delete_file_w(lpFileName);
}

BOOL WINAPI hook_MoveFileExW(LPCWSTR existing_name, LPCWSTR new_name, DWORD flags) {
    if (t_hook_depth || !g_active || !g_orig_move_file_ex_w) {
        return g_orig_move_file_ex_w ? g_orig_move_file_ex_w(existing_name, new_name, flags) : FALSE;
    }
    Reentry guard;
    std::wstring mapped_old, mapped_new;
    const bool has_old = map_path(existing_name, mapped_old);
    const bool has_new = map_path(new_name, mapped_new);
    if (has_new) ensure_parent(mapped_new);
    return g_orig_move_file_ex_w(has_old ? mapped_old.c_str() : existing_name,
                                 has_new ? mapped_new.c_str() : new_name, flags);
}

BOOL WINAPI hook_RemoveDirectoryW(LPCWSTR lpPathName) {
    if (t_hook_depth || !g_active || !g_orig_remove_directory_w) {
        return g_orig_remove_directory_w ? g_orig_remove_directory_w(lpPathName) : FALSE;
    }
    Reentry guard;
    std::wstring mapped;
    if (map_path(lpPathName, mapped)) return g_orig_remove_directory_w(mapped.c_str());
    return g_orig_remove_directory_w(lpPathName);
}

template <typename Fn>
bool create_and_queue(const char* name, void* detour, Fn& orig) {
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    void* target = kernel32 ? reinterpret_cast<void*>(GetProcAddress(kernel32, name)) : nullptr;
    if (!target) return false;
    if (MH_CreateHook(target, detour, reinterpret_cast<void**>(&orig)) != MH_OK) return false;
    if (MH_QueueEnableHook(target) != MH_OK) {
        MH_RemoveHook(target);
        orig = nullptr;
        return false;
    }
    return true;
}

} // namespace

bool vanilla_save_isolation_active() { return g_active.load(); }

bool install_vanilla_save_isolation(const std::wstring& vanilla_root, const std::wstring& redirect_root) {
    if (g_active.load()) return true;
    const std::wstring root = vanilla_trim_root(vanilla_root);
    const std::wstring redirect = vanilla_trim_root(redirect_root);
    if (root.empty() || redirect.empty()) return false;
    // Refuse degenerate mappings (identical folders or either one nested in the other).
    const auto same_or_nested = [](const std::wstring& child, const std::wstring& parent) {
        return child.size() >= parent.size() && vanilla_prefix_equal_ci(child, parent) &&
               (child.size() == parent.size() || child[parent.size()] == L'\\');
    };
    if (same_or_nested(redirect, root) || same_or_nested(root, redirect)) {
        HM2_LOG_WARN("PERSIST", "Vanilla save isolation rejected: redirect overlaps the vanilla save folder");
        return false;
    }
    g_vanilla_root = root;
    g_redirect_root = redirect;
    ensure_dirs(redirect);

    // Queue every hook first and enable them in one MinHook pass so the game's
    // own threads are suspended only once while the switch is flipped.
    const bool create_file = create_and_queue("CreateFileW", reinterpret_cast<void*>(&hook_CreateFileW), g_orig_create_file_w);
    if (!create_file) g_orig_create_file_w = nullptr;
    const int queued = (create_file ? 1 : 0) +
        (create_and_queue("GetFileAttributesW", reinterpret_cast<void*>(&hook_GetFileAttributesW), g_orig_get_attributes_w) ? 1 : 0) +
        (create_and_queue("GetFileAttributesExW", reinterpret_cast<void*>(&hook_GetFileAttributesExW), g_orig_get_attributes_ex_w) ? 1 : 0) +
        (create_and_queue("FindFirstFileW", reinterpret_cast<void*>(&hook_FindFirstFileW), g_orig_find_first_file_w) ? 1 : 0) +
        (create_and_queue("FindFirstFileExW", reinterpret_cast<void*>(&hook_FindFirstFileExW), g_orig_find_first_file_ex_w) ? 1 : 0) +
        (create_and_queue("CreateDirectoryW", reinterpret_cast<void*>(&hook_CreateDirectoryW), g_orig_create_directory_w) ? 1 : 0) +
        (create_and_queue("DeleteFileW", reinterpret_cast<void*>(&hook_DeleteFileW), g_orig_delete_file_w) ? 1 : 0) +
        (create_and_queue("MoveFileExW", reinterpret_cast<void*>(&hook_MoveFileExW), g_orig_move_file_ex_w) ? 1 : 0) +
        (create_and_queue("RemoveDirectoryW", reinterpret_cast<void*>(&hook_RemoveDirectoryW), g_orig_remove_directory_w) ? 1 : 0);
    if (!create_file) {
        HM2_LOG_WARN("PERSIST", "Vanilla save isolation unavailable: CreateFileW hook failed");
        return false;
    }
    if (MH_ApplyQueued() != MH_OK) {
        // The hooks stay pass-through because g_active is still false.
        HM2_LOG_WARN("PERSIST", "Vanilla save isolation unavailable: MH_ApplyQueued failed");
        return false;
    }
    g_active.store(true);
    HM2_LOG_INFO("PERSIST", "Vanilla save isolation active (" + std::to_string(queued) + " file hooks): " +
                 narrow_utf8(root) + " -> " + narrow_utf8(redirect));
    return true;
}

bool install_vanilla_save_isolation_from_config() {
    std::wstring vanilla, redirect;
    if (!vanilla_save_redirect_roots(vanilla, redirect)) return false;
    // Called right after install_dx9_hooks() in initialize_mod: MinHook is
    // normally already initialized, but tolerate a standalone call so the file
    // hooks are in place before the engine reaches its first save I/O.
    const MH_STATUS init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        HM2_LOG_WARN("PERSIST", "Vanilla save isolation unavailable: MinHook init failed");
        return false;
    }
    return install_vanilla_save_isolation(vanilla, redirect);
}

} // namespace hm2coop::persist
