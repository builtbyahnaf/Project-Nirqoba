$cl = "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\cl.exe"
$common = @('/nologo','/c','/O2','/Ob2','/DNDEBUG','/DNRQ_RUNTIME_DEBUG_ENABLED=0','/Iruntime/include','/Iruntime/src','/EHsc','/std:c++20')
$src = 'runtime/src/gc.cpp'
$native = @()
$gl = @()
for ($i = 0; $i -lt 3; $i++) {
  $sw = [Diagnostics.Stopwatch]::StartNew()
  & $cl @common /Fobuild\bo05\t_gc_native.obj $src | Out-Null
  $sw.Stop(); $native += $sw.ElapsedMilliseconds
  $sw = [Diagnostics.Stopwatch]::StartNew()
  & $cl @common /GL /Fobuild\bo05\t_gc_gl.obj $src | Out-Null
  $sw.Stop(); $gl += $sw.ElapsedMilliseconds
}
"native_ms=" + ($native -join ',')
"gl_ms=" + ($gl -join ',')
"native_obj=" + (Get-Item build\bo05\t_gc_native.obj).Length
"gl_obj=" + (Get-Item build\bo05\t_gc_gl.obj).Length
