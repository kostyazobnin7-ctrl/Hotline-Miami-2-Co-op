"""Package a Hotline Miami 2 Co-op Mod build into dist/HM2-Coop-v<version>.zip.

Only the mod DLL, launcher scripts, guides and notices go into the archive.
Game executables, WAD files, saves and screenshots are never packaged.
"""
import datetime
import hashlib
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VERSION_FILE = ROOT / "include" / "core" / "version.hpp"


def read_versions() -> tuple[str, int]:
    text = VERSION_FILE.read_text(encoding="utf-8")
    version = re.search(r'MOD_VERSION\s*=\s*"([^"]+)"', text)
    proto = re.search(r"NET_PROTO_VERSION\s*=\s*(\d+)", text)
    if not version or not proto:
        raise SystemExit("Could not parse MOD_VERSION / NET_PROTO_VERSION from version.hpp")
    return version.group(1), int(proto.group(1))


MOD_VERSION, NET_PROTO = read_versions()
BUILD_DIR = ROOT / "build_dev2"
WINMM = BUILD_DIR / "Release" / "winmm.dll"
DIST = ROOT / "dist" / f"HM2-Coop-v{MOD_VERSION}"
ZIP_PATH = ROOT / "dist" / f"HM2-Coop-v{MOD_VERSION}.zip"

INSTALL_BAT = r"""@echo off
chcp 65001 >nul
setlocal EnableDelayedExpansion
title Hotline Miami 2 Co-op __VERSION__ - Installer

echo ============================================================
echo   Hotline Miami 2: Wrong Number - Co-op Mod __VERSION__ Installer
echo ============================================================
echo.

set "SRC_DLL=%~dp0winmm.dll"
if not exist "%SRC_DLL%" (
    echo [ERROR] winmm.dll not found next to install.bat!
    echo Extract the entire HM2-Coop-v__VERSION__.zip archive first.
    pause
    exit /b 1
)

set "GAME_DIR="
if exist "%~dp0HotlineMiami2.exe" set "GAME_DIR=%~dp0"
if not defined GAME_DIR if exist "C:\Program Files (x86)\Steam\steamapps\common\Hotline Miami 2\HotlineMiami2.exe" set "GAME_DIR=C:\Program Files (x86)\Steam\steamapps\common\Hotline Miami 2"
if not defined GAME_DIR if exist "D:\SteamLibrary\steamapps\common\Hotline Miami 2\HotlineMiami2.exe" set "GAME_DIR=D:\SteamLibrary\steamapps\common\Hotline Miami 2"
if not defined GAME_DIR if exist "E:\SteamLibrary\steamapps\common\Hotline Miami 2\HotlineMiami2.exe" set "GAME_DIR=E:\SteamLibrary\steamapps\common\Hotline Miami 2"

if defined GAME_DIR (
    echo Detected Hotline Miami 2 at:
    echo   "!GAME_DIR!"
    set /p "USE_DET=Install into this folder? [Y/N] (default Y): "
    if /i "!USE_DET!"=="N" set "GAME_DIR="
)

if not defined GAME_DIR (
    echo.
    set /p "GAME_DIR=Enter full path to Hotline Miami 2 folder: "
    set "GAME_DIR=!GAME_DIR:"=!"
)

if not exist "!GAME_DIR!\HotlineMiami2.exe" (
    echo.
    echo [ERROR] HotlineMiami2.exe was not found in:
    echo   "!GAME_DIR!"
    pause
    exit /b 1
)

if not exist "!GAME_DIR!\hlm2_data_desktop.wad" (
    echo.
    echo [ERROR] hlm2_data_desktop.wad was not found! Game installation may be incomplete.
    pause
    exit /b 1
)

if exist "!GAME_DIR!\winmm.dll" (
    if not exist "!GAME_DIR!\winmm.dll.bak_before_coop" (
        echo Backing up existing winmm.dll to winmm.dll.bak_before_coop ...
        copy /Y "!GAME_DIR!\winmm.dll" "!GAME_DIR!\winmm.dll.bak_before_coop" >nul
    )
)

echo Copying winmm.dll to "!GAME_DIR!" ...
copy /Y "%SRC_DLL%" "!GAME_DIR!\winmm.dll" >nul
if errorlevel 1 (
    echo [ERROR] Failed to copy winmm.dll. Check folder permissions or close the game first.
    pause
    exit /b 1
)

if not exist "!GAME_DIR!\winmm.dll" (
    echo [ERROR] Verification failed: winmm.dll missing after copy!
    pause
    exit /b 1
)

echo.
echo [SUCCESS] HM2 Co-op __VERSION__ installed successfully!
echo Launch Hotline Miami 2 normally via Steam.
echo In the main menu, click "CO-OP [C]" (or press C / Tab). Press F8 for debug info.
echo All players must run the same co-op version (__VERSION__).
echo.
pause
exit /b 0
"""

