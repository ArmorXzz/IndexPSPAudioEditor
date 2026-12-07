@echo off
setlocal
rem Build IndexPSPAudioEditor with MinGW-w64 g++.
rem Toolchain: set W64DEVKIT to your w64devkit root, or keep ..\toolchain\w64devkit.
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
set "CORE=src\pspsnd.cpp src\bgm.cpp src\notes.cpp src\log.cpp src\i18n.cpp"
set "FLAGS=-std=c++17 -O2 -Wall -Wextra -I src"

echo [1/5] core tests
"%GXX%" %FLAGS% -o build\tests.exe tests\test_core.cpp %CORE% || exit /b 1
echo [2/5] bgm tests
"%GXX%" %FLAGS% -o build\bgm_test.exe tests\bgm_test.cpp %CORE% || exit /b 1
echo [3/5] cli
"%GXX%" %FLAGS% -o build\indexpspaudio.exe src\main.cpp %CORE% || exit /b 1
echo [4/5] gui
"%GXX%" %FLAGS% -mwindows -municode -DIPSAUDIO_GUI -o build\indexpspaudio-gui.exe src\gui_win32.cpp src\ui_font.cpp %CORE% -lcomctl32 -lole32 -lcomdlg32 -lgdi32 -lwinmm || exit /b 1
echo [5/5] run tests
build\tests.exe
build\bgm_test.exe
echo.
echo Done. Binaries in build\indexpspaudio.exe and build\indexpspaudio-gui.exe