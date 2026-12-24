# HM2 Co-op 1.1 roadmap

Development, not release-ready. The order below is a release gate, not a claim that the stages passed. Historical milestones remain in [docs/ROADMAP.md](docs/ROADMAP.md).

| Stage | Implemented or documented | Remaining evidence |
| --- | --- | --- |
| A. UI | Overlay, local character picker and sprite rendering; Host/Join report startup failures (`fd2b52e`). Auto/manual choice and reset are distinct (`0e637f1`). Lobby protocol v2 carries actual mask choice (`a3e23bc`). | Verify menu behavior and Jacket/Martin as distinct selectable, rendered characters in game. |
| B. Lobby/network | Standalone loopback covers normal connection, lobby messages and state exchange; a bind failure no longer takes the host to the lobby (`fd2b52e`). | Verify real lobby Ready/Start, 2/3/4 slots, and ordinary disconnect/rejoin using legitimate Steam sessions. |
| C. Gameplay | Client input gate, tracked button releases and focus-loss handling; standalone position, door and story synchronization checks; host-authoritative `EnemySync` for the expanded active enemy families (`enemy_filter.hpp`: par 50/1337/2309/…) plus retried client `CombatEvent` kill reports; live two-process (`s30`/`s31`, `s126b`) and four-process Sandboxie (`s40b`, `s125`) checks in tutorial room 2 (`3/3` applied, client kill ⇄ host deactivation, host kill → client suppression, `peers=4`); host-side room 8 bedroom (`s126b`: 3 active enemies, `obj=125` killed, 2 left); **two-process first combat scene room 11 (`s165`: `peers=2`, 7 active enemies, client `EnemySync applied 7/7 room=11`)**; synthetic mouse menu navigation, hammer pickup/strike/throw and aim-cursor control in Sandboxie (`s43`–`s48`). | Verify physical keyboard/mouse and Alt+Tab/focus changes; complete a combat level with real kills, damage/weapons/corpses and player death/restart; client-side room 8 and natural room-2 exit are still unverified. |
| D. Campaign | Client `RoomFlow` policy (`include/core/room_flow_policy.hpp`): only the front-end Continue chain `0 → 118 → 7` is forced when no local player is active; all other room loads are deferred (`native entry required` / `local player active`). Live dual-process runs: Continue `384 → 0 → 118 → 7 → 2` (`s130`), deferral `2 → 8` (`s132`, client survives), NEW GAME `0 → 82 → 15 → 5 → 11` with native client entry (`s165`); room 15 exit trigger and title room 5 → mission room 11 mapped (`s157`–`s163`); tutorial room 2 walked to the north hammer area (`s42`–`s48`). | Synchronize campaign triggers/dialogs/`LevelComplete` and finish room 11 (and later chapters) on 2, 3 and 4 peers. Forced-load crashes (`2→8`, `0→82`, both GML Variant copy) are deferred, not root-caused; client currently must perform native menu/trigger steps itself. |
| E. Settings | Validated port range (`fd2b52e`). Explicit `-coop_instance_saves` in a valid staged run separates Host/Client mod progress and mod-only backups; invalid opt-in disables mod persistence (`470919b`). Without opt-in, legacy mod saves remain shared within one Windows identity. | Vanilla `savedata.vfs` and Steam Cloud are **not** isolated. Verify distinct Windows Documents/AppData/Steam userdata and independently entitled Steam copies before launching. Test save round-trip/resume only with disposable slots. |
| F. Regression and release | Win32 builds; CTest **15/15** (incl. `enemy_sync`, RoomFlow policy assertions, Room HUD hints, late-join replay) and Python unittest **27 OK** (campaign log envelope + handoff); GitHub Actions workflow `.github/workflows/build.yml`; versioned `tools/release.py` packaging for `1.1.0-dev.4` with manifest/SHA256SUMS and no game files; historical diagnostics/reports. | Complete the live matrix below, record evidence, bump version and rebuild the package, then accept a release build. Workshop and custom maps are outside this release gate. |

## Статус 1.1.0-dev.4 (23 декабря 2026)

