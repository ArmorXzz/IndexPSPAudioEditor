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
  set "WINDIRES=%W64DEVKIT%\bin\windres.exe"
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
set "CORE=src\pspsnd.cpp src\bgm.cpp src\notes.cpp src\marks.cpp src\log.cpp src\i18n.cpp src\embedded.cpp src\audio_other.cpp src\snd_names.cpp src\snd_cues.cpp"
set "WEB=src\http_server.cpp src\webui.cpp"
set "FLAGS=-std=c++17 -O2 -Wall -Wextra -I src"

echo [1/6] embed decoder + icon resources
if not exist tools\at3dec.exe (
  echo [error] tools\at3dec.exe is missing. Run tools\build_at3dec.sh, or drop a
  echo         prebuilt at3dec.exe there; it gets embedded into the GUI and CLI.
  exit /b 1
)
"%WINDIRES%" --include-dir tools -i res\decoder.rc -o build\decoder_res.o || exit /b 1
if not exist res\app.ico (
  echo [error] res\app.ico is missing; it provides the application icon.
  exit /b 1
)
"%WINDIRES%" --include-dir res -i res\icon.rc -o build\icon_res.o || exit /b 1

echo [2/6] core tests
"%GXX%" %FLAGS% -o build\tests.exe tests\test_core.cpp %CORE% || exit /b 1
echo [3/6] bgm tests
"%GXX%" %FLAGS% -o build\bgm_test.exe tests\bgm_test.cpp %CORE% || exit /b 1
echo [4/6] cli
"%GXX%" %FLAGS% -o build\indexpspaudio.exe src\main.cpp %CORE% %WEB% build\decoder_res.o build\icon_res.o -lws2_32 -lcomdlg32 -lole32 -static || exit /b 1
echo [5/6] gui
"%GXX%" %FLAGS% -mwindows -municode -DIPSAUDIO_GUI -o build\indexpspaudio-gui.exe src\gui_win32.cpp src\ui_font.cpp src\audio_out.cpp %CORE% %WEB% build\decoder_res.o build\icon_res.o -lcomctl32 -lole32 -lcomdlg32 -lgdi32 -lwinmm -lws2_32 || exit /b 1
echo [6/6] run tests
build\tests.exe
build\bgm_test.exe
echo.
echo Done. Binaries in build\indexpspaudio.exe and build\indexpspaudio-gui.exe