#pragma once
// Pure path-mapping policy for staged vanilla save isolation: every file under
// the game's Documents save folder (savedata.vfs, window.dat, controls.dat and
// Steam Auto-Cloud markers) is redirected into a role-local directory when the
// coop staged-save option is active. Header-only with no Windows dependencies
// so CTest can verify it on any host.

#include <cwctype>
#include <string>

namespace hm2coop::persist {

inline std::wstring vanilla_normalize_separators(const std::wstring& in) {
    std::wstring out(in);
    for (auto& c : out) {
        if (c == L'/') c = L'\\';
    }
    return out;
}

inline bool vanilla_char_equal_ci(wchar_t a, wchar_t b) {
    if (a == b) return true;
    return std::towlower(static_cast<wint_t>(a)) == std::towlower(static_cast<wint_t>(b));
}

// Case-insensitive comparison of the first prefix.size() characters. The
// caller must ensure path is at least as long as prefix.
inline bool vanilla_prefix_equal_ci(const std::wstring& path, const std::wstring& prefix) {
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (!vanilla_char_equal_ci(path[i], prefix[i])) return false;
    }
    return true;
}

// Normalizes a root for prefix matching: '/' -> '\\', strips the Win32 "\\?\"
// namespace prefix and removes trailing separators (keeping "C:\" intact).
inline std::wstring vanilla_trim_root(const std::wstring& raw) {
    std::wstring p = vanilla_normalize_separators(raw);
    if (p.rfind(L"\\\\?\\", 0) == 0) p.erase(0, 4);
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    return p;
}

// If raw_path lies inside vanilla_root (the folder itself or any descendant),
// writes redirect_root + relative suffix into out and returns true. Sibling
// folders that merely share a name prefix ("HotlineMiami2Extra") are not
// matched. Empty roots or paths never match.
inline bool map_vanilla_save_path(const wchar_t* raw_path, const std::wstring& vanilla_root,
                                  const std::wstring& redirect_root, std::wstring& out) {
    out.clear();
    if (!raw_path || !*raw_path) return false;
    const std::wstring root = vanilla_trim_root(vanilla_root);
    const std::wstring redirect = vanilla_trim_root(redirect_root);
    if (root.empty() || redirect.empty()) return false;

    std::wstring path = vanilla_normalize_separators(raw_path);
    if (path.rfind(L"\\\\?\\", 0) == 0) path.erase(0, 4);
    if (path.size() < root.size() || !vanilla_prefix_equal_ci(path, root)) return false;
    // The root itself or a path separated by a backslash, never a sibling.
    if (path.size() != root.size() && path[root.size()] != L'\\') return false;

    out = redirect;
    if (path.size() > root.size()) out += path.substr(root.size());
    return true;
}

} // namespace hm2coop::persist
