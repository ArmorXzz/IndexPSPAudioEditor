@echo off
setlocal
rem Build IndexPSPSNDEditor (C++ version) with MinGW-w64 g++.
rem Toolchain: set W64DEVKIT to your w64devkit root, or keep ..\..\toolchain\w64devkit.
cd /d "%~dp0"

if not defined W64DEVKIT (
  if exist "%~dp0..\toolchain\w64devkit\bin\g++.exe" set "W64DEVKIT=%~dp0..\toolchain\w64devkit"
)
if not defined W64DEVKIT (
  if exist "%~dp0..\..\toolchain\w64devkit\bin\g++.exe" set "W64DEVKIT=%~dp0..\..\toolchain\w64devkit"
)
if not defined W64DEVKIT (
  where g++ >nul 2>nul && set "GXX=g++"
) else (
  set "GXX=%W64DEVKIT%\bin\g++.exe"
  set "PATH=%W64DEVKIT%\bin;%PATH%"
)
if not defined GXX (
  echo [error] g++ not found. Set W64DEVKIT or install MinGW-w64.
  exit /b 1
)

rem Keep compiler temp files inside the project (some sandboxes deny %%TEMP%%).
if not exist "%~dp0build\tmp" mkdir "%~dp0build\tmp"
set "TMP=%~dp0build\tmp"
set "TEMP=%~dp0build\tmp"

if not exist build mkdir build

echo [1/4] core tests
"%GXX%" -std=c++17 -O2 -Wall -Wextra -I src -o build\tests.exe tests\test_core.cpp src\pspsnd.cpp src\log.cpp src\i18n.cpp || exit /b 1
echo [2/4] cli
"%GXX%" -std=c++17 -O2 -Wall -Wextra -I src -o build\indexpspsnd.exe src\main.cpp src\pspsnd.cpp src\log.cpp src\i18n.cpp || exit /b 1
echo [3/4] gui
"%GXX%" -std=c++17 -O2 -Wall -Wextra -mwindows -municode -DIPSND_GUI -I src -o build\indexpspsnd-gui.exe src\gui_win32.cpp src\pspsnd.cpp src\log.cpp src\i18n.cpp src\ui_font.cpp -lcomctl32 -lole32 -lcomdlg32 -lgdi32 -lwinmm || exit /b 1
echo [4/4] run tests
build\tests.exe
echo.
echo Done. Binaries in build\indexpspsnd.exe and build\indexpspsnd-gui.exe