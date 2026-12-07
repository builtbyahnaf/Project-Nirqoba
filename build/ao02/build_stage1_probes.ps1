$cl = "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\cl.exe"
$link = "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\link.exe"
$common = @('/nologo','/c','/O2','/Ob1','/Oi','/Gw','/Zc:inline','/Zc:preprocessor','/Zc:__cplusplus','/permissive-','/EHsc','/std:c++20','/MD','/DNDEBUG','/DNRQ_RUNTIME_DEBUG_ENABLED=0','/DNOMINMAX','/D_CRT_SECURE_NO_WARNINGS','/Ibuild/msvc-dev/include','/Iruntime/include','/Iruntime/src')

& $cl @common /Fobuild\ao02\gc_stage1.obj build\ao02\gc_stage1.cpp | Out-Null
if ($LASTEXITCODE -ne 0) { "stage1 compile failed"; exit 1 }

$others = @(Get-ChildItem build/msvc-dev/runtime/CMakeFiles/nirqoba_runtime.dir/src/*.obj |
  Where-Object { $_.Name -ne 'gc.cpp.obj' } | ForEach-Object { $_.FullName })

& $link /NOLOGO /OUT:build\ao02\mixed_nogate.exe build\ao02\mixed_probe.obj build\ao02\gc_stage1.obj @others psapi.lib dxgi.lib | Out-Null
"mixed_nogate link rc=$LASTEXITCODE"
& $link /NOLOGO /OUT:build\ao02\frag_nogate2.exe build\ao\frag_probe.obj build\ao02\gc_stage1.obj @others psapi.lib dxgi.lib | Out-Null
"frag_nogate2 link rc=$LASTEXITCODE"
