# Отчёт об исследовании (Phase 0): Hotline Miami 2: Wrong Number — Co-op Mod

> **Дата исследования:** 2026-12-02  
> **Статус:** Phase 0 завершена (код мода не создавался, файлы игры не изменялись).

---

## 1. Среда разработки (верифицированные факты)

Проверена локальная система (Windows):

| Компонент | Статус | Детали |
|---|---|---|
| ОС | Установлена | Windows |
| Python | Установлен | `Python 3.12.10` (`C:\Users\kosty\AppData\Local\Programs\Python\Python312\python.exe`) |
| .NET SDK | Установлен | `10.0.401` (`C:\Program Files\dotnet\dotnet.exe`) |
| Пакетный менеджер | Установлен | `winget.exe` |
| Git | Отсутствует в PATH | Не найден (`git` не распознан, `C:\Program Files\Git\cmd\git.exe` отсутствует) |
| C/C++ компиляторы | Отсутствуют | `cl`, `clang`, `gcc`, `zig`, `cmake`, `ninja`, `nmake` не найдены; в `C:\Program Files (x86)\Microsoft Visual Studio` присутствует только `Installer` |
| Инструменты отладки/RE | Частично | `UndertaleModTool` (для HM1, не применим к HM2); в `Documents\My Games\HotlineMiami2` обнаружен `CheatEngine.Mcp` |
| Предыдущий проект | Доступен | Локально в `C:\Users\kosty\HLMR-R-coop-work`, исходники изучены из GitHub-репозитория (`_ref_prev_coop`) |

---

## 2. Целевая игра: Hotline Miami 2: Wrong Number

Расположение: `E:\SteamLibrary\steamapps\common\Hotline Miami 2`

### 2.1. Состав файлов в папке игры
- `HotlineMiami2.exe` — 26 086 400 байт (~24.9 МБ)
- `hlm2_data_desktop.wad` — 94 196 956 байт (~89.8 МБ)
- `hlm2_music_desktop.wad` — 488 239 033 байт (~465.6 МБ)
- `hlm2_patch_desktop.wad` — 187 байт
- Библиотеки: `SDL2.dll`, `glew32.dll`, `FreeImage.dll`, `fmod.dll`, `d3dx9_43.dll`, `steam_api.dll`
- Конфигурация: `gamecontrollerdb.txt`, каталог `Config`

### 2.2. Исполняемый файл (`HotlineMiami2.exe`)
- **Архитектура:** 32-bit x86 Windows PE (`Machine = 0x14c`), `ImageBase = 0x400000`.
- **Секции PE (6 шт.):**
  - `.text`: VA `0x401000`, VirtualSize `0x1317b1b` (~19.1 МБ машинного кода)
  - `.rdata`: VA `0x1719000`, VirtualSize `0x26d4c7` (~2.4 МБ)
  - `.data`: VA `0x1987000`, VirtualSize `0x3ac68`
  - `_RDATA`, `.rsrc`, `.reloc`
- **Таблица импорта (PE Import Table):**
  `steam_api.dll`, `OPENGL32.dll`, `glew32.dll`, `SDL2.dll`, `SHLWAPI.dll`, `fmod.dll`, `d3dx9_43.dll`, `FreeImage.dll`, `KERNEL32.dll`, `USER32.dll`, `GDI32.dll`, `SHELL32.dll`, `ole32.dll`, `WINMM.dll`.

### 2.3. Движок, рантайм и формат данных
- **Движок:** **НЕ GameMaker** (нет `data.win` и GML-рантайма). Это нативное C++ приложение, созданное **Abstraction Games**.
- **Внутренние подсистемы (подтверждено по MSVC RTTI — 381 строка `type_info`):**
  - Фреймворк Abstraction Games (`Ag*`): `AgPlayerManager`, `AgNetworkManager`, `AgSessionManager`, `AgDialogManager`, `AgLocalizationManager`, `AgAudioManagerFMOD`, `AgSDLInputManager`, `AgSDLGamepadController`, `AgDisplayManager`, `AgServiceCommand`.
  - Транслированный слой **GameBaker / SilverWare**: `GameBakerApplication`, `GameBakerGraphics`, `GameBakerLoader`, `GBSaveManager`, `RoomManager`, `SpriteManager`, `SilverWareRenderer`.
  - Пространство имён `gml`: `gml::GMLObject`, `gml::GMLColor`, `gml::GMLTexture`, `gml::GMLBackground`, `gml::GMLAlarmInstance`, `gml::InstanceListGMLIteratorData<gml::GMLObject>`.