- Протокол обновлён до **HM2C v4**: добавлены `EnemySync` (хост → клиенты, 10 Гц, до 24 активных врагов: позиция/угол) и `CombatEvent` (клиент → хост, `Kill` с повтором 160 мс до 3 с). CTest — **14/14**, включая `enemy_sync`.
- Живой двухпроцессный прогон в Sandboxie (`Continue`): хост провёл клиента `RoomFlow` `384 → 0 → 118 → 7 → 2`; убийство врага клиентом деактивировало врага на хосте (`deactivated=1`, снимки `0/0`), убийство хостом подавило локального врага у клиента (`Client suppressed`). См. [docs/DEV4.md](docs/DEV4.md).
- Живой 4-процессный прогон (`s40b`, Sandboxie `HM2Host`/`HM2Client`/`HM2P3`/`HM2P4`): все `peers=4`, клиенты применили `1/1`, убийство `Client` → хост `deactivated=1`, `P3` и `P4` — `Client suppressed`, далее у всех `0/0` и `Enemies active=0`.
- QA-мышь в Sandboxie (`s36`, `s43`–`s48`): `wakewindow` + `cursorat` + сырой клик активируют CONTINUE; в комнате 2 сырые RMB/LMB подбирают, бьют и метают молоток; относительный `mousemove` управляет прицелом (`obj=38`, `mousemove 416 113` → `(371.7,175.8)`).
- Упаковка: `python tools/release.py` собирает `dist/HM2-Coop-v1.1.0-dev.4.zip` из `build_dev2/Release/winmm.dll` с манифестом и `SHA256SUMS.txt`, без игровых файлов.
- Фильтры семейств врагов/дверей (`par=50/1337/...`) и комната 8 (24 декабря, `s125`–`s132`): клиент принимает `3/3` врагов в комнате 2 и подавляет `obj=41/42/40`; хост в спальне комнаты 8 видит 3 врагов (`obj=125 par=1337`, `obj=126 par=50`, `obj=233 par=50`) и убивает `obj=125`. Краш клиента при `RoomFlow` override `2 → 8` (`0xC0000005`, `+0x15192f`) воспроизведён и обойдён: override откладывается при активном локальном игроке (`s132`, клиент жив, `peers=2`); причина краша не установлена. CTest — 14/14.
- Открытые ворота: синхронизация урона/оружия/трупов, триггеры кампании и полное прохождение боевой главы, боевые комнаты с несколькими врагами, физический ввод на реальной машине, реальные разные ПК и потеря пакетов, изоляция штатных сохранений/Steam Cloud.

## Статус после входа в комнату 11 (24 декабря 2026, `s163`–`s165`)

- **Вход в кампанию:** NEW GAME `265 → 0 → 82 → 15`; комната 15 — управляемая сцена «Down Under» (16 `Enter` завершают диалог). Выход: гараж с цветным фургоном слева, изнутри гаража `(115,140)` → `walkto 85 140 90` → титульная комната 5 → боевая комната 11 (~4.5 с). Подробности: [docs/DEV4.md](docs/DEV4.md).
- **Политика RoomFlow:** форсированный `0 → 82` упал в `s164` так же, как `2 → 8` (`0xC0000005`, GML Variant copy). Теперь форсируется только `0 → 118 → 7`; остальные переходы клиент проходит сам (`native entry required` / `local player active`). `syncmask 32` — только для QA.
- **Живой 2P-прогон (`s165`):** Host и Client в Sandboxie оба прошли NEW GAME, встретились в комнате 15 (`peers=2`), оба дошли до комнаты 11; в комнате 11 у обоих `pos=(304,624)`, `Enemies active=7`, клиент принял `EnemySync applied 7/7 room=11`. Скриншот: [docs/screenshots/20-down-under-2p-room11.png](docs/screenshots/20-down-under-2p-room11.png). Это вход в первую боевую сцену и синхронизация состояния врагов, но **не** прохождение уровня.
- **Открытые ворота:** боевые эффекты (урон/оружие/труп/респавн), триггеры/диалоги/`LevelComplete`, полное прохождение room 11 и кампании, живая матрица 2/3/4, реальные ПК/потеря пакетов/физический ввод, изоляция `savedata.vfs`/Steam Cloud.
- **Тесты:** CTest 15/15, Python unittest 27 OK.

## Level Select: lobby plan, not direct chapter loading

