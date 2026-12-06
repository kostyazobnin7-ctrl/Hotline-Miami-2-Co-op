"""Generate complete x86 proxy for SysWOW64/winmm.dll (all 192 exports)."""
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SYS_WINMM = Path(r"C:\Windows\SysWOW64\winmm.dll")
OUT_DEF = ROOT / "src" / "loader" / "winmm_proxy.def"
OUT_CPP = ROOT / "src" / "loader" / "winmm_proxy.cpp"


def read_exports(dll_path: Path):
    data = dll_path.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt = struct.unpack_from("<H", data, pe + 20)[0]
    exp_rva, _ = struct.unpack_from("<II", data, pe + 24 + 96)
    secs = []
    for i in range(nsec):
        s = data[pe + 24 + opt + i * 40 : pe + 24 + opt + (i + 1) * 40]
        vs, va, rs, ra = struct.unpack_from("<IIII", s, 8)
        secs.append((va, vs, ra, rs))

    def r2o(r):
        for va, vs, ra, rs in secs:
            if va <= r < va + max(vs, rs):
                return ra + (r - va)
        return None

    off = r2o(exp_rva)
    num_names = struct.unpack_from("<I", data, off + 24)[0]
    addr_names = struct.unpack_from("<I", data, off + 32)[0]
    noff = r2o(addr_names)
    names = []
    for i in range(num_names):
        nrva = struct.unpack_from("<I", data, noff + i * 4)[0]
        o = r2o(nrva)
        names.append(data[o : data.find(b"\x00", o)].decode("ascii"))
    return names


def main():
    names = read_exports(SYS_WINMM)

    def_lines = ["LIBRARY winmm", "EXPORTS"]
    for n in names:
        def_lines.append(f"    {n} = _proxy_{n}")
    OUT_DEF.write_text("\n".join(def_lines) + "\n", encoding="utf-8")

    cpp = [
        '#include "core/mod_main.hpp"',
        "#include <windows.h>",
        "#include <atomic>",
        "#include <string>",
        "",
        "namespace {",
        "HMODULE g_real_winmm = nullptr;",
        "std::atomic<bool> g_mod_started{false};",
        "",
        "DWORD WINAPI mod_init_thread(LPVOID) {",
        "    hm2coop::core::initialize_mod();",
        "    return 0;",
        "}",
        "",
        "void trigger_mod_init_once() {",
        "    bool expected = false;",
        "    if (g_mod_started.compare_exchange_strong(expected, true)) {",
        "        HANDLE h = CreateThread(nullptr, 0, mod_init_thread, nullptr, 0, nullptr);",
        "        if (h) CloseHandle(h);",
        "    }",
        "}",
        "} // namespace",
        "",
        'extern "C" {',
    ]

    for n in names:
        cpp.append(f"FARPROC p_{n} = nullptr;")
    cpp.append("")
    cpp.append("static void ensure_real_winmm() {")
    cpp.append("    if (g_real_winmm) return;")
    cpp.append("    wchar_t sys_dir[MAX_PATH]{};")
    cpp.append("    GetSystemDirectoryW(sys_dir, MAX_PATH);")
    cpp.append('    std::wstring path = std::wstring(sys_dir) + L"\\\\winmm.dll";')
    cpp.append("    g_real_winmm = LoadLibraryW(path.c_str());")
    cpp.append("    if (!g_real_winmm) return;")
    for n in names:
        cpp.append(f'    p_{n} = GetProcAddress(g_real_winmm, "{n}");')
    cpp.append("}")
    cpp.append("")

    for n in names:
        cpp.append(f"__declspec(naked) void _proxy_{n}() {{ __asm {{ jmp dword ptr [p_{n}] }} }}")

    cpp.extend([
        '} // extern "C"',
        "",
        "BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {",
        "    if (reason == DLL_PROCESS_ATTACH) {",
        "        DisableThreadLibraryCalls(hModule);",
        "        ensure_real_winmm();",
        "        trigger_mod_init_once();",
        "    } else if (reason == DLL_PROCESS_DETACH) {",
        "        hm2coop::core::shutdown_mod();",
        "        if (g_real_winmm) {",
        "            FreeLibrary(g_real_winmm);",
        "            g_real_winmm = nullptr;",
        "        }",
        "    }",
        "    return TRUE;",
        "}",
    ])
    OUT_CPP.write_text("\n".join(cpp) + "\n", encoding="utf-8")
    print(f"Generated {len(names)} winmm proxy exports.")


if __name__ == "__main__":
    main()
