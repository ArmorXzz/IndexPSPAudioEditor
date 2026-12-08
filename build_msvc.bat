@echo off
rem Build with MSVC (Visual Studio 2019/2022 x64 Native Tools prompt).
cd /d "%~dp0"
if not exist build mkdir build
if not exist tools\at3dec.exe (
  echo [error] tools\at3dec.exe is missing; it gets embedded as a resource.
  exit /b 1
)
rc /nologo /I tools /fo build\decoder_res.res res\decoder.rc || exit /b 1
rc /nologo /I res /fo build\icon_res.res res\icon.rc || exit /b 1
set "CORE=src\pspsnd.cpp src\bgm.cpp src\notes.cpp src\marks.cpp src\i18n.cpp src\log.cpp src\embedded.cpp src\audio_other.cpp src\snd_names.cpp src\snd_cues.cpp"
set "WEB=src\http_server.cpp src\webui.cpp"
cl /nologo /std:c++17 /O2 /W4 /EHsc /I src %CORE% %WEB% src\main.cpp build\decoder_res.res build\icon_res.res ws2_32.lib comdlg32.lib /Fe:build\indexpspaudio.exe || exit /b 1
cl /nologo /std:c++17 /O2 /W4 /EHsc /I src /DIPSAUDIO_GUI /DUNICODE /D_UNICODE %CORE% %WEB% src\audio_out.cpp src\ui_font.cpp src\gui_win32.cpp build\decoder_res.res build\icon_res.res /link /SUBSYSTEM:WINDOWS comctl32.lib ole32.lib comdlg32.lib gdi32.lib winmm.lib ws2_32.lib /OUT:build\indexpspaudio-gui.exe || exit /b 1
cl /nologo /std:c++17 /O2 /W4 /EHsc /I src %CORE% tests\test_core.cpp /Fe:build\tests.exe || exit /b 1
cl /nologo /std:c++17 /O2 /W4 /EHsc /I src %CORE% tests\bgm_test.cpp /Fe:build\bgm_test.exe || exit /b 1
build\tests.exe
build\bgm_test.exe