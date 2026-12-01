# Installs the MS-1 application into a clone of github.com/m-vave/fm1_open.
# Usage:  powershell -ExecutionPolicy Bypass -File Install-MS1.ps1 -Sdk C:\path\to\fm1_open
# The original application files are moved (not deleted) to <Sdk>\app-groove-backup.
param([Parameter(Mandatory=$true)][string]$Sdk)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (!(Test-Path (Join-Path $Sdk 'sdk\Build.ps1'))) { throw "Not an fm1_open checkout: $Sdk" }
$app = Join-Path $Sdk 'app'
$backup = Join-Path $Sdk 'app-groove-backup'
if (Test-Path $backup) { throw "Already installed? $backup exists." }
New-Item -ItemType Directory -Path $backup | Out-Null
foreach ($f in 'fm_factory.c','fm_factory.inc','fm_library.c','fm_patch.h','instrument.h','midi_router.c','presets.c',
               'project.c','samples.c','screen.c','transfer.c','track_session.inc','tuning_hook.h','version.h') {
    Move-Item -LiteralPath (Join-Path $app $f) -Destination $backup
}
Copy-Item -LiteralPath (Join-Path $app 'board\audio.c') -Destination (Join-Path $backup 'audio.c')
Copy-Item -LiteralPath (Join-Path $here 'app\ms1') -Destination $app -Recurse
Copy-Item -LiteralPath (Join-Path $here 'app\board\audio.c') -Destination (Join-Path $app 'board\audio.c') -Force
Copy-Item -LiteralPath (Join-Path $here 'app\version.h') -Destination (Join-Path $app 'version.h')
Copy-Item -LiteralPath (Join-Path $here 'app\midi_router.c') -Destination (Join-Path $app 'midi_router.c') -Force
Write-Host "MS-1 installed. Build with:  build.bat --package   (output: build\...\*.fwsc)"
