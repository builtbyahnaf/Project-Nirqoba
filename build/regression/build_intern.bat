@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /O2 /MD /nologo /std:c++20 /EHsc /I "runtime\include" "build\regression\intern_probe.cpp" /Fo:"build\regression\intern_probe.obj" /Fe:"build\regression\intern_probe.exe" /link "build\msvc-dev\lib\nirqoba_runtime.lib" dxgi.lib
