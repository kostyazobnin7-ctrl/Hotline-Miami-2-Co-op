# HANDOFF_FOR_NEXT_AGENT.md — Hotline Miami 2 Co-op Mod (1.1.0-dev.4)

Обновлено: 2026-12-24 (после `c2f56bd`; текущий HEAD включает политику RoomFlow, Room HUD hints, строгий campaign-log checker, CI и живой прогон `s163`–`s165`).
Коротко: мод в состоянии разработки `1.1.0-dev.4`, протокол `HM2C v4`. Вживую подтверждены синхронизация врагов в туториале/комнате 8 и вход двух игроков в первую боевую сцену **Down Under (room 11: `peers=2`, 7 врагов, `EnemySync 7/7`)**. До релиза не готов — см. `ROADMAP.md`.

## 1. Где всё лежит

- **Папка проекта (исходники, сборка, тесты, релиз):**
  `C:\Users\kosty\.gemini\antigravity\scratch\Hotline-Miami-2-Co-op`
- **GitHub-репозиторий:** `https://github.com/kostyazobnin7-ctrl/Hotline-Miami-2-Co-op`
  - ветка `main`; базовый коммит `c2f56bd` (актуальный HEAD — `git log -1`, после него добавлены `include/core/room_flow_policy.hpp`, Room HUD hints, строгий campaign-log checker, CI и live-доказательство `s163`–`s165`)
- **Рабочая сборка (Win32 Release):** `build_dev2/Release/winmm.dll`
- **Готовый dev-архив:** `dist/HM2-Coop-v1.1.0-dev.4.zip` (без игровых файлов, с `SHA256SUMS.txt` и манифестом)
- **Тестовый экземпляр игры (YYC):** `work/quiet-game/HotlineMiami2.exe` + WAD-файлы; запускается через Sandboxie-профили `HM2Host`, `HM2Client`, `HM2P3`, `HM2P4` (`C:\Sandbox\kosty\...`). Реальную установку Steam и реальные сохранения не трогать.
- **Бэкап сейва песочницы Host:** `work/qa/backup/HM2Host-savedata.vfs` (1116 байт, sha256 начинается на `6a47951728b65111`).
- **Скрипты и логи живых прогонов:** `work/qa/` и `work/qa/out/` (всё в `.gitignore`).
- **Документация:** `ROADMAP.md` (release gates), `docs/DEV4.md`, `docs/KNOWN_ISSUES.md`, `docs/TESTING.md`, `CHANGELOG.md`, `docs/ARCHITECTURE.md`, `docs/REVERSE_ENGINEERING.md`.
- **Скриншоты-доказательства:** `artifacts/screenshots/` и `work/qa/out/`.

## 2. Сборка, тесты, живые прогоны

```powershell
cd C:\Users\kosty\.gemini\antigravity\scratch\Hotline-Miami-2-Co-op

# Сборка Release x86
& "C:\Program Files\CMake\bin\cmake.exe" --build build_dev2 --config Release --parallel 4

# Юнит-тесты (на текущем HEAD — 15/15 PASS)
& "C:\Program Files\CMake\bin\ctest.exe" --test-dir build_dev2 -C Release --output-on-failure

# Python-тесты QA-инструментов (27 OK)
python -B -m unittest discover -s tests -p "test_*.py"
```

Один живой процесс в Sandboxie (скрипт должен заканчиваться `log done` и `end`):

```powershell
python work\qa\run_game.py Host --script "Host=C:\Users\kosty\.gemini\antigravity\scratch\Hotline-Miami-2-Co-op\work\qa\sXXX.txt" --deploy --tag sXXX --timeout 110 --until "QA] done"
```

Два и более процесса:

```powershell
python work\qa\run_game.py Host Client --script "Host=<abs Host script>" --script "Client=<abs Client script>" --deploy --tag sXXX --timeout 260 --until "QA] done"
```

