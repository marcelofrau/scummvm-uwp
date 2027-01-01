# Fetches the official unversioned runtime binary used by ScummVM UWP.
# The ScummVM datafiles are tracked with Git LFS; the 152 MB core stays
# gitignored and is downloaded from the libretro buildbot before building.
param(
    [string]$CoreUrl = 'https://buildbot.libretro.com/nightly/windows/x86_64/latest/scummvm_libretro.dll.zip'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$coresDir = Join-Path $root 'launcher\ScummVMLauncher\cores'
$tmp = Join-Path $env:TEMP 'scummvm-uwp-payload'
$coreZip = Join-Path $tmp 'scummvm_libretro.dll.zip'
$core = Join-Path $coresDir 'scummvm_libretro.dll'

New-Item -ItemType Directory -Force $tmp | Out-Null
New-Item -ItemType Directory -Force $coresDir | Out-Null
Remove-Item -LiteralPath $coreZip -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath $core -Force -ErrorAction SilentlyContinue

Write-Host 'Fetching ScummVM libretro core (buildbot) ...' -ForegroundColor Cyan
& curl.exe -fLsS -o $coreZip $CoreUrl
if ($LASTEXITCODE -ne 0) { throw "Failed to download ScummVM core from $CoreUrl" }
& tar.exe -xf $coreZip -C $coresDir scummvm_libretro.dll
if ($LASTEXITCODE -ne 0) { throw 'Failed to extract scummvm_libretro.dll' }

if (-not (Test-Path -LiteralPath $core -PathType Leaf)) { throw 'scummvm_libretro.dll missing after fetch.' }
$size = (Get-Item -LiteralPath $core).Length
if ($size -lt 50MB) { throw "Downloaded core is unexpectedly small ($size bytes)." }
Write-Host "Payload ready: scummvm_libretro.dll ($size bytes)." -ForegroundColor Green
