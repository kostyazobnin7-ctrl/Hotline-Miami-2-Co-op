"""Build script for Hotline Miami 2 Co-op Mod (32-bit x86 MSVC)."""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD_DIR = ROOT / "build_x86"
CMAKE = Path(r"C:\Program Files\CMake\bin\cmake.exe")


def run(cmd):
    print(">", " ".join(str(c) for c in cmd))
    r = subprocess.run([str(c) for c in cmd], cwd=ROOT)
    if r.returncode != 0:
        sys.exit(r.returncode)


def main():
    config = "Debug" if "--debug" in sys.argv else "Release"
    cmake_exe = str(CMAKE) if CMAKE.exists() else "cmake"

    run([
        cmake_exe,
        "-S", str(ROOT),
        "-B", str(BUILD_DIR),
        "-G", "Visual Studio 17 2022",
        "-A", "Win32",
    ])
    run([
        cmake_exe,
        "--build", str(BUILD_DIR),
        "--config", config,
        "--parallel",
    ])

    test_exe = BUILD_DIR / config / "hm2_net_test.exe"
    if "--test" in sys.argv and test_exe.exists():
        run([str(test_exe)])


if __name__ == "__main__":
    main()
