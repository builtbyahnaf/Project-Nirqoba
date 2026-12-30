<#
.SYNOPSIS
    Verifies toolchain/toolchain.json against toolchain/versions.lock.json.

.DESCRIPTION
    Checks that the resolved toolchain matches the pinned LLVM/MLIR version and
    install directory, that the LLVM/MLIR tools and CMake package files live
    under the pinned prefix, that MSVC and Windows SDK versions meet the lock
    minimums, and that the SHA-256 input digests recorded by bootstrap.ps1 still
    match the files on disk.

    The recorded input digests detect drift or tampering of the installed
    toolchain after bootstrap. They are generated locally from the toolchain
    present on this machine and are not a signature or an external trust
    anchor; the archive SHA-256 in versions.lock.json is verified when
    bootstrap.ps1 downloads and extracts the SDK.

    Exits non-zero with the specific mismatch and remediation on failure.

.NOTES
    Called by scripts/build.ps1 and the CI workflows. Run bootstrap.ps1 first.
#>
[CmdletBinding()]
param(
    [string]$ToolchainJson = '',
    [string]$LockPath = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $ToolchainJson) { $ToolchainJson = Join-Path $repoRoot 'toolchain/toolchain.json' }
if (-not $LockPath) { $LockPath = Join-Path $repoRoot 'toolchain/versions.lock.json' }

function Fail([string]$Message) {
    Write-Host "verify-toolchain: $Message" -ForegroundColor Red
    exit 1
}

if (-not (Test-Path -LiteralPath $LockPath -PathType Leaf)) { Fail "lock file is missing: $LockPath" }
if (-not (Test-Path -LiteralPath $ToolchainJson -PathType Leaf)) {
    Fail "toolchain/toolchain.json is missing. Run scripts/bootstrap.ps1 first."
}
$lock = Get-Content -LiteralPath $LockPath -Raw | ConvertFrom-Json
$tc = Get-Content -LiteralPath $ToolchainJson -Raw | ConvertFrom-Json

if ([int]$lock.schema -ne 1) { Fail "unsupported versions.lock.json schema $($lock.schema)." }
if ([int]$tc.schema -ne 1) { Fail "unsupported toolchain.json schema $($tc.schema)." }
if ([string]$tc.llvmVersion -ne [string]$lock.llvm.version) {
    Fail "toolchain.json resolves LLVM $($tc.llvmVersion) but versions.lock.json pins $($lock.llvm.version). Run scripts/bootstrap.ps1 -Force."
}

function Normalize-FullPath([string]$Path) {
    return [System.IO.Path]::GetFullPath($Path).TrimEnd([System.IO.Path]::DirectorySeparatorChar, [System.IO.Path]::AltDirectorySeparatorChar)
}
function Test-UnderPrefix([string]$Path, [string]$Prefix) {
    $p = Normalize-FullPath $Path
    $root = Normalize-FullPath $Prefix
    return ($p -ieq $root) -or $p.StartsWith($root + [System.IO.Path]::DirectorySeparatorChar, [System.StringComparison]::OrdinalIgnoreCase)
}

$expectedPrefix = Normalize-FullPath (Join-Path $repoRoot ([string]$lock.llvm.install_dir))
$actualPrefix = Normalize-FullPath ([string]$tc.llvmPrefix)
if ($actualPrefix -ine $expectedPrefix) {
    Fail "toolchain.json llvmPrefix '$actualPrefix' does not match the pinned install_dir '$expectedPrefix'. Run scripts/bootstrap.ps1."
}

foreach ($field in 'mlirDir', 'llvmDir', 'mlirTblgen', 'linker', 'vcvars64', 'clExe', 'msvcLib', 'ninjaExe') {
    if (-not [string]$tc.$field) { Fail "toolchain.json field '$field' is empty. Run scripts/bootstrap.ps1." }
}
foreach ($field in 'mlirDir', 'llvmDir', 'mlirTblgen', 'linker') {
    if (-not (Test-UnderPrefix ([string]$tc.$field) $actualPrefix)) {
        Fail "toolchain.json $field '$($tc.$field)' is outside the pinned LLVM prefix '$actualPrefix'."
    }
}

if (-not (Test-Path -LiteralPath ([string]$tc.vcvars64) -PathType Leaf)) { Fail "vcvars64.bat is missing: $($tc.vcvars64)" }
if (-not (Test-Path -LiteralPath ([string]$tc.clExe) -PathType Leaf)) { Fail "cl.exe is missing: $($tc.clExe)" }
if (-not (Test-Path -LiteralPath ([string]$tc.msvcLib) -PathType Container)) { Fail "MSVC x64 library directory is missing: $($tc.msvcLib)" }
if (-not (Test-Path -LiteralPath ([string]$tc.ninjaExe) -PathType Leaf)) { Fail "ninja is missing: $($tc.ninjaExe)" }

