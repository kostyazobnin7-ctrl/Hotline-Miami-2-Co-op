# Changelog

## 1.1.0 development (unreleased)

### 1.1.0-dev.4

- **Host-authoritative combat enemy sync** (protocol **v4**, `NET_PROTO_VERSION = 4`): `EnemySync` (`MsgType = 18`) broadcasts up to 24 active combat enemies (`parent_index == 1337`) at 10 Hz with `instance_id`, `object_index`, `x`, `y`, `angle`; clients validate host endpoint, room, count, finite coordinates and monotonic `seq`, then apply positions/angles to local instances by `instance_id` (fallback: same object within 48 px).
- **Client combat reports**: `CombatEvent` (`MsgType = 19`, client → host) carries `Kill` when a host-listed enemy disappears near the local player (110 px). The client retries every 160 ms for up to 3 s until a fresh host snapshot omits that enemy; the host validates sender/room and deactivates the enemy (`+0xD4`). If a fresh snapshot omits a local enemy, the client deactivates its local copy (`Client suppressed`). `Hit`/`Knockout` are reserved; only enemy position/angle and disappearance are synchronized.
- **QA additions**: `enemies`, `deact`, `forcefocus`, `clickat`, `wheel`, `rclick*`, `mclick*`; `status` now includes `esync` snapshot count, focus diagnostics and raw-input counters.
- **Tests**: new `enemy_sync` CTest (snapshot delivery/validation, 4-peer fan-out, direction checks, `CombatEvent` validation, `RoomFlow` suppression in `NativeMenu`); CTest suite is now **14 targets**, all passing.
- **Live dual-process verification** (Sandboxie `HM2Host` + `HM2Client`, `Continue` plan, `-coop_localhost`): host drove `RoomFlow` `384 → 0 → 118 → 7 → 2`; client applied host snapshot `1/1`; client `SPACE` kill reported to host (`Host applied client event kind=3 ... deactivated=1`, snapshot `0/0`); host kill propagated to client (`Client suppressed enemy=100141 obj=41`, snapshot `0/0`, both `Enemies active=0`). Logs: `work/qa/out/s30*.log`, `s31*.log`; `s30b` repeated the client-kill path on the final protocol-v4 DLL. Details: [docs/DEV4.md](docs/DEV4.md).
- **Live 4-process combat check (`s40b`)**: Host + Client + P3 + P4 in Sandboxie (`HM2P3`/`HM2P4` boxes added via `SbieIni.exe`); all four `peers=4`, all three clients applied host `EnemySync` `1/1`; `Client` killed the tutorial enemy with `SPACE`, host logged `deactivated=1`, `P3` and `P4` logged `Client suppressed enemy=100141 obj=41`, then all saw `0/0` and `Enemies active=0`.
- **Broadened enemy/door families (`s125`–`s132`)**: `include/game/enemy_filter.hpp` (`par=50/1337/2309/...`) and `include/game/door_filter.hpp`; `obj=2300` renamed to `player_ghost_*` (camera-center ghost, not cursor). CTest `enemy_sync` adds 28 enemy-filter and 11 door-filter cases; suite 14/14.
- **Live room 2/8 checks (`s125`, `s126b`)**: 4-process run `peers=4`, client applied `3/3` room-2 enemies and suppressed `obj=41/42/40` on host kills; 2-process run synced door `(192,452)` (`ang=38.2`), host reached room 8 and the bedroom (`Enemies active=3`: `obj=125 par=1337`, `obj=126 par=50`, `obj=233 par=50`), `aimenemy 125` + `clicktap` killed the girl (`Enemies active=2`).
- **Client RoomFlow override crash + fix**: forcing room 8 while the client has an active local player in room 2 crashed `HotlineMiami2.exe+0x15192f` (`0xC0000005`, GML variant copy) even with `syncmask 15` (all client enemy/door writes off). `on_room_pre_step` now defers `RoomFlow` overrides while the local player is active in the current room (`Client deferred RoomFlow: 2 -> 8 ...`); front-end overrides (`0->118`, `118->7`) still apply. QA op `syncmask <mask>` added (`bit4` = ignore RoomFlow, `bit5` = force override). Verified `s132`: client stays alive in room 2, host final `peers=2`, no crash. Details: [docs/DEV4.md](docs/DEV4.md).
- **QA mouse/aim in Sandboxie**: new ops `wakewindow` (posted activation messages, `focus=1 fg=0`), `cursorat x y`, `sdlclickat`/`sdlmousemove_at`/`sdlmousemove`/`sdlclicktap*`; QA autotest bypasses the focus gate in `refresh_input_capture`. Raw menu clicks now activate `CONTINUE` (`0 → 118`); in room 2 raw RMB picks up the hammer, LMB strikes and RMB throws it; relative raw `mousemove dx dy` moves the in-game aim cursor (`obj=38`, ≈ `0.577`/`0.562` world px per unit after the first event, base `(132.1,112.5)`), `mousemove 416 113` aims exactly at `(371.7,175.8)`. Logs `work/qa/out/s36*.log`, `s43*.log`–`s48*.log`.
- **Release packaging**: `tools/release.py` now derives version/protocol from `include/core/version.hpp`, builds from `build_dev2/Release/winmm.dll`, verifies x86 PE, emits `dist/HM2-Coop-v1.1.0-dev.4.zip` with installer/uninstaller/guides/manifest/SHA256SUMS, and never packages `.exe`/`.wad`.
- **QA additions (`s123`–`s132`)**: `winclick`, `sdlmclickat`, cursor sampling in `status` (`cursor_found/player_ghost_found`), `syncmask <mask>`.
- Still missing: damage/weapons/knockdown/corpse replication (host-killed enemy only disappears on clients), client combat in room 8 (natural room-2 exit locks after suppression; override deferred), campaign triggers/dialogs/`LevelComplete`, full campaign playthrough, physical mouse/keyboard and real multi-PC tests.

