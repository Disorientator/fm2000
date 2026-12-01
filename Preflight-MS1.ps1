# MS-1 pre-flash gate.  Read-only: changes nothing.  Run from the fm1_open folder after a build:
#     .\Preflight-MS1.ps1
# It answers one question: is it reasonable to flash what is in build\dx7 right now?
#   1. is the firmware newer than every MS-1 source file (no stale build)?
#   2. does MS-1 code that runs from SRAM call into flash (memcpy, memset, helpers ...)?  That hangs the audio interrupt
#      when flash is busy and caused the first boot loops.
#   3. is there enough heap left for the effect memory plus the SDK's own needs?
#   4. is the workbench page newer than the firmware (so you flash the build you just made)?
[CmdletBinding()]
param([string]$Toolchain = 'C:\JL\pi32', [int]$MinHeap = 152000)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$elf = Join-Path $root 'build\dx7\sdk.elf'
$fwsc = Join-Path $root 'build\dx7\generated\FM1_OFFICIAL_OPEN.fwsc'
$map = Join-Path $root 'build\dx7\sdk.map'
$page = Join-Path $root 'build\ms1-workbench\index.html'
$objdump = Join-Path $Toolchain 'bin\llvm-objdump.exe'
$problems = New-Object System.Collections.ArrayList
function Fail([string]$m) { [void]$problems.Add($m); Write-Host "  FAIL  $m" -ForegroundColor Red }
function Ok([string]$m) { Write-Host "  ok    $m" -ForegroundColor Green }

Write-Host 'MS-1 preflight'
foreach ($p in @($elf, $fwsc, $map, $objdump)) { if (!(Test-Path -LiteralPath $p)) { throw "Missing: $p  (build first: sdk\Build.ps1 -FirmwareOnly -Toolchain '$Toolchain')" } }

# 1. stale build
$newestSrc = Get-ChildItem -LiteralPath (Join-Path $root 'app') -Recurse -File | Where-Object { $_.Extension -in '.c', '.h', '.inc' } | Sort-Object LastWriteTime -Descending | Select-Object -First 1
$elfTime = (Get-Item -LiteralPath $elf).LastWriteTime
if ($newestSrc.LastWriteTime -gt $elfTime) { Fail "firmware is older than $($newestSrc.Name) - rebuild with sdk\Build.ps1" } else { Ok "firmware is newer than every source file (newest: $($newestSrc.Name))" }

# 2. calls from RAM code into flash
$section = ''; $cur = ''; $secOf = @{}; $calls = New-Object System.Collections.ArrayList
foreach ($line in (& $objdump -d --no-show-raw-insn $elf)) {
    if ($line -match '^Disassembly of section (\S+):') { $section = $Matches[1]; continue }
    if ($line -match '^([A-Za-z_][\w.$]*):\s*$') { $cur = $Matches[1]; $secOf[$cur] = $section; continue }
    if ($cur -and $line -match '\bcall\b.*<([A-Za-z_][\w.$]*)') { [void]$calls.Add([pscustomobject]@{ Caller = $cur; Callee = $Matches[1]; Sec = $section }) }
}
$ours = '^(ms1_|render_|build_|part_|do_note|drain_|set_midi|apply_|seq_|svf_|interp_|db2lin|noise|lfo_|shelf|fx_|polyblep|copy_bytes|zero_bytes|clampi|priority_|alloc|steal|release|mod_fx|delay_fx|tap|biq|key)'
$bad = $calls | Where-Object { $_.Sec -eq '.ram0_data' -and $_.Caller -match $ours -and $secOf[$_.Callee] -ne '.ram0_data' } | ForEach-Object { "$($_.Caller) -> $($_.Callee)" } | Sort-Object -Unique
$msRam = ($secOf.Keys | Where-Object { $_ -match $ours -and $secOf[$_] -eq '.ram0_data' }).Count
if ($msRam -lt 20) { Fail "only $msRam MS-1 functions found in RAM - the disassembly format may have changed, do not trust this check" }
elseif ($bad) { foreach ($b in $bad) { Fail "RAM code calls into flash: $b" } }
else { Ok "no calls from MS-1 SRAM code into flash ($msRam MS-1 functions in RAM)" }

# 3. heap
$m = Select-String -LiteralPath $map -Pattern '_MALLOC_SIZE = ' -Context 1, 0 | Select-Object -First 1
$heap = 0
if ($m) {
    # the linker map prints  "<address>   _MALLOC_SIZE = (...)"  on one line (older layouts: address on the line before)
    if ($m.Line -match '0x([0-9a-fA-F]+)\s+_MALLOC_SIZE') { $heap = [Convert]::ToInt32($Matches[1], 16) }
    elseif ($m.Context.PreContext.Count -gt 0 -and $m.Context.PreContext[0].Trim() -match '^0x([0-9a-fA-F]+)') { $heap = [Convert]::ToInt32($Matches[1], 16) }
}
if ($heap -le 0) { Fail 'could not read the heap size from sdk.map' }
elseif ($heap -lt $MinHeap) { Fail "heap is only $heap bytes (need at least ${MinHeap}: effect memory 100 kB plus the SDK's own use)" }
else { Ok "heap $heap bytes (minimum $MinHeap)" }

# 4. workbench page
if (!(Test-Path -LiteralPath $page)) { Fail 'workbench page missing - run .\Make-MS1-Workbench.ps1' }
elseif ((Get-Item -LiteralPath $page).LastWriteTime -lt (Get-Item -LiteralPath $fwsc).LastWriteTime) { Fail 'workbench page is older than the firmware - run .\Make-MS1-Workbench.ps1, then restart the web server' }
else { Ok 'workbench page is newer than the firmware' }

Write-Host ''
if ($problems.Count -eq 0) { Write-Host 'PREFLIGHT OK - safe to flash (Start update).' -ForegroundColor Green; exit 0 }
Write-Host "PREFLIGHT FAILED ($($problems.Count) problem(s)) - do not flash." -ForegroundColor Red; exit 1
