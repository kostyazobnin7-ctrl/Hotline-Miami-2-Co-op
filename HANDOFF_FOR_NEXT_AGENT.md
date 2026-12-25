# HANDOFF_FOR_NEXT_AGENT.md — Hotline Miami 2 Co-op Mod (1.1.0-dev.4)

Обновлено: 2026-12-25 (после `s260` добавлены `waitstill`/`waitalive`/`finisher`/`hunt`/`finishall`, соло-зачистка room 11 реальными казнями и экран завершения уровня `s303`/`s304`; далее `s305`–`s310`: дом после зачистки доступен, найдена лестница `s306`, 2P реальные казни 5/7 + guard/лок `hunt` (`s307`–`s310`); см. `git log -2`).
Коротко: мод в состоянии разработки `1.1.0-dev.4`, протокол `HM2C v4`. Вживую подтверждены синхронизация врагов в туториале/комнате 8, вход в первую боевую сцену **Down Under (room 11)** на 2, 3 и 4 игроках (`EnemySync 7/7`), боевые события (`s179`, `s185`, `s211`), изоляция штатных сохранений игры в staged-режиме (`s233`), полная зачистка room 11 на 2 игроках (`s260`, только нокдауны), **соло-зачистка room 11 реальными казнями (`s303`, `s304`): 7 трупов `obj=51`, `Enemies active=0`, игрок жив, HUD `7000PTS` и экран завершения уровня (фургон + маска в двери)**, после которой **дом остаётся доступным** для варпов/камеры (`s306`) и в нём найдена **деревянная лестница** (world ≈ `x 335..425, y 0..60`) — кандидат на выход/второй этаж; в 2P реальными казнями Host убил 5 врагов с синхронизацией `EnemySync`/`Client suppressed` (`s307`). До релиза не готов — см. `ROADMAP.md`.

- **После зачистки: дом доступен, лестница найдена (`s306`, соло).** После 7 реальных казней и `7000PTS` `warp` внутри дома двигает игрока и нарисованная камера реально следует за ним (`work/qa/out/_v306_map00.png`…`_v306_map12.png`: интерьер дома, трупы, HUD `7000PTS`; поле `view=` в `status` после зачистки заморожено на `(64,505)` и не отражает камеру). В `_v306_map10.png` (варп `360,135`) видны деревянные ступени: world ≈ `x 335..425, y 0..60`, площадка `y≈58..87`, дверной проём `y≈87..95` — выход/второй этаж. Ходы `hold w/s` в `s306` длились 30 мс (не успели) — это не лок.
- **2P реальные казни и устойчивость `hunt`/`finishall` (`s307`–`s310`).** `s307`: Host реально убил 5 (`100947`, `100784`, `100945`, `100783`, `101175`→`200908`), Client прошёл `EnemySync 7/7` → … → `1/2` и `Client suppressed` по 6 врагам; guard `finishall` сработал в 2P (`guard=1 threat id=100784 dist=37.9` → `hunt` → казнь). Host погиб на wildcard `hunt 170`, когда два врага сошлись в одну точку — в `hunt` добавлен лок на первый выбранный `id` (`g_hunt_lock_id`). `s308`/`s309`: `100784` догнал игрока до сейф-точки и убил в `pre_wait` — `finishall` PRE теперь досрочно выходит в CHECK, если бодрствующий враг в радиусе guard от игрока и маркер уже есть, а guard считает `min(dist до маркера, dist до игрока)`; `s309` погиб на `hunt 186` (`100945 obj=186` уползает и бьёт с ~28 px; `warp=2` на 4 px от цели). `s310`: `obj=186` по паттерну `s260` (`warpent -20` + `fight 18`) — `fight` не догнал цель (dist 32.5), игрок убит. `s311` (соло, у `@HM2-coop-plan`): guard поднял `hunt` на воскресшего `obj=183` id=200526 — цель увернулась и убила игрока; цепочка флейкует ~50%.
- **Клик-финишер (`s293`–`s303`).** Во время казни (`Space` у маркера `obj=80 par=-100`, игрок скрыт, на маркере `obj=189 par=1071`) каждый клик ЛКМ по актёру двигает фазу `[47]` `4→3→2→1→0`; на `0` актёр исчезает, игрок возвращается живым (`pobj=185`), на маркере остаётся труп `obj=51 par=-100` + кровь `obj=52 par=-100`. Клики в первые ~2–5 кадров после `warp`/`warpent` проглатываются, через ≥10 кадров попадают.
- **Новые QA-операции (`src/core/qa_script.cpp`).** `waitalive [frames]`, `waitstill <obj> <par> [need=8] [frames=240] [id]`, `finisher <safe_x> <safe_y> [max_frames] [period] [hold]`, `hunt <obj> <par> <id> <range> <frames> <max_swings> [tol=5] [standoff=4] [settle=9]` (pre-aim до варпа, варп на `standoff` px, ожидание `settle` кадров, клик, проверка ухода из активных именно того `id`, по которому били), `finishall <safe_x> <safe_y> <rounds> [pre_wait=45] [max_frames=900] [period=20] [hold=3] [guard_radius=100]` (цикл казней; guard — перед казнью сбивает ближайшего бодрствующего врага в радиусе `guard_radius`, сонных `229/230` не трогает; в `s304` guard сработал: `threat id=100784 dist=75.6` → `hunt hit=1` → казнь маркера `947`). `fight` получил аргумент допуска `tol`.
- **Соло-зачистка реальными казнями (`s303`, `s304`).** `work/qa/gen_s303.py`, `gen_s304.py`: 7 трупов `obj=51`, маркеров `0`, `Enemies active=0`, `pobj=185`; HUD `7000PTS`, на экране сцена завершения уровня (фургон на циклически меняющемся фоне, маска в проёме двери). В `s260` (только нокдауны) было `0PTS` и чистый проём. Дальше комната не меняется (`Room changed` нет), `Enter`/`Space`/ЛКМ/`R` (кроме рестарта после смерти) не двигают. `s305`: повтор цепочки умер на середине (`pobj=85`, 6 врагов), `R` на экране смерти → `RoomFlow: room=96`; цепочка `hunt`/`finishall` нестабильна.
- **Что осталось:** выйти с экрана завершения уровня в следующую комнату/`LevelComplete`; повторить зачистку реальными казнями на 2/3/4 игроках (синхронизация трупов/казней, `EnemySync`, `KnockdownTracker`); полная кампания/триггеры/диалоги; урон/HP/оружие/респавн; физический ввод/Alt-Tab; реальная сеть/потери; `savedata.vfs`/Steam Cloud; релизная упаковка.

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