### 1.1.0-dev.3

- Added opt-in QA script driver (`-coop_script <file>`): synthetic keys/mouse/click, frame and room waits, `walkto` autopilot, world dump and raw GML `InstanceState` slot dump (`state`, `stateall`). Inactive without the flag; used to drive live Sandboxie instances through the native menu (`386 → 265 → 0 → 118 → 7 → 2`) and finish the first tutorial encounter (`obj 41 → 78 → 51/52`). See [docs/DEV3.md](docs/DEV3.md).
- Added acked control queue for `RoomFlow`/`StoryEvent` (retry 150 ms, up to 128 commands, `ControlAck` = 17), host-authoritative door ownership, localhost-only UDP policy (`-coop_localhost`, port 1024–65527) and client-side tutorial assist (synthetic `SPACE` within 27 px of the stunned enemy when the partner has finished the encounter).
- Protocol version bumped to **3**; all peers must run the same build. CTest suite now has 13 targets (`network`, `two_process_net`, `two_process_net_loss`, `four_process_net`, `localhost_mode`, `tutorial_combat`, ...).
- Combat sync (enemies, damage, weapons, deaths) and campaign triggers are still not implemented; dev.3 is a development build, not a release.

### Earlier 1.1.0 development notes

- Preserved the original room-step return contract and guarded both room-state writes before applying a transition; added standalone coverage for accepted and skipped overrides (`0ff52dd`, `94e08a7`).
- Added diagnostics around applied client room transitions (`29f23f2`). This is observability, not a confirmed campaign-start fix.
- Added guarded dual-instance staging and reporting for save routing and launch blockers (`983d7c9`, `a25c135`). Staging is not evidence that Steam supports a second local instance or that separate executable folders isolate saves.
- Host now stays out of the lobby on a bind failure; both Host and Join show startup failures. The port range is restricted to 1024–65527 so all eight client fallback ports fit, and Settings warns that co-op progress is shared within a Windows identity (`fd2b52e`). Compiled; existing standalone input-gate test passed. Real in-game UI behavior was not verified.
- Standalone input, room-step and networking tests do not qualify as live 2/3/4-player campaign acceptance. No 1.1 release is claimed; see [ROADMAP.md](ROADMAP.md) for gates and remaining work.
- Removed the inactive level selector. The lobby now requires at least one remote player and all occupied remote slots Ready before start; readiness is not campaign verification (`bc38200`). Win32 build and two standalone tests passed; real game not tested.
- The lobby no longer guesses remote character choices; the local picker is unchanged. The lobby protocol does not carry the selected character, so remote choice synchronization remains pending (`b5b7c6b`). Win32 Release and two existing standalone tests passed; real game not tested.
- The local picker now distinguishes Auto from explicit choice and can reset to Auto (`0e637f1`). No wire changes; remote synchronization is still pending. Win32 Release and two existing standalone tests passed; real game not tested.
- Lobby protocol v2 now synchronizes actual mask choices (`a3e23bc`). Win32 Release and three standalone tests passed (`lobby_mask`, `input_gate`, `room_step_contract`). Loopback covers choice changes, Ready preservation, graceful reconnect, and Auto reset. Update all peers: v1/v2 are incompatible by design; mixed builds, abrupt reconnect, delayed updates, and the real game were not tested.
- Extended standalone lobby loopback to simulate silence and manually reconnect on the same local UDP port (`3c3a1df`); verifies slot, Ready and mask reset followed by the new selection. Three targeted tests passed five runs each. This is not a real process-termination or game test.
- Added opt-in staged Host/Client paths for mod progress and mod-only backups (`470919b`). Invalid opt-in disables persistence instead of falling back to Documents. Win32 Release built; four targeted tests passed three runs each. `instance_save` checked separate synthetic role fixtures, hard-link rejection and an untouched synthetic vanilla-save sentinel; real gameplay was not tested. No isolation for the game's `savedata.vfs` or Steam Cloud is provided.

