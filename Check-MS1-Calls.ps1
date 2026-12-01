# Read-only. Lists calls from MS-1 code that runs in RAM (.ram0_data) to code that lives in flash (.text).
# Audio-interrupt code must not do that: flash can be busy, and a hidden memcpy/memset/__divsi3 call would hang it.
param([string]$Elf = 'build\dx7\sdk.elf', [string]$Toolchain = 'C:\JL\pi32')
$objdump = Join-Path $Toolchain 'bin\llvm-objdump.exe'
$section = ''; $cur = ''; $secOf = @{}; $calls = New-Object System.Collections.ArrayList
foreach ($line in (& $objdump -d --no-show-raw-insn $Elf)) {
    if ($line -match '^Disassembly of section (\S+):') { $section = $Matches[1]; continue }
    if ($line -match '^([A-Za-z_][\w.$]*):\s*$') { $cur = $Matches[1]; $secOf[$cur] = $section; continue }
    if ($cur -and $line -match '\bcall\b.*<([A-Za-z_][\w.$]*)') { [void]$calls.Add([pscustomobject]@{Caller=$cur; Callee=$Matches[1]; Sec=$section}) }
}
$ours = '^(ms1_|render_|build_|part_|do_note|drain_|set_midi|apply_|seq_|svf_|interp_|db2lin|noise|lfo_|shelf|fx_|polyblep|copy_bytes|zero_bytes|clampi|priority_|alloc|steal|release)'
$out = $calls | Where-Object { $_.Sec -eq '.ram0_data' -and $_.Caller -match $ours -and $secOf[$_.Callee] -ne '.ram0_data' } | ForEach-Object { "$($_.Caller) -> $($_.Callee)  [$($secOf[$_.Callee])]" } | Sort-Object -Unique
"functions seen: $($secOf.Count); calls seen: $($calls.Count); MS1 functions in RAM: $(($secOf.Keys | Where-Object { $_ -match $ours -and $secOf[$_] -eq '.ram0_data' }).Count)"
$out