# Юнит-тесты (на текущем HEAD — 17/17 PASS)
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

Staged-прогон с изоляцией vanilla-сохранений (Sandboxie `HM2Host`, копия `C:\Users\kosty\hm2s3\HM2-Coop-Diagnostics\dual-test\Host\Game` с `receipt.json`, `-coop_instance_saves`):

```powershell
python work\qa\run_staged.py --game "C:\Users\kosty\hm2s3\HM2-Coop-Diagnostics\dual-test\Host\Game" --script "C:\Users\kosty\.gemini\antigravity\scratch\Hotline-Miami-2-Co-op\work\qa\s233_stage.txt" --tag sXXX --timeout 60 --clean --port 48263
```

`run_staged.py` сам копирует свежий `winmm.dll` в stage, ищет `coop.log` в stage и sandbox-слое, печатает хэши `savedata.vfs` до/после и деревья; в Sandboxie запись идёт в `C:\Sandbox\kosty\HM2Host\user\current\hm2s3\...`. Реальные `C:\Users\kosty\OneDrive\Документы\My Games\HotlineMiami2\savedata.vfs` не трогать.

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

### 3.5. Активная сцена room 11, бой и живая матрица 2–4 игроков (`s166`–`s185`)
- **`Enter` снимает карточку `ZEBRA / ROLL DODGE` (`s166`).** После `wakewindow; wait 20; keytap enter 5; wait 120` камера отъезжает к фургону `North West 188th St`, появляется HUD `CUTS`, игрок в `(304,588)` (в `status` — центр камеры/коллизии), view `480x270 vis=1`. Без `Enter` сцена ждёт вечно.
- **Карта и управление (`s168`–`s176`).** Дверь в дом: от `(304,588)` `walkto 300 520` → `(304,516)` (проём), затем `walkto 300 470` (внутри `(328,472)`). `dumpworld`: 211 инстансов, 64 уникальных `obj`, двери `obj=25` ×3 в `(388,448)`, враги `par=171`: `obj=170` ×3, `184`, `186`, `229`, `230` (`id=100781` `(200,200)`, `100783` `(488,432)`…). В активной сцене: ЛКМ — удар/нокдаун, `Space` — roll-dodge (откат ~15–52 px), `R` на экране смерти — рестарт, `rclicktap` рядом с выпавшим оружием — подбор. Один точный удар с дистанции ≲40 px сбивает врага (`Enemies active` 7→6, инстанс исчезает, выпадает оружие); с ~57 px удар не проходит. Без деактивации сбитый враг встаёт через ~7 с под новым `instance_id` (`100784` → `200763`/`200802`). Враги убивают стоящего в доме за ~1.5–5 с; у фургона снаружи безопасно. `fight -1 -1` опасен — целью становится собственная `obj=185 par=36`/`player_ghost`; целиться только в `170/184/186/229/230`.
- **QA `fight` с chase-логикой (uncommitted → в этом коммите).** `src/core/qa_script.cpp`: при `dist > range*0.80` зажимает WASD к цели, при `dist <= range` кликает ЛКМ; `walk_set_held(0)` на завершении/очистке.
- **`s179` (2P, бой):** Client `warp 330 370; fight 170 -1 42 240` → `fight swing=1 tgt id=100784 dist=39.7` → `Client reported enemy=100784 obj=170 room=11` → Host `Host applied client event kind=3 enemy=100784 room=11 deactivated=1`, `Enemies active=6` → Client `EnemySync applied 6/6 room=11` и `Client suppressed enemy=200873 obj=183 (removed on host)`. `obj=183` — локальный пост-нокдаун вариант семьи `par=171`, отсутствующий в свежем снимке хоста; подавление — штатное поведение host-authoritative синка, не баг фильтра (в `enemy_filter.hpp` `183` не исключён и не должен быть).
- **`s180` (2P):** Host погиб в доме до свинга (`PRESS R TO RESTART`), host-kill → suppression в room 11 не подтверждён (есть в room 2, `s125`).
- **`s167` (3 игрока):** Host, Client, P4 нативно дошли до room 11 (`peers=3`, `started=1`, `Enemies active=7`, у клиентов `EnemySync 7/7`); P3 застрял в room 0 (ввод после `wakewindow` потерян).
- **`s181`–`s185`: `HM2P3` + `wakewindow` = остановка процесса.** В `HM2P3` вызов `wakewindow` обрывает лог сразу после `wake_window_focus posted` (дальше скрипт не тикает, дампа нет). Без `wakewindow` P3 сырыми `keytap` проходит меню и доходит до room 11. В `s184`/`s185` P3 запускается без `wakewindow` (`wait 420`), P4 — `wait 720`, Host/Client — как раньше. Ограничение стенда, не мода.
- **`s184` (4 игрока, вход):** Host/Client/P3/P4 нативно `NEW GAME → 15 → 5 → 11`; Host `peers=4 started=1`, `Enemies active=7`; у Client/P3/P4 `EnemySync applied 7/7 room=11`.
- **`s185` (4 игрока, бой):** Client `warp 330 370; fight 170 -1 42 220` → `fight swing=1 tgt id=100783 dist=26.2` → Host `deactivated=1` → P3 и P4 `Client suppressed enemy=100783 obj=170 (removed on host)` → у всех клиентов `EnemySync 6/6 room=11`, Host `Enemies active=6`; Client также подавляет `obj=183` (`200700`). Скриншот `docs/screenshots/21-room11-4p-combat-sync.png`. Логи `work/qa/out/s165-*`, `s167-*`, `s179-*`, `s184-*`, `s185-*`; скрипты `work/qa/s165_*.txt`, `s167_*.txt`, `s179_*.txt`, `s184_*.txt`, `s185_*.txt`, заголовок `s168_probe.txt` (1–55).