## 1.0.0 (Public Friends Release — Milestones 1–14)

### Добавлено (Milestone 14)
- **Исправлена синхронизация масок в 4-Player Lobby:** все 4 слота корректно отображают индивидуальные маски (`P1: Jacket`, `P2: PigButcher`, `P3: Tiger`, `P4: Bear`, скриншот `18-four-player-lobby.png`).
- **Публичный пакет `dist/HM2-Coop-v1.0.zip`:** умный установщик/деинсталлятор (`install.bat`, `uninstall.bat`) с автопоиском HM2, бэкапом конфликтующих DLL и проверкой файлов, полная документация (`README_RU.txt`, `README_EN.txt`, `INSTALLATION.md`, `HOST_GUIDE.md`, `JOIN_GUIDE.md`, `TROUBLESHOOTING.md`, `LICENSES_AND_NOTICES.txt`, `SHA256SUMS.txt`) и `FINAL_RELEASE_REPORT.md`.

### Добавлено (Milestone 13 — Native Main Menu Integration)
- **Интеграция в главное меню HM2 (`src/ui/overlay.cpp`, `src/core/mod_main.cpp`):** добавлен пункт `CO-OP [C]` прямо в оригинальное главное меню (`Room=0` после `265`), с блокировкой игрового ввода (`GetRawInputData`/`WndProc`) при открытии кооперативных экранов.
- **Кооперативные экраны в стиле HM2:** `MAIN CO-OP MENU`, `JOIN GAME`, `FOUR-PLAYER LOBBY` (4 слота с оригинальными спрайтами, пингом, масками, статусами и выбором уровня), `CHARACTER SELECT` (превью `Jacket`, `PigButcher`, `Tiger`, `Bear`), `SETTINGS`; сохранено меню разработчика по `F8`.
- **Визуальное подтверждение:** сняты скриншоты `16-main-menu-coop-entry.png` – `19-character-selection.png` на живых процессах `HotlineMiami2.exe`.

### Добавлено (Milestone 12 — Original HM2 Character Rendering)
- **Декодер `AGAR` WAD и `AGTEXTUREPACKER` `.meta` (`src/game/wad_sprites.cpp`):** чтение оригинальных PNG-атласов и UV-координат кадров напрямую из `hlm2_data_desktop.wad` (read-only) через Windows WIC в DX9Ex-текстуры (`D3DPOOL_SYSTEMMEM -> D3DPOOL_DEFAULT`).
- **Оригинальные персонажи (`Jacket`, `PigButcher`, `Tiger`, `Bear`):** двухслойный рендер (оригинальные анимированные ноги + торс с поворотом), синхронизация выбора персонажа (`Character: <Name> (Cycle)` в `F8` меню), взгляда (по курсору `obj=38`) и состояния движения (`flags & 8`).
- **Живой 4-player тест (`task-1085`):** подтверждена загрузка `4/4` атласов на всех 4 процессах, синхронный рендер в `Room=2` и синхронизация двери `(192, 452)` (`ang=32.5`) на всех 4 клиентах; сняты скриншоты `13`–`15`.

### Добавлено (Milestone 11)
- **Реальная физика и синхронизация дверей (`src/game/hm2_state.cpp`):** найдено точное смещение `image_angle` в `InstanceState` (`0x28 + 13 * 16`); реализованы `read_gml_real`/`write_gml_real` и подтверждена синхронизация двери `(192, 452)` в `Room=2` (`ang=38.2`, 28 мс).
- **Release Candidate `v0.1.0-rc1` (`include/core/version.hpp`, `tools/release.py`):** собран пакет `dist/hm2-coop-v0.1.0-rc1`, проверены установка, запуск и удаление, подтверждена запись/чтение `coop_progress.dat` (`room_id=2, seq=5`).

