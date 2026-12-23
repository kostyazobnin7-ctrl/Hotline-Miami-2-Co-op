# Hotline Miami 2: Wrong Number — Co-op Mod

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![Platform](https://img.shields.io/badge/platform-Win32%20x86-0078D4?style=flat-square)
![Protocol](https://img.shields.io/badge/protocol-HM2C%20v3-8A2BE2?style=flat-square)
![Status](https://img.shields.io/badge/status-1.1.0--dev.3-FF6B35?style=flat-square)

Неофициальный фанатский мод кооперативного прохождения **Hotline Miami 2: Wrong Number** для 2–4 игроков.
Мод работает как прокси-загрузчик `winmm.dll` рядом с оригинальным `HotlineMiami2.exe` (32-bit, CRC32 `0x78060780`) и не изменяет файлы игры.

> **Статус: в активной разработке (1.1.0-dev.3).** Лобби, сетевой транспорт, синхронизация персонажей, дверей, комнат, паузы и рестарта работают и проверены на живых процессах игры. Синхронизации боя (враги, урон, оружие, смерти) и полного прохождения кампании в кооперативе пока нет.

## Скриншоты

| | |
|---|---|
| ![Главное меню](docs/screenshots/16-main-menu-coop-entry.png) | ![Лобби на 4 игрока](docs/screenshots/18-four-player-lobby.png) |
| Пункт **CO-OP [C]** в главном меню HM2 | Лобби на 4 слота с оригинальными масками |
| ![Выбор персонажа](docs/screenshots/19-character-selection.png) | ![Оригинальные спрайты](docs/screenshots/14-original-sprites-4p.png) |
| Выбор персонажа | Оригинальные спрайты `Jacket`, `PigButcher`, `Tiger`, `Bear` из WAD |

## Что уже работает

| Блок | Состояние |
|---|---|
| Прокси-загрузчик `winmm.dll` | 192 экспорта через naked `jmp`-трамплины, проверка CRC32 `.exe`, SEH crash-лог |
| DX9 / оверлей | Перехват `Direct3DCreate9Ex → CreateDeviceEx → PresentEx/ResetEx`, Dear ImGui (`F8`) |
| Меню и лобби | Нативная интеграция `CO-OP [C]`, 4 слота, выбор масок с синхронизацией, Host/Join, Ready/Start |
| Сеть | UDP `HM2C` v3, RTT, heartbeat, локальный режим `-coop_localhost` (только `127.0.0.1`), до 4 пиров |
| Синхронизация | Позиции и анимации игроков (интерполяция), комнаты (`RoomFlow`), двери, пауза, рестарт, `StoryEvent` |
| Персонажи | Оригинальные атласы из `hlm2_data_desktop.wad` (read-only, WIC → DX9), 4 маски |
| Сохранения | Изолированный профиль `coop_profile.dat`, многоканальный `SaveSync`; опционально `-coop_instance_saves` |
| QA | Скриптовый драйвер `-coop_script` (ввод, ожидания, дампы мира и GML-слотов инстансов) |

## Чего пока нет

- Синхронизации боевого урона, оружия, добиваний, смертей и врагов: в бою каждый экземпляр симулирует своих врагов, удалённый персонаж рисуется поверх игры.
- Подтверждённого прохождения кампании в кооперативе и синхронизации триггеров/кат-сцен.
- Живых тестов на разных физических ПК и с четырьмя реальными копиями игры (4-процессный тест — локальный, через Sandboxie/CTest).
- Полной изоляции штатных сохранений HM2 и Steam Cloud (мод не трогает `savedata.vfs`, но и не изолирует его).

Актуальный список ворот релиза — в [ROADMAP.md](ROADMAP.md), детали текущей сборки — в [docs/DEV3.md](docs/DEV3.md) *(в работе)* и [docs/DEV2.md](docs/DEV2.md).

## Быстрый старт

Требования: Windows 10/11 x64, Visual Studio 2022 (toolset x86), CMake ≥ 3.20, Python 3.11+.
Оригинальная Hotline Miami 2: Wrong Number должна быть установлена легально; файлы игры в репозиторий не входят.

```powershell
# 1. Сборка Win32 Release + CTest
cmake -S . -B build_dev2 -G "Visual Studio 17 2022" -A Win32
cmake --build build_dev2 --config Release --parallel 4
ctest --test-dir build_dev2 -C Release --output-on-failure

# 2. Копия игры и запуск стенда (оригинал в Steam не изменяется)
python tools/stand.py setup --count 2
python tools/stand.py run --clients 1
```

В игре откройте кооп-меню клавишей `F8` (или пункт `CO-OP [C]` в главном меню).
Для теста на одном ПК добавляйте `-coop_localhost`: UDP-трафик мода ограничивается `127.0.0.1`.

## Структура репозитория

```
src/core/      mod_main (хуки Present/Reset, кадровая логика), qa_script
src/game/      чтение RoomManager/World/InstanceState, WAD-атласы, tutorial
src/net/       UDP-транспорт, NetSession, протокол, локальный режим
src/ui/        DX9-оверлей, лобби, выбор персонажа, рендер удалённых игроков
src/loader/    прокси winmm.dll и совместимость
src/persist/   coop_profile.dat, SaveSync, бэкапы
src/sync*, diag/, core/   интерполятор, логирование, версия
tests/         CTest-цели (network, two_process_net, four_process_net, lobby_mask, ...)
docs/          архитектура, сетевой дизайн, реверс, тестирование, скриншоты
tools/         build.py, stand.py, release.py, Sandboxie-стенд
```

## Документация

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — архитектура мода
- [docs/NETWORK_DESIGN.md](docs/NETWORK_DESIGN.md) — протокол и синхронизация
- [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md) — карта памяти и хуки HM2
- [docs/BUILD_GUIDE.md](docs/BUILD_GUIDE.md) — сборка
- [docs/TESTING.md](docs/TESTING.md) — тесты и стенд
- [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) — известные проблемы
- [ROADMAP.md](ROADMAP.md) — ворота релиза и матрица живых тестов
- [CHANGELOG.md](CHANGELOG.md) — история изменений

## Дисклеймер

Фанатский некоммерческий проект. Не связан с Dennaton Games, Devolver Digital и Abstraction Games.
Hotline Miami 2: Wrong Number и все её ассеты принадлежат правообладателям; в репозитории нет оригинальных исполняемых файлов, WAD-архивов и игровых данных.

---

## English

Unofficial co-op mod for **Hotline Miami 2: Wrong Number** (2–4 players). Injects as `winmm.dll` next to the original 32-bit executable (CRC32 `0x78060780`) and leaves game files untouched.

**Implemented:** four-slot lobby, mask selection sync, UDP protocol v3, localhost-only mode, player/door/room/pause/restart synchronization, original WAD sprites, isolated co-op profile, opt-in QA script driver.

**Not yet implemented:** combat sync (enemies, damage, weapons, deaths), campaign triggers, verified full-campaign co-op playthrough, real multi-PC tests. Current version: `1.1.0-dev.3`.
