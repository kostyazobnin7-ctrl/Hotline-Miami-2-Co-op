# Руководство по сборке (Build Guide)

## Требования
- **Windows** (x64 или x86)
- **Visual Studio 2022 Build Tools** (MSVC x86 C++17, в текущей среде: `D:\BuildTools`, MSVC 14.44)
- **CMake** ≥ 3.20 (`C:\Program Files\CMake\bin\cmake.exe`)
- **Python** 3.12+
- Зависимости в `third_party/` (уже включены в проект):
  - `third_party/minhook`
  - `third_party/imgui`

## Команды сборки

```powershell
# Сборка Release (x86 Win32)
python tools/build.py

# Сборка Release + запуск модульного сетевого теста hm2_net_test.exe
python tools/build.py --test

# Сборка Debug
python tools/build.py --debug
```

## Выходные артефакты (`build_x86/Release/`)
- `winmm.dll` — основная DLL мода (прокси-загрузчик + все модули).
- `hm2_net_test.exe` — автономный тест сетевого протокола `HM2C`.

## Регенерация прокси-экспортов `winmm.dll`
```powershell
python tools/gen_winmm_proxy.py
```
Читает таблицу экспортов `C:\Windows\SysWOW64\winmm.dll` (192 функции) и обновляет `src/loader/winmm_proxy.def` и `src/loader/winmm_proxy.cpp`.
