@echo off
setlocal
cd /d "%~dp0"

set ROOT=%~dp0..
if not exist "%ROOT%\bin\cpuemu-lib.lib" (
    echo cpuemu-lib.lib not found. Build the library first:
    echo   msbuild cpuemu.slnx /p:Configuration=Release /p:Platform=x64
    exit /b 1
)

set FAILED=0

echo === API tests ===
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0run_api_tests.ps1"
if errorlevel 1 set FAILED=1

echo === CLI tests ===
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0run_tests.ps1"
if errorlevel 1 set FAILED=1

echo === x64 runtime comparison ===
call "%~dp0run_runtime_compare.bat"
if errorlevel 1 set FAILED=1

echo === x32 runtime comparison ===
call "%~dp0run_runtime_compare_x32.bat"
if errorlevel 1 set FAILED=1

if "%FAILED%"=="1" (
    echo Some test suites failed.
    exit /b 1
)

echo All test suites passed.
exit /b 0