$requiredFiles = @(
    (Join-Path ([string]$tc.mlirDir) 'MLIRConfig.cmake'),
    (Join-Path ([string]$tc.llvmDir) 'LLVMConfig.cmake'),
    ([string]$tc.mlirTblgen),
    ([string]$tc.linker)
)
foreach ($file in $requiredFiles) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { Fail "required toolchain file is missing: $file" }
}

# Minimum compiler and SDK versions from the lock file.
$toolsetMatch = [regex]::Match([string]$tc.msvcToolset, '^([0-9]+)[.]([0-9]+)')
if (-not $toolsetMatch.Success) { Fail "toolchain.json msvcToolset '$($tc.msvcToolset)' is not a version." }
$toolsetVersion = [version]($toolsetMatch.Groups[1].Value + '.' + $toolsetMatch.Groups[2].Value)
if ($toolsetVersion -lt [version]([string]$lock.msvc.minimum_toolset)) {
    Fail "MSVC toolset $($tc.msvcToolset) is older than the pinned minimum $($lock.msvc.minimum_toolset)."
}
$clFileVersion = [string](Get-Item -LiteralPath ([string]$tc.clExe)).VersionInfo.FileVersion
$clMajorMatch = [regex]::Match($clFileVersion, '^([0-9]+)')
if (-not $clMajorMatch.Success) { Fail "cannot read the cl.exe major version from '$clFileVersion'." }
if ([int]$clMajorMatch.Groups[1].Value -lt [int]$lock.msvc.minimum_cl_major) {
    Fail "cl.exe major version $($clMajorMatch.Groups[1].Value) is older than the pinned minimum $($lock.msvc.minimum_cl_major)."
}
if ([version]([string]$tc.sdkVersion) -lt [version]([string]$lock.msvc.minimum_windows_sdk)) {
    Fail "Windows SDK $($tc.sdkVersion) is older than the pinned minimum $($lock.msvc.minimum_windows_sdk)."
}

# Recorded input digests: every key build input must still match the digest
# recorded at bootstrap time, and no recorded entry may be missing.
if (-not ($tc.PSObject.Properties.Name -contains 'inputDigests') -or $null -eq $tc.inputDigests) {
    Fail "toolchain.json has no recorded toolchain input digests. Run scripts/bootstrap.ps1 to record them."
}
$entries = @($tc.inputDigests)
if ($entries.Count -eq 0) {
    Fail "toolchain.json has an empty inputDigests list. Run scripts/bootstrap.ps1 to record the digests."
}
$requiredDigestNames = @('mlir-tblgen', 'MLIRConfig.cmake', 'LLVMConfig.cmake', 'cl.exe')
$seenNames = @{}
foreach ($entry in $entries) {
    $name = [string]$entry.name
    $path = [string]$entry.path
    $expectedBytes = [int64]$entry.bytes
    $expectedHash = ([string]$entry.sha256).ToLowerInvariant()
    if (-not $name -or -not $path -or $expectedHash -notmatch '^[0-9a-f]{64}$' -or $expectedBytes -lt 0) {
        Fail 'toolchain.json contains a malformed inputDigests entry.'
    }
    if ($seenNames.ContainsKey($name)) { Fail "toolchain.json records duplicate input digest '$name'." }
    $seenNames[$name] = $true
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { Fail "recorded toolchain input is missing: $name at '$path'." }
    $item = Get-Item -LiteralPath $path
    if ([int64]$item.Length -ne $expectedBytes) {
        Fail "toolchain input '$name' size changed (expected $expectedBytes bytes, found $($item.Length)). Re-run scripts/bootstrap.ps1 after reviewing the toolchain change."
    }
    $actualHash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actualHash -ne $expectedHash) {
        Fail "toolchain input '$name' SHA-256 mismatch (expected $expectedHash, got $actualHash). Re-run scripts/bootstrap.ps1 after reviewing the toolchain change."
    }
}
foreach ($requiredName in $requiredDigestNames) {
    if (-not $seenNames.ContainsKey($requiredName)) { Fail "toolchain.json is missing the recorded digest for '$requiredName'. Run scripts/bootstrap.ps1." }
}

Write-Host "verify-toolchain: LLVM/MLIR $($tc.llvmVersion), MSVC toolset $($tc.msvcToolset), SDK $($tc.sdkVersion), $($entries.Count) input digests match" -ForegroundColor Green
exit 0