- **Игровая логика:** скомпилирована в нативный машинный код x86 внутри `.text` (вероятно, GML-исходник игры был переведён транслятором GameBaker в C++). Имена комнат (`rm*`) и скриптов (`scr*`) в строках бинарника отсутствуют; обнаружено лишь 16 строк `obj*` (в основном объекты редактора уровней: `objEditorDoorH`, `objEditorNextRoom`, `objNextroom`, `objElevator`, `objDarkness` и др.).
- **Формат `.wad` (`AGAR` v1.1):**
  - В `hlm2_data_desktop.wad` содержится 4522 записи:
    - `Atlases` (4140: `.png`, `.meta`)
    - `Fonts` (152: `.fnt`, `.png`)
    - `Sounds` (135: `.wav`, `.mp3`)
    - `Shaders` (74: `.vsh`, `.fsh`)
    - `GL` (20: `.bin`)
    - `Assets/hlm2_localization.bin` (1)
  - Скриптов, байткода или описаний игровой логики внутри `.wad` **нет**.

---

## 3. Анализ предыдущего проекта (`Hotline-Miami-Redux-Redux-Co-op`)

Предыдущий проект (v2.2.2, протокол 24) реализован для **Hotline Miami: Redux-Redux** на движке **GameMaker Studio 1.4**.

