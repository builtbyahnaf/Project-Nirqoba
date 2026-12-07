$cl = "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\cl.exe"
$link = "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\link.exe"
$common = @('/nologo','/c','/O2','/Ob1','/Oi','/Gw','/Zc:inline','/Zc:preprocessor','/Zc:__cplusplus','/permissive-','/EHsc','/std:c++20','/MD','/DNDEBUG','/DNRQ_RUNTIME_DEBUG_ENABLED=0','/DNOMINMAX','/D_CRT_SECURE_NO_WARNINGS','/Ibuild/msvc-dev/include','/Iruntime/include','/Iruntime/src')

& $cl @common /Fobuild\ao02\gc_skiplong.obj build\ao02\gc_skiplong.cpp | Out-Null
if ($LASTEXITCODE -ne 0) { "skiplong compile failed"; exit 1 }

$others = @(Get-ChildItem build/msvc-dev/runtime/CMakeFiles/nirqoba_runtime.dir/src/*.obj |
  Where-Object { $_.Name -ne 'gc.cpp.obj' } | ForEach-Object { $_.FullName })

& $link /NOLOGO /OUT:build\ao02\frag_skiplong.exe build\ao\frag_probe.obj build\ao02\gc_skiplong.obj @others psapi.lib dxgi.lib | Out-Null
"skiplong link rc=$LASTEXITCODE"
if (Test-Path build/ao02/frag_skiplong.exe) { "bytes=" + (Get-Item build/ao02/frag_skiplong.exe).Length }
