@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /nologo /O2 /EHa /std:c++17 /Fe:build\ao\vector_alignment.exe benchmarks\bottleneck_discovery\alignment\vector_alignment.cpp /Fo:build\ao\