`run_game.py` деплоит `build_dev2/Release/winmm.dll` в `work/quiet-game` и копирует его в песочницы. Не передавать несуществующий скрипт — прогон просто съест весь таймаут.

## 3. Что уже сделано (закоммичено и запушено)

### 3.1. Koop-ядро и протокол v4
- Прокси-загрузчик `winmm.dll`, рендер/оверлей DX9 + ImGui, сеть UDP `47800` (локально QA-порт `48251`), до 4 игроков.
- `MOD_VERSION = "1.1.0-dev.4"`, `NET_PROTO_VERSION = 4`, `sizeof(LobbyStatePayload) == 132` (проверяется в `tests/level_select_test.cpp`).
- **`EnemySync = 18`** (host → clients, 10 Гц, максимум 24 активных врага): `instance_id`, `object_index`, `x/y/angle`.
- **`CombatEvent = 19`** (client → host, отчёт `Kill`): повтор каждые 160 мс до 3 с, пока свежий снапшот хоста не перестанет содержать `instance_id`.
- Единые фильтры семейств врагов и дверей: `include/game/enemy_filter.hpp`, `include/game/door_filter.hpp` (используются во всех путях чтения/применения/деактивации). `obj=2300` переименован в `player_ghost_*`.
- **Политика клиентского `RoomFlow` (`include/core/room_flow_policy.hpp`):** форсировать разрешено только проверенную front-end цепочку `0 → 118 → 7` при отсутствии локального игрока; все остальные переходы откладываются (`Client deferred RoomFlow ... native entry required` / `local player active`). Причины: краши GML Variant copy при `2→8` (`+0x15192f`, `s128z`) и `0→82` (`s164`). `syncmask 32` форсирует override только для QA.
- Диагностика `syncmask <mask>` (QA-операция, не env — env не проходит через Sandboxie `Start.exe`):
  - `1` — не применять enemy x/y/angle;
  - `2` — не подавлять врагов;
  - `4` — не отправлять kill reports;
  - `8` — не применять двери;
  - `16` — игнорировать `RoomFlow`;
  - `32` — форсировать override в игровой комнате.

### 3.2. Живые доказательства (в репозитории/логах)
- `s125`: 4 процесса (Host + Client + P3 + P4) в комнате 2: `peers=4`, `EnemySync applied 3/3`, убийство клиентом → на хосте `deactivated=1`, у P3/P4 `Client suppressed`.
- `s126b`: хост в комнате 8 (спальня): 3 активных врага, `obj=125` убит, двери синхронизируются.
- `s128z`: воспроизведение краша при принудительном override `2→8`.
- `s132`: проверено откладывание override — клиент пишет `Client deferred RoomFlow: 2 -> 8 ...`, остаётся в комнате 2, хост видит `peers=2`, краша нет.
- `CTest` 14/14, включая `enemy_sync` и `level_select`.
- Упаковка `dist/HM2-Coop-v1.1.0-dev.4.zip`, обновлены `CHANGELOG.md`, `ROADMAP.md`, `docs/DEV4.md`, `docs/KNOWN_ISSUES.md`, `docs/TESTING.md`.
- QA-ввод в Sandboxie: `wakewindow` + `cursorat` + сырые клики работают; `rclicktap`/`clicktap` подбирают/бьют/метают молоток; относительный `mousemove dx dy` управляет прицелом (`obj=38`, ≈0.577/0.562 мир. px на единицу, база `(132.1,112.5)`). Прицел из A в B: `dx≈(Bx-Ax)/0.577`, `dy≈(By-Ay)/0.562`; `cursorat` сам прицел не двигает.

