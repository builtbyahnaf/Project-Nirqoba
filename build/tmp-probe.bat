@echo off
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "D:\Actual Project Files\Project Nirqoba"
cl /O2 /MD /nologo /std:c++20 /EHsc /I "runtime\include" "benchmarks\stress_test_2\investigation\build_probe.cpp" /Fe:"build\ab\build_probe.exe" /link "build\msvc-release\lib\nirqoba_runtime.lib"
exit /b %errorlevel%
