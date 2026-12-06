"""Package Hotline Miami 2 Co-op Mod v1.0 public release into dist/HM2-Coop-v1.0.zip."""
import hashlib
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DIST = ROOT / "dist" / "HM2-Coop-v1.0"
ZIP_PATH = ROOT / "dist" / "HM2-Coop-v1.0.zip"
WINMM = ROOT / "build_x86" / "Release" / "winmm.dll"

INSTALL_BAT = r"""@echo off
chcp 65001 >nul
setlocal EnableDelayedExpansion
title Hotline Miami 2 Co-op v1.0 - Installer

echo ============================================================
echo   Hotline Miami 2: Wrong Number - Co-op Mod v1.0 Installer
echo ============================================================
echo.

set "SRC_DLL=%~dp0winmm.dll"
if not exist "%SRC_DLL%" (
    echo [ERROR] winmm.dll not found next to install.bat!
    echo Extract the entire HM2-Coop-v1.0.zip archive first.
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
echo [SUCCESS] HM2 Co-op v1.0 installed successfully!
echo Launch Hotline Miami 2 normally via Steam.
echo In the main menu, click "CO-OP [C]" (or press C / Tab). Press F8 for debug info.
echo.
pause
exit /b 0
"""

UNINSTALL_BAT = r"""@echo off
chcp 65001 >nul
setlocal EnableDelayedExpansion
title Hotline Miami 2 Co-op v1.0 - Uninstaller

echo ============================================================
echo   Hotline Miami 2 Co-op Mod v1.0 - Uninstaller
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

README_RU = """Hotline Miami 2: Wrong Number — Кооперативный мод (v1.0)
=========================================================

ПОШАГОВАЯ ИНСТРУКЦИЯ ДЛЯ НАЧИНАЮЩИХ
------------------------------------
1. Распакуйте весь ZIP-архив в любую пустую папку (НЕ запускайте install.bat прямо из архива!).
2. Запустите файл install.bat.
   - Установщик сам найдёт вашу папку Hotline Miami 2 в Steam (или попросит указать путь вручную).
   - Оригинальные файлы игры и ваши сохранения НЕ изменяются!
3. Запустите Hotline Miami 2 через Steam как обычно.
4. В главном меню игры (под пунктом QUIT GAME) появится кнопка "CO-OP [C]".
   Нажмите на неё мышкой или нажмите клавишу C / Tab.

КАК ИГРАТЬ С ДРУЗЬЯМИ (до 4 игроков)
------------------------------------
- Для игры по локальной сети (LAN) или через интернет (Radmin VPN / ZeroTier):
  1) Один игрок (Хост) выбирает: CO-OP -> HOST GAME.
  2) Остальные игроки выбирают: CO-OP -> JOIN GAME, вводят IP-адрес хоста
     (например, IP из Radmin VPN / ZeroTier), порт 47800 и нажимают CONNECT.
  3) В лобби можно выбрать персонажа (Jacket, PigButcher, Tiger, Bear) через CHARACTER SELECT.
  4) Клиенты нажимают SET READY, после чего Хост нажимает START SESSION.
- Диагностика: клавиша F8 открывает/скрывает техническое окно.

УДАЛЕНИЕ МОДА
-------------
Запустите uninstall.bat — он удалит только winmm.dll и восстановит исходное состояние.
"""

README_EN = """Hotline Miami 2: Wrong Number — Co-op Mod (v1.0)
==================================================

Quick Start:
1. Extract the entire ZIP archive to a folder.
2. Run install.bat (auto-detects your Steam HM2 folder or asks for the path).
3. Launch Hotline Miami 2 normally via Steam.
4. Click "CO-OP [C]" (or press C / Tab) in the original main menu.
5. Host: CO-OP -> HOST GAME. Friends: CO-OP -> JOIN GAME -> enter Host IP & port 47800.
6. Press F8 anytime to toggle the diagnostic overlay.

Uninstall:
Run uninstall.bat to remove winmm.dll safely without touching original game files or saves.
"""

INSTALLATION_MD = """# Installation Guide (HM2 Co-op v1.0)

1. Extract `HM2-Coop-v1.0.zip` to a temporary folder.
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
"""

JOIN_GUIDE_MD = """# Join Guide

1. Ensure you have the exact same game version (`HotlineMiami2.exe` Steam build, CRC32 `0x78060780`) and mod version (`1.0.0`) as the host.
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
  - All players must use the same Steam version of `HotlineMiami2.exe` and `HM2 Co-op v1.0`.
"""

LICENSES_TXT = """Hotline Miami 2 Co-op Mod v1.0 - Third-Party Licenses & Notices
================================================================

This mod does NOT include any Hotline Miami 2 executables, WAD archives,
sprites, audio, or copyrighted game assets. Original character sprites are
loaded at runtime from the user's own local installation of Hotline Miami 2.

Included Open-Source Libraries:
1. Dear ImGui (MIT License) - https://github.com/ocornut/imgui
2. MinHook (BSD 2-Clause License) - https://github.com/TsudaKageyu/minhook
"""


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    if not WINMM.exists():
        subprocess.check_call([sys.executable, str(ROOT / "tools" / "build.py")])

    if DIST.exists():
        shutil.rmtree(DIST)
    DIST.mkdir(parents=True, exist_ok=True)

    shutil.copy2(WINMM, DIST / "winmm.dll")
    (DIST / "install.bat").write_text(INSTALL_BAT, encoding="utf-8")
    (DIST / "uninstall.bat").write_text(UNINSTALL_BAT, encoding="utf-8")
    (DIST / "README_RU.txt").write_text(README_RU, encoding="utf-8")
    (DIST / "README_EN.txt").write_text(README_EN, encoding="utf-8")
    (DIST / "INSTALLATION.md").write_text(INSTALLATION_MD, encoding="utf-8")
    (DIST / "HOST_GUIDE.md").write_text(HOST_GUIDE_MD, encoding="utf-8")
    (DIST / "JOIN_GUIDE.md").write_text(JOIN_GUIDE_MD, encoding="utf-8")
    (DIST / "TROUBLESHOOTING.md").write_text(TROUBLESHOOTING_MD, encoding="utf-8")
    shutil.copy2(ROOT / "CHANGELOG.md", DIST / "CHANGELOG.md")
    (DIST / "LICENSES_AND_NOTICES.txt").write_text(LICENSES_TXT, encoding="utf-8")

    sums = []
    for f in sorted(DIST.iterdir()):
        if f.is_file():
            sums.append(f"{sha256_file(f)}  {f.name}")
    (DIST / "SHA256SUMS.txt").write_text("\n".join(sums) + "\n", encoding="utf-8")

    if ZIP_PATH.exists():
        ZIP_PATH.unlink()
    with zipfile.ZipFile(ZIP_PATH, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for f in sorted(DIST.iterdir()):
            if f.is_file():
                zf.write(f, arcname=f"HM2-Coop-v1.0/{f.name}")

    print(f"Release folder: {DIST}")
    print(f"Release ZIP:    {ZIP_PATH} ({ZIP_PATH.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
