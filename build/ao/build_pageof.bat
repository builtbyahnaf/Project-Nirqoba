@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /nologo /std:c++20 /O2 /Ob2 /DNDEBUG /EHsc /MD /Fe:build/ao/pageof.exe /Fo:build/ao/ build/ao/pageof.cpp /link /SUBSYSTEM:CONSOLE
