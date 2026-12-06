# Обратная разработка (Phase 1): Hotline Miami 2: Wrong Number

> **Объект анализа:** `E:\SteamLibrary\steamapps\common\Hotline Miami 2\HotlineMiami2.exe` и `hlm2_data_desktop.wad`  
> **Методика:** Статический анализ PE-заголовков, таблиц импорта/экспорта, MSVC RTTI, виртуальных таблиц (`vtable`), строковых констант и формата архива `AGAR`.

---

## 1. Исполняемый файл и точка входа

- **Формат:** 32-bit x86 Windows PE (`Machine = 0x14c`), `ImageBase = 0x400000`.
- **Точка входа (EntryPoint):** `VA 0x1303377` (`RVA 0xf03377` — стандартный CRT-стаб MSVC).
- **Секции (6 шт.):**
  - `.text` (`VA 0x401000`, `VSize 0x1317b1b` ≈ 19.1 МБ) — скомпилированный машинный код игры и движка.
  - `.rdata` (`VA 0x1719000`, `VSize 0x26d4c7` ≈ 2.4 МБ) — константы, RTTI, `vtable`, строки.
  - `.data` (`VA 0x1987000`, `VSize 0x3ac68`), `_RDATA`, `.rsrc`, `.reloc`.
- **Таблица экспортов:** `RVA 0x1586440`, размер `135` байт.
- **Evidence:** Прямой разбор PE-заголовка `HotlineMiami2.exe`.
- **Confidence:** **HIGH**.
- **Remaining unknowns:** Назначение экспортируемых символов в `Export Directory` (вероятно `NvOptimusEnablement` / `AmdPowerXpressRequestHighPerformance`).

---

## 2. Таблица импорта (ключевые зависимости)

| DLL | Кол-во импортов | Ключевые функции / роль |
|---|---|---|
| `SDL2.dll` | 41 | `SDL_CreateWindow`, `SDL_GL_CreateContext`, `SDL_GL_SwapWindow`, `SDL_WaitEvent`, `SDL_GetWindowWMInfo`, ввод геймпада (`SDL_GameController*`). Примечательно: `SDL_PollEvent` не импортируется — оконные сообщения идут через `USER32.dll` (`GetMessageW`/`DispatchMessageW`) и Raw Input (`RegisterRawInputDevices`). |
| `OPENGL32.dll` | 27 | Базовый OpenGL рендер (`glDrawElements`, `glDrawArrays`, `glTexImage2D`, `glBindTexture`, `glClear` и т.д.). |
| `glew32.dll` | 50 | Расширения OpenGL: шейдеры (`__glewCreateProgram`, `__glewUseProgram`), VBO (`__glewBindBuffer`), FBO (`__glewBindFramebufferEXT`). |
| `steam_api.dll` | 15 | `SteamAPI_Init`, `SteamAPI_RestartAppIfNecessary`, `SteamAPI_RunCallbacks`, `SteamUser`, `SteamUserStats`, `SteamFriends`, `SteamUGC`. |
| `fmod.dll` | 31 | Звуковой движок FMOD (`FMOD_System_Create`, `createSound`, `createStream`, `ChannelControl`). |
| `FreeImage.dll` | 11 | Загрузка текстур из памяти (`FreeImage_LoadFromMemory`). |
| `d3dx9_43.dll` | 1 | `D3DXCompileShader` (вероятно, вспомогательный компилятор/кросс-инструмент). |
| `WINMM.dll` | 2 | **Только `timeBeginPeriod` и `timeEndPeriod`.** Идеальный кандидат для лёгкой прокси-DLL. |
| `KERNEL32.dll` | 127 | Файлы, потоки, `CreateSemaphoreA/W`. **Важно:** `CreateMutexA/W` отсутствует — Win32 mutex не блокирует второй экземпляр игры. |

- **Evidence:** Разбор `DataDirectory[1]` (Import Directory) в `HotlineMiami2.exe`.
- **Confidence:** **HIGH**.
- **Remaining unknowns:** Вызывает ли `SteamAPI_RestartAppIfNecessary` перезапуск или блокировку второго локального экземпляра при отсутствии `steam_appid.txt` или запущенном Steam.

---

## 3. Архитектура классов (MSVC RTTI и vtables)

Восстановлено **381 строка RTTI** (`type_info`) и **371 класс с `vtable`** в `.rdata`:

