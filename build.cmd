@echo off
rem Configure, build and test inside a Visual Studio developer environment (works without cmake on PATH).
rem Arguments are passed to ctest, e.g. build.cmd -LE window (see .github/workflows/windows-build.yml).
rem Needs: Visual Studio 2022 or later with the C++ desktop workload. See docs/operations/verification.md.
setlocal
if defined VSCMD_VER goto env_ready
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" echo build.cmd: vswhere.exe not found. Install Visual Studio 2022 or later. & exit /b 1
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR echo build.cmd: no Visual Studio with the C++ tools was found. & exit /b 1
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul || exit /b 1
:env_ready
rem Ninja matches the compiler's /showIncludes lines byte for byte, and cl writes them in the console code page.
rem Configure and build must use the same one or header changes are silently missed, so both are pinned to UTF-8.
for /f "tokens=2 delims=:." %%a in ('chcp') do set "OLDCP=%%a"
chcp 65001 >nul
set "FRESH="
if exist "%~dp0build\CMakeCache.txt" if not exist "%~dp0build\.utf8-console" set "FRESH=--fresh"
rem Not named RC: CMake reads the RC environment variable as the resource compiler.
set "BUILD_RC=1"
cmake %FRESH% -S "%~dp0." -B "%~dp0build" -G Ninja || goto done
type nul > "%~dp0build\.utf8-console"
cmake --build "%~dp0build" || goto done
ctest --test-dir "%~dp0build" --output-on-failure %*
set "BUILD_RC=%ERRORLEVEL%"
goto done_ok
:done
set "BUILD_RC=%ERRORLEVEL%"
:done_ok
chcp %OLDCP% >nul
exit /b %BUILD_RC%
