param([string]$Out)
$tc = Get-Content toolchain/toolchain.json -Raw | ConvertFrom-Json
$repo = (Get-Location).Path
$bat = @"
@echo off
call "$($tc.vcvars64)"
cd /d "$repo"
cl /nologo /std:c++20 /O2 /EHsc /MD /I runtime/include build\ao\layout_bench.cpp /Fe:$Out /link build\msvc-dev\lib\nirqoba_runtime.lib psapi.lib
"@
Set-Content -Path build/ao/clbench.bat -Value $bat -Encoding ascii
& cmd /c "build\ao\clbench.bat"
exit $LASTEXITCODE
