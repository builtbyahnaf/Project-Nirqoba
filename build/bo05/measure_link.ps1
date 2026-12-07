$link = "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\link.exe"
$objs = @(Get-ChildItem build/bo05/nolto_objs/*.obj | ForEach-Object { $_.FullName })
$lto  = @(Get-ChildItem build/bo05/lto_objs/*.obj  | ForEach-Object { $_.FullName })

$nativeTimes = @()
$ltoTimes = @()
for ($i = 0; $i -lt 3; $i++) {
  $sw = [Diagnostics.Stopwatch]::StartNew()
  & $link /NOLOGO /OUT:build\bo05\t_native.exe build\bo05\probe_nolto.obj build\bo05\boundary_noop.obj @objs dxgi.lib /SUBSYSTEM:CONSOLE | Out-Null
  $sw.Stop(); $nativeTimes += $sw.ElapsedMilliseconds
  $rn = $LASTEXITCODE
  $sw = [Diagnostics.Stopwatch]::StartNew()
  & $link /NOLOGO /LTCG /OUT:build\bo05\t_lto.exe build\bo05\probe_lto.obj build\bo05\noop_lto.obj @lto dxgi.lib /SUBSYSTEM:CONSOLE | Out-Null
  $sw.Stop(); $ltoTimes += $sw.ElapsedMilliseconds
  $rl = $LASTEXITCODE
}
"native_ms=" + ($nativeTimes -join ',')
"lto_ms=" + ($ltoTimes -join ',')
"rc_native=$rn rc_lto=$rl"
(Get-Item build\bo05\t_native.exe).Length
(Get-Item build\bo05\t_lto.exe).Length
