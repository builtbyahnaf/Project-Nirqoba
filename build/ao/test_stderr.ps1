$ErrorActionPreference = 'Stop'
$code = 1
$previous = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    & "$PSScriptRoot\fail-probe.bat" 2>&1 | Tee-Object -FilePath "$PSScriptRoot\fail-probe.log"
    $code = $LASTEXITCODE
} finally {
    $ErrorActionPreference = $previous
}
Write-Host "captured_exit=$code"
if ($code -ne 1) { exit 9 }
