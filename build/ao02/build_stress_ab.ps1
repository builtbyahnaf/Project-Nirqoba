# Build Stage 1 and Stage 2 runtime libraries, compile stress tests 02/03 against
# each, then run them interleaved. The driver compiler is unchanged; only the
# static runtime library is swapped, following the existing kits/bisect method.
$ErrorActionPreference = 'Stop'
$root = "D:\Actual Project Files\Project Nirqoba"
$libexe = "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\lib.exe"
$lib = Join-Path $root "build\msvc-dev\lib\nirqoba_runtime.lib"
$current = Join-Path $root "build\ao02\nirqoba_runtime_current.lib"
$objs = @(Get-ChildItem "$root\build\msvc-dev\runtime\CMakeFiles\nirqoba_runtime.dir\src\*.obj" |
  Where-Object { $_.Name -ne 'gc.cpp.obj' } | ForEach-Object { $_.FullName })

if (-not (Test-Path $current)) { Copy-Item $lib $current }

& $libexe /NOLOGO "/OUT:$root\build\ao02\nirqoba_runtime_s1.lib" "$root\build\ao02\gc_s1.obj" @objs | Out-Null
if ($LASTEXITCODE -ne 0) { throw "s1 lib failed" }
& $libexe /NOLOGO "/OUT:$root\build\ao02\nirqoba_runtime_s2.lib" "$root\build\msvc-dev\runtime\CMakeFiles\nirqoba_runtime.dir\src\gc.cpp.obj" @objs | Out-Null
if ($LASTEXITCODE -ne 0) { throw "s2 lib failed" }

$tests = @{
  '02' = "$root\benchmarks\stress_test_2\nirqoba\02_mark_and_sweep.nrqba"
  '03' = "$root\benchmarks\stress_test_2\nirqoba\03_cyclic_graph_reclamation.nrqba"
}
foreach ($rev in @('s1','s2')) {
  Copy-Item "$root\build\ao02\nirqoba_runtime_$rev.lib" $lib -Force
  foreach ($id in @('02','03')) {
    $exe = "$root\build\ao02\stress${id}_$rev.exe"
    $result = & "$root\build\msvc-dev\bin\nirqoba.exe" build $tests[$id] -o $exe -O3 2>&1
    if ($LASTEXITCODE -ne 0) { Copy-Item $current $lib -Force; throw "compile $id $rev failed: $result" }
  }
}
Copy-Item $current $lib -Force
"compiled both revisions"
