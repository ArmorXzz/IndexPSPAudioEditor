@echo off
rem Build with MSVC (Visual Studio 2019/2022 x64 Native Tools prompt).
cd /d "%~dp0"
if not exist build mkdir build
cl /nologo /std:c++17 /O2 /W4 /EHsc /I src src\pspsnd.cpp src\i18n.cpp src\log.cpp src\main.cpp /Fe:build\indexpspsnd.exe || exit /b 1
cl /nologo /std:c++17 /O2 /W4 /EHsc /I src /DIPSND_GUI /DUNICODE /D_UNICODE src\pspsnd.cpp src\i18n.cpp src\log.cpp src\ui_font.cpp src\gui_win32.cpp /link /SUBSYSTEM:WINDOWS comctl32.lib ole32.lib comdlg32.lib gdi32.lib winmm.lib /OUT:build\indexpspsnd-gui.exe || exit /b 1
cl /nologo /std:c++17 /O2 /W4 /EHsc /I src src\pspsnd.cpp src\i18n.cpp tests\test_core.cpp /Fe:build\tests.exe || exit /b 1
build\tests.exe