### 3.6. Нокдаун, казнь, смерть игрока и QA-телепорты (`s186`–`s209`, 24–25 декабря 2026)
- **Нокдаун:** после одного точного удара враг `obj=170` исчезает из `Enemies active` (7 → 6), на его месте `obj=80 par=-100` (`objKnockedOut`). Семейство `par=145` (`obj=83/174/175/176/177`) — дрейфующий вторичный маркер, не тело (в `s199` `warpent -1 145` приводял к мёртвому игроку). Без казни враг встаёт через ~3.3–7 с с новым `instance_id` (`200xxx`; в `s223` — 3.3 с).
- **Казнь:** `keytap space` при игроке в ~≤30 px от `obj=80` (или `warpent 80 -1 0 0`) → `player_found=0 pobj=-1`, на месте маркера `obj=189 par=1071`, `view` уезжает на сцену, враг не респавнится. `s204`: через ~2.4 с игрок вернулся (`pobj=185`, `(210.5,379.4)`), ЛКМ оставил труп `obj=51` и `1000PTS`. `s202`, `s208`, `s209`: финишер завис на 5–10+ с (игрок не вернулся, фон вне комнаты циклически меняет цвет). Причина не установлена; в сетевом коде казнь не участвует. `s203`: `Space` при 58 px → roll-dodge (70 px).
- **Смерть игрока:** живой локальный игрок в room 11 — `obj=185 par=36`, мёртвый — `obj=85 par=36` (`PRESS R TO RESTART`); `status` печатает `pobj=`. У фургона снаружи (`warp 304 620`) безопасно; в доме враги (`obj=170/184`) убивают за 1–4 с.
- **QA (`src/core/qa_script.cpp`, закоммичено вместе с доками):** `warpent <obj> <par> <dx> <dy>` / `cursorent ...` — телепорт игрока/курсора к ближайшему активному экземпляру с offset (`par=-1` wildcard); `fight ... [max_swings]` — стоп после N-го свинга; `fight_step` останавливается на 88% `range`, допуск наведения 5 px; `status` выводит `pobj=`.
- **Логи/скрипты:** `work/qa/out/s186`–`s209*.log`, `work/qa/s186_*.txt`–`s209_host.txt`; парсер `work/qa/plog.py <tag-Host> [summary|dumps|all|room]` (в `.gitignore`, не в репо).

