@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /nologo /std:c++20 /O2 /EHsc /MD /I runtime/include /I build/msvc-dev/include /Fe:build/ao/leak_probe.exe /Fo:build/ao/ build/ao/leak_probe.cpp build/msvc-dev/lib/nirqoba_runtime.lib /link /SUBSYSTEM:CONSOLE psapi.lib
