param(
    [string]$Root = (Join-Path $PSScriptRoot ".."),
    [string]$OutDir = (Join-Path $env:TEMP "cpuemu-coverage"),
    [int]$FuzzIterations = 500,
    [switch]$KeepSnapshot
)

$ErrorActionPreference = "Stop"

$rootPath = (Resolve-Path $Root).Path
$outPath = [System.IO.Path]::GetFullPath($OutDir)

function Find-Tool {
    param([string]$Name, [string[]]$ExtraDirs = @())
    foreach ($dir in $ExtraDirs) {
        if (-not $dir -or -not (Test-Path $dir)) { continue }
        $candidate = Join-Path $dir $Name
        if (Test-Path $candidate) { return $candidate }
    }
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    return $null
}

# Locate Visual Studio (vcvars64.bat) and LLVM tools.
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$vsRoot = $null
if (Test-Path $vswhere) {
    $vsRoot = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null | Select-Object -First 1
}
if (-not $vsRoot) { $vsRoot = "C:\Program Files\Microsoft Visual Studio\18\Community" }
$vcvars = Join-Path $vsRoot "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) {
    Write-Host "vcvars64.bat not found: $vcvars"
    exit 1
}

$llvmDirs = @(
    (Join-Path $vsRoot "VC\Tools\Llvm\x64\bin"),
    "C:\Program Files\LLVM\bin"
)
$clangCl = Find-Tool "clang-cl.exe" $llvmDirs
$profdata = Find-Tool "llvm-profdata.exe" $llvmDirs
$llvmCov = Find-Tool "llvm-cov.exe" $llvmDirs
if (-not $clangCl -or -not $profdata -or -not $llvmCov) {
    Write-Host "LLVM coverage tools not found (clang-cl=$clangCl llvm-profdata=$profdata llvm-cov=$llvmCov)"
    exit 1
}
Write-Host "clang-cl: $clangCl"
Write-Host "llvm-profdata: $profdata"
Write-Host "llvm-cov: $llvmCov"

if (Test-Path $outPath) { Remove-Item -Recurse -Force $outPath }
$srcDir = Join-Path $outPath "src"
$buildDir = Join-Path $outPath "build"
$profDir = Join-Path $outPath "prof"
$htmlDir = Join-Path $outPath "html"
New-Item -ItemType Directory -Force -Path $srcDir, $buildDir, $profDir | Out-Null

# Snapshot the sources and tests so concurrent edits do not change the measured tree.
Copy-Item -Recurse -Force (Join-Path $rootPath "cpuemu") (Join-Path $srcDir "cpuemu")
New-Item -ItemType Directory -Force -Path (Join-Path $srcDir "tests") | Out-Null
foreach ($file in @("api_tests.c", "exception_tests.c", "feature_tests.c", "simd_tests.c", "fuzz_decode.cpp", "runtime_compare.cpp", "benchmark.cpp")) {
    $source = Join-Path $rootPath "tests\$file"
    if (Test-Path $source) { Copy-Item -Force $source (Join-Path $srcDir "tests\$file") }
}

