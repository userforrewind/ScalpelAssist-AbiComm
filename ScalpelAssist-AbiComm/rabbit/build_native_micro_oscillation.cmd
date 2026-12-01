@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "BUILD_DIR=%~dp0..\work\native-micro-oscillation-build"
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
cl /nologo /LD /O2 /W4 /WX /EHsc /std:c++20 /Fo"%BUILD_DIR%\native_micro_oscillation.obj" /Fe"%~dp0native_micro_oscillation.dll" "%~dp0native_micro_oscillation.cpp" /link /IMPLIB:"%BUILD_DIR%\native_micro_oscillation.lib"
if errorlevel 1 exit /b 1
exit /b 0
