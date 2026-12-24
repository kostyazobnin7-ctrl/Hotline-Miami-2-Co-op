# HANDOFF_FOR_NEXT_AGENT.md — Hotline Miami 2 Co-op Mod (1.1.0-dev.4)

Обновлено: 2026-12-24, после коммита `7776320` (`origin/main`).
Коротко: мод в состоянии разработки `1.1.0-dev.4`, протокол `HM2C v4`. Базовая сетевая синхронизация и убийства врагов проверены вживую в туториальной комнате 2; сейчас идёт живое исследование входа в кампанию (комната 15 «Down Under»). До релиза не готов — см. `ROADMAP.md`.

## 1. Где всё лежит

- **Папка проекта (исходники, сборка, тесты, релиз):**
  `C:\Users\kosty\.gemini\antigravity\scratch\Hotline-Miami-2-Co-op`
- **GitHub-репозиторий:** `https://github.com/kostyazobnin7-ctrl/Hotline-Miami-2-Co-op`
  - ветка `main`, последний коммит `777632077689b5d504f4aa10320f43ec47709049` (`Broaden enemy/door sync families, live room 2/8 checks, defer gameplay RoomFlow overrides`)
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

# Юнит-тесты (на коммите 7776320 — 14/14 PASS)
& "C:\Program Files\CMake\bin\ctest.exe" --test-dir build_dev2 -C Release --output-on-failure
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
- Клиентский `RoomFlow` override откладывается, если у клиента есть активный локальный игрок в комнате (`on_room_pre_step` в `src/core/mod_main.cpp`). Front-end переходы (`0→118`, `118→7`) работают; override в игровую комнату принудительно включается битом 5 `syncmask`.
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

### 3.3. Что сделано уже после коммита `7776320` (только ignored `work/qa`)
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

## 4. Что осталось сделать (по приоритету)

### Приоритет 1 — Выход из комнаты 15 в боевую кампанию и живой кооп в кампании
1. Продолжить с точки входа в гараж: из `(106.2,246.5)` (после `warp 142 240; walkto 108 240` или естественным путём через `walkto` из зала вниз-влево) подойти вплотную к цветному фургону с разных сторон (зад/бок/кабина), пробовать `space`, `enter`, `e`, `f`, `clicktap`, `rclicktap`, удержание/повтор, а также `walkto` внутрь/вокруг фургона. Проверить, не требуется ли сначала поговорить с NPC/дожать диалог (хотя 45 Enter не меняли комнату) или активировать объект в аркаде/доме.
2. Если взаимодействие не находится — искать триггер в данных/коде: `work/quiet-game/HotlineMiami2.exe` (YYC), сканеры `work/qa/exe_scan.py`, `disasm.py`, `disasm_crash.py`; смотреть строки/скрипты, связанные с `rmParty`/van/garage/transition, объекты комнаты 15 и их GML-состояния (`state`/`instances`/`dumpworld` в QA). Существующие RVA/смещения движка — в `docs/REVERSE_ENGINEERING.md` и истории git (старый v1.0 handoff).
3. Как только комната сменится: зафиксировать исходную/целевую комнату и `RoomFlow seq`, затем прогнать 2 процесса Host+Client в комнате 15 и следующей боевой сцене. Проверить, работает ли клиентский override в игровую комнату кампании или всё ещё нужен deferral; краш `2→8` (`0xC0000005` на `HotlineMiami2.exe+0x15192f` в GML-копировании Variant) корнем не устранён — `syncmask` и логи в помощь.

### Приоритет 2 — Бой и туториал
- Сейчас синхронизируются только позиция/угол врага и его исчезновение. Нет: урона/HP, оглушения/нокдауна, оружия в руках удалённого игрока (спрайты `spr*Walk9mm/Shotgun/Bat` уже есть в `.meta`), снарядов, нативной анимации смерти/трупа на клиенте после убийства хостом, респавна.
- Туториал: после подавления врагов на хосте у клиента в комнате 2 остаётся невидимый барьер на лестнице в `(564, ~236.3)`; `2→8` override отложен. Туториал не является ядром поставки, но это лучший полигон для боевого синка.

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
- `include/game/enemy_filter.hpp`, `include/game/door_filter.hpp`, `include/game/hm2_state.hpp`.
- `include/net/protocol.hpp`, `include/core/version.hpp`.
- `tests/enemy_sync_test.cpp`, `tests/level_select_test.cpp` (и остальные 12 тестов).
- `work/qa/run_game.py` — запуск Sandboxie-стенда.
- `work/qa/s151_map.txt` … `s162_natural_garage.txt` — последние сценарии комнаты 15; свежие логи `work/qa/out/s157-Host.log` … `s162-Host.log`; карта `work/qa/out/v_room15_fullmap.png`, аннотированные скрины `v_s160_y240.png`, `v_s162_garage_ann.png`.
- `ROADMAP.md`, `docs/DEV4.md`, `docs/KNOWN_ISSUES.md`, `docs/TESTING.md`, `CHANGELOG.md`.