### 3.7. Постоянный нокдаун хоста, мёртвые тиммейты и `s210`–`s211` (25 декабря 2026)
- **`KnockdownTracker` (`include/game/knockdown_tracker.hpp`, host-only, протокол v4 без изменений).** В хост-ветке `src/core/mod_main.cpp` на 10-Гц тике рядом с `read_world_enemies()` читаются маркеры `obj=80` (`read_world_instances_by_object(80, -1)`), трекер помечает пропавшего врага как сбитого, если маркер был ≤100 px от его последней позиции, и возвращает свежий инстанс, появившийся ≤100 px от места падения в течение 15 с. Хост деактивирует его (`+0xD4`) до сборки `EnemySync`, исключает из снимка и логирует `Host suppressed revived enemy=<id> obj=<obj> pos=(x,y) (knockdown kept permanent, dropped (x,y) <ms> ms ago)`. Убитые (без маркера) и снятые клиентским `Kill` (`forget`) не запоминаются. CTest `knockdown_tracker` (11 кейсов) → **16/16**.
- **`s210` (соло):** свинг по `100784` (7 → 6), игрок жив и ушёл на `warp 304 640`, к `t3s` враг встал `id=200533 obj=170` — в соло хост-ветка не активна (нет `Connected`), это ожидаемо.
- **`s211` (2 игрока, Host+Client, живое доказательство):** Host: `warpent 170 171 -22 0; fight 170 -1 24 14 1` → `fight swing=1 tgt id=100783 dist=8.8`, `Enemies active=6`; Client: `EnemySync applied 7/7 room=11 seq=277` → `Client suppressed enemy=100783 obj=170 (removed on host)` → `EnemySync applied 6/6 room=11`; через 3.6 с Host: `Host suppressed revived enemy=200627 obj=183 pos=(483.3,460.3) (knockdown kept permanent, dropped (480.5,461.0) 3648 ms ago)`. Host `Enemies active=6` и Client `6/6` на `t3/t6/t9/t12`, id `200627` клиенту не приходил. Это же первое живое **host-kill → `Client suppressed` в room 11**. Логи `work/qa/out/s211-Host.log`, `s211-Client.log`; скрипты `work/qa/s211_host.txt`, `s211_client.txt` (построены из `s179_*.txt` строками 1–60 + хвост).
- **Мёртвый удалённый игрок:** `PlayerStatePayload.flags` bit0 = 0 при `obj=85 par=36` (`game::is_dead_player_state` в `include/game/hm2_state.hpp`), оверлей не рисует его спрайт, `together` не считает его присутствующим. Static_assert'ы в `tests/enemy_sync_test.cpp`.