$libObj = Join-Path $buildDir "library.obj"
$clangClArg = "`"$clangCl`""
$buildBat = Join-Path $buildDir "build.bat"
$lines = New-Object System.Collections.Generic.List[string]
$lines.Add("@echo off")
$lines.Add("call `"$vcvars`" >nul")
$lines.Add("if errorlevel 1 exit /b 1")
# Only library.cpp is instrumented, so all test executables share the same
# instrumented functions and their profile data can be merged.
$lines.Add("$clangClArg /nologo /std:c++20 /MD /EHsc /O1 /W3 /D_CRT_SECURE_NO_WARNINGS /I `"$srcDir\cpuemu`" /clang:-fprofile-instr-generate /clang:-fcoverage-mapping /c `"$srcDir\cpuemu\source\library.cpp`" /Fo`"$libObj`"")
$lines.Add("if errorlevel 1 exit /b 1")
$tests = @(
    @{ Name = "api_tests"; Src = "tests\api_tests.c"; Ext = "c" },
    @{ Name = "exception_tests"; Src = "tests\exception_tests.c"; Ext = "c" },
    @{ Name = "feature_tests"; Src = "tests\feature_tests.c"; Ext = "c" },
    @{ Name = "simd_tests"; Src = "tests\simd_tests.c"; Ext = "c" },
    @{ Name = "fuzz_decode"; Src = "tests\fuzz_decode.cpp"; Ext = "cpp" },
    @{ Name = "runtime_compare"; Src = "tests\runtime_compare.cpp"; Ext = "cpp" },
    @{ Name = "benchmark"; Src = "tests\benchmark.cpp"; Ext = "cpp" }
)
foreach ($test in $tests) {
    $src = Join-Path $srcDir $test.Src
    if (-not (Test-Path $src)) { continue }
    $exe = Join-Path $buildDir ($test.Name + ".exe")
    $flags = '/TC /MD /O1'
    if ($test.Ext -eq "cpp") { $flags = '/TP /std:c++20 /MD /EHsc /O1' }
    $lines.Add("$clangClArg /nologo $flags /I `"$srcDir\cpuemu\source`" /I `"$srcDir\cpuemu`" `"$src`" `"$libObj`" /Fe`"$exe`" /clang:-fprofile-instr-generate /link /SUBSYSTEM:CONSOLE")
    $lines.Add("if errorlevel 1 exit /b 1")
}
Set-Content -Path $buildBat -Value $lines -Encoding ASCII

Write-Host "Building instrumented library and tests..."
cmd /c "`"$buildBat`""
if ($LASTEXITCODE -ne 0) {
    Write-Host "Build failed"
    exit $LASTEXITCODE
}

# Run the tests. Only library.cpp is instrumented, so each profile contains
# only the emulator coverage.
$runDir = Join-Path $outPath "run"
New-Item -ItemType Directory -Force -Path $runDir | Out-Null
$runs = @(
    @{ Exe = "api_tests.exe"; Args = @() },
    @{ Exe = "exception_tests.exe"; Args = @() },
    @{ Exe = "feature_tests.exe"; Args = @() },
    @{ Exe = "simd_tests.exe"; Args = @() },
    @{ Exe = "fuzz_decode.exe"; Args = @("$FuzzIterations") },
    @{ Exe = "runtime_compare.exe"; Args = @() },
    @{ Exe = "benchmark.exe"; Args = @("2000") }
)
$testFailed = $false
foreach ($run in $runs) {
    $exe = Join-Path $buildDir $run.Exe
    if (-not (Test-Path $exe)) { continue }
    $profileFile = Join-Path $profDir ($run.Exe + ".profraw")
    $env:LLVM_PROFILE_FILE = $profileFile
    Write-Host "Running $($run.Exe)..."
    & $exe @($run.Args) | Out-Host
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Test failed: $($run.Exe) (exit $LASTEXITCODE)"
        $testFailed = $true
    }
}
Remove-Item Env:LLVM_PROFILE_FILE -ErrorAction SilentlyContinue

$rawFiles = @(Get-ChildItem -Path $profDir -Filter "*.profraw" -ErrorAction SilentlyContinue)
if ($rawFiles.Count -eq 0) {
    Write-Host "No profile data generated"
    exit 1
}

$mergedProfile = Join-Path $profDir "cpuemu.profdata"
& $profdata merge -sparse @($rawFiles.FullName) -o $mergedProfile
if ($LASTEXITCODE -ne 0) {
    Write-Host "llvm-profdata merge failed"
    exit $LASTEXITCODE
}

$reportExe = Join-Path $buildDir "api_tests.exe"
if (-not (Test-Path $reportExe)) { $reportExe = Join-Path $buildDir "fuzz_decode.exe" }

# Only report files from the emulator sources, not tests.
$reportFilter = ".*[\\/]cpuemu[\\/]source[\\/].*"
$reportText = & $llvmCov report $reportExe "-instr-profile=$mergedProfile" "-sources=$reportFilter" 2>&1 | Out-String
Set-Content -Path (Join-Path $outPath "report.txt") -Value $reportText
Write-Host $reportText

& $llvmCov show $reportExe "-instr-profile=$mergedProfile" "-sources=$reportFilter" -format=html "-output-dir=$htmlDir"
if ($LASTEXITCODE -ne 0) {
    Write-Host "llvm-cov show failed"
    exit $LASTEXITCODE
}

$totalLine = ($reportText -split "`r?`n" | Where-Object { $_ -match "^\s*TOTAL\s" } | Select-Object -First 1)
if ($totalLine) {
    Write-Host "Coverage summary: $($totalLine.Trim())"
} else {
    Write-Host "Coverage report generated in $outPath"
}

if (-not $KeepSnapshot) {
    # Keep report/html/profdata, remove the large source snapshot and objects.
    Remove-Item -Recurse -Force $srcDir, $buildDir -ErrorAction SilentlyContinue
}

if ($testFailed) { exit 1 }
exit 0
