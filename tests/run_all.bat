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

echo === Exception tests ===
if exist "%~dp0run_exception_tests.ps1" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0run_exception_tests.ps1"
    if errorlevel 1 set FAILED=1
) else (
    echo run_exception_tests.ps1 not found, skipped.
)

echo === Feature tests ===
if exist "%~dp0run_feature_tests.ps1" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0run_feature_tests.ps1"
    if errorlevel 1 set FAILED=1
) else (
    echo run_feature_tests.ps1 not found, skipped.
)

echo === CLI tests ===
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0run_tests.ps1"
if errorlevel 1 set FAILED=1

echo === x64 runtime comparison ===
call "%~dp0run_runtime_compare.bat"
if errorlevel 1 set FAILED=1

echo === x32 runtime comparison ===
call "%~dp0run_runtime_compare_x32.bat"
if errorlevel 1 set FAILED=1

echo === Fuzzing (short run) ===
if exist "%~dp0run_fuzz.bat" (
    call "%~dp0run_fuzz.bat" 2000 500
    if errorlevel 1 set FAILED=1
) else (
    echo run_fuzz.bat not found, skipped.
)

echo === DLL test ===
if exist "%~dp0run_dll_test.bat" (
    call "%~dp0run_dll_test.bat"
    if errorlevel 1 set FAILED=1
) else (
    echo run_dll_test.bat not found, skipped.
)

echo === Benchmark (report only) ===
if exist "%~dp0run_bench.bat" (
    call "%~dp0run_bench.bat"
    if errorlevel 1 (
        echo Benchmark failed to build or run.
        set FAILED=1
    )
) else (
    echo run_bench.bat not found, skipped.
)

if "%FAILED%"=="1" (
    echo Some test suites failed.
    exit /b 1
)

echo All test suites passed.
exit /b 0
