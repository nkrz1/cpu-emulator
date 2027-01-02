@echo off
setlocal
cd /d "%~dp0"

if defined VCINSTALLDIR goto :have_vcvars
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSROOT="
set "VSROOTFILE=%TEMP%\cpuemu_vsroot.txt"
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

set OUT=%TEMP%\cpuemu-runtime-compare
if not exist "%OUT%" mkdir "%OUT%"

cl /nologo /W3 /MD /EHsc /I "%ROOT%\bin" runtime_compare.cpp "%ROOT%\bin\cpuemu-lib.lib" /Fo"%OUT%\\" /Fe"%OUT%\runtime_compare.exe"
if errorlevel 1 exit /b 1

"%OUT%\runtime_compare.exe"
exit /b %ERRORLEVEL%

:no_vcvars
echo vcvars64.bat not found under "%VSROOT%"
exit /b 1
