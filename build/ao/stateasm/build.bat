@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
cd /d "D:/Actual Project Files/Project Nirqoba/build/ao/stateasm"
cl /nologo /std:c++20 /O2 /Ob2 /DNDEBUG /EHsc /MD /Fas /Fe:state_ab.exe state_ab.cpp /link /SUBSYSTEM:CONSOLE
