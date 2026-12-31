<#
.SYNOPSIS
    Optionally builds/packages, installs, and launches ScummVM UWP locally on PC without opening Visual Studio.
.EXAMPLE
    pwsh -NoProfile -File scripts/run.ps1
    pwsh -NoProfile -File scripts/run.ps1 -Build
    pwsh -NoProfile -File scripts/run.ps1 -SkipInstall
#>
[CmdletBinding()]
param(
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [ValidateSet('x64')][string]$Platform = 'x64',
    [switch]$Build,
    [switch]$SkipInstall
)
$ErrorActionPreference = 'Stop'

if ($Build) {
    & "$PSScriptRoot\package.ps1" -Configuration $Configuration -Platform $Platform
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

if (-not $SkipInstall) {
    & "$PSScriptRoot\install.ps1" -Configuration $Configuration -Platform $Platform
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host 'Launching ScummVM UWP ...' -ForegroundColor Cyan
$pkg = Get-AppxPackage -Name 'ScummVMLauncher' -ErrorAction SilentlyContinue
if ($pkg) {
    Start-Process "shell:AppsFolder\$($pkg.PackageFamilyName)!App"
    Write-Host "Launched ($($pkg.PackageFullName))." -ForegroundColor Green
} else {
    Start-Process 'scummvm:'
    Write-Host 'Launched via scummvm: protocol.' -ForegroundColor Green
}