### Добавлено (Milestones 4–7)
- **Визуальные доказательства (Milestone 4):** подтверждены скриншоты `03-player-detection.png`, `04-remote-player-rendered.png`, `05-movement-synchronization.png` из реального игрового мира (`Room=2`).
- **Лобби-протокол и UI (`src/net/net_session.cpp`, `src/ui/overlay.cpp`):** добавлены пакеты `LobbyState`, `Ready`, `Start`; расширено окно лобби `F8` (`490x340`) с кнопками `Set Ready` и `Start Session`, статусами `[HOST]`/`[READY]`/`[WAIT]`.
- **Синхронизация комнат (`RoomFlow`, Milestone 5):** перехват `RoomManager::Step` (`RVA 0xECD610`), безопасное переключение комнат в игровом потоке (`384 -> 118 -> 7 -> ...`) без крашей.
- **Синхронизация дверей и событий (`Doors`, `StoryEvent`):** идентификация объектов дверей (`obj=25`, `par=25`) в `World`, синхронизация угла по `(x, y)` и передача `StoryEvent` (пауза/рестарт/диалог).
- **4 игрока, сохранения и релиз (`src/persist/save_sync.cpp`, `tools/release.py`):** уникальные цвета 4 игроков, тест 4-player + `LobbyFull`, автоматический бэкап сохранений в `Documents\My Games\HotlineMiami2\coop_backups`, сборка дистрибутива в `dist/hm2-coop-v0.1.0`.
- **Milestone 8–10 (Integration, Animated Characters, 4P Gameplay & SaveSync):**
  - Анимированный многослойный рендер удалённых игроков (шагающие ноги, плечи, маска, цвета P1–P4).
  - Живой тест 4 реальных процессов в одной комнате `Room=2` (`10-m10-four-players-in-game.png`).
  - Синхронизация `PauseState` (`Escape`), `LevelRestart` и многочанковый `SaveSync`/`SaveAck` в изолированный профиль `coop_progress.dat` с кнопкой `Resume Saved Room`.

### Добавлено
- **Сборка и структура (`tools/build.py`, `CMakeLists.txt`):** модульная архитектура (`core`, `loader`, `game`, `net`, `ui`, `diag`), статическая линковка CRT (`/MT`) для x86 MSVC.
- **Сетевой модуль (`src/net/`):** неблокирующий Winsock2 UDP транспорт, протокол `HM2C` (`HELLO`, `WELCOME`, `REJECT`, `PING`, `PONG`, `LEAVE`, `PLAYER_STATE`), сглаженный RTT, проверка версии протокола и `EXE CRC32`.
- **Автотест сети (`tests/net_test_app.cpp`):** проверка подключения, обмена координатами и отклонения при несовпадении `EXE CRC32`.
- **Прокси-загрузчик (`src/loader/winmm_proxy.cpp`, `tools/gen_winmm_proxy.py`):** полный прокси всех 192 экспортов `SysWOW64\winmm.dll` через naked `jmp`-трамплины без изменения оригинальных файлов игры.
- **Диагностика (`src/diag/`):** потокобезопасный `coop.log` с кольцевым буфером последних логов/пакетов и SEH-обработчик критических сбоев (`coop_crash_log.txt`).
- **Рендер-хук и UI (`src/core/mod_main.cpp`, `src/ui/overlay.cpp`):** перехват `Direct3DCreate9Ex -> IDirect3D9Ex::CreateDeviceEx -> IDirect3DDevice9::EndScene/Reset` с помощью MinHook, встроенный оверлей Dear ImGui (клавиша `F8`).
- **Интеграция с HM2 (`src/game/hm2_state.cpp`):** чтение `RoomManager` (`RVA 0x15BA374`), текущего `room_id` (`RVA 0x15B98D4`), `View0`, обход интрузивного списка `World` (`RVA 0x15B9870`, `+0xFA8`/`+0xFAC`/`+0xD8`), чтение координат `RoomInstance` (`+0x60`/`+0x68`) и `InstanceState` (`sprite_index` `+0x1A8`, `image_index` `+0x1C8`, `direction` `+0x28+9*16`).
- **Интерполяция и мировой рендер (`src/synchronization/interpolator.cpp`, `src/ui/overlay.cpp`):** буфер снапшотов с плавной линейной интерполяцией (`RemoteInterpolator`), отправка `PlayerStatePayload` и отрисовка маркера удалённого игрока в мировых координатах (`View0`) поверх игры.
- **Визуальные доказательства:** добавлены реальные DX9-скриншоты `artifacts/screenshots/01-mod-loaded.png` и `02-multiplayer-connected.png`.
- **Тестовый стенд (`tools/stand.py`):** изолированный запуск 2+ экземпляров `HotlineMiami2.exe` с `steam_appid.txt` и CLI-флагами `-coop_host` / `-coop_join`.