UNINSTALL_BAT = r"""@echo off
chcp 65001 >nul
setlocal EnableDelayedExpansion
title Hotline Miami 2 Co-op __VERSION__ - Uninstaller

echo ============================================================
echo   Hotline Miami 2 Co-op Mod __VERSION__ - Uninstaller
echo ============================================================
echo.

set "GAME_DIR="
if exist "%~dp0HotlineMiami2.exe" set "GAME_DIR=%~dp0"
if not defined GAME_DIR if exist "C:\Program Files (x86)\Steam\steamapps\common\Hotline Miami 2\HotlineMiami2.exe" set "GAME_DIR=C:\Program Files (x86)\Steam\steamapps\common\Hotline Miami 2"
if not defined GAME_DIR if exist "D:\SteamLibrary\steamapps\common\Hotline Miami 2\HotlineMiami2.exe" set "GAME_DIR=D:\SteamLibrary\steamapps\common\Hotline Miami 2"
if not defined GAME_DIR if exist "E:\SteamLibrary\steamapps\common\Hotline Miami 2\HotlineMiami2.exe" set "GAME_DIR=E:\SteamLibrary\steamapps\common\Hotline Miami 2"

if not defined GAME_DIR (
    set /p "GAME_DIR=Enter full path to Hotline Miami 2 folder: "
    set "GAME_DIR=!GAME_DIR:"=!"
)

if exist "!GAME_DIR!\winmm.dll" (
    del /F /Q "!GAME_DIR!\winmm.dll"
    if exist "!GAME_DIR!\winmm.dll" (
        echo [ERROR] Could not remove winmm.dll. Please close HotlineMiami2.exe first.
        pause
        exit /b 1
    )
    echo Removed mod winmm.dll.
) else (
    echo winmm.dll is not present in "!GAME_DIR!".
)

if exist "!GAME_DIR!\winmm.dll.bak_before_coop" (
    move /Y "!GAME_DIR!\winmm.dll.bak_before_coop" "!GAME_DIR!\winmm.dll" >nul
    echo Restored previous winmm.dll backup.
)

if exist "!GAME_DIR!\coop.log" del /F /Q "!GAME_DIR!\coop.log" >nul 2>&1
if exist "!GAME_DIR!\coop_crash_log.txt" del /F /Q "!GAME_DIR!\coop_crash_log.txt" >nul 2>&1

echo.
echo Note: Original game files and user saves were NOT modified.
set /p "DEL_SAVES=Delete isolated co-op progress (coop_profile)? [y/N]: "
if /i "!DEL_SAVES!"=="y" (
    rmdir /S /Q "%USERPROFILE%\Documents\My Games\HotlineMiami2\coop_profile" 2>nul
    rmdir /S /Q "%USERPROFILE%\OneDrive\Документы\My Games\HotlineMiami2\coop_profile" 2>nul
    echo Removed isolated coop_profile (if present).
)

echo.
echo [DONE] Uninstallation complete.
pause
exit /b 0
"""

