# Sets what MS-1 starts with.  Run from the fm1_open folder, then rebuild and flash as usual.
#     .\Set-MS1-Features.ps1 -Default 15     everything on at power-up (normal)
#     .\Set-MS1-Features.ps1 -Default 0      safe mode: effects, sequencer, controllers and arpeggiator start OFF
# Bits: 1 effects, 2 motion sequencer, 4 controllers (bend, wheel, aftertouch), 8 arpeggiator.
# In safe mode switch them on from the bank sender page, section 4, one at a time.
[CmdletBinding()]
param([Parameter(Mandatory)][ValidateRange(0, 15)][int]$Default)
$f = Join-Path $PSScriptRoot 'app\ms1\ms1_config.h'
if (!(Test-Path -LiteralPath $f)) { throw "Missing $f" }
$t = [IO.File]::ReadAllText($f)
$n = [regex]::Replace($t, '(?m)^#define MS1_FEATURES_DEFAULT \d+', "#define MS1_FEATURES_DEFAULT $Default")
if ($n -eq $t -and $t -notmatch "#define MS1_FEATURES_DEFAULT $Default\b") { throw 'MS1_FEATURES_DEFAULT line not found in ms1_config.h' }
[IO.File]::WriteAllText($f, $n)
Write-Host "MS1_FEATURES_DEFAULT is now $Default. Rebuild: sdk\Build.ps1 -FirmwareOnly -Toolchain 'C:\JL\pi32'"
