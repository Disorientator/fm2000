# Shows where the firmware's bytes go. Keep this file in the fm1_open folder (NOT inside sdk: the build rejects extra files there),
# then run it from the sdk folder after a normal build:
#     cd sdk ; ..\Size-Report-MS1.ps1                (uses build\dx7\sdk.elf and C:\JL\pi32)
#     ..\Size-Report-MS1.ps1 -Top 80                 (longer lists)
# It writes size-report.txt next to the script as well. Nothing is changed or flashed.
[CmdletBinding()]
param([string]$Elf = 'build\dx7\sdk.elf', [string]$Toolchain = 'C:\JL\pi32', [int]$Top = 50)
$ErrorActionPreference = 'Stop'
if (!(Test-Path -LiteralPath $Elf)) { throw "Missing $Elf - build first, or pass -Elf <path>." }
$bin = Join-Path $Toolchain 'bin'
$nm = Join-Path $bin 'llvm-nm.exe'; $size = Join-Path $bin 'llvm-size.exe'; $objdump = Join-Path $bin 'llvm-objdump.exe'
if (!(Test-Path -LiteralPath $nm)) { throw "No llvm-nm.exe in $bin" }
$out = New-Object System.Collections.Generic.List[string]
function Say($t) { $out.Add($t); Write-Host $t }
Say "== Sections (llvm-size) =="
if (Test-Path -LiteralPath $size) { (& $size -A $Elf) | ForEach-Object { Say $_ } }
elseif (Test-Path -LiteralPath $objdump) { (& $objdump -h $Elf) | ForEach-Object { Say $_ } }
else { Say '(no llvm-size.exe or llvm-objdump.exe found)' }
# symbols: address size type name   (sizes in decimal)
$rows = New-Object System.Collections.Generic.List[object]
(& $nm --size-sort -S --radix=d $Elf) | ForEach-Object {
    $p = $_ -split '\s+', 4
    if ($p.Count -eq 4 -and $p[1] -match '^\d+$') { $rows.Add([pscustomobject]@{ Size = [int]$p[1]; Type = $p[2]; Name = $p[3] }) }
}
$ours = '^(ms1_|groove_|scene_|gfx_|ms1|fm1_app|build_cache|decode_timbre|rebuild|part_|env_tick|start_voice|init_program|shelf|stage|g[a-z]+_)'
$code = $rows | Where-Object { $_.Type -cmatch '^[tT]$' } | Sort-Object Size -Descending
$data = $rows | Where-Object { $_.Type -cmatch '^[dDrR]$' } | Sort-Object Size -Descending   # kept in the firmware file (b = RAM only, left out)
$ram = $rows | Where-Object { $_.Type -cmatch '^[bB]$' }
Say ""; Say ("== Code symbols: total {0} bytes in {1} symbols; names that look like ours: {2} bytes ==" -f ($code | Measure-Object Size -Sum).Sum, $code.Count, (($code | Where-Object { $_.Name -match $ours }) | Measure-Object Size -Sum).Sum)
$code | Select-Object -First $Top | ForEach-Object { Say ("{0,7}  {1}" -f $_.Size, $_.Name) }
Say ""; Say ("== Data kept in the firmware file (tables, fonts, strings): total {0} bytes in {1} symbols; (RAM-only symbols: {2} bytes, not counted) ==" -f ($data | Measure-Object Size -Sum).Sum, $data.Count, ($ram | Measure-Object Size -Sum).Sum)
$data | Select-Object -First $Top | ForEach-Object { Say ("{0,7}  {1}  {2}" -f $_.Size, $_.Type, $_.Name) }
$f = Join-Path $PSScriptRoot 'size-report.txt'
$out | Set-Content -LiteralPath $f -Encoding UTF8
Write-Host ""; Write-Host "Saved $f"
