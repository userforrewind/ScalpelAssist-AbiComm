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
  echo kd2.exe is missing. Run build-mapper.ps1 first.
  pause
  exit /b 1
)
if not exist "driver.sys" (
  echo driver.sys is missing. Run build-driver.ps1 first.
  pause
  exit /b 1
)
set "MAPPER_LOG=%~dp0mapper-last.log"
"kd2.exe" "driver.sys" --auto > "%MAPPER_LOG%" 2>&1
set "MAPPER_RESULT=%errorlevel%"
echo Mapper exit code: %MAPPER_RESULT%
echo Log: %MAPPER_LOG%
type "%MAPPER_LOG%"
pause
exit /b %MAPPER_RESULT%
