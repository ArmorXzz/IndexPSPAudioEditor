@echo off
setlocal
rem Build the Windows release archive (binaries + required fonts + docs).
rem Run build_mingw.bat first, then this script.
cd /d "%~dp0"

if not exist build\indexpspaudio.exe (
  echo [error] build\indexpspaudio.exe not found. Run build_mingw.bat first.
  exit /b 1
)
if not exist build\indexpspaudio-gui.exe (
  echo [error] build\indexpspaudio-gui.exe not found. Run build_mingw.bat first.
  exit /b 1
)
if not exist "build\fonts\OPPO Sans 4.0.ttf" (
  echo [warn] build\fonts\OPPO Sans 4.0.ttf missing - the archive will fall back to system fonts.
)

set "REL=v0.13.7"
set "NAME=IndexPSPAudioEditor_%REL%_win64"
if exist "dist\%NAME%" rd /s /q "dist\%NAME%"
mkdir "dist\%NAME%"
mkdir "dist\%NAME%\fonts"

copy /y build\indexpspaudio.exe      "dist\%NAME%\" >nul
copy /y build\indexpspaudio-gui.exe  "dist\%NAME%\" >nul
copy /y README.md                    "dist\%NAME%\" >nul
copy /y README.zh-CN.md              "dist\%NAME%\" >nul
copy /y README.ja.md                 "dist\%NAME%\" >nul
copy /y CHANGELOG.md                 "dist\%NAME%\" >nul
copy /y LICENSE                      "dist\%NAME%\" >nul
if exist "build\fonts\OPPO Sans 4.0.ttf" copy /y "build\fonts\OPPO Sans 4.0.ttf" "dist\%NAME%\fonts\" >nul
copy /y "fonts\OPPO Sans 4.0 License Notice.txt" "dist\%NAME%\fonts\" >nul
copy /y "fonts\README.md"                        "dist\%NAME%\fonts\" >nul
mkdir "dist\%NAME%\licenses" 2>nul
copy /y "licenses\FFMPEG_LGPLv2.1.txt" "dist\%NAME%\licenses\" >nul
mkdir "dist\%NAME%\docs" 2>nul
mkdir "dist\%NAME%\docs\dat12" 2>nul
mkdir "dist\%NAME%\docs\img" 2>nul
copy /y docs\DAT12.md "dist\%NAME%\docs\" >nul
copy /y docs\PSPSND.md "dist\%NAME%\docs\" >nul
copy /y docs\img\*.png "dist\%NAME%\docs\img\" >nul
copy /y docs\OTHER_FORMATS.md "dist\%NAME%\docs\" >nul
copy /y docs\dat12\*.csv "dist\%NAME%\docs\dat12\" >nul

powershell -NoProfile -Command "Compress-Archive -Path 'dist\%NAME%\*' -DestinationPath 'dist\%NAME%.zip' -Force"
if errorlevel 1 (
  echo [error] compress failed
  exit /b 1
)
echo.
echo Done: dist\%NAME%.zip