### 3.3. Исследование комнаты 15 (историческое, `s151`–`s162`; итог и следующий шаг — в 3.4)
- **Вход в NEW GAME (кампания) найден и воспроизводится:**
  `waitconnect 600; waitroom 265 2400; wait 60; keytap enter 5; waitroom 0 1800; wait 120; wakewindow; wait 30; keytap w 5; wait 80; keytap enter 5; waitroom 82 1200; wait 120; keytap enter 5; waitroom 15 1800; wait 180;` затем 16× (`keytap enter 5; wait 80`).
  Путь комнат: `265 → 0 → 82 → 15`; `RoomFlow seq`: `384=1, 0=2, 82=3, 15=4`.
- **Комната 15 — это играбельная сцена «Down Under» (вечеринка The Fans), а не бесконечная катсцена.**
  После ~14–16 нажатий Enter диалог заканчивается: локальный игрок `obj=266 par=36` в `(352,240)`, view `480x270 vis=1`, `LocalPlayer DETECTED: id=101882`; WASD двигает игрока (например `d` → `x=500`, `s` → `y=276`). 22/45 нажатий Enter оставляют ту же комнату.
- **Пауза:** `keytap esc` в комнате 15 → комната 96 (`Host broadcast RoomFlow: room=96`), `keytap enter` возвращает в 15. Удержание Esc 1.5 с не скипает; `syskey` через `keybd_event` Sandboxie-ввод не наблюдает (сырой `keytap` работает). «ESC TO SKIP» в этом пути ничего не скипает.
- **Карта комнаты 15:** `work/qa/out/v_room15_fullmap.png` (мир: дом/убежище примерно `x≈0..600, y≈30..290`). Красная плиточная ванная/комната примерно `x≈115..200, y≈40..190`; аркада/комната 50 Blessings `x≈505..600, y≈200..285`, символ `obj=2317` в `(560,248)`; двор снаружи; справа снаружи фургон примерно `x≈610..666, y≈117..222`.
- **Выход из аркады во двор (warp-проверка):** `warp 550 250` → `walkto 550 330` → `(556,334)` → `walkto 650 330` → `(652,334)` → `walkto 704 250` → `(704,250)` → `walkto 704 160` → `(704,160)`. Мир по x зажимается на `704`.
- **Фургон справа снаружи:** `warp 663 160` помещает спрайт внутрь фургона, движения/триггера нет; `space`, `rclicktap`, `clicktap`, `enter` в зоне фургона ничего не делают; слева от `(704,160)` стена останавливает на `x≈685`; `warp 680 250` + `w` → `y≈106`, `warp 680 90` + `s` → `y≈234`, `space` — без перехода. Это, судя по всему, не тот фургон/не тот триггер.
- **Гараж слева от зала (цветной фургон):** комната с фургоном слева от ванной/зала, правый край стены примерно `x≈132`. Фургон внутри гаража.
  - `warp 55 <y>` помещает внутрь фургона, но `walkto` вправо упирается в `x≈58` (коллизия фургона), перехода нет.
  - Из зала слева в стене на `y=150..230` не пройти: `warp 142 y; walkto 108 y` упирается в `x≈133.5`.
  - **Найден естественный проход в гараж снизу справа:** `warp 142 240; walkto 108 240` → игрок оказывается в гараже в `(106.2,246.5)` (аналогично `y=250` → `(106.5,247.0)`), лог `s160-Host.log`, скриншот `work/qa/out/v_s160_y240.png`. `keytap space` в этой точке перехода не даёт, но дальнейшее приближение к фургону изнутри гаража и другие клавиши/ракурсы ещё не проверены.
  - **Важно про координаты:** `status pos` — это центр экрана/камеры (коллизионная точка), а видимый спрайт игрока рисуется примерно на 28–32 мир. px левее по x. Не судить о нахождении в гараже по картинке: сверяй `pos` и `view`.
  - В `s162` естественным шагом из зала удалось дойти до `(133.9,166.9)` вдоль правой стороны стены гаража (сценарий: `(352,240)→(300,219.7)→(274.7,214.7)→(200.8,218.2)→(155.9,235.9)→(137.9,235.9)→(133.9,196.9)→(133.9,166.9)`), но это снаружи гаража у стены, не внутри.
