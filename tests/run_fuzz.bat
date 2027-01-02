@echo off
setlocal
cd /d "%~dp0"

set DECODE_ITERS=2000
set COMPARE_ITERS=500
if not "%~1"=="" set DECODE_ITERS=%~1
if not "%~2"=="" set COMPARE_ITERS=%~2

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSROOT="
set "VSROOTFILE=%TEMP%\cpuemu_vsroot_fuzz.txt"
if exist "%VSWHERE%" "%VSWHERE%" -latest -products * -property installationPath > "%VSROOTFILE%" 2>nul
if exist "%VSROOTFILE%" set /p VSROOT=<"%VSROOTFILE%"
if exist "%VSROOTFILE%" del "%VSROOTFILE%" >nul 2>nul
if not defined VSROOT set "VSROOT=C:\Program Files\Microsoft Visual Studio\18\Community"
if not exist "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" goto :no_vcvars
if not exist "%VSROOT%\VC\Auxiliary\Build\vcvars32.bat" goto :no_vcvars

set ROOT=%~dp0..
if not exist "%ROOT%\bin\cpuemu-lib.lib" (
    echo cpuemu-lib.lib not found. Build the library first:
    echo   msbuild cpuemu.slnx /p:Configuration=Release /p:Platform=x64
    exit /b 1
)
if not exist "%ROOT%\bin\cpuemu.h" (
    echo cpuemu.h not found. Build the library first:
    echo   msbuild cpuemu.slnx /p:Configuration=Release /p:Platform=x64
    exit /b 1
)
if not exist "%ROOT%\cpuemu\source\library.cpp" (
    echo cpuemu sources not found in "%ROOT%\cpuemu"
    exit /b 1
)

set FAILED=0

set OUT64=%TEMP%\cpuemu-fuzz-decode
if not exist "%OUT64%" mkdir "%OUT64%"
set OUT32=%TEMP%\cpuemu-fuzz-x32
if not exist "%OUT32%" mkdir "%OUT32%"
set OUTX64=%TEMP%\cpuemu-fuzz-x64
if not exist "%OUTX64%" mkdir "%OUTX64%"
set X64_ITERS=500
if not "%~2"=="" set X64_ITERS=%~2

echo === decode fuzzer ===
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /W3 /MD /EHsc /I "%ROOT%\bin" fuzz_decode.cpp "%ROOT%\bin\cpuemu-lib.lib" /Fo"%OUT64%\\" /Fe"%OUT64%\fuzz_decode.exe"
if errorlevel 1 exit /b 1
"%OUT64%\fuzz_decode.exe" %DECODE_ITERS%
if errorlevel 1 set FAILED=1

echo === x32 fuzz compare ===
call "%VSROOT%\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /W3 /MD /EHsc /std:c++20 /I "%ROOT%\bin" /I "%ROOT%\cpuemu" fuzz_compare_x32.cpp "%ROOT%\cpuemu\source\library.cpp" /Fo"%OUT32%\\" /Fe"%OUT32%\fuzz_compare_x32.exe"
if errorlevel 1 exit /b 1
"%OUT32%\fuzz_compare_x32.exe" %COMPARE_ITERS%
if errorlevel 1 set FAILED=1

echo === x64 fuzz compare ===
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
ml64 /nologo /c /Fo"%OUTX64%\native_capture_x64.obj" native_capture_x64.asm
if errorlevel 1 exit /b 1
cl /nologo /W3 /MD /EHsc /I "%ROOT%\bin" fuzz_compare_x64.cpp "%OUTX64%\native_capture_x64.obj" "%ROOT%\bin\cpuemu-lib.lib" /Fo"%OUTX64%\\" /Fe"%OUTX64%\fuzz_compare_x64.exe"
if errorlevel 1 exit /b 1
"%OUTX64%\fuzz_compare_x64.exe" %X64_ITERS%
if errorlevel 1 set FAILED=1

if "%FAILED%"=="1" (
    echo Fuzzing failed.
    exit /b 1
)

echo Fuzzing passed.
exit /b 0

:no_vcvars
echo vcvars32.bat/vcvars64.bat not found under "%VSROOT%"
exit /b 1
