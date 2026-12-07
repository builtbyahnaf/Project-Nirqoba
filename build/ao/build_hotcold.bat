@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /nologo /O2 /EHa /std:c++17 /Fe:build\ao\field_position.exe benchmarks\bottleneck_discovery\hot_cold\field_position.cpp /Fo:build\ao\
