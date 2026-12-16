@echo off
setlocal

powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0Build-Installers.ps1" %*
set "BUILD_EXIT_CODE=%ERRORLEVEL%"

if not "%BUILD_EXIT_CODE%"=="0" (
    echo.
    echo Installer build failed with exit code %BUILD_EXIT_CODE%.
)

echo.
pause

exit /b %BUILD_EXIT_CODE%