- **Объекты комнаты 15:** полный дамп 110 инстансов/69 уникальных в `s151-Host.log`. Заметные: `obj=266 par=36` — локальный игрок; `obj=38` — прицел; `obj=25/26` — двери; `obj=235/236` в `(96,172)`; `obj=270` в `(600,296)`; `obj=1712` `(208,244)`; `obj=1713` `(384,276)`; `obj=2302` `(60,120)`; `obj=2317` `(560,248)`; `obj=1338/1339 par=84` в `(608,192),(264,184),(608,288),(512,288),(160,96)`. `state 811` совпадений не дал. `Enemies active=0`: тусовщики (`par=39`, `obj=257..265` и др.) не входят в `enemy_filter`, поэтому боевой синк комнаты 15 сейчас их не видит.

### 3.4. Прорыв: комната 15 → 5 → 11, политика RoomFlow и живой 2P в первой боевой сцене (`s163`–`s165`)
- **Триггер выхода из комнаты 15 найден:** подойти изнутри гаража к `(115,140)` и пойти влево в фургон — `warp 115 140; wait 15; walkto 85 140 90` (или natural walk). Через ~1.4 с загружается титульная карточка `1ST SCENE DOWN UNDER` (**room 5**), которая сама переходит в боевую **room 11** через ~4.5 с. Простой `warp 115 140` без движения в фургон НЕ триггерит (именно поэтому `s165` сломался в первом запуске). Вход в гараж снизу справа: `warp 142 240; walkto 108 240` → `(106.2,246.5)`; `status pos` — центр камеры/коллизии, спрайт рисуется левее на ~28–32 px.
- **Комната 11 (`Down Under`):** локальный игрок `(304,624)`, view `480x270 vis=1`, подсказка `ZEBRA / ROLL DODGE`, `Enemies active=7`: `id=100781 obj=170 (200,200)`, `100783 obj=170 (488,432)`, `100784 obj=170 (328,352)`, `100947 obj=184 (393,340)`, `100945 obj=186 (488,200)`, `101175 obj=229 (132,384)`, `101176 obj=230 (196,160)`.
- **Краш `0→82` (`s164`):** клиент при форсированном host `RoomFlow 0→82` умер в том же GML Variant copy (миндамп `hotlinemiami2_...T17_29_34C0.mdmp`), не дойдя до room 82. Вынесена политика `include/core/room_flow_policy.hpp`: форсируется только `0→118` и `118→7` без локального игрока; `0→82`, `82→15`, `5→11`, `15→5`, `2→8` и т.п. откладываются. CTest `level_select` содержит static_assert на эти случаи.
- **Живой 2P-прогон `s165` (Host+Client, NEW GAME):** оба скрипта сами прошли меню (`room 0`: `wakewindow; keytap w 5; wait 80; keytap enter 5` → room 82 → `keytap enter 5` → room 15), оба отыграли 16 Enter, оба сделали `warp 115 140; walkto 85 140 90` → room 5 → room 11. Клиент залогировал `Client deferred RoomFlow: 0 -> 82 (seq=3, native entry required)`, `82 -> 15`, `15 -> 5 (local player active)`, `5 -> 11 (native entry required)` и выжил; в room 11 у обоих `peers=2`, `pos=(304,624)`, `Enemies active=7`, клиент пишет `EnemySync applied 7/7 room=11 seq=274...`. Логи: `work/qa/out/s165-Host.log`, `s165-Client.log`; скрипты: `work/qa/s165_host.txt`, `s165_client.txt`; скриншот: `docs/screenshots/20-down-under-2p-room11.png`. Это вход и синхронизация состояния врагов, НЕ прохождение уровня.
- **Прочие изменения в HEAD:** `include/ui/room_hud.hpp` + `overlay.cpp` — `RoomHudHint` (room 15 intro не chapter picker, pause room 96 → `Paused`, front-end → `UseChapterMenu`); `tests/level_select_test.cpp` — late-join replay последнего cached room flow и порядок за `StoryEvent` barrier; `tools/check_campaign_exit.py` — строгий заголовок/футер лога, `tests/test_campaign_log_handoff.py`; `.github/workflows/build.yml` — Windows CI (configure/build/CTest/Python tests). **CTest 15/15, Python unittest 27 OK.**

