# FM-2000 helper: builds a small static release site for the firmware - one self-contained flasher page
# (feature summary + uploader, no simulator), the .fwsc file, a source archive and checksums.
# Upload the output folder to any static host (for example Cloudflare Pages, "Direct Upload").
#
# Run from the fm1_open folder after  sdk\Build.ps1 -FirmwareOnly :
#     .\Make-MS1-Release.ps1                                   (test run with the placeholder name)
#     .\Make-MS1-Release.ps1 -ProductName 'Name' -Version '1.3.3' -SiteUrl 'https://example.pages.dev'
# Output: build\ms1-release\
#
# -SiteUrl is optional.  With it the page links the source archive by its full HTTPS address; without it the
# link is relative (source/...), which works when the whole folder is served from one place.
# Test it locally from localhost (the page needs a secure context):  cd build\ms1-release ; python -m http.server 8000
[CmdletBinding()]
param(
    [string]$ProductName = 'FM-2000',
    [string]$Version = '1.3.3',
    [string]$SiteUrl = ''
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$sdk = Join-Path $root 'sdk'
$build = Join-Path $root 'build\dx7'
$fwFile = Join-Path $build 'generated\FM1_OFFICIAL_OPEN.fwsc'
$utf8 = New-Object System.Text.UTF8Encoding($false)
function Hash([string]$f) { (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash.ToLowerInvariant() }
function JsString([string]$s) { ($s | ConvertTo-Json -Compress).Replace('<', '<') }
if ($ProductName -notmatch '^[A-Za-z0-9][A-Za-z0-9 ._-]{0,30}$') { throw 'ProductName: letters, digits, space . _ - only (max 31).' }
if ($Version -notmatch '^[0-9A-Za-z][0-9A-Za-z._-]{0,15}$') { throw 'Version: letters, digits . _ - only (max 16).' }
if ($SiteUrl -and $SiteUrl -notmatch '^https://[^\s/?#@]+(/[^\s?#]*)?$') { throw 'SiteUrl must be an https:// address without credentials, e.g. https://example.pages.dev' }
$tpl = Join-Path $PSScriptRoot 'release\flasher.html.in'
$i18n = Join-Path $PSScriptRoot 'release\ms1_i18n.json'
$updater = Join-Path $sdk 'WebUpdate.js'
$stockFile = Join-Path $sdk 'firmware\FM-1_015.fwsc'
foreach ($p in @($fwFile, (Join-Path $build 'build-identity.json'), $tpl, $i18n, $updater, $stockFile, (Join-Path $root 'LICENSE.md'), (Join-Path $root 'THIRD_PARTY.md'), (Join-Path $root 'release\bank.html.in'), (Join-Path $root 'release\help.html.in'), (Join-Path $root 'release\FM2000-Presets.syx'), (Join-Path $root 'release\export.html.in'), (Join-Path $root 'release\qrcode.js'), (Join-Path $root 'web\waves.html'), (Join-Path $root 'web\wavecap.js'))) {
    if (!(Test-Path -LiteralPath $p)) { throw "Missing: $p  (run sdk\Build.ps1 -FirmwareOnly first; keep the release folder next to this script)" }
}
# 1. package description (same fields the SDK page expects; release_version stays in the SDK's Vnn form)
$v = [IO.File]::ReadAllText((Join-Path $root 'app\version.h'))
$release = [regex]::Match($v, '(?m)^#define FM1_RELEASE_VERSION "(V[0-9]{2,3})"').Groups[1].Value
$product = [regex]::Match($v, '(?m)^#define FM1_UPDATE_PRODUCT "(FM-1_8[0-9]{6})"').Groups[1].Value
if (!$release -or !$product) { throw 'version.h is missing FM1_RELEASE_VERSION / FM1_UPDATE_PRODUCT' }
$ident = Get-Content -LiteralPath (Join-Path $build 'build-identity.json') -Raw | ConvertFrom-Json
if ($ident.release_version -cne $release) { throw 'The firmware was built with a different release version; rebuild it.' }
$stockHash = 'db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a'
if ((Hash $stockFile) -cne $stockHash) { throw 'sdk\firmware\FM-1_015.fwsc (the way back to stock) is missing or changed.' }
$pkgBytes = [IO.File]::ReadAllBytes($fwFile)
$stockBytes = [IO.File]::ReadAllBytes($stockFile)
$stock = [ordered]@{schema=1;kind='stock';product='FM-1_015';profile='M-VAVE Original V15';family=7;release_version='V15';
    build_id=$stockHash;sha256=$stockHash;bytes=$stockBytes.Length;
    loader_sha256='ef1f2db89b011fa53e71df363f0122de0ea896618c53fb53e8da676322004541';data=[Convert]::ToBase64String($stockBytes)}
$pkg = [ordered]@{schema=1;product=$product;profile='dx7';family=7;release_version=$release;
    build_id=$ident.build_id;sha256=(Hash $fwFile);bytes=$pkgBytes.Length;
    loader_sha256=(Hash (Join-Path $sdk 'tools\pack\ota.bin'));hardware_validated=$false;
    data=[Convert]::ToBase64String($pkgBytes);stock=$stock} | ConvertTo-Json -Depth 4 -Compress
# 2. output folder
$out = Join-Path $root 'build\ms1-release'
if (Test-Path -LiteralPath $out) { Remove-Item -LiteralPath $out -Recurse -Force }
New-Item -ItemType Directory -Path (Join-Path $out 'source') -Force | Out-Null
$slug = ($ProductName.ToLowerInvariant() -replace '[^a-z0-9]+', '-').Trim('-')
$fwName = "$slug-$Version.fwsc"
$zipName = "$slug-$Version-source.zip"
Copy-Item -LiteralPath $fwFile -Destination (Join-Path $out $fwName)
# 3. source archive: everything needed to rebuild this firmware against the FM1 Open SDK
$stage = Join-Path $root 'build\ms1-release-stage'
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Path $stage | Out-Null
foreach ($item in @('app', 'docs', 'tests', 'release', 'README.md', 'LICENSE.md', 'THIRD_PARTY.md', 'Install-MS1.ps1', 'Preflight-MS1.ps1', 'Check-MS1-Calls.ps1', 'Set-MS1-Features.ps1', 'Make-MS1-Workbench.ps1', 'Make-MS1-Release.ps1', 'genfont.py')) {
    $src = Join-Path $root $item
    if (Test-Path -LiteralPath $src) { Copy-Item -LiteralPath $src -Destination (Join-Path $stage $item) -Recurse -Force }
}
@"
$ProductName $Version - source archive
Firmware file : $fwName
SHA-256       : $(Hash $fwFile)
Build ID      : $($ident.build_id)
Update product: $product

These are the application sources of this firmware. They build against the FM1 Open SDK from
https://github.com/m-vave/fm1_open (see README.md here for the install and build steps). The SDK itself and its
proprietary engine library keep their own licences (see THIRD_PARTY.md).
"@ | Set-Content -LiteralPath (Join-Path $stage 'BUILD-INFO.txt') -Encoding UTF8
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($stage, (Join-Path $out "source\$zipName"))
Remove-Item -LiteralPath $stage -Recurse -Force
# 4. the page
$sourceUrl = if ($SiteUrl) { $SiteUrl.TrimEnd('/') + "/source/$zipName" } else { "source/$zipName" }
$notices = @("APP: GPLv3 with the FM1 SDK linking exception; no warranty. SDK and firmware resources have separate redistribution terms in THIRD_PARTY.md. Source: $sourceUrl",
    'FM-1 V15 recovery firmware: https://www.m-vave.com/download (PC Firmware / FM-1 V15). Distributed by M-VAVE under Apache-2.0. Retain applicable licenses and notices; components with separate licenses retain their terms. See THIRD_PARTY.md.')
$notices += "`nExport page: qrcode-generator 2.0.4 by Kazuhiko Arase, MIT licence (https://github.com/kazuhikoarase/qrcode-generator). 'QR Code' is a registered trademark of DENSO WAVE INCORPORATED."
foreach ($file in @('THIRD_PARTY.md', 'LICENSE.md')) { $notices += "`n===== $file =====`n" + [IO.File]::ReadAllText((Join-Path $root $file)) }
# the SDK updater, without its project-library / sample code (everything from the CRC-32 table on)
$js = [IO.File]::ReadAllText($updater)
$cut = $js.IndexOf('  const crc32Table=')
if ($cut -lt 0) { throw 'WebUpdate.js has a different layout than expected.' }
$js = $js.Substring(0, $cut) + "  globalThis.FM1Web={abortable,assetBytes,crc16,inspectPackage,prepare,pack7,frame,parse,capability,Link,pairs,Updater};`n})();`n"
if ($js -match '</script') { throw 'Unexpected </script in the updater.' }
$page = [IO.File]::ReadAllText($tpl)
$map = [ordered]@{
    '/*MS1_NAME_JS*/' = (JsString $ProductName)
    '/*MS1_VERSION_JS*/' = (JsString $Version)
    '/*MS1_NAME*/' = [Net.WebUtility]::HtmlEncode($ProductName)
    '/*MS1_VERSION*/' = [Net.WebUtility]::HtmlEncode($Version)
    '/*MS1_SOURCE_URL*/' = [Net.WebUtility]::HtmlEncode($sourceUrl)
    '/*MS1_I18N*/' = ([IO.File]::ReadAllText($i18n, $utf8).Trim().Replace('<', '<'))
    '/*MS1_PAYLOAD*/' = ('const MS1_PACKAGE = ' + $pkg + ';')
    '/*MS1_NOTICES*/' = [Net.WebUtility]::HtmlEncode(($notices -join "`n"))
}
foreach ($key in $map.Keys) { $page = $page.Replace($key, [string]$map[$key]) }
$page = $page.Replace('/*MS1_UPDATER*/', $js)   # last: the updater text must not be searched for markers
if ($page -match '/\*MS1_[A-Z_]+\*/') { throw 'Unexpanded placeholder in the page.' }
[IO.File]::WriteAllText((Join-Path $out 'index.html'), $page, $utf8)
$presetsFile = Join-Path $PSScriptRoot 'release\FM2000-Presets.syx'
$bank = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'release\bank.html.in')).Replace('/*MS1_NAME*/', [Net.WebUtility]::HtmlEncode($ProductName)).Replace('/*MS1_NAME_JS*/', (JsString $ProductName)).Replace('/*MS1_PRESETS*/', ('const PRESETS_B64 = "' + [Convert]::ToBase64String([IO.File]::ReadAllBytes($presetsFile)) + '";'))
Copy-Item -LiteralPath $presetsFile -Destination (Join-Path $out 'FM2000-Presets.syx') -Force
if ($bank -match '/\*MS1_[A-Z_]+\*/') { throw 'Unexpanded placeholder in the bank page.' }
[IO.File]::WriteAllText((Join-Path $out 'bank.html'), $bank, $utf8)
$qrLib = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'release\qrcode.js'))
$export = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'release\export.html.in')).Replace('/*MS1_NAME*/', [Net.WebUtility]::HtmlEncode($ProductName)).Replace('/*MS1_QRLIB*/', $qrLib)
if ($export -replace [regex]::Escape($qrLib), '' -match '/\*MS1_[A-Z_]+\*/') { throw 'Unexpanded placeholder in the export page.' }
[IO.File]::WriteAllText((Join-Path $out 'export.html'), $export, $utf8)
$help = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'release\help.html.in')).Replace('/*MS1_NAME*/', [Net.WebUtility]::HtmlEncode($ProductName))
if ($help -match '/\*MS1_[A-Z_]+\*/') { throw 'Unexpanded placeholder in the help page.' }
[IO.File]::WriteAllText((Join-Path $out 'help.html'), $help, $utf8)
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'web\waves.html') -Destination (Join-Path $out 'waves.html') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'web\wavecap.js') -Destination (Join-Path $out 'wavecap.js') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'release\page-map.png') -Destination (Join-Path $out 'page-map.png') -Force
# 5. extras for static hosting, checksums
[IO.File]::WriteAllText((Join-Path $out '_headers'), "/*`n  X-Content-Type-Options: nosniff`n  Referrer-Policy: no-referrer`n/index.html`n  Cache-Control: no-cache`n/`n  Cache-Control: no-cache`n", $utf8)
$sums = foreach ($f in @('index.html', 'bank.html', 'export.html', 'help.html', 'waves.html', 'wavecap.js', 'page-map.png', 'FM2000-Presets.syx', $fwName, "source\$zipName")) { '{0}  {1}' -f (Hash (Join-Path $out $f)), $f.Replace('\', '/') }
[IO.File]::WriteAllText((Join-Path $out 'SHA256SUMS.txt'), (($sums -join "`n") + "`n"), $utf8)
Write-Host "Release folder: $out"
Get-ChildItem -LiteralPath $out -Recurse -File | ForEach-Object { Write-Host ('  {0,10:N0}  {1}' -f $_.Length, $_.FullName.Substring($out.Length + 1)) }
Write-Host 'Test locally:  cd build\ms1-release ; python -m http.server 8000   then open http://localhost:8000'
Write-Host 'Publish:       upload the whole folder (Cloudflare Pages: Workers & Pages > Create > Pages > Upload assets).'
