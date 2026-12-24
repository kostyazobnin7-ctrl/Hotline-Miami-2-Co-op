# Тестирование (Testing)

## 1. Автономный тест сетевого протокола (`hm2_net_test.exe`)
- Команда: `python tools/build.py --test`
- Проверяет:
  - привязку UDP-сокетов хоста (`47800`) и клиента (`47801`);
  - рукопожатие `HELLO` -> `WELCOME`;
  - обмен 20 пакетами `PLAYER_STATE` и точность полученных координат;
  - отклонение клиента с несовпадающим `EXE CRC32` (`RejectReason::ExeMismatch`).
- Последний прогон: **PASS** (`Connected: OK`, `Pkts(H=25/25, C=25/25)`, `Reject check: OK`).

## 2. Интеграционный тест 2 экземпляров `HotlineMiami2.exe`
- Подготовка: `python tools/stand.py setup --count 2`
- Запуск: `python tools/stand.py run --clients 1`
- Остановка: `python tools/stand.py stop`
- Проверяет:
  - одновременный запуск двух копий `HotlineMiami2.exe` (`p1` и `p2`) без конфликта Steam/Mutex;
  - загрузку `winmm.dll` и проверку `CRC32=0x78060780`;
  - перехват `Direct3DCreate9Ex -> CreateDeviceEx -> PresentEx/ResetEx` и инициализацию Dear ImGui DX9;
  - реальное UDP-соединение `p2 -> p1` (`Connected to host! Assigned player_id=1`);
  - чтение смены `Room=0 -> 386 -> 265 -> 0 -> 118 -> 7 -> 2`;
  - детекцию локального игрока (`obj=35, par=36`), интерполяцию и мировой рендер удалённого игрока в `Room=2` (`[P2] ClientP2` и `[P1] HostP1`).

## 3. Визуальные доказательства (Screenshots)
- `artifacts/screenshots/01-mod-loaded.png` — загрузка мода и оверлей `F8` в главном меню HM2.
- `artifacts/screenshots/02-multiplayer-connected.png` — подключение двух живых экземпляров HM2 (`Host` и `Client`).
- `artifacts/screenshots/03-player-detection.png` — детекция локального игрока в `Room=2` (`pos=(360.0, 480.0)`).
- `artifacts/screenshots/04-remote-player-rendered.png` — отрисовка удалённого игрока `[P2] ClientP2` на стороне хоста в `Room=2`.
- `artifacts/screenshots/05-movement-synchronization.png` — синхронизация движения: `p2` сместился в `(510.0, 480.0)` и видит `[P1] HostP1` на `(360.0, 480.0)` (`RTT: 15ms`).
- `artifacts/screenshots/06-m8-roomflow-lobby-p1.png` и `07-m8-roomflow-lobby-p2.png` — интеграционный тест Milestone 8 (`RoomFlow` + обновлённый Lobby UI `490x340` с `[ACTIVE]`, `[READY]`, без обрезки строк).
- `artifacts/screenshots/08-m9-animated-character-p1.png` и `09-m9-animated-character-p2.png` — анимированный топ-даун рендер удалённого игрока (шагающие ноги, плечи, маска) и `LevelRestart`.
- `artifacts/screenshots/10-m10-four-players-in-game.png` — все 4 реальных игрока (`HostP1`, `ClientP2`, `ClientP3`, `ClientP4`) одновременно в игровой комнате `Room=2` (`Peers: 4`, разброс входа ~2 мс).
- `artifacts/screenshots/11-m11-door-test.png` и `12-m11-door-synced-client.png` — живой тест физического открывания двери `(192, 452)` в `Room=2` (`Host door moved ang=38.2` -> `Client synced door ang=38.2`, задержка 28 мс), отображение `Co-op Save: room=2 [Resume Saved Room]`, а также сборка/установка `v0.1.0-rc1`.
- `artifacts/screenshots/13-original-sprites-2p.png`, `14-original-sprites-4p.png`, `15-original-sprites-animation.png` — живой 4-player тест оригинальных спрайтов HM2 (`Jacket`, `PigButcher`, `Tiger`, `Bear`), загруженных напрямую из `hlm2_data_desktop.wad` (`AGAR` + `AGTEXTUREPACKER` `.meta`, WIC PNG -> DX9Ex текстуры).
- `artifacts/screenshots/16-main-menu-coop-entry.png` – `19-character-selection.png` — нативная интеграция в главное меню HM2 (`CO-OP [C]`), подменю Co-op, 4-Player Lobby с 4 живыми процессами и экран выбора персонажа (`Jacket`, `PigButcher`, `Tiger`, `Bear`).

