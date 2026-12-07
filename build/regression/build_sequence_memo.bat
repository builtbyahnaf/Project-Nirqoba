@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /O2 /MD /nologo /std:c++20 /EHsc /I "build\regression\371memo\include" "build\regression\sequence_probe.cpp" /Fo:"build\regression\sequence_memo.obj" /Fe:"build\regression\sequence_rmemo.exe" /link "build\regression\371memo\nirqoba_runtime.lib" dxgi.lib
