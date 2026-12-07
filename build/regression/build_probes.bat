@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
if not exist "build\regression" mkdir "build\regression"
for %%P in (allocation_probe runtime_call_probe traversal_probe layout_probe) do (
  cl /O2 /MD /nologo /std:c++20 /EHsc /I "runtime\include" ^
     "benchmarks\stress_test_2\investigation\%%P.cpp" ^
     /Fo:"build\regression\%%P.obj" ^
     /Fe:"build\regression\%%P.exe" ^
     /link "build\msvc-dev\lib\nirqoba_runtime.lib"
  if errorlevel 1 exit /b 1
)
echo probes built