| Класс | `vtable` (VA) | Базовые классы / роль | Слоты / ссылки в `.text` |
|---|---|---|---|
| `GameBakerApplication` | `0x17301e4` | `AgProgram`, `AgReferencedObject`, `AgIThreadHost`. Главный цикл и жизненный цикл приложения. | 13 слотов; `0x129e676`, `0x129e7ee` |
| `gml::GMLObject` | `0x17311d0` | Без базовых классов. Базовая структура игрового объекта, транслированного из GML. | 4 слота; `0x12d7f04`, `0x12ea45e` |
| `gml::InstanceListGMLIteratorData<GMLObject>` | `0x172cf94` | `gml::IGMLIteratorData`. Итератор по спискам экземпляров объектов. | — |
| `GBSaveManager` | `0x17314c8` | `AgSingleton<GBSaveManager>`. Управление сохранениями (`cloud:/save.dat`, `savedata.vfs`, `levels.dat` и др.). | 3 слота; `0x12e2866` |
| `AgPlayerManager` | `0x172df2c` | `AgSingleton<AgPlayerManager>`. Платформенный менеджер локальных игроков/профилей SDK Abstraction Games. | 4 слота; `0x1249048`, `0x124927e` |
| `AgNetworkManager` | `0x172e95c` | `AgSingleton<AgNetworkManager>`. Платформенная абстракция SDK SilverWare; 2 из 4 слотов — заглушки (`0x1265110`, `0xa1e810`). | 4 слота; `0x1264a8f` |
| `AgSessionManager` | `0x172e9b0` | `AgSingleton<AgSessionManager>`. Абстракция локальной сессии/профиля SilverWare (`AgDefaultSessionManager`). | 5 слотов; `0x1264e6b` |
| `AgDialogManager` | `0x172df60` | `AgSingleton<AgDialogManager>`. Системные диалоги ОС/платформы (`AgDefaultDialogManager`), **не** внутриигровые диалоги. | — |
| `AgSDLInputManager` | `0x172f398` | `AgInputManager`, `AgSingleton<AgInputManager>`. Ввод через SDL2/PC. | — |
| `RoomManager` / `SpriteManager` / `GameBakerGraphics` / `SilverWareRenderer` | — (через `AgServiceCommand`) | Команды рендера и управления комнатами/спрайтами передаются через очередь `AgServiceCommand` (`0x17307f4`, `0x1730804`, `0x1730814`, `0x17307d4`). | — |

### Ключевые выводы по движку:
1. **Роль GameBaker:** Транслятор GML → C++. Игровые комнаты, скрипты и объекты скомпилированы в нативный код (`.text`), а базовые сущности представлены единым типом `gml::GMLObject` (всего 4 виртуальных метода — логика объектов не полиморфна на уровне C++ vtables, а, вероятно, диспетчеризуется по числовому ID объекта/события).
2. **Роль SilverWare (`Ag*`):** Кроссплатформенный слой Abstraction Games (окно, рендер, ввод, звук, файлы/VFS, лидерборды). Классы `AgNetworkManager`, `AgSessionManager`, `AgPlayerManager`, `AgDialogManager` относятся к платформенному SDK (консоли/PC/Steam), а **не** содержат готового кооперативного сетевого слоя для игры.

- **Evidence:** Восстановление `TypeDescriptor`, `CompleteObjectLocator`, `ClassHierarchyDescriptor` и `vtable` из секции `.rdata` `HotlineMiami2.exe`.
- **Confidence:** **HIGH** (адреса, иерархия, заглушки в `vtable`) / **MEDIUM** (внутренняя диспетчеризация `gml::GMLObject` — требует дизассемблирования в Ghidra).
- **Remaining unknowns:**
  - Точные смещения полей внутри `gml::GMLObject` (`x`, `y`, `sprite_index`, `image_index`, `image_angle`, `object_index`).
  - Глобальные указатели на текущую комнату (`RoomManager`), список экземпляров и матрицу камеры.
  - Точный адрес главного цикла обновления логики (Step) внутри `GameBakerApplication`.

---

## 4. Формат ресурсов и сохранений

### 4.1. Архив `hlm2_data_desktop.wad` (`AGAR` v1.1)
- Заголовок: magic `AGAR`, версия `1.1`, 4522 записи.
- Содержимое: `Atlases/` (`.png` + `.meta`), `Fonts/` (`.fnt` + `.png`), `Sounds/` (`.wav`, `.mp3`), `Shaders/` (`.vsh`, `.fsh`), `GL/` (`.bin`), `Assets/hlm2_localization.bin`.
- **Вывод:** Архив полностью разобран на уровне индекса; скриптов логики в нём нет, но при необходимости из него можно напрямую извлекать оригинальные атласы спрайтов и шрифты.
- **Confidence:** **HIGH**.

### 4.2. Система сохранений и конфигурации
- В бинарнике обнаружены пути виртуальной файловой системы `GBSaveManager`:
  `cloud:/save.dat`, `savedata.vfs`, `levels.dat`, `hardlevels.dat`, `fans.dat`, `cobra.dat`, `soldier.dat`, `son.dat`, `ending.dat`, `money.dat`, `achievements.dat`, `config:/Levels/scores.dat`, `config:controls.dat`, `config:window.dat`.
- В папке игры: `Config\System.json` (JSON с настройками `defaultAgeRestriction`, `vibration`, `directory`).
- **Evidence:** Строки `.rdata` и чтение `Config\System.json`.
- **Confidence:** **HIGH** (набор файлов) / **LOW** (бинарный формат `save.dat` и `savedata.vfs` ещё не разобран).
- **Remaining unknowns:** Формат сериализации `cloud:/save.dat` / `savedata.vfs` и механизм синхронизации со Steam Cloud.
