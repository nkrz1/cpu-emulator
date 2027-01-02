@echo off
setlocal
cd /d "%~dp0"

if defined VCINSTALLDIR goto :have_vcvars
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSROOT="
set "VSROOTFILE=%TEMP%\cpuemu_vsroot_bench.txt"
if exist "%VSWHERE%" "%VSWHERE%" -latest -products * -property installationPath > "%VSROOTFILE%" 2>nul
if exist "%VSROOTFILE%" set /p VSROOT=<"%VSROOTFILE%"
if exist "%VSROOTFILE%" del "%VSROOTFILE%" >nul 2>nul
if not defined VSROOT set "VSROOT=C:\Program Files\Microsoft Visual Studio\18\Community"
if not exist "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" goto :no_vcvars
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul

:have_vcvars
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

set OUT=%TEMP%\cpuemu-bench
if not exist "%OUT%" mkdir "%OUT%"

cl /nologo /W3 /MD /EHsc /I "%ROOT%\bin" benchmark.cpp "%ROOT%\bin\cpuemu-lib.lib" /Fo"%OUT%\\" /Fe"%OUT%\benchmark.exe"
if errorlevel 1 exit /b 1

"%OUT%\benchmark.exe" %*
exit /b %ERRORLEVEL%

:no_vcvars
echo vcvars64.bat not found under "%VSROOT%"
exit /b 1
