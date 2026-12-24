# Hotline Miami 2: Wrong Number Co-op

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![Windows x86](https://img.shields.io/badge/platform-Win32%20x86-0078D4?style=flat-square)
![HM2C v4](https://img.shields.io/badge/protocol-HM2C%20v4-8A2BE2?style=flat-square)
![1.1.0-dev.4](https://img.shields.io/badge/status-1.1.0--dev.4-FF6B35?style=flat-square)

Неофициальный кооперативный мод для **2–4 игроков**. Собирайте команду в лобби, выбирайте маски и тестируйте синхронизацию в Hotline Miami 2: Wrong Number.

[Быстрый старт](#быстрый-старт) · [Что работает](#что-работает) · [Проверка](#проверка) · [Дорожная карта](ROADMAP.md) · [English](#english)

> [!IMPORTANT]
> **1.1.0-dev.4 — сборка для разработки, не готовый релиз.** Боевая синхронизация проверена в туториале на одном ПК. Полное кооперативное прохождение кампании и игра на разных физических ПК пока не подтверждены. Мод не изолирует штатные сохранения HM2 или Steam Cloud.

![Четыре занятых слота в кооперативном лобби Hotline Miami 2](docs/screenshots/18-four-player-lobby.png)

*Архивный скриншот лобби v1.0.0. Показывает интерфейс, а не проверку кампании или текущей сборки.*

## Быстрый старт

**Для сборки:** Windows 10/11 x64, Visual Studio 2022 с компонентами C++ x86, CMake 3.20+, Python 3.11+ для инструментов и тестов. Нужна легальная копия HM2: 32-битный `HotlineMiami2.exe` с CRC32 `0x78060780`.

~~~powershell
cmake -S . -B build_dev2 -G "Visual Studio 17 2022" -A Win32
cmake --build build_dev2 --config Release --parallel 4
ctest --test-dir build_dev2 -C Release --output-on-failure
~~~

1. Используйте `build_dev2/Release/winmm.dll` рядом с совместимым `HotlineMiami2.exe`. Для тестов используйте проверенное изолированное окружение с отдельными временными сохранениями. Мод не перезаписывает игровые `.exe` и `.wad`; существующий `winmm.dll` не заменяйте без резервной копии.
2. Запустите свою легальную копию обычным способом. Откройте лобби через **F8** или пункт **CO-OP [C]** в главном меню; один игрок выбирает Host, остальные — Join, затем Ready.
3. У всех участников должна быть одинаковая версия мода: `HM2C v4` несовместим с dev.3 и более ранними сборками. Флаг `-coop_localhost` ограничивает трафик мода адресом `127.0.0.1`; сохранения он не изолирует.

[Подробная сборка](docs/BUILD_GUIDE.md) · [Совместимость и ограничения dev.4](docs/DEV4.md)

## Что работает

| В моде | Что уже подтверждено |
| --- | --- |
| Лобби на четыре слота, маски, Host/Join и Ready/Start | Локальные прогоны на одном ПК; кадр выше архивный. |
| UDP, позиции и анимации игроков, двери, `RoomFlow`, пауза и рестарт | Локальные проверки сетевой логики. Переходы между игровыми комнатами не следует считать надёжными. |
| Снимки позиции и угла врагов от хоста, отчёты об убийстве от клиентов | Живые прогоны на двух и четырёх процессах в комнате 2 (Sandboxie, синтетический ввод). |
| Профиль мода `coop_profile.dat` и `SaveSync` | `-coop_instance_saves` отделяет только данные мода на подготовленном стенде, не `savedata.vfs` и не Steam Cloud. |

Пока не синхронизируются урон, оглушение, оружие, снаряды и часть эффектов смерти. Триггеры кампании и диалоги остаются в работе. Ручной выбор главы, полное прохождение и ввод на разных ПК не подтверждены. Подробнее: [известные проблемы](docs/KNOWN_ISSUES.md).

## Проверка

**Текущая цель:** подтвердить обычный выход из комнаты 15 у Host + Client. Затем повторить на трёх и четырёх участниках, пройти одну боевую главу и проверить работу на отдельных ПК. [Критерии готовности →](ROADMAP.md)

[Руководство по проверке выхода из комнаты 15](docs/CAMPAIGN_EXIT_QA.md) описывает два независимых инструмента:

- `tools/wait_campaign_logs.py` ждёт свежие QA-метки во всех 2–4 журналах. Не запускает и не останавливает игру.
- `tools/check_campaign_exit.py` сверяет локальные снимки комнаты и состав группы. Он не ведёт игру и не заменяет живую проверку.

Оба инструмента можно проверить без запуска игры. В этой проверке 25 синтетических тестов журналов; это не тест кампании.

~~~powershell
py -3 -B -m unittest discover -s tests -p 'test_*campaign*.py' -v
~~~

## Для разработчиков

| Раздел | Содержание |
| --- | --- |
| [Архитектура](docs/ARCHITECTURE.md) · [Сетевой дизайн](docs/NETWORK_DESIGN.md) · [Заметки по движку](docs/REVERSE_ENGINEERING.md) | Устройство мода, протокол и интерфейсы с игрой |
| [Тестирование](docs/TESTING.md) · [Дорожная карта](ROADMAP.md) | Проверки, границы подтверждённого и условия релиза |
| [История изменений](CHANGELOG.md) · [dev.4](docs/DEV4.md) · [dev.3](docs/DEV3.md) | Изменения и совместимость сборок |

`src/core` связывает игру и мод; `src/net` содержит транспорт и протокол; `src/game` отвечает за состояние игры; `src/ui` — за лобби и оверлей. Инструменты в `tools`, проверки в `tests`.

## English

Unofficial **2–4 player** Windows x86 co-op mod for Hotline Miami 2: Wrong Number. Development build `1.1.0-dev.4`, protocol `HM2C v4`; all players need the same mod version. Tutorial combat sync was tested locally with two and four instances. Full campaign co-op, multi-PC play, and vanilla/Steam Cloud save isolation are not verified. The campaign QA tools inspect logs only.

---

Фанатский некоммерческий проект, не связанный с Dennaton Games, Devolver Digital или Abstraction Games. Игра и игровые материалы принадлежат правообладателям. Оригинальные исполняемые файлы, WAD-архивы и сохранения не распространяются.