## 4. Тесты Milestone 8 (Integration, 4-Player & Stability)
- **Автономный тест (`hm2_net_test.exe`):** `Connected: OK`, `Lobby Ready: OK, Start: OK`, `World Sync (RoomFlow/Doors/StoryEvent): OK`, `4-Player & LobbyFull check: OK`, `Stability (Malformed/Disconnect/Reconnect): OK`, `Reject check: OK`.
- **Живой 4-экземплярный тест (`p1`–`p4`):** все 4 процесса `HotlineMiami2.exe` подключились (`player_id=0..3`, ники `HostP1`, `ClientP2`, `ClientP3`, `ClientP4`), `Ready=1`, `crash: False`.
- **Релизный пакет (`dist/hm2-coop-v0.1.0`):** проверена установка `winmm.dll`, запуск игры с инициализацией хуков, и чистое удаление; оригинальная папка Steam не изменена.

## 5. QA-драйвер, живой стенд Sandboxie и бой (1.1.0-dev.4)

Флаг `-coop_script <файл>` включает построчный QA-сценарий (в обычной игре не активен). Команды: `wait`, `waitroom <id> [кадры]`, `waitroomnot <id> [кадры]`, `waitplayer`, `waitconnect`, `waitstarted`, `waitpeer`, `key <имя> <down|up>`, `keytap`/`hold <имя> [кадры]`, `syskey <имя> <down|up>`, `click`/`clicktap`, `rclick`/`rclicktap`, `mclick`/`mclicktap`, `sdlclicktap`/`sdlrclicktap`/`sdlmclicktap`, `sdlclickat x y [right] [hold]`, `sdlmousemove dx dy`, `sdlmousemove_at x y`, `wheel`, `mousemove dx dy`, `forcefocus`, `wakewindow`, `cursorat x y`, `clickat x y [right]`, `releaseall`, `walkto x y [кадры]`, `aimat x y`, `aimto x y [кадры] [tol]`, `aimenemy <obj> <par> [кадры] [tol]`, `fight <obj> <par> [range] [кадры] [max_swings]`, `warpent <obj> <par> <dx> <dy>`, `cursorent <obj> <par> <dx> <dy>`, `enemies`, `deact <obj> <slot> <val>`, `status`, `dumpworld`, `state <obj> <par|*> <слотов>`, `stateall <слотов>`, `shot <bmp>`, `log <текст>`, `end`. `-coop_autotest` (или активный QA-скрипт в localhost-режиме) снимает блокировку ввода по фокусу окна, чтобы синтетический ввод доходил до игры в Sandboxie. `fight` с версии `s179` сам подходит к ближайшей цели через WASD, пока дистанция больше `0.88 * range` (с `s207`), наводит прицел серво (допуск 5 px) и жмёт ЛКМ в радиусе `range`; 5-й аргумент `max_swings` (с `s205`) завершает бой сразу после N-го свинга (`0` — без лимита). `warpent`/`cursorent` (с `s192`) телепортируют локального игрока/прицел к ближайшему активному экземпляру по фильтру `obj`/`par` (`-1` — wildcard) плюс смещение; `walkent <obj> <par> <dx> <dy> [frames]` (с `s214`) ведёт игрока к такому же экземпляру через WASD (`walkto`) без телепорта.

Стенд: `work/qa/run_game.py` запускает `HotlineMiami2.exe` из `work/quiet-game` в Sandboxie (`HM2Host`/`HM2Client`/`HM2P3`/`HM2P4`) с `-coop_localhost -coop_port 48251`, деплоит свежий `build_dev2/Release/winmm.dll` и собирает `coop.log` и BMP-скриншоты в `work/qa/out/`. Боксы `HM2P3`/`HM2P4` добавлены в `C:\Windows\Sandboxie.ini` через `SbieIni.exe set HM2P3 Enabled y`; бэкап конфигурации — `work/qa/out/Sandboxie.ini.bak`.

