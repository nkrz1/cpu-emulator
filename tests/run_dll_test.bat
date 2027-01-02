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
if not exist "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" goto :no_vcvars
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

set ROOT=%~dp0..
if not exist "%ROOT%\cpuemu_lib\cpuemu_lib.vcxproj" (
    echo cpuemu_lib project not found
    exit /b 1
)

msbuild "%ROOT%\cpuemu.slnx" /p:Configuration=ReleaseDll /p:Platform=x64 /nologo /v:minimal
if errorlevel 1 exit /b 1

if not exist "%ROOT%\bin\cpuemu.dll" (
    echo cpuemu.dll not found. Build the DLL first:
    echo   msbuild cpuemu.slnx /p:Configuration=ReleaseDll /p:Platform=x64
    exit /b 1
)

set OUT=%TEMP%\cpuemu-dll-test
if not exist "%OUT%" mkdir "%OUT%"
copy /Y "%ROOT%\bin\cpuemu.dll" "%OUT%\cpuemu.dll" >nul

cl /nologo /W3 /MD /I "%ROOT%\bin" dll_client.c "%ROOT%\bin\cpuemu.lib" /Fo"%OUT%\\" /Fe"%OUT%\dll_client.exe"
if errorlevel 1 exit /b 1

"%OUT%\dll_client.exe"
exit /b %ERRORLEVEL%

:no_vcvars
echo vcvars64.bat not found under "%VSROOT%"
exit /b 1
