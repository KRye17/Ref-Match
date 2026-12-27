@echo off
setlocal
cd /d "%~dp0"
set "CMAKE=cmake"
where cmake >nul 2>nul && goto build
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto missing
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -find "**\CMake\bin\cmake.exe"`) do set "CMAKE=%%i"
if "%CMAKE%"=="cmake" goto missing
:build
"%CMAKE%" -S . -B build -A x64 || goto failed
"%CMAKE%" --build build --config Release --target MixCheck_VST3 || goto failed
echo.
echo DONE. Copy this folder to C:\Program Files\Common Files\VST3
echo   %cd%\build\MixCheck_artefacts\Release\VST3\REF-MATCH.vst3
pause
exit /b 0
:missing
echo Please install Visual Studio Community with "Desktop development with C++" first.
pause
exit /b 1
:failed
echo.
echo BUILD FAILED. Please copy the error text above and send it to Claude.
pause
exit /b 1
