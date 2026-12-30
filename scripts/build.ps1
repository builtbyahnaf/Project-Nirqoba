<#
.SYNOPSIS
    Configures and builds Nirqoba with the pinned toolchain.

.DESCRIPTION
    Loads toolchain/toolchain.json written by bootstrap.ps1, enters the MSVC x64 environment
    through vcvars64.bat, then runs the CMake preset for the requested configuration.

    Run bootstrap.ps1 first; this script fails with an actionable message if the toolchain is absent.

.PARAMETER Configuration
    Release or RelWithDebInfo. Debug is not supported: the pinned MLIR SDK is a Release build with
    the dynamic Release CRT, so a debug-CRT compiler would fail to link.

.PARAMETER Clean
    Delete the configuration's build directory before configuring.

.PARAMETER Target
    Optional CMake target to build instead of everything.
#>
[CmdletBinding()]
param(
    [ValidateSet('Release', 'RelWithDebInfo')]
    [string]$Configuration = 'RelWithDebInfo',
    [switch]$Clean,
    [string]$Target = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $PSScriptRoot
$toolchainPath = Join-Path $RepoRoot 'toolchain/toolchain.json'
if (-not (Test-Path $toolchainPath)) {
    Write-Host 'toolchain/toolchain.json is missing. Run .\scripts\bootstrap.ps1 first.' -ForegroundColor Red
    exit 4
}
$tc = Get-Content $toolchainPath -Raw | ConvertFrom-Json

# Refuse to build with a toolchain that does not match the lock file or whose
# recorded build-input digests no longer match the files on disk. The verifier
# prints the specific mismatch and remediation.
$verifyToolchain = Join-Path $RepoRoot 'scripts/verify_toolchain.ps1'
if (-not (Test-Path -LiteralPath $verifyToolchain -PathType Leaf)) {
    Write-Host "required toolchain verification script is missing: $verifyToolchain" -ForegroundColor Red
    exit 4
}
$previousErrorAction = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    & $verifyToolchain -ToolchainJson $toolchainPath
    $verifyCode = $LASTEXITCODE
} finally {
    $ErrorActionPreference = $previousErrorAction
}
if ($verifyCode -ne 0) {
    Write-Host 'toolchain verification failed; refusing to build with an unverified toolchain.' -ForegroundColor Red
    exit 4
}

$preset = if ($Configuration -eq 'Release') { 'windows-msvc-release' } else { 'windows-msvc-dev' }
$relativeBuildDir = if ($Configuration -eq 'Release') { 'build/msvc-release' } else { 'build/msvc-dev' }
$buildDir = Join-Path $RepoRoot $relativeBuildDir

