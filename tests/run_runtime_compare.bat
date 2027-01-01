@echo off
setlocal
cd /d "%~dp0"

where cl >nul 2>nul
if errorlevel 1 call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"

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
