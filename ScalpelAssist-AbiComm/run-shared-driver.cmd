@echo off
setlocal
cd /d "%~dp0bin\x64"
fltmc >nul 2>&1
if errorlevel 1 (
  echo Run this script as Administrator.
  pause
  exit /b 1
)
if not exist "kd2.exe" (
  echo kd2.exe is missing.
  pause
  exit /b 1
)
if not exist "robrun-shared.sys" (
  echo robrun-shared.sys is missing.
  pause
  exit /b 1
)
"kd2.exe" "robrun-shared.sys" --auto > "%~dp0shared-driver-last.log" 2>&1
set "RESULT=%errorlevel%"
type "%~dp0shared-driver-last.log"
echo Mapper exit code: %RESULT%
pause
exit /b %RESULT%
