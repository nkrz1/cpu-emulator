@echo off
setlocal
cd /d "%~dp0"

where cl >nul 2>nul
if errorlevel 1 call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"

set ROOT=%~dp0..
if not exist "%ROOT%\bin\x64emu-lib.lib" (
    echo x64emu-lib.lib not found. Build the library first:
    echo   msbuild x64emu.slnx /p:Configuration=Release /p:Platform=x64
    exit /b 1
)
if not exist "%ROOT%\bin\x64emu.h" (
    echo x64emu.h not found. Build the library first:
    echo   msbuild x64emu.slnx /p:Configuration=Release /p:Platform=x64
    exit /b 1
)

cl /nologo /W3 /MD /I "%ROOT%\bin" c_example.c "%ROOT%\bin\x64emu-lib.lib" /Fe:c_example.exe
if errorlevel 1 exit /b 1

cl /nologo /W3 /MD /EHsc /I "%ROOT%\bin" cpp_example.cpp "%ROOT%\bin\x64emu-lib.lib" /Fe:cpp_example.exe
if errorlevel 1 exit /b 1

"%~dp0c_example.exe"
if errorlevel 1 exit /b 1

"%~dp0cpp_example.exe"
if errorlevel 1 exit /b 1
