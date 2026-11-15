@echo off
rem Configure, build and test inside the VS 18 developer environment (works without cmake on PATH).
call "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul || exit /b 1
cmake -S "%~dp0." -B "%~dp0build" -G Ninja || exit /b 1
cmake --build "%~dp0build" || exit /b 1
ctest --test-dir "%~dp0build" --output-on-failure