Проверенный сценарий (`work/qa/s5_tutorial_door.txt`): меню `386 → 265 → 0 → 118` (два Enter: карточка главы) `→ 7 → 2`; в комнате 2 игрок идёт к двери сцены `(192,452)`, поднимается на сцену и добивает оглушённого врага `SPACE`. Контрольные точки: `tut(st=1,down=0)` до, `tut(st=0,down=1,at=(210,408))` после оглушения и `tut(st=0,down=0,body=1,fx=1)` после добивания.

Двухпроцессная проверка боя (`work/qa/s30_*.txt`, `work/qa/s31_*.txt`, план `Continue`): хост рассылает `RoomFlow`, клиент следует `0 → 118 → 7 → 2`; `EnemySync` доставляет врага `id=100141 obj=41 (210,432)` (`applied 1/1`). В `s30` клиент убивает врага `SPACE`, шлёт `CombatEvent`, хост деактивирует врага (`deactivated=1`), оба видят `Enemies active=0`; в `s31` врага убивает хост, клиент получает `0/0` и подавляет локальный инстанс (`Client suppressed`). Полный список ограничений — в [DEV4.md](DEV4.md).

Четырёхпроцессная проверка боя (`work/qa/s40_host4.txt`, `s40_p2_killer.txt`, `s40_watch.txt`; тег `s40b`): `Host`, `Client`, `P3`, `P4` в Sandboxie; все `peers=4`, клиенты применяют `1/1`, `Client` убивает врага `SPACE` → хост `deactivated=1`, `P3` и `P4` — `Client suppressed enemy=100141 obj=41`, затем у всех `0/0` и `Enemies active=0`.

Мышь и прицел в Sandboxie (`work/qa/s34*`–`s38*`, `s43`–`s48`): `wakewindow` + `cursorat 330 362` + `clicktap 3` активируют CONTINUE в главном меню (`0 → 118`); в комнате 2 `rclicktap` подбирает молоток, `clicktap` бьёт, `rclicktap` метает; прицел (`obj=38`) двигается сырыми относительными `mousemove dx dy` (≈ `0.577`/`0.562` мировых px на единицу; после первого события база `(132.1,112.5)`), `mousemove 416 113` ставит прицел в `(371.7,175.8)` (цель `(372,176)`). Подробности — в [DEV4.md](DEV4.md).

Фильтры семейств и комната 8 (`work/qa/s128_*.txt`–`s132_*.txt`, теги `s125`, `s126b`, `s128z`, `s129b`, `s130`, `s132`): `enemy_filter`/`door_filter` расширены на `par=50/1337/...`; в комнате 2 клиент принимает `3/3` и подавляет `obj=41/42/40`, дверь `(192,452)` синхронизируется (`ang=38.2`). Хост в комнате 8 проходит в спальню: `Enemies active=3` (`obj=125 par=1337`, `obj=126 par=50`, `obj=233 par=50`), `aimenemy 125 1337 300 4` + `clicktap 5` убивает девушку (`Enemies active=2`). QA-операция `syncmask <mask>`: `1` — не применять позиции врагов, `2` — не подавлять, `4` — не слать kill-отчёты, `8` — не применять двери, `16` — игнорировать `RoomFlow`, `32` — форсировать `RoomFlow` override в игровой комнате. `s132` (по умолчанию): `Client deferred RoomFlow: 2 -> 8 (seq=6, local player active)`, клиент остаётся в комнате 2 жив (`peers=2`), краша нет; `s128z` без исправления — клиент падает на `2 → 8` (`0xC0000005`, `HotlineMiami2.exe+0x15192f`).

## 6. Живой кооп в комнате 11 (`Down Under`), `s163`–`s185`

Сценарий входа (одинаков для Host/Client/P4): `waitconnect` → `waitroom 265` → `Enter` → `waitroom 0` → `wait 120` → `wakewindow` → `keytap w 5; wait 80; keytap enter 5` → `waitroom 82` → `wait 120; keytap enter 5` → `waitroom 15` → `wait 180` → 16×(`keytap enter 5; wait 80`) → `wait 60` → `warp 115 140; wait 15; walkto 85 140 90` → `waitroom 5` → `waitroom 11` → `wait 90` → `wakewindow` → `keytap enter 5` (снимает карточку маски) → `status/enemies`. В комнате 11 активная сцена: `pos=(304,588)`, view `480x270 vis=1`, HUD `CUTS`, `Enemies active=7`.

