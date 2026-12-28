param(
    [string]$PayloadDir = "c:\AI\项目6 PDS软件对标\dist\PatternStudio_v7",
    [string]$OutExe = "c:\AI\项目6 PDS软件对标\dist\PatternStudio_PDS_Setup_v1.0.exe"
)

$ErrorActionPreference = "Stop"

$rootDir = "c:\AI\项目6 PDS软件对标"
$workDir = Join-Path $rootDir "build\installer"
$sevenZip = "C:\Program Files\7-Zip\7z.exe"
$vcvars = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
$stubSrc = Join-Path $rootDir "installer\setup_main.cpp"
$stubExe = Join-Path $workDir "setup_stub.exe"
$payloadZip = Join-Path $workDir "payload.zip"

if (-not (Test-Path (Join-Path $PayloadDir "PatternStudio.exe"))) {
    throw "Payload missing PatternStudio.exe: $PayloadDir"
}
if (-not (Test-Path $sevenZip)) {
    throw "7-Zip not found at $sevenZip"
}

New-Item -ItemType Directory -Force -Path $workDir | Out-Null
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $OutExe) | Out-Null
if (Test-Path $payloadZip) { Remove-Item -Force $payloadZip }
if (Test-Path $stubExe) { Remove-Item -Force $stubExe }
if (Test-Path $OutExe) { Remove-Item -Force $OutExe }

Write-Host "[1/3] Compressing payload from $PayloadDir ..."
& $sevenZip a -tzip -mx=5 $payloadZip (Join-Path $PayloadDir "*") | Out-Null
if ($LASTEXITCODE -ne 0) { throw "7z compression failed ($LASTEXITCODE)" }

Write-Host "[2/3] Compiling pure Win32 installer stub ..."
$clCmd = "call `"$vcvars`" && cl /nologo /O2 /MT /std:c++20 /utf-8 /DUNICODE /D_UNICODE /EHsc `"$stubSrc`" /Fe:`"$stubExe`" /Fo:`"$workDir\setup_main.obj`" /link /SUBSYSTEM:WINDOWS"
cmd.exe /c $clCmd
if ($LASTEXITCODE -ne 0) { throw "cl.exe failed ($LASTEXITCODE)" }

Write-Host "[3/3] Concatenating stub + payload + PDSINST1 footer -> $OutExe ..."
$stubBytes = [System.IO.File]::ReadAllBytes($stubExe)
$zipBytes = [System.IO.File]::ReadAllBytes($payloadZip)
[uint64]$offset = $stubBytes.Length
[uint64]$size = $zipBytes.Length

$fs = [System.IO.File]::Open($OutExe, [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write)
try {
    $fs.Write($stubBytes, 0, $stubBytes.Length)
    $fs.Write($zipBytes, 0, $zipBytes.Length)
    $magic = [System.Text.Encoding]::ASCII.GetBytes("PDSINST1")
    $offBytes = [System.BitConverter]::GetBytes($offset)
    $sizeBytes = [System.BitConverter]::GetBytes($size)
    $fs.Write($magic, 0, 8)
    $fs.Write($offBytes, 0, 8)
    $fs.Write($sizeBytes, 0, 8)
} finally {
    $fs.Close()
}

$outInfo = Get-Item $OutExe
$sizeMB = [Math]::Round($outInfo.Length / 1MB, 2)
Write-Host ("SUCCESS: {0} ({1} MB, payload={2} MB)" -f $OutExe, $sizeMB, [Math]::Round($size / 1MB, 2))
