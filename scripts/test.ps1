<#
.SYNOPSIS
    Compiles and runs host-side C++ unit tests for ScummVMLauncher (no UWP/WinRT required).
.PARAMETER Coverage
    Enables LLVM source-based coverage instrumentation and prints an llvm-cov report.
#>
[CmdletBinding()]
param(
    [switch]$Coverage
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$srcDir   = Join-Path $repoRoot 'launcher\ScummVMLauncher'
$testDir  = Join-Path $srcDir 'tests'
$outDir   = Join-Path $repoRoot 'out\tests'
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

function Find-LlvmDir {
    $candidates = @(
        "C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Tools\Llvm\x64\bin",
        "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\Llvm\x64\bin",
        "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\Llvm\x64\bin",
        "C:\Program Files\LLVM\bin",
        "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Tools\Llvm\x64\bin",
        "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\x64\bin",
        "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin"
    )
    $cmd = Get-Command 'clang++' -ErrorAction SilentlyContinue
    if ($cmd) { $candidates += (Split-Path -Parent $cmd.Source) }
    foreach ($dir in $candidates) {
        if ($dir -and (Test-Path -LiteralPath (Join-Path $dir 'clang++.exe')) -and
            (-not $Coverage -or ((Test-Path -LiteralPath (Join-Path $dir 'llvm-profdata.exe')) -and (Test-Path -LiteralPath (Join-Path $dir 'llvm-cov.exe'))))) {
            return $dir
        }
    }
    throw "Required LLVM toolchain (clang++, llvm-profdata, llvm-cov) not found."
}

$llvmDir = Find-LlvmDir
$clang = Join-Path $llvmDir 'clang++.exe'
$commonFlags = @(
    '-std=c++17', '-UNDEBUG', '-Wall', '-Wextra', '-Wno-unused-function',
    '-D_CRT_SECURE_NO_WARNINGS',
    '-D_ALLOW_COMPILER_AND_STL_VERSION_MISMATCH',
    "-I$srcDir",
    "-I$srcDir\miniz"
)
if ($Coverage) {
    $commonFlags += @('-fprofile-instr-generate', '-fcoverage-mapping')
}

$minizObjs = @()
foreach ($cfile in (Get-ChildItem (Join-Path $srcDir 'miniz') -Filter '*.c')) {
    $obj = Join-Path $outDir "$($cfile.BaseName).obj"
    & $clang -x c -c $cfile.FullName -o $obj -D_CRT_SECURE_NO_WARNINGS "-I$srcDir\miniz"
    if ($LASTEXITCODE -ne 0) { throw "Failed to compile $($cfile.Name)" }
    $minizObjs += $obj
}

$tests = @(
    @{ Name = 'protocol_test';       NeedsMiniz = $false },
    @{ Name = 'audio_ring_test';     NeedsMiniz = $false },
    @{ Name = 'frontend_logic_test'; NeedsMiniz = $false },
    @{ Name = 'bootstrap_test';      NeedsMiniz = $true  },
    @{ Name = 'log_helper_test';     NeedsMiniz = $true  }
)

$exes = @()
$profraws = @()
foreach ($t in $tests) {
    $src = Join-Path $testDir "$($t.Name).cpp"
    $exe = Join-Path $outDir "$($t.Name).exe"
    $args = @($commonFlags) + @($src)
    if ($t.NeedsMiniz) { $args += $minizObjs }
    $args += @('-o', $exe)
    Write-Host "==> Compiling $($t.Name)" -ForegroundColor Cyan
    & $clang @args
    if ($LASTEXITCODE -ne 0) { throw "Compilation failed for $($t.Name)" }
    $exes += $exe

    $profraw = Join-Path $outDir "$($t.Name).profraw"
    if ($Coverage) { $env:LLVM_PROFILE_FILE = $profraw; $profraws += $profraw }
    & $exe
    if ($LASTEXITCODE -ne 0) { throw "Test failed: $($t.Name)" }
}

if ($Coverage) {
    Remove-Item Env:\LLVM_PROFILE_FILE -ErrorAction SilentlyContinue
    $llvmProfdata = Join-Path $llvmDir 'llvm-profdata.exe'
    $llvmCov      = Join-Path $llvmDir 'llvm-cov.exe'
    $profdata     = Join-Path $outDir 'scummvm-tests.profdata'
    & $llvmProfdata merge -sparse @profraws -o $profdata
    if ($LASTEXITCODE -ne 0) { throw 'llvm-profdata merge failed' }

    $objArgs = @()
    for ($i = 0; $i -lt $exes.Count; $i++) {
        if ($i -gt 0) { $objArgs += '-object' }
        $objArgs += $exes[$i]
    }
    Write-Host "`n=== ScummVM UWP Unit Test Coverage ===" -ForegroundColor Green
    & $llvmCov report @objArgs "-instr-profile=$profdata" --ignore-filename-regex='tests\\|miniz\\|Program Files|Windows Kits'
}

Write-Host "`nAll $($tests.Count) ScummVM UWP unit test suites PASSED." -ForegroundColor Green