README_RU = """Hotline Miami 2: Wrong Number — Кооперативный мод (__VERSION__)
================================================================

ПОШАГОВАЯ ИНСТРУКЦИЯ
--------------------
1. Распакуйте весь ZIP-архив в любую пустую папку (НЕ запускайте install.bat прямо из архива!).
2. Запустите install.bat.
   - Установщик найдёт папку Hotline Miami 2 в Steam (или попросит указать путь вручную).
   - Оригинальные файлы игры и ваши сохранения НЕ изменяются: копируется только winmm.dll.
3. Запустите Hotline Miami 2 через Steam как обычно.
4. В главном меню игры (под пунктом QUIT GAME) появится кнопка "CO-OP [C]".
   Нажмите на неё мышкой или нажмите клавишу C / Tab.

КАК ИГРАТЬ С ДРУЗЬЯМИ (2–4 игрока)
----------------------------------
- Для игры по локальной сети (LAN) или через интернет (Radmin VPN / ZeroTier):
  1) Один игрок (Хост) выбирает: CO-OP -> HOST GAME.
  2) Остальные игроки выбирают: CO-OP -> JOIN GAME, вводят IP-адрес хоста
     (например, IP из Radmin VPN / ZeroTier), порт 47800 и нажимают CONNECT.
  3) В лобби каждый выбирает персонажа (Jacket, PigButcher, Tiger, Bear) в CHARACTER SELECT.
  4) Клиенты нажимают SET READY, после чего Хост нажимает START SESSION.
- Диагностика: клавиша F8 открывает/скрывает техническое окно.
- Все игроки должны использовать одинаковую версию мода (__VERSION__, протокол HM2C v__PROTO__).

ЧТО СИНХРОНИЗИРУЕТСЯ
--------------------
- Лобби до 4 игроков, выбор масок, готовность и старт сессии.
- Позиции/анимации игроков, комнаты (RoomFlow), двери, пауза и рестарт.
- Боевые враги: хост рассылает снимки активных врагов 10 раз в секунду;
  убийство врага на клиенте отправляется хосту и применяется у всех.
- Изолированный профиль coop_profile и SaveSync прогресса.

УДАЛЕНИЕ МОДА
-------------
Запустите uninstall.bat — он удалит только winmm.dll и восстановит исходное состояние.

СБОРКА: DEVELOPMENT BUILD
-------------------------
Это разрабатываемая сборка __VERSION__. Полное прохождение кампании 2P/4P
на реальных разных ПК и с физической клавиатурой/мышью ещё требует проверки.
"""

README_EN = """Hotline Miami 2: Wrong Number — Co-op Mod (__VERSION__)
=========================================================

Quick Start:
1. Extract the entire ZIP archive to an empty folder.
2. Run install.bat (auto-detects your Steam HM2 folder or asks for the path).
3. Launch Hotline Miami 2 normally via Steam.
4. Click "CO-OP [C]" (or press C / Tab) in the original main menu.
5. Host: CO-OP -> HOST GAME. Friends: CO-OP -> JOIN GAME -> enter Host IP & port 47800.
6. Clients click SET READY and pick a mask; Host clicks START SESSION.
7. Press F8 anytime to toggle the diagnostic overlay.

Synchronized by this build:
- 4-slot lobby, mask choices, Ready/Start.
- Player positions/animations, RoomFlow rooms, doors, pause and restart.
- Combat enemies: host snapshots active enemies at 10 Hz; client kills are
  reported to the host and applied on every peer.
- Isolated coop_profile and SaveSync progress.

All players must use the same mod build (__VERSION__, HM2C protocol v__PROTO__).

Uninstall:
Run uninstall.bat to remove winmm.dll safely without touching original game files or saves.

STATUS: DEVELOPMENT BUILD __VERSION__
A full 2P/4P campaign playthrough on separate physical PCs with physical
keyboard/mouse input still requires live verification.
"""