### 3.1. Архитектура предыдущего проекта
- **Язык и среда:** 100% GML (`src/gml`, `base/gml`), встроенные в `data.win`.
- **Сборка и патч:** `tools/build.py` (Python) + `tools/coopbuild2` (C# + `UndertaleModLib`, декомпиляция и инъекция GML-кода по шаблонам/регулярным выражениям) + `tools/coopdelta` (патч для конечных пользователей).
- **Транспорт и сеть:** встроенный UDP-сокет GMS (`network_create_socket_ext`, порт `47800`), бинарные буферы, 30 типов пакетов (`HELLO`, `WELCOME`, `REJECT`, `SLOT_REQ`, `READY`, `LOBBY_STATE`, `PING`, `PONG`, `LEAVE`, `START`, `INPUT`, `SNAPSHOT`, `WORLD`, `PEVENT`, `RESTART_CD`, `LEVEL_RESTART`, `SPEC_STATE`, `SPEC_TARGET`, `ENTS`, `HUD`, `FX`, `DOORS`, `STORY`, `PROPS`, `FLOW`, `MASK`, `PROG`, `LOOK`, `SAVE`, `SAVE_ACK`).
- **Модель синхронизации:**
  - Авторитарный хост (P1) и до 3 клиентов (P2–P4).
  - Сглаженный пинг, рендер-часы (`net_clock_render`) и интерполяция сущностей.
  - Синхронизация переходов комнат (`WORLD`), сюжетного потока и музыки (`FLOW`), диалогов (`MSG`), сюжетных предметов/триггеров (`STORY`, `PROPS`), дверей по координатам `(x, y)` (`DOORS`), прогресса и сохранений (`SAVE`, `SAVE_ACK`, `PROG`).
- **Диагностика и тестирование:**
  - Оверлей `F9`, таблица `TAB`, сплит-скрин отладки `F5`.
  - Контекстный crash-лог (`coop_crash_log.txt` с последними событиями и пакетами).
  - Локальный стенд `tools/stand.py`, запускающий 2–4 копии игры с раздельными профилями сохранений (`--name HLMR_R_Coop_pN`) и параметрами `-coop_host` / `-coop_join` / `-coop_lag` / `-coop_jitter`.

---

## 4. Сравнение и оценка переиспользования

### 4.1. Что НЕ совместимо и не может быть скопировано
1. **Весь GML-код (`src/gml`, `base/gml`)**: в HM2 нет GMS-рантайма, модифицируется нативный C++ процесс.
2. **Инструментарий `coopbuild2` / `coopdump` / `coopdelta` / `UndertaleModLib`**: `data.win` отсутствует.
3. **Игровые идентификаторы**: имена объектов (`objPlayer`, `objDoor`, `objTransitioner`), комнат (`rmPause`, `rmInterlude`) и скриптов (`scrGetMessage`) из HM1 не существуют в HM2 в том же виде.
4. **Боевая система / враги**: явно исключены из скоупа данного проекта.

### 4.2. Что переиспользуемо (концептуально и архитектурно)
1. **Сетевая модель и протокол:** бинарный UDP-протокол с авторитарным хостом, версионированием (`NET_PROTO` + `COOP_VERSION`), рукопожатием (`HELLO/WELCOME/REJECT`), измерением RTT (`PING/PONG`), состоянием лобби (`LOBBY_STATE`, `READY`, `START`), частыми снапшотами позиций (`SNAPSHOT`) и надёжными событиями с повторами/подтверждениями (`FLOW`, `WORLD`, `DOORS`, `STORY`, `SAVE/PROG`).
2. **Интерполяция и буферизация времени:** логика `net_clock_render` (плавное подтягивание рендер-часов клиента к серверному времени с защитой от джиттера).
3. **Принципы синхронизации мира:**
   - Привязка дверей и интерактивных объектов по координатам/индексу в комнате, а не по указателям памяти.
   - Разделение «пауза/меню» и «рестарт уровня/смена комнаты».
   - Централизованное управление переходами и диалогами от хоста.
4. **Инфраструктура разработки:**
   - Python-оркестрация сборки (`tools/build.py`) и многоэкземплярный стенд (`tools/stand.py`) с CLI-флагами автоподключения и эмуляцией лага/джиттера.
   - Кольцевой буфер последних событий/пакетов для `coop_crash_log.txt`, сетевой оверлей и строгая изоляция/резервное копирование оригинальных файлов.

---

## 5. Способы модификации HM2 и рекомендуемый стек

### 5.1. Метод внедрения (без изменения оригинальных файлов)
Поскольку логика игры находится в 32-битном `HotlineMiami2.exe`, единственный надёжный способ модификации — **нативная x86 C++ DLL**, загружаемая в адресное пространство игры:
- **Вариант А (рекомендуемый для разработки и релиза):** **DLL-прокси для системной библиотеки** (например, `winmm.dll`, которая импортируется `HotlineMiami2.exe` и в оригинале берётся из `Windows\SysWOW64`, то есть в папке игры её нет — оригинальные файлы не перезаписываются; удаление одного файла `winmm.dll` полностью откатывает мод) **ИЛИ** отдельный лаунчер-инжектор (`CreateProcess` + `LoadLibraryA`).
- *Важно:* не подменять `d3dx9_43.dll`, `SDL2.dll`, `glew32.dll`, так как их оригиналы уже лежат в папке игры.

### 5.2. Рекомендуемый технологический стек
- **Язык мода:** C++ (x86 / 32-bit, стандарта C++17/20).
- **Перехват функций (Hooking):** MinHook или SafetyHook (поддержка x86).
- **Сеть:** Winsock2 (UDP, неблокирующие сокеты) — нулевые внешние зависимости, полная совместимость с бинарным протоколом в стиле HM1 Co-op.
- **UI и отладочный HUD:** Перехват `SDL_GL_SwapWindow` (`SDL2.dll`) + **Dear ImGui** (SDL2 + OpenGL2/3) для лобби, настроек и диагностического оверлея; для отображения удалённых игроков в мире — OpenGL-рендер в мировых координатах (или вызов найденных функций `GameBakerGraphics` / `SpriteManager` после реверса).
- **Сборка и тестирование:** CMake + MSVC (Visual Studio Build Tools x86) + Python 3.12 (`build.py`, `stand.py`).

---

## 6. Технические ограничения и основные риски

1. **Отсутствие C++ компилятора (x86) в текущей среде** *(подтверждённый блокер до начала Phase 2)*: требуется установка MSVC Build Tools (компонент C++ x86) или совместимого x86 тулчейна.
2. **Необходимость реверс-инжиниринга бинарника (20 МБ `.text`)**: нет исходных символов (PDB), имена комнат/скриптов скомпилированы. Потребуется статический (Ghidra) и динамический (x32dbg / Cheat Engine) анализ для поиска структур `RoomManager`, `AgPlayerManager`, `gml::GMLObject`, координат игрока, состояния паузы/перехода и диалогов.
3. **Зависимость от `steam_api.dll`**: пока не проверено *(гипотеза/риск)*, разрешает ли `HotlineMiami2.exe` запуск двух копий одновременно на одном ПК или требуется флаг/изоляция для локального стенда.
4. **Стабильность при обновлениях и разных версиях игры**: так как хуки завязаны на адреса/сигнатуры в `.text`, необходимо использовать **поиск по байтовым сигнатурам (pattern scanning)** вместо жёстких адресов и проверять хеш/версию `HotlineMiami2.exe` при старте.
5. **Отрисовка удалённых игроков**: до завершения реверса `SpriteManager` / `GameBakerGraphics` неизвестно, насколько просто вызывать игровой рендер напрямую; запасной вариант — собственный OpenGL-рендер текстур из `hlm2_data_desktop.wad` (формат `AGAR` уже разобран в Phase 0).

---

## 7. Выводы и рекомендация по первому этапу (Phase 1)

Следующий шаг (Phase 1) — **проектирование архитектуры (`docs/ARCHITECTURE.md`)** и параллельное базовое исследование бинарника:
1. Проверить поведение `HotlineMiami2.exe` при запуске 2 экземпляров (влияние `steam_api.dll`).
2. Определить точные структуры и сигнатуры в `HotlineMiami2.exe` для:
   - главного игрового цикла / обновления кадра (`GameBakerApplication` / `SDL_GL_SwapWindow`);
   - текущей комнаты/уровня (`RoomManager`);
   - локального игрока (позиция `x, y`, угол, текущий спрайт/кадр, состояние);
   - камеры (для корректного мирового рендера удалённых игроков).
3. На основе этого зафиксировать модульную архитектуру в `docs/ARCHITECTURE.md` и подготовить сборочную среду (MSVC x86 + CMake) для Phase 2.
