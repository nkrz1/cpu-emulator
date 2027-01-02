@echo off
setlocal
cd /d "%~dp0"

if defined VCINSTALLDIR goto :have_vcvars
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSROOT="
set "VSROOTFILE=%TEMP%\cpuemu_vsroot_examples.txt"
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

cl /nologo /W3 /MD /I "%ROOT%\bin" c_example.c "%ROOT%\bin\cpuemu-lib.lib" /Fe:c_example.exe
if errorlevel 1 exit /b 1

cl /nologo /W3 /MD /EHsc /I "%ROOT%\bin" cpp_example.cpp "%ROOT%\bin\cpuemu-lib.lib" /Fe:cpp_example.exe
if errorlevel 1 exit /b 1

cl /nologo /W3 /MD /I "%ROOT%\bin" exception_example.c "%ROOT%\bin\cpuemu-lib.lib" /Fe:exception_example.exe
if errorlevel 1 exit /b 1

"%~dp0c_example.exe"
if errorlevel 1 exit /b 1

"%~dp0cpp_example.exe"
if errorlevel 1 exit /b 1

"%~dp0exception_example.exe"
exit /b %ERRORLEVEL%

:no_vcvars
echo vcvars64.bat not found under "%VSROOT%"
exit /b 1