INSTALLATION_MD = """# Installation Guide (HM2 Co-op __VERSION__)

1. Extract `HM2-Coop-v__VERSION__.zip` to a temporary folder.
2. Run `install.bat`.
   - The installer verifies `HotlineMiami2.exe` and `hlm2_data_desktop.wad` in the target folder.
   - If a non-mod `winmm.dll` already exists, it is backed up as `winmm.dll.bak_before_coop`.
   - Only `winmm.dll` is installed. No `.exe` or `.wad` files are modified.
3. Launch Hotline Miami 2 via Steam.
4. To uninstall, run `uninstall.bat` (restores backups and never deletes your original saves).
"""

HOST_GUIDE_MD = """# Host Guide

1. Open **CO-OP [C]** in the HM2 main menu.
2. Optionally adjust your Nickname and Port (`47800` UDP default) in **SETTINGS**.
3. Click **HOST GAME** to open the **Four-Player Lobby**.
4. Share your IP address with friends:
   - **LAN:** your local IPv4 address (e.g. `192.168.1.x`).
   - **Internet:** use a virtual LAN tool (**Radmin VPN** or **ZeroTier**) and share the VPN IP, OR forward **UDP port 47800** on your router to your PC.
5. Wait for players to join and click **SET READY**, then click **START SESSION**.
6. Combat enemies are host-authoritative: the host broadcasts active enemy snapshots at 10 Hz and applies client kill reports.
"""

JOIN_GUIDE_MD = """# Join Guide

1. Ensure you have the exact same game version (`HotlineMiami2.exe` Steam build, CRC32 `0x78060780`) and mod version (`__VERSION__`, HM2C protocol v__PROTO__) as the host.
2. Open **CO-OP [C]** in the HM2 main menu -> **JOIN GAME**.
3. Enter your **Nickname**, the **Host IP** (LAN IP, Radmin VPN/ZeroTier IP, or public IP if port-forwarded), and **Port** (`47800`).
4. Click **CONNECT TO HOST**.
5. Once in the lobby, choose your character in **CHARACTER SELECT** (`Jacket`, `PigButcher`, `Tiger`, `Bear`) and click **SET READY**.

> **Note on Internet Play:** Direct internet connections without a VPN or router UDP port forwarding (`47800`) may be blocked by NAT/firewalls. Radmin VPN or ZeroTier is recommended for playing with friends over the internet.
"""

TROUBLESHOOTING_MD = """# Troubleshooting

- **"CO-OP [C]" does not appear in the main menu:**
  - Wait until the Devolver Digital / Dennaton intro splashes finish and the main menu (`NEW GAME / CONTINUE`) appears.
  - Check that `winmm.dll` is in the same folder as `HotlineMiami2.exe` and `coop.log` is created on launch.
- **Connection timed out / Cannot connect:**
  - Verify Windows Firewall allows UDP port `47800` for `HotlineMiami2.exe`.
  - If playing over the internet, ensure both host and clients are in the same Radmin VPN / ZeroTier network (or UDP `47800` is port-forwarded on the host's router).
- **Rejected (ExeMismatch / VersionMismatch):**
  - All players must use the same Steam version of `HotlineMiami2.exe` and the same co-op build (`__VERSION__`).
- **Enemies do not match between peers:**
  - Update every peer to `__VERSION__`; older builds use an incompatible protocol.
"""

LICENSES_TXT = """Hotline Miami 2 Co-op Mod __VERSION__ - Third-Party Licenses & Notices
=======================================================================

This mod does NOT include any Hotline Miami 2 executables, WAD archives,
sprites, audio, or copyrighted game assets. Original character sprites are
loaded at runtime from the user's own local installation of Hotline Miami 2.

Included Open-Source Libraries (linked into winmm.dll):
1. Dear ImGui (MIT License) - https://github.com/ocornut/imgui
2. MinHook (BSD 2-Clause License) - https://github.com/TsudaKageyu/minhook
"""


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def subst(text: str) -> str:
    return text.replace("__VERSION__", MOD_VERSION).replace("__PROTO__", str(NET_PROTO))


