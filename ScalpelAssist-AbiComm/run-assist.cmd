@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0run-probe.ps1" -Mode assist -Seconds 600
pause
