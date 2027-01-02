@echo off
setlocal
cd /d "%~dp0"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSROOT="
set "VSROOTFILE=%TEMP%\cpuemu_vsroot.txt"
if exist "%VSWHERE%" "%VSWHERE%" -latest -products * -property installationPath > "%VSROOTFILE%" 2>nul
if exist "%VSROOTFILE%" set /p VSROOT=<"%VSROOTFILE%"
if exist "%VSROOTFILE%" del "%VSROOTFILE%" >nul 2>nul
if not defined VSROOT set "VSROOT=C:\Program Files\Microsoft Visual Studio\18\Community"
if not exist "%VSROOT%\VC\Auxiliary\Build\vcvars32.bat" goto :no_vcvars
call "%VSROOT%\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b 1

set ROOT=%~dp0..
if not exist "%ROOT%\bin\cpuemu.h" (
    echo cpuemu.h not found. Build the library first:
    echo   msbuild cpuemu.slnx /p:Configuration=Release /p:Platform=x64
    exit /b 1
)
if not exist "%ROOT%\cpuemu\source\library.cpp" (
    echo cpuemu sources not found in "%ROOT%\cpuemu"
    exit /b 1
)

set OUT=%TEMP%\cpuemu-runtime-compare-x32
if not exist "%OUT%" mkdir "%OUT%"

:: Use a 32-bit compiler so the same code runs natively on the real x86 CPU.
:: The library sources are compiled directly in x86 mode for this test.
cl /nologo /W3 /MD /EHsc /std:c++20 /I "%ROOT%\bin" /I "%ROOT%\cpuemu" runtime_compare_x32.cpp "%ROOT%\cpuemu\source\library.cpp" /Fo"%OUT%\\" /Fe"%OUT%\runtime_compare_x32.exe"
if errorlevel 1 exit /b 1

"%OUT%\runtime_compare_x32.exe"
exit /b %ERRORLEVEL%

:no_vcvars
echo vcvars32.bat not found under "%VSROOT%"
exit /b 1
