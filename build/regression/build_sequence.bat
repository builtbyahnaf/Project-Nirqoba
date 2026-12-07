@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /O2 /MD /nologo /std:c++20 /EHsc /I "runtime\include" "build\regression\sequence_probe.cpp" /Fo:"build\regression\sequence_probe.obj" /Fe:"build\regression\sequence_r371.exe" /link "build\msvc-dev\lib\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
cl /O2 /MD /nologo /std:c++20 /EHsc /I "build\regression\301\runtime\include" "build\regression\sequence_probe.cpp" /Fo:"build\regression\sequence_probe_301.obj" /Fe:"build\regression\sequence_r301.exe" /link "build\regression\301\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
echo built
