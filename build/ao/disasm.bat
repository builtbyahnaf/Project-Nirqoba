@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat" >/dev/null
cd /d "D:/Actual Project Files/Project Nirqoba"
dumpbin /nologo /disasm build\msvc-dev\runtime\CMakeFiles\nirqoba_runtime.dir\src\gc.cpp.obj > build\ao\gc.asm