### 3.8. QA `walkent` и казнь в room 11 (`s212`–`s226`, 25 декабря 2026)
- **`walkent <obj> <par> <dx> <dy> [frames]`** (`src/core/qa_script.cpp`): как `warpent`, но игрок идёт к ближайшему активному инстансу через WASD (`walkto`); `warp_local_player` (`src/game/hm2_state.cpp`) получил fallback на неактивный слот `par=36` (в финишере слот отсутствует, warp всё равно `ok=0`).
- **`range` для `fight`:** `range=24` даёт удар с 22 px и промах; рабочий — `range=18` (порог 15.8 px), свинги с `dist` 6–17.
- **Сбитые встают через ~3.3 с**, не через 7 с (`s223`: `184` сбит в 57.26 → `200607 obj=183` в 60.54).
- **`Space` у `obj=80` — лотерея:** `s213` (28 px) и `s225` (стоя на маркере) — roll на 70 px; `s214` (`walkent 80 -1 0 0`, 1.5 px) — `Space` → `pobj=85` сразу (умер, труп `obj=51` и кровь); `s219`/`s222` — финишер завис (`player_found=0` 10+ с); `s216`/`s217`/`s220`/`s224` — возврат мёртвым (`pobj=85`); `s223`/`s226`/`s227` — нажатия `Space` после `warpent 80` не были казнями (roll'ы, смерть `pobj=85` или зависший финишер; см. поправку в 3.9). Чистый возврат живым — только `s204` (1000 PTS). Причина различий не найдена; вероятно, исход зависит от живых врагов рядом/в момент возврата.
- **Волна:** `s223`/`s226` — `184` + три `170` (+ `230`→`170`) сбиты за 1.3 с → `Enemies active` 7 → 2 (`186`, `229`); после казни воскресшие возвращаются, комната не зачищается. `deact -1 0 1` → `Enemies active=0`, без `LevelComplete` (`s215`); `walkto 304 680`/`240 600` у фургона — таймаут коллизии (`s221`). Логи/скрипты: `work/qa/out/s212`–`s227*.log`, `work/qa/s212_host.txt`–`s227_host.txt`.

### 3.9. Изоляция vanilla-сохранений в staged-режиме (`s228`–`s233`, 25 декабря 2026)
- **Код (закоммичено в этом коммите):** `include/persist/vanilla_save_policy.hpp` — чистая `map_vanilla_save_path` (case-insensitive, смешанные разделители, срез `\\?\`, сама папка → корень редиректа, sibling-префиксы не матчатся); `include/persist/vanilla_save_isolation.hpp` + `src/persist/vanilla_save_isolation.cpp` — 9 MinHook-хуков kernel32 (`CreateFileW`, `GetFileAttributesW`, `GetFileAttributesExW`, `FindFirstFileW`, `FindFirstFileExW`, `CreateDirectoryW`, `DeleteFileW`, `MoveFileExW`, `RemoveDirectoryW`), `thread_local` guard, ленивое создание каталогов через оригинальный `CreateDirectoryW`, батч `create_and_queue` + один `MH_ApplyQueued`, `std::atomic<bool> g_active`, отказ при перекрытии корней.
- **Порядок установки в `initialize_mod`:** `install_dx9_hooks()` → `install_vanilla_save_isolation_from_config()` (внутри — `save_sync` с `-coop_instance_saves`). Если изоляцию поставить раньше DX9-хуков, игра успевает вызвать `Direct3DCreate9Ex` до их установки: `s231` — лог без `Direct3DCreate9Ex called`, без ImGui/QA, но с `RoomFlow room=384`; возврат порядка → `s232`/`s233` работают. `install_dx9_hooks` терпит `MH_Initialize() == MH_ERROR_ALREADY_INITIALIZED`.
- **Условие:** только валидный staged-прогон (`HM2-Coop-Diagnostics\dual-*\Host|Client\Game\HotlineMiami2.exe` + `receipt.json`, `nNumberOfLinks==1`, без reparse). Вне staged-режима хуки не ставятся; невалидный opt-in отключает и сохранения мода, и хуки. `vanilla_save_redirect_roots` в `src/persist/save_sync.cpp`.
- **Тест:** `tests/vanilla_save_test.cpp` (CTest `vanilla_save_isolation`, TIMEOUT 60) — кейсы политики 1–16 + probe-режим `--probe <vanilla> <redirect> <sibling> <outside>` (реальные Win32 create/write/read/attributes/FindFirstFile/каталоги/MoveFileEx/DeleteFile через хуки); **CTest 17/17**, Python 27 OK (первый прогон CTest дал флейк `two_process_net_loss` под нагрузкой, повтор — Pass).
- **Живое доказательство `s232`/`s233`:** staged-копия `C:\Users\kosty\hm2s3\HM2-Coop-Diagnostics\dual-test`, скрипт `work/qa/s233_stage.txt` (`wait 900; stage1; status; wait 600; stage2; status; log done; end`), `run_staged.py --clean --port 48263`. Лог: `39.431 Mod saves staged` → `39.463 Hooked Direct3DCreate9Ex/Create9` → `39.496 Vanilla save isolation active (9 file hooks): C:\Users\kosty\OneDrive\Документы\My Games\HotlineMiami2 -> ...\dual-test\Host\ModSaves\vanilla` → `39.509 Direct3DCreate9Ex called` → `Present hooks` → `WAD` → `ImGui` → `QA Script loaded` → комнаты `265`, `384`. В sandbox-слое: `Host\ModSaves\coop_profile.dat` 8 Б и `Host\ModSaves\vanilla\savedata.vfs` **1024 Б** (sha256 `c025467e523ca168…`, mtime 02:22:05 — записан игрой через редирект). До/после не изменились: sandbox-Documents `savedata.vfs` 1143 Б `8f631beb5c783ce8…` mtime 02:12:11 и реальный `C:\Users\kosty\OneDrive\Документы\My Games\HotlineMiami2\savedata.vfs` 1355 Б `0f509731d4d6be80…` (август 2026); `documents savedata untouched: True`.
- **Поправка к `s223`–`s227`:** в `s223` игрок сдвинулся +22 px в стену, маркер `200605` уехал, `Enemies active` 2 → 5; в `s226` два `Space` — roll'ы, третий → `pobj=85`; в `s227` первый `Space` — roll, второй запустил финишер, игрок не вернулся (`player_found=0`, `warpent ok=0`, `Enemies active=6`). «Две казни в s223» — ошибка чтения лога; чистая казнь с возвратом живым — только `s204`.
- **Не покрыто:** Steam Cloud / `steam_autocloud.vdf` / `userdata`, другие ПК/профили, не-staged запуск с OneDrive-профилем, поведение при `Debug`/нестандартных путях.

### 3.10. QA-фильтры по id, `moveent`, доведённый `fight` и полная зачистка room 11 (`s234`–`s260`, 25 декабря 2026)
- **Код (в этом коммите):** `find_nearest_active(..., int32_t id_filter = 0)` (`include/game/hm2_state.hpp`, `src/game/hm2_state.cpp`); `warpent`/`cursorent`/`aimenemy` — id 5-м аргументом, `walkent`/`fight` — 6-м (`src/core/qa_script.cpp`); новая операция `moveent <obj> <par> <x> <y> [id]` (`game::move_active_instance`) — переставляет активный инстанс, пишет только нативную позицию `node+0x60/0x68` (запись GML-слотов x/y 41/42/63 и 44/45/64 врагу ломала попадания: `s253`/`s254` — курсор не доходил/свинги без попаданий; после отката на нативную запись `moveent` на псевдо-`fight` в `s255` сбил пса с 10 px).
- **`fight_step` (`src/core/qa_script.cpp`):** `g_fight_settle = 1` (было 2), лог каждые 8 кадров с `ppos=`, авто-шаг WASD только при `dist > range + 8` (18 + 8 = 26 px) плюс fallback после 24 кадров (`dist > 0.9*range`). Причина: в `s256` k4 (100781) шаг в зоне 18–22 px вместе с бегущим навстречу врагом и stale-снимком протащил игрока сквозь цель (свинг с dist 2.0 не засчитан, игрок погиб); в `s258`/`s259` пульсирующий шаг (1 кадр из 3) не догонял `obj=186`.
- **Механика удара:** свинг с `dist` 0.5–18.0 сбивает; `dist` 16.0 в `s255` (запись GML-слотов) не засчитан. `obj=186` (`100945`) уползает по x 488 → 515 (~1.1 px/кадр) и бьёт с ~28 px; надёжно бьётся первым, `warpent -20` без пре-ожидания, авто-шаг успевает за ним (`s260` k1: dist 8.5). С `id` в `fight`/`cursorent` цель выбирается точно; без `id` `fight 170 171` берёт ближайшего `170`.
- **Спящие `229`/`230`** (`101175`/`101176`) просыпаются, когда игрок ближе ~40–50 px, и становятся `obj=170` с новым id (`200xxx`), поэтому `warpent` к `100781` (около (200,200)) будит `101176`; добиваются nearest-`170` ударом или пробуждением `warpent <par> -1 -40 0 <id>` + `wait 10`.
- **Живой 2P-прогон `s260` (Host + Client, `gen_s260.py` → `work/qa/s260_host.txt`, `s260_client.txt`):** Host: `100945` (186, dist 8.5) → `100783` (12.5) → `100947` (184, 10.0) → `100784` (0.5) → `100781` (11.0) → `Enemies active` 7 → 1; `wake 101176/101175` + nearest-`170` (`200584`, dist 12.0) → **`Enemies active=0`**, `pobj=185` на `(304,640)`; `after_all`/`after_2s`/`after_6s` — `Enemies active=0`. Хост подавил все 7 возвратов: `200575 obj=183`, `200582 obj=170`, `200583 obj=183`, `200588 obj=170`, `200590 obj=170`, `200592 obj=170`, `200594 obj=170` (`knockdown kept permanent`). Client: `EnemySync applied 7/7 room=11` → `Client suppressed enemy=100945/100783/100947/100784/101176/100781/101175 (removed on host)` → `EnemySync applied 0/0 room=11` (`c1`–`c4`), `Enemies active=0`, `pobj=185` на `(304,588)`.
- **Почему нет `LevelComplete`.** После `Enemies active=0` игра остаётся в room 11 (6+ с, `view` у фургона; скрин `work/qa/out/s260-Host-after_6s.png` — фургон без выхода/стрелки, 0PTS; `s260-Client-c4.png` — клиент стоит у фургона). Как и `deact -1 0 1` (`s215`), наш ноль активных врагов не запускает GML-условие завершения уровня. В дампе `instances` после зачистки из «военных» семейств остался только `200572 obj=177 par=145` (дрейфующий маркер, не тело); все `par=171` исчезли. Рабочая гипотеза: игра считает настоящие убийства (казнь/труп `obj=51`/счётчик уровня), а не нокдауны/деактивацию; следующий шаг — искать счётчик через `stateall` в начале комнаты/после удара/после казни или добиться реального убийства последнего врага.
- **Логи/скрипты:** `work/qa/out/s234`–`s260*.log`, `work/qa/gen_s248.py`–`gen_s260.py`, `work/qa/section_summary.py <Host.log>` (сводка по секциям: enemies/pobj/swings/suppressed), `work/qa/sumlog.py <log> [N]`, `work/qa/list_ops.py`.
- **Тесты:** Win32 Release собран, CTest **17/17**, Python **27 OK** (после правок `hm2_state`/`qa_script`).

## 4. Что осталось сделать (по приоритету)

### Приоритет 1 — Боевая комната 11: полный проход главы, бой, триггеры
1. **Пройти room 11 до конца.** Вход в активную сцену подтверждён на 2, 3 и 4 игроках (`s165`, `s167`, `s184`), зачистка всех 7 врагов — на 2 игроках (`s260`: `Enemies active=0` на хосте и клиенте, `EnemySync 0/0`, все 7 возвратов подавлены, игрок жив) и **соло реальными казнями** (`s303`/`s304`: 7 трупов `obj=51`, `7000PTS`, сцена завершения уровня). После зачистки игра остаётся в room 11, но дом доступен: `warp` двигает игрока и камера следует (`s306`); в `_v306_map10.png` найдена **деревянная лестница** (world ≈ `x 335..425, y 0..60`, площадка `y≈58..87`, проём `y≈87..95`). Следующий шаг: после зачистки дойти/доехать до лестницы естественным ходом (`hold w` из коридора, `walkto`) и поймать `Room changed` (следующая комната/второй этаж); если не сработает — искать триггер выхода в других объектах дома/фургона или счётчик в `stateall`. Для 2P повторить зачистку реальными казнями (сейчас 5/7 в `s307`; `obj=186` — стрелок, уползает и бьёт с ~28 px; `gen_s313.py` пробует `hunt 947` + `finishall guard_radius=240`).
2. **Синхронизировать бой:** урон/HP, оглушение/нокдаун отдельным событием (сейчас `Kill`), оружие в руках удалённого игрока (спрайты `spr*Walk9mm/Shotgun/Bat` уже есть), снаряды, нативную анимацию смерти/труп на клиенте после убийства хостом, респавн. Host-kill → client suppression в room 11 подтверждён в `s211` (Host бьёт `100783` → `Client suppressed` → `6/6`; возврат сбитого подавлен трекером); на клиенте враг просто исчезает без трупа/анимации.
3. **Сюжет/диалоги/переходы:** триггеры, диалоги, `LevelComplete`, переходы глав, повтор для 3 и 4 игроков. Сейчас клиент должен сам проходить меню/триггеры; форсированный `RoomFlow` в игровые/интро-комнаты небезопасен (краши `2→8`, `0→82` в GML Variant copy, корень не найден).
4. **Живая матрица 2/3/4:** вход в room 11 есть у 2 (`s165`), 3 (`s167`) и 4 (`s184`/`s185`) игроков; осталось повторить полный проход главы всеми составами, включая управляемый ввод P3 в 3P-составе (`s167` P3 застрял в room 0).

### Приоритет 2 — Туториал и полигон боя
- Туториал: после подавления врагов на хосте у клиента в комнате 2 остаётся невидимый барьер на лестнице в `(564, ~236.3)`; `2→8` override отложен. Туториал не является ядром поставки; комната 11 теперь основной полигон.

### Приоритет 3 — Кампания, сюжет, сохранения
- Триггеры/диалоги/`LevelComplete`/переходы глав, выбор маски, продолжение с сохранения; сейчас кампания не синхронизируется.
- Штатные `savedata.vfs` в staged-прогоне изолированы хуками (`s233`), но Steam Cloud/`userdata` не изолируются; в не-staged запуске сохранения игры остаются общими для Windows-пользователя. Реальные Steam/OneDrive-сейвы не трогать.

### Приоритет 4 — Сетевые и релизные ворота (`ROADMAP.md`)
- Живая матрица 2/3/4 игрока: пройти одну неизменённую главу кампании всеми составами.
- Реальный ввод (физическая клавиатура/мышь), Alt+Tab/потеря фокуса.
- Разные физические ПК (LAN/VPN/интернет), потеря пакетов 5–10%, высокий пинг; надёжная доставка `RoomFlow`/`StoryEvent`/`SaveSync`.
- Полное прохождение кампании с переходами глав и чекпоинтом quit/relaunch/resume на одноразовых сейвах.
- После этого — повышать версию и собирать релиз; сейчас `1.1.0-dev.4` релизом не является.

## 5. Правила и грабли

1. **Не изменять** оригинальные `.exe`/`.wad` в папке Steam-игры; **не включать** игровые файлы в релизные архивы; **не перезаписывать** реальные сохранения пользователя.
2. После правок кода: Win32 Release сборка + `CTest` (17/17, включая `vanilla_save_isolation`) + Python unittest (27 OK), затем живая проверка на процессах `HotlineMiami2.exe`. Юнит-тесты не заменяют живое доказательство.
3. `work/qa`, `work/qa/out`, `work/quiet-game`, `build_*`, `dist` — ignored; коммитить только исходники/доки/тесты. Пуш:
   `git -c credential.helper= -c "credential.helper=!gh auth git-credential" push origin main`.
4. Sandboxie-ввод: сырые `keytap`/`clicktap`/`rclicktap` работают; `syskey` (`keybd_event`) не доходит; env-переменные не пробрасываются через `Start.exe` (использовать QA-операцию `syncmask`). В боксе `HM2P3` не вызывать `wakewindow` (процесс замолкает); в 4P-прогонах P3 — `wait 420` без `wakewindow`, P4 — `wait 720` с `wakewindow`. Иногда Sandboxie теряет синтетический ввод хоста в комнате 0 — просто перезапустить прогон.
5. `run_game.py` не запускать с несуществующим путём к скрипту; скрипт QA завершать `log done` и `end`.
6. Консоль PowerShell портит UTF-8 кириллицу в выводе — читать логи через Python с `io.TextIOWrapper(..., encoding='utf-8', errors='replace')` или helper-скрипты.
7. `status pos` — центр камеры/коллизии; спрайт игрока смещён примерно на 28–32 px влево по x. При навигации сверять `pos`/`view`, а не только пиксели спрайта.
8. `warp` пишет позицию напрямую и на проверенных координатах не запускает комнатные выходы; естественные `walkto`/клавиши предпочтительнее.

## 6. Ключевые файлы

- `src/core/mod_main.cpp` — хуки, клиентский enemy/door/CombatEvent-синк, `syncmask`, `on_room_pre_step`/`on_room_post_step`, `RoomFlow`.
- `src/game/hm2_state.cpp` — хук `RoomManager::Step`, чтение/применение врагов и дверей, `warp`, дампы мира/инстансов/состояний.
- `src/core/qa_script.cpp` — QA-операции: `syncmask`, `walkto`, `warp`, `warpent`, `moveent`, `walkent`, `cursorent`, `aimat/aimenemy/fight` (`max_swings`, id-фильтр 6-м аргументом), `key/keytap/syskey`, `clicktap/rclicktap`, `state/stateall/dumpworld/instances`, `status` (`pobj=`), `enemies`, `shot`, `log`.
- `src/ui/overlay.cpp` — DX9-оверлей и инъекция ввода (`inject_raw_key/mouse`, `wake_window_focus`, `force_foreground`, `inject_sdl_*`, `inject_win_click`).
- `include/core/room_flow_policy.hpp` — единственное место правила «какие клиентские RoomFlow можно форсировать» (`0→118`, `118→7`; остальное deferred).
- `include/game/enemy_filter.hpp`, `include/game/door_filter.hpp`, `include/game/hm2_state.hpp` (`is_dead_player_state`: `obj=85 par=36`), `include/game/knockdown_tracker.hpp` (постоянный нокдаун хоста; CTest `knockdown_tracker`).
- `include/net/protocol.hpp`, `include/core/version.hpp`.
- `include/ui/room_hud.hpp`, `src/ui/overlay.cpp` — Room HUD hints для front-end/intro/pause.
- `tests/enemy_sync_test.cpp`, `tests/level_select_test.cpp`, `tests/room_hud_test.cpp`, `tests/vanilla_save_test.cpp`, `tests/test_campaign_exit.py`, `tests/test_campaign_log_handoff.py` (всего 17 CTest + 27 Python-тестов).
- `include/persist/vanilla_save_policy.hpp`, `include/persist/vanilla_save_isolation.hpp`, `src/persist/vanilla_save_isolation.cpp` — политика и хуки изоляции vanilla-сохранений.
- `.github/workflows/build.yml` — Windows CI: configure/build/CTest/Python tests.
- `work/qa/run_game.py` — запуск Sandboxie-стенда; `work/qa/run_staged.py` — staged-прогон с `-coop_instance_saves` (хэши `savedata.vfs` до/после).
- `work/qa/s165_host.txt`, `work/qa/s165_client.txt` — эталонный 2P NEW GAME → room 15 → room 5 → room 11; логи `work/qa/out/s165-Host.log`, `s165-Client.log`.
- `work/qa/s184_host.txt`, `s184_client.txt`, `s184_p3.txt`, `s184_p4.txt` — эталонный 4P-прогон до room 11 (`peers=4`, `EnemySync 7/7`); `work/qa/s185_client.txt` — тот же вход + `warp 330 370; fight 170 -1 42 220` (живой удар Client → `deactivated=1` → `6/6` у всех). Логи `work/qa/out/s184-*.log`, `s185-*.log`.
- `work/qa/s179_host.txt`, `s179_client.txt` — 2P-бой в room 11 (chase + один свинг); логи `work/qa/out/s179-Host.log`, `s179-Client.log`.
- `work/qa/s166_r11_probe.txt` — одиночный зонд room 11: `Enter` снимает карточку маски, открывает фургон `North West 188th St` / HUD `CUTS`; сетка скринов `work/qa/out/v_s166_grid.png`; `work/qa/s168_probe.txt` — заголовок входа 1–55 (до `wait 90; wakewindow; keytap enter`).
- `work/qa/s151_map.txt` … `s163_van_probe.txt` — исследование комнаты 15 и триггера; карта `work/qa/out/v_room15_fullmap.png`, аннотированные скрины `v_s160_y240.png`, `v_s162_garage_ann.png`.
- `docs/screenshots/20-down-under-2p-room11.png` — Host+Client в room 11 (7 врагов, sync 7/7).
- `docs/screenshots/21-room11-4p-combat-sync.png` — 4 игрока в room 11: Host/Client/P3/P4 после удара Client (`deactivated=1`, `EnemySync 6/6`, `Client suppressed`).
- `ROADMAP.md`, `docs/DEV4.md`, `docs/KNOWN_ISSUES.md`, `docs/TESTING.md`, `CHANGELOG.md`.