- **`s165` (2 игрока, вход):** Host/Client `peers=2`, `Enemies active=7`, у Client `EnemySync applied 7/7 room=11`. Скриншот `docs/screenshots/20-down-under-2p-room11.png`.
- **`s166`/`s168`–`s176` (соло, механика):** `Enter` снимает карточку маски; `Space` — roll-dodge; ЛКМ с дистанции ≤ ~40 px сбивает врага (инстанс исчезает, потом встаёт через ~7 с под новым id); у входа в дом враги убивают за ~2–4 с (`PRESS R TO RESTART`, `R` — рестарт). `fight` с преследованием проверен в `s179`/`s185`.
- **`s179` (2 игрока, бой):** Client: `warp 330 370; fight 170 -1 42 240` → `fight swing=1 tgt id=100784 dist=39.7` → `Client reported enemy=100784 obj=170 room=11`; Host: `Host applied client event kind=3 enemy=100784 room=11 deactivated=1`, `Enemies active=6`; Client: `EnemySync applied 6/6 room=11`, `Client suppressed enemy=200873 obj=183 (removed on host)`.
- **`s167` (3 игрока, вход):** Host+Client+P4 `peers=3`, `started=1`, `Enemies active=7`; у Client и P4 `EnemySync applied 7/7 room=11`. P3 в этом прогоне застрял в комнате 0 из-за `wakewindow` (см. ниже).
- **`s184` (4 игрока, вход):** Host/Client/P3/P4 `peers=4`, `started=1`, `Enemies active=7`; все три клиента `EnemySync applied 7/7 room=11` (`seq=275+`).
- **`s185` (4 игрока, бой):** та же четвёрка; Client бьёт `id=100783` (`dist=26.2`) → `Client reported enemy=100783 obj=170 room=11` → Host `Host applied client event kind=3 enemy=100783 room=11 deactivated=1` → `P3` и `P4`: `Client suppressed enemy=100783 obj=170 (removed on host)` → у Client/P3/P4 `EnemySync applied 6/6 room=11`, у Host `Enemies active=6`; Client также `Client suppressed enemy=200700 obj=183 (removed on host)`. Скриншот `docs/screenshots/21-room11-4p-combat-sync.png`.
- **Песочница `HM2P3`:** `wakewindow` в `HM2P3` обрывает выполнение (лог заканчивается на `wake_window_focus posted`); в `s184`/`s185` скрипт P3 не содержит `wakewindow` (доп. `wait 420`), P4 — `wait 720`; сырые `keytap` работают без `wakewindow`. У `P3`/`P4` окно 1920×1080 — в коллаже скриншоты приведены к 480×270.
- **Логи/скрипты:** `work/qa/out/s165-*.log`, `s167-*.log`, `s179-*.log`, `s184-*.log`, `s185-*.log`; сценарии `work/qa/s165_*.txt`, `s167_*.txt`, `s179_*.txt`, `s184_*.txt`, `s185_*.txt`, `s168_probe.txt` (базовый заголовок входа). Границы подтверждённого: вход в активную сцену на 2/3/4 игроках и одно боевое событие в room 11; полное прохождение комнаты/кампании и полная боевая репликация — ещё нет.

## 7. Нокдаун, казнь и смерть в room 11 (`s186`–`s209`)

Соло-прогоны с заголовком `work/qa/s168_probe.txt` (строки 1–55): безопасный старт после `Enter` — `warp 304 620` (у фургона снаружи); бой — `warpent 170 171 -24 0; wait 3; fight 170 -1 24 14 1` (один свинг); враг сбит (`obj=80 par=-100` на месте, `Enemies active` 7 → 6). Казнь — `warpent 80 -1 0 0; wait 2; keytap space 3`.

