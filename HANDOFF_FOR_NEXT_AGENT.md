# HANDOFF_FOR_NEXT_AGENT.md — Hotline Miami 2 Co-op Mod (1.1.0-dev.4)

> Актуальный статус сборки, протокол v4, живая проверка боя и ограничения: [docs/DEV4.md](docs/DEV4.md). Ниже — историческая база v1.0.0 и обновлённые приоритеты.

Этот документ предназначен для следующего ИИ-агента, продолжающего разработку кооперативного мода для **Hotline Miami 2: Wrong Number**.

---

## 1. Где всё находится

- **Рабочая папка проекта (исходники, сборка, тесты, релиз):**
  `C:\Users\kosty\.gemini\antigravity\scratch\Hotline-Miami-2-Co-op`
- **Установленный мод в Steam-версии игры:**
  `E:\SteamLibrary\steamapps\common\Hotline Miami 2\winmm.dll`
  *(оригинальные `.exe`, `.wad` и сохранения не изменены; для удаления достаточно удалить `winmm.dll` или запустить `uninstall.bat`)*
- **Готовый релизный архив для друзей:**
  `C:\Users\kosty\.gemini\antigravity\scratch\Hotline-Miami-2-Co-op\dist\HM2-Coop-v1.0.zip`
- **Изолированный стенд для мульти-инстанс тестов (p1..p4):**
  `C:\Users\kosty\.gemini\antigravity\scratch\Hotline-Miami-2-Co-op\work\instances\p1` .. `p4`
