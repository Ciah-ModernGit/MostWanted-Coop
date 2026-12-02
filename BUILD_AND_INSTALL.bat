@echo off
setlocal
cd /d "%~dp0"

call build.bat
if errorlevel 1 (
    echo.
    echo [STOP] Build failed. The game was not modified.
    exit /b 1
)

echo.
echo [NEXT] Verifying speed.exe and installing NFSMWCoopCareer.asi into scripts\...
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-NFSMWCoopCareer.ps1" %*
exit /b %ERRORLEVEL%
