@echo off
rem Replays saved answers through the prototype of an older commit and of this tree, then compares them (Issue #158, see README.md).
rem Usage: tools\dub-proto\compare.cmd <items.json> <raw.json> <new output folder> [older commit]
rem No model call, no voice engine, no window. Everything is written under build\ and the output folder.
setlocal
if "%~3"=="" echo usage: compare.cmd items.json raw.json output-folder [older commit] & exit /b 2
set "ITEMS=%~f1"
set "RAW=%~f2"
set "OUT=%~f3"
set "OLD=%~4"
if not defined OLD set "OLD=c132b73126de05de944060b39f41ac7ab20ae98a"
cd /d "%~dp0..\.."
if defined VSCMD_VER goto env_ready
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR echo compare.cmd: no Visual Studio with the C++ tools was found. & exit /b 2
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul || exit /b 2
:env_ready
rem Same console code page as build.cmd, so Ninja reads the header dependencies.
for /f "tokens=2 delims=:." %%a in ('chcp') do set "OLDCP=%%a"
chcp 65001 >nul
set "TREE=build\dub-old\%OLD%"
if not exist "%TREE%" mkdir "%TREE%"
if not exist "%OUT%" mkdir "%OUT%"
set "RC=2"
git archive --format=tar -o "%TREE%.tar" %OLD% src tools/dub-proto || goto done
"%SystemRoot%\System32\tar.exe" -xf "%TREE%.tar" -C "%TREE%" || goto done
copy /y tools\dub-proto\probe.cpp "%TREE%\tools\dub-proto\" >nul || goto done
copy /y tools\dub-proto\fake.hpp "%TREE%\tools\dub-proto\" >nul || goto done
cmake -S . -B build -G Ninja "-DDUB_OLD_TREE=%CD:\=/%/build/dub-old/%OLD%" >nul || goto done
cmake --build build --target dub_probe dub_probe_old >nul || goto done
build\dub_probe_old.exe run "%ITEMS%" "%RAW%" docs\reference\suzune-persona.txt "%OUT%\old.json" || goto done
build\dub_probe.exe run "%ITEMS%" "%RAW%" docs\reference\suzune-persona.txt "%OUT%\new.json" || goto done
build\dub_probe.exe compare "%OUT%\old.json" "%OUT%\new.json"
set "RC=%ERRORLEVEL%"
:done
chcp %OLDCP% >nul
exit /b %RC%
