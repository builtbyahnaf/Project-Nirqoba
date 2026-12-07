@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /O2 /MD /nologo /std:c++20 /EHsc /I "build\regression\301\runtime\include" "benchmarks\stress_test_2\investigation\layout_probe.cpp" /Fo:"build\regression\layout_301.obj" /Fe:"build\regression\layout_301.exe" /link "build\regression\301\nirqoba_runtime.lib" dxgi.lib
