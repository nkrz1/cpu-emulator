param(
    [string]$Root = (Join-Path $PSScriptRoot "..")
)

$ErrorActionPreference = "Stop"

$rootPath = (Resolve-Path $Root).Path
$lib = Join-Path $rootPath "bin\cpuemu-lib.lib"
$header = Join-Path $rootPath "bin\cpuemu.h"

if (-not (Test-Path $lib)) {
    Write-Host "cpuemu-lib.lib not found: $lib"
    Write-Host "Build first: msbuild cpuemu.slnx /p:Configuration=Release /p:Platform=x64"
    exit 1
}

if (-not (Test-Path $header)) {
    Write-Host "cpuemu.h not found: $header"
    Write-Host "Build first: msbuild cpuemu.slnx /p:Configuration=Release /p:Platform=x64"
    exit 1
}

$out = Join-Path $env:TEMP "cpuemu-feature-tests"
New-Item -ItemType Directory -Force -Path $out | Out-Null

$sources = @("feature_tests.c", "simd_tests.c")
$vcvars = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    $vsRoot = $null
    if (Test-Path $vswhere) {
        $vsRoot = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null | Select-Object -First 1
    }
    if (-not $vsRoot) {
        $vsRoot = "C:\Program Files\Microsoft Visual Studio\18\Community"
    }
    $vcvars = Join-Path $vsRoot "VC\Auxiliary\Build\vcvars64.bat"
    if (-not (Test-Path $vcvars)) {
        Write-Host "cl.exe not found and vcvars64.bat not found: $vcvars"
        exit 1
    }
}

$failed = $false
foreach ($name in $sources) {
    $src = Join-Path $PSScriptRoot $name
    if (-not (Test-Path $src)) { continue }

    $outArg = $out + "\\"
    $exe = Join-Path $out ([System.IO.Path]::GetFileNameWithoutExtension($name) + ".exe")
    $compile = 'cl /nologo /W3 /MD /I "' + $rootPath + '\bin" "' + $src + '" "' + $lib + '" /Fo"' + $outArg + '" /Fe"' + $exe + '"'
    if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
        $compile = "call `"$vcvars`" >nul && $compile"
    }
    cmd /c $compile
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Compile failed: $name"
        $failed = $true
        continue
    }

    & $exe
    if ($LASTEXITCODE -ne 0) {
        $failed = $true
    }
}

if ($failed) { exit 1 }
exit 0
