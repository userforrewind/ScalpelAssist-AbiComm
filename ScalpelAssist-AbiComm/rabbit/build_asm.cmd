@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
ml64 /nologo /c /Fo "%~dp0compile_probe.obj" "%~dp0compile_probe.asm"
if errorlevel 1 exit /b 1
link /nologo /dll /noentry /out:"%~dp0compile_probe.dll" "%~dp0compile_probe.obj"
if errorlevel 1 exit /b 1
python "%~dp0extract_shellcode.py"
exit /b %ERRORLEVEL%
