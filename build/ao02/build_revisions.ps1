# Rebuild the three revisions of runtime/src/gc.cpp as standalone objects and link
# them with the unchanged objects from the development tree, so the frag workload
# can be compared against the exact base, Stage 1 and Stage 2 sources.
$cl = "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\cl.exe"
$link = "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\link.exe"
$common = @('/nologo','/c','/O2','/Ob2','/Oi','/Gw','/Zc:inline','/Zc:preprocessor','/Zc:__cplusplus','/permissive-','/EHsc','/std:c++20','/MD','/DNDEBUG','/DNRQ_RUNTIME_DEBUG_ENABLED=0','/DNOMINMAX','/D_CRT_SECURE_NO_WARNINGS','/Ibuild/msvc-dev/include','/Iruntime/include','/Iruntime/src')

cmd /c "git show cc969e2:runtime/src/gc.cpp > build\ao02\gc_base.cpp"
cmd /c "git show 16c5fb6:runtime/src/gc.cpp > build\ao02\gc_s1.cpp"
Copy-Item runtime/src/gc.cpp build/ao02/gc_s2.cpp -Force

foreach ($revision in @('gc_base','gc_s1','gc_s2')) {
  & $cl @common "/Fobuild\ao02\$revision.obj" "build\ao02\$revision.cpp" | Out-Null
  if ($LASTEXITCODE -ne 0) { "$revision compile failed"; exit 1 }
}

& $cl @common /Fobuild\ao02\frag_nocount.obj build\ao02\frag_probe_nocount.cpp | Out-Null
if ($LASTEXITCODE -ne 0) { "frag probe compile failed"; exit 1 }
& $cl @common /Fobuild\ao02\mixed_probe.obj build\ao02\mixed_probe.cpp | Out-Null
if ($LASTEXITCODE -ne 0) { "mixed probe compile failed"; exit 1 }

$others = @(Get-ChildItem build/msvc-dev/runtime/CMakeFiles/nirqoba_runtime.dir/src/*.obj |
  Where-Object { $_.Name -ne 'gc.cpp.obj' } | ForEach-Object { $_.FullName })

foreach ($revision in @('gc_base','gc_s1','gc_s2')) {
  & $link /NOLOGO "/OUT:build\ao02\frag_$revision.exe" build\ao02\frag_nocount.obj "build\ao02\$revision.obj" @others psapi.lib dxgi.lib | Out-Null
  if ($LASTEXITCODE -ne 0) { "frag $revision link failed"; exit 1 }
}
foreach ($revision in @('gc_s1','gc_s2')) {
  & $link /NOLOGO "/OUT:build\ao02\mixed_$revision.exe" build\ao02\mixed_probe.obj "build\ao02\$revision.obj" @others psapi.lib dxgi.lib | Out-Null
  if ($LASTEXITCODE -ne 0) { "mixed $revision link failed"; exit 1 }
}
"built"
