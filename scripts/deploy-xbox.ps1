<#
.SYNOPSIS
    Installs the newest signed ScummVMLauncher .msix on an Xbox in Dev Mode
    through the Device Portal (:11443) and launches it.

.DESCRIPTION
    Credentials and console IP come from parameters, environment variables, or a
    gitignored .env at the repo root (XBOX_IP, XBOX_PORT, XBOX_USER, XBOX_PASS).
    Never commit .env.

    Tip: the real cold-start test is launching from the Dev Home tile with no
    debugger attached; this script's launch is a convenience, not that test.

.EXAMPLE
    pwsh -NoProfile -File scripts/deploy-xbox.ps1
    pwsh -NoProfile -File scripts/deploy-xbox.ps1 -Build
    pwsh -NoProfile -File scripts/deploy-xbox.ps1 -Build -NoBump -CleanInstall
    pwsh -NoProfile -File scripts/deploy-xbox.ps1 -NoLaunch
#>
[CmdletBinding()]
param(
    [string]$XboxIp = $env:XBOX_IP,
    [int]$PortalPort = 11443,
    [string]$User = $env:XBOX_USER,
    [string]$Pass = $env:XBOX_PASS,
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [string]$PackagePath = '',
    [switch]$Build,
    [switch]$NoBump,
    [switch]$NoLaunch,
    [switch]$CleanInstall
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$envFile = Join-Path $root '.env'
if (Test-Path $envFile) {
    foreach ($line in Get-Content $envFile) {
        if ($line -match '^\s*([^#=]+?)\s*=\s*(.*)\s*$') {
            $k = $Matches[1].Trim()
            $v = $Matches[2].Trim().Trim('"').Trim("'")
            if ($k -eq 'XBOX_IP' -and -not $XboxIp) { $XboxIp = $v }
            if ($k -eq 'XBOX_PORT' -and $v -and -not $PSBoundParameters.ContainsKey('PortalPort')) { $PortalPort = [int]$v }
            if ($k -eq 'XBOX_USER' -and -not $User) { $User = $v }
            if ($k -eq 'XBOX_PASS' -and -not $Pass) { $Pass = $v }
        }
    }
}
if (-not $XboxIp) { throw 'Provide -XboxIp or set XBOX_IP in .env (copy from .env.example).' }

if ($Build) {
    $prevNoInc = $env:SCUMMVM_DONT_INCREMENT
    if ($NoBump) { $env:SCUMMVM_DONT_INCREMENT = '1' }
    try {
        # package.ps1 runs build.ps1, MSBuild /t:Publish, and signs the .msix with signtool.
        & (Join-Path $PSScriptRoot 'package.ps1') -Configuration $Configuration -Platform 'x64'
        if ($LASTEXITCODE -ne 0) { throw "Build/package failed ($LASTEXITCODE)" }
    } finally {
        if ($NoBump) {
            if ($null -eq $prevNoInc) { Remove-Item Env:\SCUMMVM_DONT_INCREMENT -ErrorAction SilentlyContinue }
            else { $env:SCUMMVM_DONT_INCREMENT = $prevNoInc }
        }
    }
}

$pkgName = 'ScummVMLauncher'
if ($PackagePath) {
    if (-not (Test-Path -LiteralPath $PackagePath)) { throw "Package not found: $PackagePath" }
    $msix = Get-Item -LiteralPath $PackagePath
} else {
    # package.ps1 signs the generated package and copies it to dist\ScummVM.appx.
    # Prefer that deployable artifact; the MSIX files under AppPackages are raw
    # MSBuild outputs and may not be accepted by the Xbox deployment service.
    $signedPackage = Join-Path $root 'dist\ScummVM.appx'
    if (Test-Path -LiteralPath $signedPackage) {
        $msix = Get-Item -LiteralPath $signedPackage
        Write-Host "Using signed package: $($msix.FullName)" -ForegroundColor DarkGray
    } else {
        throw "Signed package not found: $signedPackage. Run scripts/package.ps1 -Configuration $Configuration first."
    }
}

# Fail locally if packaging omitted an essential file. Xbox Device Portal errors
# otherwise tend to surface as a generic splash/startup failure.
Add-Type -AssemblyName System.IO.Compression.FileSystem
$packageZip = [IO.Compression.ZipFile]::OpenRead($msix.FullName)
try {
    $requiredEntries = @(
        'AppxManifest.xml',
        'ScummVMLauncher.exe',
        'cores/scummvm_libretro.dll',
        'system/scummvm.zip',
        'Assets/SplashScreen.scale-200.png',
        'SDL2.dll',
        'opengl32.dll'
    )
    foreach ($entry in $requiredEntries) {
        if (-not $packageZip.GetEntry($entry)) { throw "Deploy package is incomplete; missing $entry from $($msix.FullName)." }
    }
} finally {
    $packageZip.Dispose()
}

$base = "https://${XboxIp}:${PortalPort}"
$auth = if ($User) { @('-u', "${User}:${Pass}") } else { @() }

Write-Host "Connecting to Device Portal at $base ..." -ForegroundColor Cyan
$hdr = (& curl.exe -s -k --connect-timeout 10 @auth -D - -o NUL "$base/api/os/info") -join "`n"
if ($hdr -notmatch 'HTTP/[\d.]+\s+200') {
    throw "Failed to reach Device Portal at $base (check Xbox Dev Mode, IP, and credentials). Response: $($hdr -split "`n" | Select-Object -First 1)"
}
$csrf = if ($hdr -match 'CSRF-Token=([^;\r\n]+)') { $Matches[1] } else { '' }
$csrfArgs = if ($csrf) { @('-H', "X-CSRF-Token: $csrf", '-H', "Cookie: CSRF-Token=$csrf") } else { @() }

# Terminate any running instance cleanly before uploading.
try {
    $procsJson = (& curl.exe -s -k @auth "$base/api/resourcemanager/processes") -join "`n"
    if ($procsJson) {
        $procs = ($procsJson | ConvertFrom-Json).Processes
        $running = $procs | Where-Object {
            ($null -ne $_.PSObject.Properties['PackageFullName'] -and $_.PackageFullName -like "${pkgName}_*")
        } | Select-Object -First 1
        if ($running) {
            Write-Host "Stopping running instance: $($running.PackageFullName) ..." -ForegroundColor DarkGray
            $b64Stop = [Uri]::EscapeDataString([Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($running.PackageFullName)))
            & curl.exe -s -k @auth @csrfArgs -X DELETE "$base/api/taskmanager/app?package=$b64Stop" | Out-Null
            Start-Sleep -Seconds 1
        }
    }
} catch {
    Write-Warning "Could not check/stop running instance (continuing): $_"
}

if ($CleanInstall) {
    $pkgsJson = ((& curl.exe -s -k @auth "$base/api/app/packagemanager/packages") -join "`n") | ConvertFrom-Json
    $existing = $pkgsJson.InstalledPackages | Where-Object {
        $null -ne $_.PSObject.Properties['PackageFullName'] -and $_.PackageFullName -like "${pkgName}_*"
    } | Select-Object -First 1
    if ($existing) {
        Write-Host "CleanInstall: uninstalling $($existing.PackageFullName) ..." -ForegroundColor Yellow
        $oldEnc = [Uri]::EscapeDataString($existing.PackageFullName)
        & curl.exe -s -k @auth @csrfArgs -X DELETE "$base/api/app/packagemanager/package?package=$oldEnc" | Out-Null
        Start-Sleep -Seconds 2
    }
}

function Wait-DeployState {
    param([int]$MaxSeconds = 90, [switch]$AllowInUse)
    for ($i = 0; $i -lt $MaxSeconds; $i++) {
        Start-Sleep -Seconds 1
        $raw = (& curl.exe -s -k -w "`nHTTP_CODE:%{http_code}" @auth "$base/api/app/packagemanager/state") -join "`n"
        if ($raw -match 'HTTP_CODE:204') { continue }
        if ($raw -match 'HTTP_CODE:200') {
            $body = ($raw -replace "`nHTTP_CODE:.*$", '').Trim()
            if (-not $body) { return 'ok' }
            $state = $body | ConvertFrom-Json
            if ($null -ne $state.PSObject.Properties['Success'] -and $state.Success -eq $true) {
                return 'ok'
            }
            $reason = if ($null -ne $state.PSObject.Properties['Reason']) { [string]$state.Reason } else { $body }
            if ($AllowInUse -and ($reason -match '0x80073D02' -or $state.Code -eq -2147009278)) {
                return 'in-use'
            }
            throw "Device Portal install failed: $reason"
        }
    }
    return 'timeout'
}

# 1. Install x64 framework dependencies sequentially before the main MSIX.
# package.ps1 copies the signed app to dist/, while generated dependencies remain
# beside the raw package under AppPackages.
$depsDir = Join-Path $msix.Directory.FullName 'Dependencies\x64'
if (-not (Test-Path $depsDir)) {
    $appPackages = Join-Path $root 'launcher\ScummVMLauncher\AppPackages'
    $depsDir = Get-ChildItem $appPackages -Recurse -Directory -Filter x64 -ErrorAction SilentlyContinue |
        Where-Object { $_.Parent.Name -eq 'Dependencies' } |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1 -ExpandProperty FullName
}
if ($depsDir -and (Test-Path $depsDir)) {
    $deps = @(Get-ChildItem $depsDir -Filter '*.appx' | Sort-Object Name)
    foreach ($dep in $deps) {
        Write-Host "Ensuring dependency: $($dep.Name) ..." -ForegroundColor DarkGray
        $depEnc = [Uri]::EscapeDataString($dep.Name)
        $depOut = (& curl.exe -s -k -w "`nHTTP_CODE:%{http_code}" @auth @csrfArgs -X POST "$base/api/app/packagemanager/package?package=$depEnc" -F "file=@$($dep.FullName);filename=$($dep.Name)") -join "`n"
        if ($depOut -notmatch 'HTTP_CODE:20[02]') {
            Write-Warning "Dependency upload $($dep.Name) returned: $($depOut.Trim())"
            continue
        }
        $depRes = Wait-DeployState -MaxSeconds 30 -AllowInUse
        if ($depRes -eq 'in-use') {
            Write-Host "  already installed (in use by shell), skipped." -ForegroundColor DarkGray
        } elseif ($depRes -eq 'ok') {
            Write-Host "  installed." -ForegroundColor DarkGray
        }
    }
}

# 2. Upload the main MSIX as a single-file multipart POST.
$sizeMb = [math]::Round($msix.Length / 1MB, 2)
Write-Host "Uploading $($msix.Name) ($sizeMb MB) to $base ..." -ForegroundColor Cyan
$name = [Uri]::EscapeDataString($msix.Name)
$out = (& curl.exe -s -k -w "`nHTTP_CODE:%{http_code}" @auth @csrfArgs -X POST "$base/api/app/packagemanager/package?package=$name" -F "file=@$($msix.FullName);filename=$($msix.Name)") -join "`n"
if ($out -notmatch 'HTTP_CODE:20[02]') {
    throw "Upload failed: $out"
}

$ver = if ($msix.Name -match '_(\d+\.\d+\.\d+\.\d+)_') { $Matches[1] } else { '' }
Write-Host "Waiting for $pkgName $ver to register ..." -ForegroundColor Cyan
Wait-DeployState -MaxSeconds 90 | Out-Null

$pkg = $null
for ($i = 0; $i -lt 30 -and -not $pkg; $i++) {
    $json = ((& curl.exe -s -k @auth "$base/api/app/packagemanager/packages") -join "`n") | ConvertFrom-Json
    $pkg = $json.InstalledPackages | Where-Object {
        if ($ver) { $_.PackageFullName -like "${pkgName}_${ver}_*" }
        else { $_.Name -eq $pkgName -or $_.PackageFullName -like "${pkgName}_*" }
    } | Select-Object -First 1
    if (-not $pkg) { Start-Sleep -Seconds 1 }
}
if (-not $pkg) {
    throw "Package $pkgName $ver did not show up in the installed list."
}
Write-Host "Installed: $($pkg.PackageFullName)" -ForegroundColor Green

if (-not $NoLaunch) {
    $appId = [Uri]::EscapeDataString([Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($pkg.PackageRelativeId)))
    $pfn = [Uri]::EscapeDataString([Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($pkg.PackageFullName)))
    $launchOut = (& curl.exe -s -k -w "`nHTTP_CODE:%{http_code}" @auth @csrfArgs -H 'Content-Length: 0' -X POST "$base/api/taskmanager/app?appid=$appId&package=$pfn") -join "`n"
    if ($launchOut -match 'HTTP_CODE:20[024]') {
        Write-Host 'Launched (also test a cold start from the Dev Home tile with no debugger).' -ForegroundColor Green
    } else {
        Write-Warning "Installed OK, but remote launch returned: $($launchOut.Trim())"
        Write-Host 'Launch ScummVM once from the Xbox Dev Home tile to register it for your active user.' -ForegroundColor Yellow
    }
}
