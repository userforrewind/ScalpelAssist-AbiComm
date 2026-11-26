@echo off
setlocal
set "ROOT=%~dp0"
set "KIT=C:\Program Files (x86)\Windows Kits\10"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%ROOT%bin\x64" mkdir "%ROOT%bin\x64"
cl /nologo /c /kernel /GS- /Zl /W3 /O2 /D_AMD64_ /DAMD64 /I"%KIT%\Include\10.0.28000.0\km" /I"%KIT%\Include\10.0.28000.0\shared" /Fo"%ROOT%bin\x64\driver.obj" "%ROOT%driver.c" || exit /b 1
link /nologo /driver /subsystem:native /entry:DriverEntry /nodefaultlib /machine:x64 /out:"%ROOT%bin\x64\driver.sys" "%ROOT%bin\x64\driver.obj" /libpath:"%KIT%\Lib\10.0.28000.0\km\x64" ntoskrnl.lib hal.lib wmilib.lib || exit /b 1
exit /b 0
