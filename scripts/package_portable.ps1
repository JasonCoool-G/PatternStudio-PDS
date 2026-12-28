param(
    [string]$Config = "Release"
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$BuildBin = Join-Path $Root "build\$Config\bin"
$DistDir = Join-Path $Root "dist\PatternStudio"
$Windeploy = "C:\Qt\6.8.3\msvc2022_64\bin\windeployqt6.exe"

if (-not (Test-Path (Join-Path $BuildBin "PatternStudio.exe"))) {
    throw "PatternStudio.exe not found in $BuildBin. Build first."
}

if (Test-Path $DistDir) {
    Remove-Item -Recurse -Force $DistDir
}
New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

# Copy EXE and all project DLLs
Copy-Item (Join-Path $BuildBin "PatternStudio.exe") $DistDir -Force
Copy-Item (Join-Path $BuildBin "pds_*.dll") $DistDir -Force

# Deploy Qt runtime libraries
Write-Host "[DEPLOY] Running windeployqt6..." -ForegroundColor Cyan
& $Windeploy --release --no-translations --no-opengl-sw --no-system-d3d-compiler --dir $DistDir (Join-Path $DistDir "PatternStudio.exe")
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

# Copy MSVC runtime redist DLLs if needed for clean portable launch
$VcRedistDir = Get-ChildItem "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Redist\MSVC" -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending | Select-Object -First 1
if ($VcRedistDir) {
    $CrtDir = Get-ChildItem (Join-Path $VcRedistDir.FullName "x64") -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($CrtDir) {
        Copy-Item (Join-Path $CrtDir.FullName "*.dll") $DistDir -Force
    }
}

Write-Host "[OK] Portable package created at $DistDir" -ForegroundColor Green
Get-ChildItem $DistDir -File | Select-Object Name, Length | Format-Table -AutoSize