The host now chooses **Continue / current room** (the legacy default) or **Pick in HM2 menu (manual)**. Clients see the plan read-only. Once a remote player is Ready the choice locks until all remotes are unready. Manual Start at the main menu closes the overlay without pressing Enter: the host must navigate HM2. There is no verified chapter-entry API, no chapter-to-room mapping, and no new RoomFlow or save operation. In-game navigation and campaign convergence still require live tests. F8 remains a network-only start.

The v2 lobby snapshot uses its former 16-bit reserved field (0 = default, 1 = manual). Ready stays one byte (0 = unready, 1 = default, 3 = manual). The host ignores Ready for a different plan; it has no revision or session tag to distinguish an old Ready for the same plan. Legacy v2 peers use the default mode; they cannot display or ready for manual mode. Update all peers. The standalone `level_select` test covers the menu decision model and local UDP exchange, not in-game chapter loading.

### Chapter entry: evidence required, not yet available

`src/ui/overlay.cpp` hands the manual plan back to HM2. `trigger_campaign_continue` in `src/core/mod_main.cpp` only presses Enter; F8 starts the network session only. Neither `StartPayload.room_id` nor the current `GameSnapshot` identifies an initialized chapter. A local player, a closed menu and matching room numbers do not prove entry.

`include/game/chapter_evidence.hpp` is an offline contract with **no production adapter**. A future supported source must supply a verified host chapter key, an active session and fresh selection attempt, and an immutable roster of 2-4 distinct connection tokens including the host. A retry or roster change invalidates the attempt; rejoining creates a fresh connection token. These are requirements, not existing wire fields.

For every occupied slot, collect a fresh observation for that session, attempt and occupant: a verified settled non-menu context, valid room and local player, and independent native initialization evidence for the same nonempty opaque key (exact equality, never a room mapping). Unknown transition state stays unknown; the default pending value alone is not evidence. The standalone `chapter_evidence` test supplies synthetic observations only. It neither launches nor overrides a chapter, sends packets, reads saves, nor proves gameplay synchronization.

See the [local chapter observation contract](docs/HM2_CHAPTER_ENTRY_EVIDENCE.md#наблюдения) for source limits, per-attempt checks and synthetic replay. No native chapter source has been verified.

## Live campaign acceptance

Lobby mask sync uses protocol v2; update every peer, since v1 and v2 are not compatible by design. Standalone loopback covers choice propagation, Ready preservation, graceful reconnect, Auto reset, and simulated silence with logical time followed by manual reconnect on the same local UDP port (`3c3a1df`). The timeout case verifies an empty old slot and a fresh mask and Ready state. Real process termination, delayed updates, mixed builds and game behavior were not tested. The connection and ordering checks for masks and lobby snapshots do not cover every control packet.

Lobby update `bc38200`: a host can start only with at least one remote player and all occupied remote slots Ready. The inactive level selector was removed. Ready is a lobby condition, not proof of local campaign initialization. Win32 build and two standalone tests passed; the game UI and campaign were not tested.

Use the same build and game version on all peers. Before any run, verify legitimate Steam access and distinct test save/Cloud scopes on each machine; inventory and hash protected saves before and after without overwriting them. Record the timestamp, build, number of players, observed results and sanitized log references. Stop on launch conflicts, unverified save scope, or unexpected protected-save change. No DRM workarounds.

| Players | Required real-game checks | Status |
| --- | --- | --- |
| 2 | Native startup from menu, both peers enter, play and finish one unmodified campaign level; verify doors/combat, focus changes, pause/restart, and test-slot resume. | Not verified |
| 3 | Repeat the 2-player gate with an additional peer; verify each peer's input, character and room progression; check ordinary disconnect/rejoin. | Not verified |
| 4 | Repeat with all four slots; verify start/ready, character and progression on all four, and finish the same level. | Not verified |

The one-level matrix is the initial live smoke test, not full campaign acceptance. Before release, run a multi-level campaign covering chapter transitions and the finale through completion, with cutscene play/skip behavior and a quit/relaunch/resume checkpoint verified from disposable saves on all peers. Record progression agreement and preserve personal saves throughout. This gate has not been run.

A responsive Steam game window is only a launch smoke check. Passing standalone tests does not establish that in-game lobby UI, native campaign initialization, combat, or a full level work. A second isolated, legitimately entitled Windows test environment is not yet verified.
