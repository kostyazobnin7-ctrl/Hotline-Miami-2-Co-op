# Hotline Miami 2: Wrong Number Co-op

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![Windows x86](https://img.shields.io/badge/platform-Win32%20x86-0078D4?style=flat-square)
![HM2C v4](https://img.shields.io/badge/protocol-HM2C%20v4-8A2BE2?style=flat-square)
![CTest](https://img.shields.io/badge/CTest-17%2F17-2EA043?style=flat-square)
![1.1.0-dev.4](https://img.shields.io/badge/status-1.1.0--dev.4-FF6B35?style=flat-square)

Неофициальный кооперативный мод для **2–4 игроков** в Hotline Miami 2: Wrong Number. Собирайте команду в лобби, выбирайте маски и проходите кампанию вместе.

[Быстрый старт](#быстрый-старт) · [Что работает](#что-работает) · [Проверка](#проверка) · [Структура](#структура-репозитория) · [Дорожная карта](ROADMAP.md) · [English](#english)

> [!IMPORTANT]
> **1.1.0-dev.4 — сборка для разработки, не готовый релиз.** В Sandboxie на одном ПК подтверждены синхронизация врагов в туториале и живой кооп в первой боевой сцене **Down Under** (room 11): вход **2, 3 и 4 игроков** (`peers=4`, 7 врагов, `EnemySync 7/7` на всех клиентах), боевое событие в составе 4 игроков (удар клиента → `deactivated=1` на хосте → `6/6` и `Client suppressed` у P3/P4) и в составе 2 игроков (удар хоста → `Client suppressed` у клиента, вернувшийся сбитый враг подавлен хостом, у обоих `6/6`; `s211`). Полное прохождение боевой главы и кампании, урон/оружие/трупы/респавн, триггеры и диалоги и игра на разных физических ПК пока не подтверждены; штатный `savedata.vfs` в staged-прогоне с `-coop_instance_saves` уходит в `<роль>\ModSaves\vanilla` (проверено в Sandboxie, `s233`), но Steam Cloud/`userdata` не изолируются.

![Четыре игрока в первой боевой сцене Down Under, комната 11](docs/screenshots/21-room11-4p-combat-sync.png)

*`s185`: Host, Client, P3 и P4 в комнате 11 после NEW GAME → комната 15 → титульная карточка → боевая сцена. Клиент бьёт врага `100783`; хост деактивирует его (`deactivated=1`), P3/P4 подавляют локальную копию, у всех `EnemySync 6/6`. Sandboxie, синтетический ввод, 24.12.2026.*

## Быстрый старт

**Для сборки:** Windows 10/11 x64, Visual Studio 2022 с компонентами C++ x86, CMake 3.20+, Python 3.11+ для инструментов и тестов. Нужна легальная копия HM2: 32-битный `HotlineMiami2.exe` с CRC32 `0x78060780`.

```powershell
cmake -S . -B build_dev2 -G "Visual Studio 17 2022" -A Win32
cmake --build build_dev2 --config Release --parallel 4
ctest --test-dir build_dev2 -C Release --output-on-failure
```

1. Используйте `build_dev2/Release/winmm.dll` рядом с совместимым `HotlineMiami2.exe`. Для тестов используйте проверенное изолированное окружение с отдельными временными сохранениями. Мод не перезаписывает игровые `.exe` и `.wad`; существующий `winmm.dll` не заменяйте без резервной копии.
2. Запустите свою легальную копию обычным способом. Откройте лобби через **F8** или пункт **CO-OP [C]** в главном меню; один игрок выбирает Host, остальные — Join, затем Ready.
3. У всех участников должна быть одинаковая версия мода: `HM2C v4` несовместим с dev.3 и более ранними сборками. Флаг `-coop_localhost` ограничивает трафик мода адресом `127.0.0.1`; сохранения он не изолирует.

[Подробная сборка](docs/BUILD_GUIDE.md) · [Совместимость и ограничения dev.4](docs/DEV4.md)

## Что работает

| В моде | Что уже подтверждено |
| --- | --- |
| Лобби на 4 слота, маски, Host/Join и Ready/Start | Standalone-loopback и локальные прогоны на одном ПК; кадр лобби ниже — архивный. |
| UDP, позиции и анимации игроков, двери, `RoomFlow`, пауза и рестарт | Сетевая логика и локальные прогоны; форсированный `RoomFlow` разрешён только для проверенной цепочки `0 → 118 → 7`, остальные переходы клиент проходит сам. |
| Синхронизация врагов (протокол v4) | `EnemySync` (хост → клиенты, 10 Гц, до 24 врагов: позиция/угол) и `CombatEvent` (`Kill` от клиента с повтором 160 мс до 3 с). Живые прогоны: 2 и 4 процесса в комнате 2 (`3/3`, kill → `deactivated=1`, `Client suppressed`), комната 8 на хосте (3 врага, `obj=125` убит), **room 11: 2 игрока (`s165`, `s179`, `s211`) и 4 игрока (`s184`, `s185`: `peers=4`, `7/7` → удар Client → `deactivated=1` на хосте → `6/6` и `Client suppressed` у P3/P4)**. Нокдаун хоста остаётся постоянным: `KnockdownTracker` деактивирует вернувшегося врага (`obj=183`) до рассылки (`s211`: `Host suppressed revived enemy=200627`, у обоих `6/6`). Мёртвый тиммейт (`obj=85 par=36`) отправляется как не живой, и оверлей его не рисует. |
| Вход в кампанию | NEW GAME: `265 → 0 → 82 → 15`; комната 15 — играбельная сцена Down Under, выход в комнату 5 (титульная карточка) и комнату 11 (первая боевая сцена). В `s165` (2 игрока), `s167` (3 игрока) и `s184`/`s185` (4 игрока) процессы прошли путь самостоятельно и встретились в room 11; карточка маски снимается `Enter`, после чего сцена активна. |
| Профиль мода `coop_profile.dat` и `SaveSync` | `-coop_instance_saves` в валидном staged-прогоне отделяет данные мода (`coop_profile.dat`, бэкапы) и перенаправляет штатные сохранения игры (`%Documents%\My Games\HotlineMiami2\savedata.vfs` и др.) в `<роль>\ModSaves\vanilla` через хуки kernel32 (`s233`: игра записала новый `savedata.vfs` туда, сейвы в песочнице и реальные — без изменений). Вне staged-режима хуки не ставятся. Steam Cloud/`userdata` не изолируются. |

**Пока не реализовано:** урон, оглушение, оружие в руках, снаряды, нативная анимация смерти/труп на клиенте и респавн; триггеры кампании, диалоги, `LevelComplete` и переходы глав; полное прохождение боевой главы; естественный выход клиента из туториальной комнаты 2 после подавления врагов; изоляция Steam Cloud/`userdata`; проверка на разных ПК, с потерей пакетов, физическим вводом и Alt-Tab. Подробнее: [известные проблемы](docs/KNOWN_ISSUES.md).

## Проверка

**Текущая цель:** пройти первую боевую сцену (room 11) от входа до `LevelComplete` на 2–4 игроках, добавить синхронизацию урона/оружия/смертей/респавна и сюжетных переходов, затем проверить работу на отдельных ПК. [Критерии готовности →](ROADMAP.md)

Автотесты на текущем HEAD:

```powershell
ctest --test-dir build_dev2 -C Release --output-on-failure   # 17/17
python -B -m unittest discover -s tests -p "test_*.py"      # 27 OK
```

[Руководство по проверке выхода из комнаты 15](docs/CAMPAIGN_EXIT_QA.md) описывает два независимых инструмента:

- `tools/wait_campaign_logs.py` ждёт свежие QA-метки во всех 2–4 журналах. Не запускает и не останавливает игру.
- `tools/check_campaign_exit.py` сверяет локальные снимки комнаты и состав группы, включая целостность заголовка/закрытия лога. Он не ведёт игру и не заменяет живую проверку.

```powershell
py -3 -B -m unittest discover -s tests -p 'test_*campaign*.py' -v
```

## Структура репозитория

```text
src/core/       хуки, RoomFlow, клиентский enemy/door/CombatEvent-синк, QA-драйвер
src/game/       состояние HM2, чтение/применение врагов и дверей, WAD-спрайты
src/net/        UDP-транспорт, протокол HM2C v4, локальный режим
src/ui/         DX9/ImGui-оверлей, лобби, подсказки Room HUD
src/loader/     прокси winmm.dll и совместимость
src/persist/    coop-профиль, SaveSync и изоляция данных мода
include/        заголовки, фильтры врагов/дверей и политика RoomFlow
tests/          CTest-цели и Python-тесты QA-инструментов
tools/          сборка, релизная упаковка, Sandboxie-стенд, проверка логов
docs/           архитектура, тестирование, DEV-заметки, known issues, скриншоты
work/qa/        ignored-стенд живых прогонов (логи, скрипты, скриншоты)
```

CI-сборка и тесты для Windows: [`.github/workflows/build.yml`](.github/workflows/build.yml).

## Для разработчиков

| Раздел | Содержание |
| --- | --- |
| [Архитектура](docs/ARCHITECTURE.md) · [Сетевой дизайн](docs/NETWORK_DESIGN.md) · [Заметки по движку](docs/REVERSE_ENGINEERING.md) | Устройство мода, протокол и интерфейсы с игрой |
| [Тестирование](docs/TESTING.md) · [Дорожная карта](ROADMAP.md) · [Handoff](HANDOFF_FOR_NEXT_AGENT.md) | Проверки, границы подтверждённого, следующие шаги |
| [История изменений](CHANGELOG.md) · [dev.4](docs/DEV4.md) · [dev.3](docs/DEV3.md) | Изменения и совместимость сборок |

## English

Unofficial **2–4 player** Windows x86 co-op mod for Hotline Miami 2: Wrong Number. Development build `1.1.0-dev.4`, protocol `HM2C v4`; all players need the same mod version.

Verified locally in Sandboxie on one PC with synthetic input: enemy synchronization in the tutorial; **2, 3 and 4 players** reaching the first combat scene, **Down Under (room 11)** through the normal NEW GAME flow (`s184`: `peers=4`, 7 enemies, `EnemySync 7/7` on all clients); a **4-player combat event** (`s185`: Client punches enemy `100783` → host `deactivated=1` → `EnemySync 6/6` plus `Client suppressed` on P3 and P4); and a **2-player host-side kill** (`s211`: Host punches `100783` → Client `suppressed` → `6/6`, and the revived knockdown `200627` is suppressed on the host before broadcast, both sides stay `6/6`). Not yet verified: full mission/campaign completion, full damage/weapon/corpse/respawn replication, campaign triggers and dialogues, multi-PC play, physical input/Alt-Tab, and Steam Cloud/`userdata` isolation. In a valid staged `-coop_instance_saves` run the game's Documents saves (including `savedata.vfs`) are redirected into `<role>\ModSaves\vanilla` through kernel32 file hooks (verified in Sandboxie, `s233`); outside staged runs no hooks are installed. Current tests: **CTest 17/17**, **Python unittest 27 OK**.

---

## Архивный скриншот лобби v1.0.0

![Четыре занятых слота в кооперативном лобби Hotline Miami 2](docs/screenshots/18-four-player-lobby.png)

*Архивный кадр лобби v1.0.0; показывает интерфейс, а не проверку кампании текущей сборки.*

---

Фанатский некоммерческий проект, не связанный с Dennaton Games, Devolver Digital или Abstraction Games. Игра и игровые материалы принадлежат правообладателям. Оригинальные исполняемые файлы, WAD-архивы и сохранения не распространяются.
