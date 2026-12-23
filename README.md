# Hotline Miami 2: Wrong Number — Co-op Mod

Неофициальная кооперативная модификация для **Hotline Miami 2: Wrong Number** (32-bit x86 C++).

## Тестовая сборка 1.1.0-dev.2

[Результаты проверки и ограничения](docs/DEV2.md). Общий бой пока не реализован. Для проверки используйте Pick in HM2 menu (manual) и одинаковую сборку на всех ПК.

## Архивный статус v1.0.0

| Этап | Компонент | Статус |
|---|---|---|
| Milestone 1 | Сборка x86 (MSVC + CMake), Winsock2 UDP, Logger, `hm2_net_test.exe` | **VERIFIED** |
| Milestone 2 | Прокси-загрузчик `winmm.dll` (192 экспорта), CRC32 проверка `.exe`, SEH crash-лог | **VERIFIED** |
| Milestone 3 | DX9 перехват (`Direct3DCreate9Ex -> CreateDeviceEx -> PresentEx/ResetEx`), Dear ImGui меню (`F8`), 2-экземплярное UDP-соединение внутри HM2 | **VERIFIED** ([01-mod-loaded.png](artifacts/screenshots/01-mod-loaded.png), [02-multiplayer-connected.png](artifacts/screenshots/02-multiplayer-connected.png)) |
| Milestone 4 | Чтение `RoomManager`, `room_id`, `World`, `View0` в реальном времени; детекция локального игрока, интерполяция и мировой рендер удалённого игрока | **VERIFIED** ([03-player-detection.png](artifacts/screenshots/03-player-detection.png), [04-remote-player-rendered.png](artifacts/screenshots/04-remote-player-rendered.png), [05-movement-synchronization.png](artifacts/screenshots/05-movement-synchronization.png)) |
| Milestone 5 | Полный лобби-протокол (`LobbyState`/`Ready`/`Start`), синхронизация комнат (`RoomFlow` через `RoomManager::Step`), синхронизация дверей (`InstanceState +0xF8`) и `StoryEvent` | **VERIFIED** |
| Milestone 6–13 | 4 игрока, оригинальные спрайты (`Jacket`, `PigButcher`, `Tiger`, `Bear`), нативная интеграция в главное меню (`CO-OP [C]`, 4P Lobby, Character Select), `SaveSync`, RC `v0.1.0-rc1` | **VERIFIED** ([14-original-sprites-4p.png](artifacts/screenshots/14-original-sprites-4p.png), [16-main-menu-coop-entry.png](artifacts/screenshots/16-main-menu-coop-entry.png), [18-four-player-lobby.png](artifacts/screenshots/18-four-player-lobby.png)) |

## Быстрый старт (разработка и тест)

> **Только этот ПК.** Для ограничения UDP-трафика мода укажите `-coop_localhost` и у хоста, и у каждого клиента. Адрес хоста фиксирован: `127.0.0.1`, порт хоста: 1024–65527. Пример со `stand.py` ниже не включает этот флаг. Ни он, ни отдельные копии игры не изолируют штатные сохранения HM2 и Steam Cloud.

1. Сборка и модульный сетевой тест:
   ```powershell
   python tools/build.py --test
   ```
2. Подготовка 2 изолированных копий игры (оригинальные файлы в Steam не изменяются):
   ```powershell
   python tools/stand.py setup --count 2
   ```
3. Запуск 2 экземпляров (хост + клиент) с автоматическим подключением:
   ```powershell
   python tools/stand.py run --clients 1
   ```
   В игре нажмите **F8** для открытия/скрытия оверлея лобби.

## Документация

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md)
- [docs/NETWORK_DESIGN.md](docs/NETWORK_DESIGN.md)
- [docs/BUILD_GUIDE.md](docs/BUILD_GUIDE.md)
- [docs/TESTING.md](docs/TESTING.md)
- [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md)
- [docs/ROADMAP.md](docs/ROADMAP.md)
- [CHANGELOG.md](CHANGELOG.md)
