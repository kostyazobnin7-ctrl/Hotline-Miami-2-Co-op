# Hotline Miami 2: Wrong Number — Co-op Mod v1.0 — Final Release Report

## 1. Summary
- **Release Package:** `dist/HM2-Coop-v1.0.zip` (465,217 bytes, SHA-256 verified via `SHA256SUMS.txt`)
- **Target Game Build:** `HotlineMiami2.exe` (Steam 32-bit x86, CRC32 `0x78060780`)
- **Copyright Compliance:** No game executables, `.wad` archives, or original sprite assets are distributed; original character sprites are loaded at runtime from the user's own local `hlm2_data_desktop.wad`.

---

## 2. Verified Features

### VERIFIED IN GAME (Actual HM2 Processes & Screenshots)
- **WinMM Proxy Loader & Diagnostics:** 192 exported `winmm.dll` trampolines, EXE CRC32 check (`0x78060780`), thread-safe `coop.log`, SEH `coop_crash_log.txt` (`crash: False` across all live runs).
- **Native Main Menu Integration (`16-main-menu-coop-entry.png` – `19-character-selection.png`):**
  - `CO-OP [C]` entry directly on the original HM2 main menu (`Room=0` after `265`).
  - `MAIN CO-OP MENU`, `JOIN GAME`, `FOUR-PLAYER LOBBY`, `CHARACTER SELECT`, `SETTINGS`.
  - Developer diagnostic overlay preserved on `F8`.
- **Original HM2 Character Rendering (`13-original-sprites-2p.png` – `15-original-sprites-animation.png`, `18-four-player-lobby.png`):**
  - Direct `AGAR` WAD + `AGTEXTUREPACKER` `.meta` decoding (`Jacket`, `PigButcher`, `Tiger`, `Bear`).
  - Two-layer animated rendering (original legs + torso) with facing direction and movement state.
  - Distinct synchronized masks per player in 4-player lobby (`P1: Jacket`, `P2: PigButcher`, `P3: Tiger`, `P4: Bear`).
- **Two-Player & Four-Player Movement & Interpolation (`03`–`05`, `10`, `14`):** smooth linear interpolation (`RemoteInterpolator`), RTT tracking, 4-player simultaneous presence in `Room=2`.
- **RoomFlow Synchronization:** `RoomManager::Step` (`RVA 0xECD610`) hook synchronizing `384 -> 118 -> 7 -> 2` across all clients.
- **Door Synchronization (`11-m11-door-test.png`, `12-m11-door-synced-client.png`):** real physical door interaction at `(192.0, 452.0)` (`InstanceState +0xF8`, `ang=32.5..38.2`) synced to all clients (~28 ms).
- **Pause & Level Restart:** `StoryEvent::PauseState` (`Escape`) and `StoryEvent::LevelRestart` verified across live host/client processes.
- **Isolated Cooperative Save (`coop_progress.dat`):** automatic original save backup (`coop_backups/`) and chunked `SaveSync`/`SaveAck` transfer without modifying original game saves.

### UNIT TESTED (`hm2_net_test.exe` — All 8 Checks PASS)
- `Connected: OK`
- `Lobby Ready: OK, Start: OK`
- `World Sync (RoomFlow/Doors/StoryEvent): OK`
- `4-Player & LobbyFull check: OK`
- `Stability (Malformed/Disconnect/Reconnect): OK`
- `SaveSync / SaveAck (multi-chunk): OK`
- `Character Mask Sync (4P): OK`
- `Reject check: OK`

---

## 3. Failed Tests / Untested Areas
- **Separate Physical PCs over Public Internet:** Only local loopback (`127.0.0.1`) multi-instance tests were executed on this machine. Internet play requires a virtual LAN tool (**Radmin VPN** / **ZeroTier**) or router UDP port forwarding (`47800`) and has not been tested across separate physical PCs here.
- **Full Combat Act Completion & Enemy AI Replication:** Door physics, pause, restart, and room transitions were verified in `Room=2`, but full combat level completion from start to finish with enemy AI/weapon synchronization is not implemented in `v1.0`.

---

## 4. Exact Installation Procedure (For Users)
1. Extract `HM2-Coop-v1.0.zip` to a folder.
2. Run `install.bat` (auto-detects Steam HM2 or prompts for path; backs up any existing `winmm.dll`; verifies `HotlineMiami2.exe` and `hlm2_data_desktop.wad`).
3. Launch Hotline Miami 2 normally via Steam.
4. To uninstall, run `uninstall.bat` (removes `winmm.dll`, restores backup if any, preserves original game files and saves).

---

## 5. Exact Connection Procedure
1. **Host:** Main Menu -> `CO-OP [C]` -> `HOST GAME` (opens 4-Player Lobby on UDP `47800`). Share LAN or Radmin VPN / ZeroTier IP with friends.
2. **Friends (Clients):** Main Menu -> `CO-OP [C]` -> `JOIN GAME` -> enter Nickname, Host IP, Port `47800` -> `CONNECT TO HOST`.
3. Choose masks in `CHARACTER SELECT`, clients click `SET READY`, host clicks `START SESSION`.
