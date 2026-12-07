@echo off
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" > /dev/null 2>&1 || exit /b 1
cl /nologo /O2 /std:c++20 /EHsc /MD /W0 /Fe:"D:\Actual Project Files\Project Nirqoba\build\bottleneck_discovery\layout_probe\layout_candidates.exe" "D:\Actual Project Files\Project Nirqoba\benchmarks\bottleneck_discovery\header_probe\layout_candidates.cpp"