## 4. Что осталось сделать (по приоритету)

### Приоритет 1 — Боевая комната 11: полный проход главы, бой, триггеры
1. **Пройти room 11 до конца.** Оба процесса уже входят в room 11 (`s165`). Нужно: снять подсказку `ZEBRA / ROLL DODGE` (подобрать клавишу/действие), осмотреться, составить карту комнаты, убить/нейтрализовать врагов, найти выход/`LevelComplete` и проверить переход на следующую сцену. Синхронизации урона/оружия/снарядов/трупов/респавна сейчас нет — это главный блокер полного кооп-прохождения.
2. **Синхронизировать бой:** урон/HP, оглушение/нокдаун, оружие в руках удалённого игрока (спрайты `spr*Walk9mm/Shotgun/Bat` уже есть), снаряды, нативную анимацию смерти/труп на клиенте после убийства хостом, респавн. Убийства в room 11 (7 врагов, `EnemySync applied 7/7`) — следующий живой тест: проверить kill клиентом/хостом в реальной боевой комнате, а не только в туториале.
3. **Сюжет/диалоги/переходы:** триггеры, диалоги, `LevelComplete`, переходы глав, повтор для 3 и 4 игроков. Сейчас клиент должен сам проходить меню/триггеры; форсированный `RoomFlow` в игровые/интро-комнаты небезопасен (краши `2→8`, `0→82` в GML Variant copy, корень не найден).
4. **Проверить 3/4 игроков в room 11:** скрипты `run_game.py Host Client P3 P4` по аналогии с `s165` (каждому роль-скрипт с собственным NEW GAME путём и триггером `walkto 85 140 90`); в комнате 11 проверить `peers=4`, `Enemies active=7`, `EnemySync 7/7` на всех клиентах.

### Приоритет 2 — Туториал и полигон боя
- Туториал: после подавления врагов на хосте у клиента в комнате 2 остаётся невидимый барьер на лестнице в `(564, ~236.3)`; `2→8` override отложен. Туториал не является ядром поставки; комната 11 теперь основной полигон.

### Приоритет 3 — Кампания, сюжет, сохранения
- Триггеры/диалоги/`LevelComplete`/переходы глав, выбор маски, продолжение с сохранения; сейчас кампания не синхронизируется.
- Изоляция `savedata.vfs` / Steam Cloud: мод не должен перезаписывать оригинальные сохранения; в песочнице Host сохранение забэкаплено, реальные Steam/OneDrive-сейвы не трогать.

### Приоритет 4 — Сетевые и релизные ворота (`ROADMAP.md`)
- Живая матрица 2/3/4 игрока: пройти одну неизменённую главу кампании всеми составами.
- Реальный ввод (физическая клавиатура/мышь), Alt+Tab/потеря фокуса.
- Разные физические ПК (LAN/VPN/интернет), потеря пакетов 5–10%, высокий пинг; надёжная доставка `RoomFlow`/`StoryEvent`/`SaveSync`.
- Полное прохождение кампании с переходами глав и чекпоинтом quit/relaunch/resume на одноразовых сейвах.
- После этого — повышать версию и собирать релиз; сейчас `1.1.0-dev.4` релизом не является.

## 5. Правила и грабли

1. **Не изменять** оригинальные `.exe`/`.wad` в папке Steam-игры; **не включать** игровые файлы в релизные архивы; **не перезаписывать** реальные сохранения пользователя.
2. После правок кода: Win32 Release сборка + `CTest` (14/14 на `7776320`), затем живая проверка на процессах `HotlineMiami2.exe`. Юнит-тесты не заменяют живое доказательство.
3. `work/qa`, `work/qa/out`, `work/quiet-game`, `build_*`, `dist` — ignored; коммитить только исходники/доки/тесты. Пуш:
   `git -c credential.helper= -c "credential.helper=!gh auth git-credential" push origin main`.