if ($Clean) {
    if (Test-Path $buildDir) {
        Write-Host "==> removing $buildDir"
        Remove-Item $buildDir -Recurse -Force
    }
} else {
    $cacheFile = Join-Path $buildDir 'CMakeCache.txt'
    if (Test-Path $cacheFile) {
        $cacheContent = Get-Content $cacheFile -Raw
        if ($cacheContent -match 'CMAKE_CACHEFILE_DIR:INTERNAL=(.+)') {
            $cachedDir = $matches[1].Trim().Replace('/', '\')
            $currentDir = $buildDir.Replace('/', '\')
            if ($cachedDir -ne $currentDir) {
                Write-Host "==> Stale CMakeCache.txt detected (cached for '$cachedDir', current is '$currentDir'). Cleaning build directory..." -ForegroundColor Yellow
                Remove-Item $buildDir -Recurse -Force
            }
        }
    }
}

$logDir = Join-Path $RepoRoot 'build/logs'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$logPath = Join-Path $logDir ("build-" + $Configuration + ".log")

if ($Target -and $Target -notmatch '^[A-Za-z0-9_.+-]+$') {
    Write-Host "invalid CMake target name: $Target" -ForegroundColor Red
    exit 4
}

# Batch expands percent signs itself, so escape them before interpolating any
# path into the script text. One unique batch and vcvars log per invocation
# keeps concurrent runs from overwriting each other.
function ConvertTo-BatchText([string]$Value) { return $Value.Replace('%', '%%') }
$batRepoRoot = ConvertTo-BatchText $RepoRoot
$batVcvars = ConvertTo-BatchText ([string]$tc.vcvars64)
$batMlirDir = ConvertTo-BatchText ([string]$tc.mlirDir)
$batLlvmDir = ConvertTo-BatchText ([string]$tc.llvmDir)
$batNinjaExe = ConvertTo-BatchText ([string]$tc.ninjaExe)

$configure = 'cmake --preset ' + $preset +
    ' -DMLIR_DIR="' + $batMlirDir + '"' +
    ' -DLLVM_DIR="' + $batLlvmDir + '"' +
    ' -DCMAKE_MAKE_PROGRAM="' + $batNinjaExe + '"'
$build = 'cmake --build --preset ' + $preset
if ($Target) {
    $build += ' --target "' + $Target + '"'
}

$runId = [guid]::NewGuid().ToString('N')
$batPath = Join-Path $env:TEMP ("nirqoba-build-$runId.bat")
$vcvarsLog = Join-Path $env:TEMP ("nirqoba-vcvars-$runId.log")
$batVcvarsLog = ConvertTo-BatchText $vcvarsLog
# Written as one here-string: building the batch file as an array of
# string-concatenation expressions lets PowerShell split elements containing
# quotes and spaces into separate words.
# The repository path contains spaces, so the batch file changes directory
# explicitly instead of relying on the caller's working directory. UTF-8
# without a BOM: cmd.exe treats a BOM as part of the first command.
$batContent = @"
@echo off
chcp 65001 >nul
call "$batVcvars" > "$batVcvarsLog" 2>&1 || exit /b 1
cd /d "$batRepoRoot" || exit /b 1
$configure || exit /b 1
$build || exit /b 1
"@
[System.IO.File]::WriteAllText($batPath, $batContent, [System.Text.UTF8Encoding]::new($false))

Write-Host "==> configuring and building ($Configuration, preset $preset)"
Write-Host "    log: $logPath"
# Invoke the batch file directly. Going through `cmd.exe /c "..."` loses the
# quotes when PowerShell 5.1 forwards the argument, which splits any path
# containing spaces. Under `Stop`, merged native stderr from a successful
# build's warnings would raise before $LASTEXITCODE is read, so run this one
# native command under `Continue` and restore the strict policy in `finally`.
$code = 1
$previousErrorAction = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    & $batPath 2>&1 | Tee-Object -FilePath $logPath
    $code = $LASTEXITCODE
} finally {
    $ErrorActionPreference = $previousErrorAction
    Remove-Item -LiteralPath $batPath -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $vcvarsLog -Force -ErrorAction SilentlyContinue
}
if ($code -ne 0) {
    Write-Host "build failed with exit code $code (see $logPath)" -ForegroundColor Red
    if (Test-Path $logPath) {
        Write-Host "`n--- Build Failure Diagnostics ---" -ForegroundColor Red
        $errorLines = Get-Content $logPath | Where-Object { $_ -match '(\bFAILED:\b|:\s*error\s+[A-Z0-9]+:)' }
        if ($errorLines) {
            $errorLines | Select-Object -First 30 | ForEach-Object { Write-Host $_ -ForegroundColor Red }
        }
    }
    exit $code
}
Write-Host 'build succeeded' -ForegroundColor Green

# Both runtime configurations come from one source list. This check enforces
# that no invariant check can exist in only one of them: a fatal check inside a
# configuration guard, or a per-target source addition, fails the build here
# rather than surviving as two runtimes that disagree about memory safety.
$parityScript = Join-Path $RepoRoot 'scripts/check_runtime_check_parity.py'
if (-not (Test-Path -LiteralPath $parityScript)) {
    Write-Host "required runtime parity script is missing: $parityScript" -ForegroundColor Red
    exit 4
}
$pythonCommand = Get-Command python -ErrorAction SilentlyContinue
if ($null -eq $pythonCommand) {
    Write-Host 'Python was not found on PATH. Install Python or run scripts/bootstrap.ps1.' -ForegroundColor Red
    exit 4
}
$parityCode = 1
$previousErrorAction = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    & $pythonCommand.Source $parityScript
    $parityCode = $LASTEXITCODE
} finally {
    $ErrorActionPreference = $previousErrorAction
}
if ($parityCode -ne 0) {
    Write-Host 'runtime configuration parity check failed' -ForegroundColor Red
    exit $parityCode
}
