@echo off
setlocal
rem Run from a Visual Studio Developer Command Prompt (MSVC 2019+).
for %%R in ("%~dp0..\..\..") do set "root=%%~fR"
set "work=%root%\build\work\schema-gen"
if not exist "%work%" mkdir "%work%"
if not exist "%work%" exit /b 1
set "TEMP=%work%"
set "TMP=%work%"
set "engine=%root%\app\src\main\cpp\engine"
pushd "%work%" || exit /b 1
cl /nologo /std:c11 /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS %CFLAGS% /I"%engine%\include" ^
    "%~dp0test.c" "%engine%\core\pk_uprops.c" "%engine%\core\pk_schema_gen.c" /Fe:schema-gen-test.exe
if errorlevel 1 (popd & exit /b 1)
schema-gen-test.exe
set "rc=%errorlevel%"
popd
exit /b %rc%
