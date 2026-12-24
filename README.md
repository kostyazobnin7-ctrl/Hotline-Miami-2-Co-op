# Hotline Miami 2: Wrong Number Co-op

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![Windows x86](https://img.shields.io/badge/platform-Win32%20x86-0078D4?style=flat-square)
![HM2C v4](https://img.shields.io/badge/protocol-HM2C%20v4-8A2BE2?style=flat-square)
![CTest](https://img.shields.io/badge/CTest-15%2F15-2EA043?style=flat-square)
![1.1.0-dev.4](https://img.shields.io/badge/status-1.1.0--dev.4-FF6B35?style=flat-square)

Неофициальный кооперативный мод для **2–4 игроков** в Hotline Miami 2: Wrong Number. Собирайте команду в лобби, выбирайте маски и проходите кампанию вместе.

[Быстрый старт](#быстрый-старт) · [Что работает](#что-работает) · [Проверка](#проверка) · [Структура](#структура-репозитория) · [Дорожная карта](ROADMAP.md) · [English](#english)

> [!IMPORTANT]
> **1.1.0-dev.4 — сборка для разработки, не готовый релиз.** В Sandboxie на одном ПК подтверждены синхронизация врагов в туториале и вход двух игроков в первую боевую сцену **Down Under** (room 11: `peers=2`, 7 врагов, `EnemySync 7/7`). Полное прохождение боевой главы и кампании, урон/оружие/трупы, триггеры и диалоги, игра на разных физических ПК и изоляция штатных сохранений HM2/Steam Cloud пока не подтверждены.

![Host и Client в первой боевой сцене Down Under, комната 11](docs/screenshots/20-down-under-2p-room11.png)

*Host + Client в комнате 11 после входа через NEW GAME → комната 15 → титульная карточка → боевая сцена. Sandboxie, синтетический ввод, 24.12.2026; у клиента применены все 7 врагов с хоста.*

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
| Синхронизация врагов (протокол v4) | `EnemySync` (хост → клиенты, 10 Гц, до 24 врагов: позиция/угол) и `CombatEvent` (`Kill` от клиента с повтором 160 мс до 3 с). Живые прогоны: 2 и 4 процесса в комнате 2 (`3/3`, kill → `deactivated=1`, `Client suppressed`), комната 8 на хосте (3 врага, `obj=125` убит), **room 11: Host + Client, `peers=2`, 7 врагов, `EnemySync 7/7`** (`s165`). |
| Вход в кампанию | NEW GAME: `265 → 0 → 82 → 15`; комната 15 — играбельная сцена Down Under, выход в комнату 5 (титульная карточка) и комнату 11 (первая боевая сцена). В `s165` оба процесса прошли путь самостоятельно и встретились в room 11. |
| Профиль мода `coop_profile.dat` и `SaveSync` | `-coop_instance_saves` отделяет только данные мода на подготовленном стенде, не `savedata.vfs` и не Steam Cloud. |

**Пока не реализовано:** урон, оглушение, оружие в руках, снаряды, нативная анимация смерти/труп на клиенте и респавн; триггеры кампании, диалоги, `LevelComplete` и переходы глав; полное прохождение боевой главы; естественный выход клиента из туториальной комнаты 2 после подавления врагов; изоляция `savedata.vfs`/Steam Cloud; проверка на разных ПК, с потерей пакетов, физическим вводом и Alt-Tab. Подробнее: [известные проблемы](docs/KNOWN_ISSUES.md).

## Проверка

**Текущая цель:** пройти первую боевую сцену (room 11) от входа до завершения на Host + Client, затем повторить на 3 и 4 игроках, добавить синхронизацию боевых эффектов и сюжетных переходов и проверить работу на отдельных ПК. [Критерии готовности →](ROADMAP.md)

Автотесты на текущем HEAD:

```powershell
ctest --test-dir build_dev2 -C Release --output-on-failure   # 15/15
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

Verified locally in Sandboxie on one PC with synthetic input: enemy synchronization in the tutorial and with two players in the first combat scene, **Down Under (room 11: `peers=2`, 7 enemies, `EnemySync 7/7`)**, reached through the normal NEW GAME flow. Not yet verified: full mission/campaign completion, damage/weapons/corpses, campaign triggers and dialogues, multi-PC play, physical input/Alt-Tab, and vanilla `savedata.vfs` / Steam Cloud isolation. Current tests: **CTest 15/15**, **Python unittest 27 OK**.

---

## Архивный скриншот лобби v1.0.0

![Четыре занятых слота в кооперативном лобби Hotline Miami 2](docs/screenshots/18-four-player-lobby.png)

*Архивный кадр лобби v1.0.0; показывает интерфейс, а не проверку кампании текущей сборки.*

---

Фанатский некоммерческий проект, не связанный с Dennaton Games, Devolver Digital или Abstraction Games. Игра и игровые материалы принадлежат правообладателям. Оригинальные исполняемые файлы, WAD-архивы и сохранения не распространяются.
