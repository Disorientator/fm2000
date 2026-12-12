# MS-1 helper: builds the FM1 web workbench (the page that flashes firmware over USB-MIDI) around the
# firmware image you built with  sdk\Build.ps1 -FirmwareOnly.
#
# Why this is needed: the stock workbench build compiles the stock instrument sources for its browser
# preview, and MS-1 replaces those.  So this script makes a throw-away copy of the tree with the stock app
# restored (from sdk\app-groove-backup), keeps your MS-1 version.h, and embeds your .fwsc into the page.
#
# LOCAL USE ONLY.  The page is not a distribution (its source link points at the upstream repo, not at MS-1).
# Run from the fm1_open folder:   .\Make-MS1-Workbench.ps1
[CmdletBinding()]
param([string]$SourceUrl = 'https://github.com/m-vave/fm1_open')
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$sdk = Join-Path $root 'sdk'
$build = Join-Path $root 'build\dx7'
$fwFile = Join-Path $build 'generated\FM1_OFFICIAL_OPEN.fwsc'
$backup = Join-Path $root 'app-groove-backup'
if (!(Test-Path -LiteralPath $backup)) { $backup = Join-Path $sdk 'app-groove-backup' }
function Hash([string]$f) { (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash.ToLowerInvariant() }
foreach ($p in @($fwFile, (Join-Path $build 'build-identity.json'), $backup)) {
    if (!(Test-Path -LiteralPath $p)) { throw "Missing: $p  (run sdk\Build.ps1 -FirmwareOnly first, and keep app-groove-backup)" }
}
$work = Join-Path $root 'build\ms1-web-tree'
if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
New-Item -ItemType Directory -Path $work | Out-Null
# 1. copy the tree (without build outputs, git data and the backup)
& robocopy $root $work /E /XD build .git app-groove-backup /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy failed ($LASTEXITCODE)" }
# 1b. the browser emulator (device\web: wasm_main.c, worklet.js, ...) is not part of the stock page; if it was copied into
#     the fm1_open\web folder the stock build would compile its wasm_main.c and fail, so leave those files out of the copy
foreach ($n in 'wasm_main.c', 'worklet.js', 'demo.js', 'enums.js', 'build.sh', 'fm2000.wasm', 'FM2000-Presets.syx') { Remove-Item -LiteralPath (Join-Path $work "web\$n") -Force -ErrorAction SilentlyContinue }
# 2. restore the stock app, keep MS-1's version.h
$app = Join-Path $work 'app'
Remove-Item -LiteralPath (Join-Path $app 'ms1') -Recurse -Force
foreach ($f in Get-ChildItem -LiteralPath $backup -File) {
    if ($f.Name -eq 'audio.c') { Copy-Item -LiteralPath $f.FullName -Destination (Join-Path $app 'board\audio.c') -Force }
    elseif ($f.Name -ne 'version.h') { Copy-Item -LiteralPath $f.FullName -Destination (Join-Path $app $f.Name) -Force }
}
Copy-Item -LiteralPath (Join-Path $root 'app\version.h') -Destination (Join-Path $app 'version.h') -Force
# 3. package description (same fields as sdk\Build.ps1 -Package writes)
$v = [IO.File]::ReadAllText((Join-Path $app 'version.h'))
$release = [regex]::Match($v, '(?m)^#define FM1_RELEASE_VERSION "(V[0-9]{2,3})"').Groups[1].Value
$product = [regex]::Match($v, '(?m)^#define FM1_UPDATE_PRODUCT "(FM-1_8[0-9]{6})"').Groups[1].Value
if (!$release -or !$product) { throw 'version.h is missing FM1_RELEASE_VERSION / FM1_UPDATE_PRODUCT' }
$ident = Get-Content -LiteralPath (Join-Path $build 'build-identity.json') -Raw | ConvertFrom-Json
if ($ident.release_version -cne $release) { throw 'The firmware was built with a different release version; rebuild it.' }
$pkgBytes = [IO.File]::ReadAllBytes($fwFile)
$stockFile = Join-Path $sdk 'firmware\FM-1_015.fwsc'
$stockHash = 'db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a'
if ((Hash $stockFile) -cne $stockHash) { throw 'sdk\firmware\FM-1_015.fwsc (the way back to stock) is missing or changed.' }
$stockBytes = [IO.File]::ReadAllBytes($stockFile)
$stock = [ordered]@{schema=1;kind='stock';product='FM-1_015';profile='M-VAVE Original V15';family=7;release_version='V15';
    build_id=$stockHash;sha256=$stockHash;bytes=$stockBytes.Length;
    loader_sha256='ef1f2db89b011fa53e71df363f0122de0ea896618c53fb53e8da676322004541';data=[Convert]::ToBase64String($stockBytes)}
$pkg = [ordered]@{schema=1;product=$product;profile='dx7';family=7;release_version=$release;
    build_id=$ident.build_id;sha256=(Hash $fwFile);bytes=$pkgBytes.Length;
    loader_sha256=(Hash (Join-Path $sdk 'tools\pack\ota.bin'));hardware_validated=$false;
    data=[Convert]::ToBase64String($pkgBytes);stock=$stock} | ConvertTo-Json -Depth 4 -Compress
# 4. build the workbench page.  The WASI SDK (518 MiB) is downloaded once and kept in build\tools (outside the throw-away
#    tree), then reused through FM1_WASI_SDK.  Set FM1_WASI_SDK yourself to use another copy.
$wasiKeep = Join-Path $root 'build\tools\wasi-sdk-27.0-x86_64-windows'
if (!$env:FM1_WASI_SDK -and (Test-Path -LiteralPath (Join-Path $wasiKeep 'bin\clang.exe'))) { $env:FM1_WASI_SDK = $wasiKeep; Write-Host "Reusing the WASI SDK in $wasiKeep" }
$web = & (Join-Path $work 'tools\Build-Web.ps1') -PackageJson $pkg -SourceUrl $SourceUrl
$wasiNew = Join-Path $work 'build\tools\wasi-sdk-27.0-x86_64-windows'
if (!(Test-Path -LiteralPath (Join-Path $wasiKeep 'bin\clang.exe')) -and (Test-Path -LiteralPath (Join-Path $wasiNew 'bin\clang.exe'))) {
    New-Item -ItemType Directory -Path (Split-Path $wasiKeep) -Force | Out-Null
    Move-Item -LiteralPath $wasiNew -Destination $wasiKeep
    Write-Host "Saved the WASI SDK to $wasiKeep (the next run will not download it again)."
}
$out = Join-Path $root 'build\ms1-workbench'
New-Item -ItemType Directory -Path $out -Force | Out-Null
$page = Join-Path $out 'index.html'
Copy-Item -LiteralPath (Join-Path $work 'build\official-web\FM1-Official-Open-Source.html') -Destination $page -Force
Write-Host "Workbench page: $page"
Write-Host 'Serve it from localhost (the page needs a secure context), e.g.:  cd build\ms1-workbench ; python -m http.server 8000'
