param(
    [string]$Config = "Release",
    [switch]$SkipTests,
    [string]$Target = ""
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$BuildDir = Join-Path $Root "build\$Config"
$Vcvars = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
$QtPrefix = "C:/Qt/6.8.3/msvc2022_64"
$Cmake = "C:\Program Files\CMake\bin\cmake.exe"
$Ninja = "C:\dev\tools\ninja.exe"
$Ctest = "C:\Program Files\CMake\bin\ctest.exe"

if (-not (Test-Path $Vcvars)) {
    throw "vcvars64.bat not found at $Vcvars"
}

$TargetArg = ""
if ($Target -ne "") {
    $TargetArg = "--target $Target"
}

$Cmd = @"
call "$Vcvars" >nul && "$Cmake" -S "$Root" -B "$BuildDir" -G Ninja -DCMAKE_BUILD_TYPE=$Config -DCMAKE_MAKE_PROGRAM="$Ninja" -DCMAKE_PREFIX_PATH="$QtPrefix" -DPDS_BUILD_TESTS=ON && "$Cmake" --build "$BuildDir" --parallel $TargetArg
"@

Write-Host "[BUILD] Configuring and building ($Config)..." -ForegroundColor Cyan
cmd.exe /c $Cmd
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

if (-not $SkipTests) {
    Write-Host "[TEST] Running CTest..." -ForegroundColor Cyan
    $env:PATH = "C:\Qt\6.8.3\msvc2022_64\bin;$BuildDir\bin;$env:PATH"
    & $Ctest --test-dir $BuildDir --output-on-failure
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}

Write-Host "[OK] Build (and tests) succeeded." -ForegroundColor Green