4. Sandboxie-ввод: сырые `keytap`/`clicktap`/`rclicktap` работают; `syskey` (`keybd_event`) не доходит; env-переменные не пробрасываются через `Start.exe` (использовать QA-операцию `syncmask`). Иногда Sandboxie теряет синтетический ввод хоста в комнате 0 — просто перезапустить прогон.
5. `run_game.py` не запускать с несуществующим путём к скрипту; скрипт QA завершать `log done` и `end`.
6. Консоль PowerShell портит UTF-8 кириллицу в выводе — читать логи через Python с `io.TextIOWrapper(..., encoding='utf-8', errors='replace')` или helper-скрипты.
7. `status pos` — центр камеры/коллизии; спрайт игрока смещён примерно на 28–32 px влево по x. При навигации сверять `pos`/`view`, а не только пиксели спрайта.
8. `warp` пишет позицию напрямую и на проверенных координатах не запускает комнатные выходы; естественные `walkto`/клавиши предпочтительнее.

## 6. Ключевые файлы

- `src/core/mod_main.cpp` — хуки, клиентский enemy/door/CombatEvent-синк, `syncmask`, `on_room_pre_step`/`on_room_post_step`, `RoomFlow`.
- `src/game/hm2_state.cpp` — хук `RoomManager::Step`, чтение/применение врагов и дверей, `warp`, дампы мира/инстансов/состояний.
- `src/core/qa_script.cpp` — QA-операции: `syncmask`, `walkto`, `warp`, `aimat/aimenemy/fight`, `key/keytap/syskey`, `clicktap/rclicktap`, `state/stateall/dumpworld/instances`, `status`, `enemies`, `shot`, `log`.
- `src/ui/overlay.cpp` — DX9-оверлей и инъекция ввода (`inject_raw_key/mouse`, `wake_window_focus`, `force_foreground`, `inject_sdl_*`, `inject_win_click`).
- `include/core/room_flow_policy.hpp` — единственное место правила «какие клиентские RoomFlow можно форсировать» (`0→118`, `118→7`; остальное deferred).
- `include/game/enemy_filter.hpp`, `include/game/door_filter.hpp`, `include/game/hm2_state.hpp`.
- `include/net/protocol.hpp`, `include/core/version.hpp`.
- `include/ui/room_hud.hpp`, `src/ui/overlay.cpp` — Room HUD hints для front-end/intro/pause.
- `tests/enemy_sync_test.cpp`, `tests/level_select_test.cpp`, `tests/room_hud_test.cpp`, `tests/test_campaign_exit.py`, `tests/test_campaign_log_handoff.py` (всего 15 CTest + 27 Python-тестов).
- `.github/workflows/build.yml` — Windows CI: configure/build/CTest/Python tests.
- `work/qa/run_game.py` — запуск Sandboxie-стенда.
- `work/qa/s165_host.txt`, `work/qa/s165_client.txt` — эталонный 2P NEW GAME → room 15 → room 5 → room 11; логи `work/qa/out/s165-Host.log`, `s165-Client.log`.
- `work/qa/s151_map.txt` … `s163_van_probe.txt` — исследование комнаты 15 и триггера; карта `work/qa/out/v_room15_fullmap.png`, аннотированные скрины `v_s160_y240.png`, `v_s162_garage_ann.png`.
- `docs/screenshots/20-down-under-2p-room11.png` — Host+Client в room 11 (7 врагов, sync 7/7).
- `ROADMAP.md`, `docs/DEV4.md`, `docs/KNOWN_ISSUES.md`, `docs/TESTING.md`, `CHANGELOG.md`.