def ensure_build() -> None:
    if WINMM.exists():
        return
    cmake = shutil.which("cmake") or r"C:\Program Files\CMake\bin\cmake.exe"
    print("Building Win32 Release...")
    subprocess.check_call([cmake, "-S", str(ROOT), "-B", str(BUILD_DIR),
                           "-G", "Visual Studio 17 2022", "-A", "Win32"])
    subprocess.check_call([cmake, "--build", str(BUILD_DIR), "--config", "Release", "--parallel", "4"])


def verify_dll(path: Path) -> None:
    data = path.read_bytes()
    if data[:2] != b"MZ":
        raise SystemExit(f"{path} is not a PE file")
    pe = int.from_bytes(data[0x3C:0x40], "little")
    if data[pe:pe + 4] != b"PE\0\0":
        raise SystemExit(f"{path} has no PE header")
    machine = int.from_bytes(data[pe + 4:pe + 6], "little")
    if machine != 0x14C:
        raise SystemExit(f"{path} is not x86 (machine=0x{machine:04X})")


def main() -> None:
    ensure_build()
    verify_dll(WINMM)

    if DIST.exists():
        shutil.rmtree(DIST)
    DIST.mkdir(parents=True, exist_ok=True)

    shutil.copy2(WINMM, DIST / "winmm.dll")
    (DIST / "install.bat").write_text(subst(INSTALL_BAT), encoding="utf-8-sig", newline="\r\n")
    (DIST / "uninstall.bat").write_text(subst(UNINSTALL_BAT), encoding="utf-8-sig", newline="\r\n")
    (DIST / "README_RU.txt").write_text(subst(README_RU), encoding="utf-8-sig", newline="\r\n")
    (DIST / "README_EN.txt").write_text(subst(README_EN), encoding="utf-8-sig", newline="\r\n")
    (DIST / "INSTALLATION.md").write_text(subst(INSTALLATION_MD), encoding="utf-8")
    (DIST / "HOST_GUIDE.md").write_text(subst(HOST_GUIDE_MD), encoding="utf-8")
    (DIST / "JOIN_GUIDE.md").write_text(subst(JOIN_GUIDE_MD), encoding="utf-8")
    (DIST / "TROUBLESHOOTING.md").write_text(subst(TROUBLESHOOTING_MD), encoding="utf-8")
    shutil.copy2(ROOT / "CHANGELOG.md", DIST / "CHANGELOG.md")
    (DIST / "LICENSES_AND_NOTICES.txt").write_text(subst(LICENSES_TXT), encoding="utf-8")

    dll_sha = sha256_file(DIST / "winmm.dll")
    manifest = (
        "HM2 Co-op release manifest\n"
        f"version={MOD_VERSION}\n"
        f"protocol={NET_PROTO}\n"
        f"winmm.dll.sha256={dll_sha}\n"
        f"winmm.dll.bytes={(DIST / 'winmm.dll').stat().st_size}\n"
        f"built_utc={datetime.datetime.now(datetime.timezone.utc).isoformat(timespec='seconds')}\n"
        "contains_game_files=false\n"
        "architecture=x86\n"
    )
    (DIST / "release-manifest.txt").write_text(manifest, encoding="utf-8")

    sums = []
    for f in sorted(DIST.iterdir()):
        if f.is_file() and f.name != "SHA256SUMS.txt":
            sums.append(f"{sha256_file(f)}  {f.name}")
    (DIST / "SHA256SUMS.txt").write_text("\n".join(sums) + "\n", encoding="utf-8")

    if ZIP_PATH.exists():
        ZIP_PATH.unlink()
    with zipfile.ZipFile(ZIP_PATH, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for f in sorted(DIST.iterdir()):
            if f.is_file() and f.suffix.lower() not in (".exe", ".wad"):
                zf.write(f, arcname=f"HM2-Coop-v{MOD_VERSION}/{f.name}")

    print(f"Version:      {MOD_VERSION} (protocol v{NET_PROTO})")
    print(f"Release folder: {DIST}")
    print(f"Release ZIP:    {ZIP_PATH} ({ZIP_PATH.stat().st_size} bytes)")
    print(f"winmm.dll sha256: {dll_sha}")


if __name__ == "__main__":
    main()
