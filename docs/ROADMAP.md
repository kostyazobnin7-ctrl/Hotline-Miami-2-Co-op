# Дорожная карта разработки (Roadmap): Hotline Miami 2 — Co-op Mod

> **Обновлено:** по итогам Phase 1 (глубокий реверс-инжиниринг и проектирование архитектуры).  
> **Целевой скоуп:** Кооператив для 2–4 игроков (первый прототип — 2 игрока) без боевой системы и репликации оружия/атак.

---

## Phase 0 — Предварительное исследование (Завершена)
- [x] Инспекция локального окружения и файлов Hotline Miami 2.
- [x] Определение движка (Abstraction Games C++ / GameBaker, x86 PE, OpenGL + SDL2 + FMOD, архивы `AGAR`).
- [x] Изучение предыдущего проекта (`Hotline-Miami-Redux-Redux-Co-op`).
- [x] Подготовка `docs/RESEARCH_REPORT.md` и `docs/ROADMAP.md`.

---

## Phase 1 — Глубокий реверс-инжиниринг и архитектура (Завершена)
- [x] Анализ PE-заголовков, точки входа (`0x1303377`), таблиц импорта (`WINMM.dll` — 2 функции, `SDL2.dll` — 41, `steam_api.dll` — 15, `KERNEL32.dll` без `CreateMutex`).
- [x] Восстановление 381 RTTI-строки и 371 `vtable` (`GameBakerApplication`, `gml::GMLObject`, `GBSaveManager`, `AgPlayerManager`, `AgNetworkManager`, `AgSessionManager`).
- [x] Оценка подходов к модификации (выбрана прокси-DLL `winmm.dll` + runtime hooking + `SDL_GL_SwapWindow` / Dear ImGui).
- [x] Проектирование автономного сетевого слоя (`Winsock2 UDP`, протокол `HM2C`).
- [x] Проверка доступности недостающих инструментов в `winget` (`VisualStudio.2022.BuildTools`, `CMake`, `Git`, `x64dbg`).
- [x] Создание `docs/REVERSE_ENGINEERING.md`, `docs/MODDING_FEASIBILITY.md`, `docs/NETWORK_DESIGN.md`, `docs/TECHNICAL_RISKS.md`, `docs/ARCHITECTURE.md`.

---

## Подготовка среды и Milestone 1–4 (Завершены и VERIFIED)
- [x] Установка **Visual Studio 2022 Build Tools** (x86), **CMake 4.4.4**, **Python 3.12**.
- [x] Сборка `winmm.dll` (192 экспорта), проверка `CRC32=0x78060780`, SEH crash-handler.
- [x] Перехват **Direct3D 9Ex** (`PresentEx`/`ResetEx`) + `GetRawInputData` и интеграция Dear ImGui (`F8`).
- [x] Автономный сетевой слой `Winsock2 UDP` (`hm2_net_test.exe` PASS).
- [x] Двухэкземплярный стенд `tools/stand.py` с изолированными копиями и `steam_appid.txt = 274170`.
- [x] Поиск в памяти точных RVA/смещений: `RoomManager` (`0x15BA374`), `global room` (`0x15B98D4`), `World` (`0x15B9870`), `RoomInstance` (`+0x14 id`, `+0x18 obj=35`, `+0x60/+0x68 x/y`), `InstanceState` (`+0x1A8 sprite`, `+0x1C8 image`, `direction`).
- [x] Интерполяция удалённого игрока и мировой рендер в `Room=2` — подтверждено скриншотами `01-mod-loaded.png` .. `05-movement-synchronization.png`.

---

## Phase 2 — Фундамент разработки и базовый реверс в рантайме
- [ ] Создание структуры проекта (`src/loader`, `src/net`, `src/game`, `src/ui`, `src/persist`, `src/diag`, `tools/`).
- [ ] Настройка сборки CMake (x86 Release/Debug) и скрипта `tools/build.py`.
- [ ] Реализация прокси-DLL `winmm.dll` с проверкой хеша `HotlineMiami2.exe`, логированием (`coop.log`) и SEH crash-handler.
- [ ] Перехват `SDL_GL_SwapWindow` и `WndProc`, интеграция Dear ImGui (минимальный тестовый оверлей с версией игры и мода).
- [ ] Проверка одновременного запуска двух экземпляров `HotlineMiami2.exe` (поведение `steam_api.dll`).
- [ ] Поиск в памяти/Ghidra точных адресов и смещений: `RoomManager` (текущая комната), `gml::GMLObject` игрока (`x, y`, угол, спрайт), координаты камеры.
- [ ] Создание `docs/BUILD_GUIDE.md`, `docs/TECHNICAL_DECISIONS.md` и `CHANGELOG.md`.

---

## Phase 3 — Прототип мультиплеера (2 игрока)
- [ ] Реализация модуля `net` на Winsock2 UDP (протокол `HM2C`: `HELLO/WELCOME/REJECT`, `PING/PONG`, `PLAYER_STATE`).
- [ ] Реализация интерполяции (рендер-часы) для удалённого игрока.
- [ ] Отрисовка удалённого игрока в мировых координатах (тестовый маркер → спрайт).
- [ ] Реализация локального стенда `tools/stand.py` (запуск 2 копий на `127.0.0.1` с эмуляцией лага/джиттера).
- **Критерий приёмки:** Два локальных экземпляра соединяются, видят друг друга в уровне, движение плавное, пинг и статус отображаются, отключение не роняет игру.

---

## Phase 4 — Синхронизация мира и кампании (без боевой системы)
- [ ] Исследование и хуки переходов комнат/этажей (`RoomManager`).
- [ ] Синхронизация дверей по координатам `(x, y)`.
- [ ] Синхронизация диалогов (`hlm2_localization.bin`) и сюжетных событий/катсцен.
- [ ] Синхронизация паузы, рестарта уровня и сохранений (`GBSaveManager` с бэкапом оригинала).

---

## Phase 5 — UI и UX
- [ ] Меню мультиплеера (Host, Join, Settings).
- [ ] Экран лобби (список игроков, ники, статус, пинг, Ready, индикатор хоста, Start).
- [ ] Минималистичный внутриигровой HUD и диагностический оверлей.

---

## Phase 6 — Масштабирование до 4 игроков и стабилизация
- [ ] Расширение слотов до 4 игроков и тестирование в реальных сетевых условиях (Radmin VPN / ZeroTier / LAN).
- [ ] Подготовка `docs/TESTING.md`.