- **Изолированные сохранения кооператива:**
  `C:\Users\kosty\OneDrive\Документы\My Games\HotlineMiami2\coop_profile\coop_progress.dat`
  *(бэкапы оригиналов — в `coop_backups\` рядом)*
- **Скриншоты-доказательства (01–19):**
  `C:\Users\kosty\.gemini\antigravity\scratch\Hotline-Miami-2-Co-op\artifacts\screenshots\`

---

## 2. Сборка и тестирование

- **Сборка Release x86 + юнит-тесты (`hm2_net_test.exe`):**
  ```powershell
  python tools/build.py --test
  ```
- **Сборка релизного ZIP-пакета (`dist/HM2-Coop-v1.0.zip`):**
  ```powershell
  python tools/release.py
  ```
- **Управление тестовым стендом (4 изолированных копии HM2):**
  ```powershell
  python tools/stand.py setup --count 4
  python tools/stand.py run --clients 1
  python tools/stand.py stop
  ```

---

## 3. Что уже сделано и проверено (Milestones 1–14, v1.0.0)

### Архитектура и база
- **Прокси-загрузчик (`src/loader/winmm_proxy.cpp`, `winmm_proxy.def`):** 192 экспорта `SysWOW64\winmm.dll`, проверка `HotlineMiami2.exe` (`CRC32 = 0x78060780`, ASLR `exe_base + RVA`), потокобезопасный `coop.log`, SEH crash-handler (`coop_crash_log.txt`).
- **Рендер и ввод (`src/core/mod_main.cpp`, `src/ui/overlay.cpp`):** перехват `Direct3DCreate9Ex -> CreateDeviceEx -> PresentEx/ResetEx` (MinHook + Dear ImGui DX9), перехват `GetRawInputData` и `WndProc`.
- **Сеть (`src/net/udp_socket.cpp`, `src/net/net_session.cpp`, `include/net/protocol.hpp`):** Winsock2 UDP (`47800`), протокол `HM2C` v1: `Hello`, `Welcome`, `Reject`, `LobbyState`, `Ready`, `Start`, `Ping`/`Pong` (сглаженный RTT), `Leave`, `PlayerState`, `RoomFlow`, `Doors`, `StoryEvent`, `SaveSync`/`SaveAck`. Поддержка до 4 игроков (`Host` + 3 клиента).
- **Интерполяция (`src/synchronization/interpolator.cpp`):** плавная линейная интерполяция удалённых игроков.

### Интеграция с движком HM2 (подтверждённые RVA / смещения для `CRC32=0x78060780`)
- `RVA_ROOM_MANAGER_PTR = 0x15BA374` (`+0x2E0` -> текущий `Room*`, `+0x2EC` -> `pending_room_id`)
- `RVA_GLOBAL_ROOM_ID   = 0x15B98D4`
- `RVA_WORLD_PTR        = 0x15B9870` (`+0xFAC` head, `+0xFA8` end, `+0xD8` next)
- `RVA_ROOM_MGR_STEP    = 0x0ECD610` (`RoomManager::Step` — безопасный хук смены/рестарта комнат в игровом потоке)
- `RoomInstance`: `+0xD4/+0xD5` (inactive flags), `+0x10` (`InstanceState*`), `+0x14` `id`, `+0x18` `object_index` (`35` = Player, `38` = Cursor, `2300` = Camera, `25`/`par=25` = Doors), `+0x1C` `parent_index` (`36` = Player family), `+0x60` `double x`, `+0x68` `double y`.
- `InstanceState`: `GMLValue` по 16 байт начиная с `+0x28` (тип `3` = косвенный указатель в `read_gml_real`/`write_gml_real`); `0x28 + 13 * 16` (`+0xF8`) = `image_angle` (подтверждено вживую на двери `(192, 452)`: `0.0 -> 32.5..132.2`).

### Оригинальные спрайты и меню
- **Декодер WAD (`src/game/wad_sprites.cpp`):** чтение `hlm2_data_desktop.wad` (`AGAR` v1 + таблица директорий -> чистые PNG и `AGTEXTUREPACKER` `.meta`), загрузка через WIC в DX9Ex (`D3DPOOL_SYSTEMMEM -> D3DPOOL_DEFAULT`). Загружены 4 персонажа: `Jacket`, `PigButcher`, `Tiger`, `Bear` (ноги + торс).
- **Нативное главное меню (`src/ui/overlay.cpp`):** кнопка `CO-OP [C]` на оригинальном главном меню (`Room=0` после `265`), подменю `HOST GAME`, `JOIN GAME`, `CHARACTER SELECT`, `SETTINGS`, 4-Player Lobby с разными масками, пингом и статусами. Оверлей разработчика сохранён на `F8`.

### Статус проверок
- `hm2_net_test.exe`: 8/8 проверок PASS.
- Живые тесты (2P и 4P в `Room=2`): подтверждены подключение, движение, оригинальные спрайты, `RoomFlow` (`384 -> 118 -> 7 -> 2`), двери (`ang=32.5..38.2`), `PauseState`, `LevelRestart`, `SaveSync` (`coop_progress.dat`).

---

## 4. Что осталось сделать по плану (Roadmap для следующего агента)

### Приоритет 1 — Боевая система и синхронизация врагов (AI) — частично сделано в dev.4
- [x] `EnemySync` (10 Гц, до 24 активных врагов `parent_index=1337`: `instance_id`, `object_index`, `x/y/angle`, протокол v4), `CombatEvent` клиент → хост с повтором 160 мс до 3 с, деактивация врага (`+0xD4`) на хосте и подавление у клиента. Живые прогоны `s30`/`s31` в Sandboxie и CTest `enemy_sync` (14/14).
- [ ] Урон, оглушение, оружие в руках, выстрелы/снаряды, анимация смерти, спавн трупа/эффекта на клиенте после убийства хостом и респаун. Сейчас синхронизируются только позиция/угол и исчезновение врага.
- [x] Синк врагов на 4 процессах в Sandboxie (`s40b`: Host + Client + P3 + P4, `peers=4`, `1/1 → 0/0`, `Client suppressed` у P3/P4). Осталось: настоящая боевая комната с несколькими врагами (не туториал).
- [ ] Переключать спрайты удалённых игроков с `spr*WalkUnarmed` на спрайты с оружием (`spr*Walk9mm`, `spr*WalkShotgun`, `spr*WalkBat` и т.д. — они уже есть в `.meta` загруженных атласов!).
- [x] QA-мышь в Sandboxie: `wakewindow` + `cursorat` + сырой клик открывают меню; `rclicktap`/`clicktap` подбирают, бьют и метают молоток; относительный `mousemove dx dy` управляет прицелом (`obj=38`, ≈0.577/0.562 мир. px на единицу после первого события, база `(132.1,112.5)`). Для прицела из точки A в B: `dx≈(Bx-Ax)/0.577`, `dy≈(By-Ay)/0.562`; `cursorat` сам прицел не двигает. Проверено `s43`–`s48`.

### Приоритет 2 — Полное прохождение кампании и диалоги
- Найти `object_index` диалоговых контроллеров и сюжетных триггеров в актах кампании, синхронизировать продвижение диалогов (`StoryEvent::DialogAdvance`) и завершение этажей (`StoryEvent::LevelComplete`).
- Провести реальное сквозное прохождение минимум одной полной боевой главы (от интро до экрана счёта и перехода на следующий акт) в режиме 2P и 4P. Сейчас живой `RoomFlow` проверен на `384 → 0 → 118 → 7 → 2`, туториальная комната 2 пройдена до северной зоны с молотком (`s42`–`s48`: подбор/удар/бросок и прицел работают синтетически); разрушаемая панель/следующий шаг туториала и полный проход не подтверждены.
- Глубоко связать `coop_progress.dat` с `GBSaveManager` для автоматического открытия глав/масок в кооперативе.

### Приоритет 3 — Сетевые испытания на реальных разных ПК
- Протестировать игру между двумя и более отдельными физическими компьютерами (LAN, Radmin VPN / ZeroTier, проброс UDP `47800` через интернет).
- При необходимости добавить проброс портов (UPnP) или опциональный relay/STUN для игры без VPN.
- Замерить поведение при потере пакетов (5–10%) и высоком пинге (100–200 мс), добавить доотправку важных событий (reliable ACK поверх UDP для `RoomFlow` / `StoryEvent` / `SaveSync`).

### Приоритет 4 — Полировка UI и релиз `v1.1` / `v2.0`
- Добавить отображение оружия и состояния смерти/добивания на модельке удалённого игрока.
- Добавить чат/быстрые сигналы или индикатор направления до союзников за пределами экрана (`off-screen indicators`).
- Обновлять `README.md`, `CHANGELOG.md`, `docs/TESTING.md`, `docs/KNOWN_ISSUES.md` и скриншоты после каждого этапа.

---

## 5. Важные правила проекта
1. Никогда не изменять оригинальные `.exe` и `.wad` в папке игры и не включать их в релизные архивы.
2. Не перезаписывать оригинальные сохранения пользователя.
3. Проверять всё на реальных запущенных процессах `HotlineMiami2.exe` (не считать юнит-тесты доказательством внутриигрового поведения).
4. После каждого изменения прогонять `python tools/build.py --test`.
