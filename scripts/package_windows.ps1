# Builds SYNTRA-<version>-windows-x64-setup.exe and a .zip from a Release build (Session A).
# Usage: scripts\package_windows.ps1 -Build build\ci -Out dist -Version 0.1.0   (needs Inno Setup's iscc)
# -Sounds: output of scripts/stage_sounds.py; shipped in <app>\Instruments.
# -Ffmpeg: output of scripts/fetch_ffmpeg.py windows; ffmpeg.exe goes next to SYNTRA.exe (MP3/M4A export).
param([string]$Build, [string]$Out, [string]$Version, [string]$Sounds = "", [string]$Ffmpeg = "")
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$config = "Release"
$stage = Join-Path $Out "staging"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path $stage | Out-Null
Copy-Item "$Build\src\syntra_artefacts\$config\SYNTRA.exe" $stage
foreach ($tool in "syntra-cli", "syntra-mcp", "syntra-scanner") {
    Copy-Item "$Build\src\$tool`_artefacts\$config\$tool.exe" $stage
}
Copy-Item "$root\LICENSE" "$stage\LICENSE.txt"
if (Test-Path "$root\docs\licenses\THIRD_PARTY.md") { Copy-Item "$root\docs\licenses\THIRD_PARTY.md" $stage }
if ($Ffmpeg -ne "") {
    Copy-Item "$Ffmpeg\ffmpeg.exe" $stage
    New-Item -ItemType Directory -Force -Path "$stage\ffmpeg-license" | Out-Null
    Copy-Item "$Ffmpeg\COPYING-GPLv3.txt", "$Ffmpeg\README-ffmpeg.txt" "$stage\ffmpeg-license"
}
if ($Sounds -ne "") {
    New-Item -ItemType Directory -Force -Path "$stage\Instruments" | Out-Null
    Copy-Item "$Sounds\*" "$stage\Instruments"
}

Compress-Archive -Path "$stage\*" -DestinationPath (Join-Path $Out "SYNTRA-$Version-windows-x64.zip") -Force

$iscc = (Get-Command iscc -ErrorAction SilentlyContinue).Source
if (-not $iscc) { $iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" }
& $iscc "/DAppVersion=$Version" "/DSourceDir=$(Resolve-Path $stage)" "/DOutputDir=$(Resolve-Path $Out)" "$root\packaging\windows\syntra.iss"
if ($LASTEXITCODE -ne 0) { throw "iscc failed" }
Remove-Item -Recurse -Force $stage
Get-ChildItem $Out