- **`s191`–`s199`:** калибровка `warpent`/`cursorent`/`mousemove`; `warpent -1 145` указывает на дрейфующий маркер `par=145`, не на тело; `obj=184` и `obj=170` убивают игрока за 1–2 с; курсор `obj=38` не телепортирует казнь.
- **`s202`:** `Space` при 31.6 px курсора/игрока от `obj=80` → `player_found=0`, `obj=189 par=1071` на месте маркера, `view` уехал на казнь; за 5 с игрок не вернулся, фон вне комнаты циклически менялся (teal → purple → magenta).
- **`s203`:** `Space` при 58 px от `obj=80` → roll-dodge (70 px), казнь не запускается.
- **`s204`:** `warpent 80 -1 0 0` + `Space` → через ~2.4 с `pobj=185` вернулся в `(210.5,379.4)`, ЛКМ → тело `obj=51` и `1000PTS`; затем `Space` снова roll, к `f_long` игрок мёртв (`pobj=85`), `Enemies active=6`, новые `id=200600 obj=170` и `id=200601 obj=183`.
- **`s205`–`s209`:** цикл `warpent → fight max_swings=1 → warpent 80 → Space`; `s206` — игрок мёртв на первом свинге; `s208`/`s209` — свинг и казнь прошли, но финишер завис (игрок не вернулся > 10 с, `obj=174 par=145` рядом). Скриншоты `work/qa/out/s208-Host-c1_exec.png`, `s208-Host-final.png`.
- **Смерть игрока:** `status` показывает `pobj=85` (мёртв, `PRESS R TO RESTART`) против `pobj=185` (жив); `obj=52` и кровь появляются при смерти.
- **`s210` (соло):** свинг по `100784` (7 → 6), игрок жив (`pobj=185`), ушёл на `warp 304 640`; к `t3s` враг встал (`id=200533 obj=170`) — хост-ветка трекера в соло не активна (нет `Connected`-сессии), это ожидаемо.
- **`s211` (2 игрока, Host+Client):** Host: `warpent 170 171 -22 0; fight 170 -1 24 14 1` → `fight swing=1 tgt id=100783 dist=8.8`, `Enemies active=6`; `warp 304 640`. Client: `EnemySync applied 7/7 room=11 seq=277` → `Client suppressed enemy=100783 obj=170 (removed on host)` → `EnemySync applied 6/6 room=11`. Через 3.6 с Host: `Host suppressed revived enemy=200627 obj=183 pos=(483.3,460.3) (knockdown kept permanent, dropped (480.5,461.0) 3648 ms ago)`. Host `Enemies active=6` и Client `EnemySync applied 6/6` на `t3/t6/t9/t12`. Логи `work/qa/out/s211-Host.log`, `s211-Client.log`; скрипты `work/qa/s211_host.txt`, `s211_client.txt`.
- **Юнит-проверки:** CTest `knockdown_tracker` (`tests/knockdown_tracker_test.cpp`) — 11 сценариев; `enemy_sync` — static_assert'ы `is_dead_player_state(85,36)`; всего CTest **16/16**.
- **`s212`–`s226` (соло, казнь и `walkent`):** `walkent 80 -1 0 0` подводит игрока к маркеру WASD (`s214`: 1.5 px); `Space` у маркера — не гарантированная казнь: `s213` — roll на 70 px с 28 px от маркера, `s225` — roll, стоя на маркере; `s219`/`s222` — финишер завис (`player_found=0` 10+ с); `s216`/`s217`/`s220`/`s224` — возврат мёртвым (`pobj=85`); `s223` — две казни, игрок жив, 1000 PTS (`work/qa/out/s223-Host-s223_end.png`). `fight` с `range=24` мажет с 22 px; рабочий диапазон — `range=18` (`s223`: свинги с `dist` 6–17 сбили `184` + трёх `170` + `230`→`170`, `Enemies active` 7 → 2 за 1.3 с). Сбитые встают через ~3.3 с (`184`: 57.26 → `200607 obj=183` в 60.54). `deact -1 0 1` → `Enemies active=0` без `LevelComplete` (`s215`); `walkto 304 680` / `240 600` у фургона — таймаут коллизии (`s221`). Логи/скрипты: `work/qa/out/s212`–`s226*.log`, `work/qa/s212_host.txt`–`s226_host.txt`.
