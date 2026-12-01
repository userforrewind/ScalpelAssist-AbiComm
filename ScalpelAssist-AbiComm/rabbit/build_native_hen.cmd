@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "BUILD_DIR=%~dp0..\work\native-hen-build"
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
cl /nologo /c /O1 /Oi /GS- /GR- /EHs-c- /Zl /W4 /WX /std:c++20 /Fo"%BUILD_DIR%\native_hen_cpp.obj" "%~dp0native_hen.cpp"
if errorlevel 1 exit /b 1
ml64 /nologo /c /Fo "%BUILD_DIR%\native_hen_asm.obj" "%~dp0native_hen.asm"
if errorlevel 1 exit /b 1
link /nologo /dll /noentry /nodefaultlib /incremental:no /opt:noref /export:entry /export:hen_state /export:driver_hook_state /export:micro_mode /export:micro_result /export:micro_mapped_base /export:micro_mapped_entry /export:micro_mapped_export /export:micro_exception_table /export:micro_exception_count /export:native_hen_run /export:native_hen_driver_entry /export:native_hen_driver_hook /export:native_hen_driver_cleanup /out:"%BUILD_DIR%\native_hen.dll" "%BUILD_DIR%\native_hen_asm.obj" "%BUILD_DIR%\native_hen_cpp.obj"
if errorlevel 1 exit /b 1
python "%~dp0extract_native_hen.py" "%BUILD_DIR%\native_hen.dll"
if errorlevel 1 exit /b 1
exit /b 0
