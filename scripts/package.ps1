param(
    [string]$Version = "",
    [switch]$NoBuild
)

$ErrorActionPreference = "Stop"

$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $root

if (-not $Version) {
    $libSource = Join-Path $root "cpuemu\source\library.cpp"
    $match = Select-String -Path $libSource -Pattern 'return\s+"(\d+\.\d+\.\d+)"' | Select-Object -First 1
    if (-not $match) {
        throw "Cannot read the version from $libSource"
    }
    $Version = $match.Matches[0].Groups[1].Value
}

if (-not $NoBuild) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) {
        throw "vswhere.exe not found"
    }
    $vsRoot = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsRoot) {
        throw "No Visual Studio with C++ tools found"
    }
    $msbuild = Join-Path $vsRoot "MSBuild\Current\Bin\MSBuild.exe"
    if (-not (Test-Path $msbuild)) {
        throw "MSBuild.exe not found under $vsRoot"
    }
    $toolset = "v143"
    $toolsDir = Join-Path $vsRoot "VC\Tools\MSVC"
    if (Test-Path $toolsDir) {
        $latestTools = Get-ChildItem $toolsDir -Directory | Sort-Object Name -Descending | Select-Object -First 1
        if ($latestTools -and $latestTools.Name -match '^14\.(\d+)') {
            if ([int]$Matches[1] -ge 50) { $toolset = "v145" }
        }
    }

    Write-Host "Building Release x64 with toolset $toolset..."
    $buildLog = Join-Path $env:TEMP ("cpuemu-package-build-" + [System.Guid]::NewGuid().ToString("N") + ".log")
    & $msbuild (Join-Path $root "cpuemu.slnx") /p:Configuration=Release /p:Platform=x64 "/p:PlatformToolset=$toolset" /nologo /v:minimal *> $buildLog
    $buildCode = $LASTEXITCODE
    if ($buildCode -ne 0) {
        Write-Host "First build attempt failed (exit $buildCode), retrying once..."
        & $msbuild (Join-Path $root "cpuemu.slnx") /p:Configuration=Release /p:Platform=x64 "/p:PlatformToolset=$toolset" /nologo /v:minimal *> $buildLog
        $buildCode = $LASTEXITCODE
    }
    if ($buildCode -ne 0) {
        Get-Content $buildLog | Write-Host
        Remove-Item $buildLog -ErrorAction SilentlyContinue
        throw "MSBuild failed with exit code $buildCode"
    }
    Remove-Item $buildLog -ErrorAction SilentlyContinue
}

$bin = Join-Path $root "bin"
$required = @("cpuemu-main.exe", "cpuemu-lib.lib", "cpuemu.h")
foreach ($name in $required) {
    if (-not (Test-Path (Join-Path $bin $name))) {
        throw "Missing build output: bin\$name. Build the project first."
    }
}

$stageName = "cpuemu-$Version-win64"
$dist = Join-Path $root "dist"
$stage = Join-Path $dist $stageName
if (Test-Path $stage) {
    Remove-Item -Recurse -Force $stage
}
New-Item -ItemType Directory -Force -Path $stage | Out-Null

foreach ($name in $required) {
    Copy-Item (Join-Path $bin $name) (Join-Path $stage $name)
}
$readme = Join-Path $root "README.md"
if (Test-Path $readme) {
    Copy-Item $readme (Join-Path $stage "README.md")
}
foreach ($optional in @("cpuemu.dll", "cpuemu.lib")) {
    $path = Join-Path $bin $optional
    if (Test-Path $path) {
        Copy-Item $path (Join-Path $stage $optional)
    }
}

$zip = Join-Path $dist "$stageName.zip"
if (Test-Path $zip) {
    Remove-Item -Force $zip
}
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip -Force

$hash = (Get-FileHash -Algorithm SHA256 $zip).Hash.ToLowerInvariant()
Write-Host "Package: $zip"
Write-Host "SHA256:  $hash"
Write-Host "Files:"
Get-ChildItem -File $stage | ForEach-Object { Write-Host ("  {0} ({1} bytes)" -f $_.Name, $_.Length) }
