param(
    [string]$Root = (Join-Path $PSScriptRoot "..")
)

$ErrorActionPreference = "Stop"

$rootPath = (Resolve-Path $Root).Path
$lib = Join-Path $rootPath "bin\x64emu-lib.lib"
$header = Join-Path $rootPath "bin\x64emu.h"

if (-not (Test-Path $lib)) {
    Write-Host "x64emu-lib.lib not found: $lib"
    Write-Host "Build first: msbuild x64emu.slnx /p:Configuration=Release /p:Platform=x64"
    exit 1
}

if (-not (Test-Path $header)) {
    Write-Host "x64emu.h not found: $header"
    Write-Host "Build first: msbuild x64emu.slnx /p:Configuration=Release /p:Platform=x64"
    exit 1
}

$out = Join-Path $env:TEMP "x64emu-api-tests"
New-Item -ItemType Directory -Force -Path $out | Out-Null

$src = Join-Path $PSScriptRoot "api_tests.c"
$vcvars = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
$needsVcvars = -not (Get-Command cl.exe -ErrorAction SilentlyContinue)

$outArg = $out + "\\"
$compile = 'cl /nologo /W3 /MD /I "' + $rootPath + '\bin" "' + $src + '" "' + $lib + '" /Fo"' + $outArg + '" /Fe"' + $out + '\api_tests.exe"'

if ($needsVcvars) {
    if (-not (Test-Path $vcvars)) {
        Write-Host "cl.exe not found and vcvars64.bat not found: $vcvars"
        exit 1
    }
    $compile = "call `"$vcvars`" >nul && $compile"
}

cmd /c $compile
if ($LASTEXITCODE -ne 0) {
    Write-Host "Compile failed"
    exit $LASTEXITCODE
}

& "$out\api_tests.exe"
exit $LASTEXITCODE
