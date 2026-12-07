@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /nologo /O2 /DNDEBUG /std:c++20 /EHsc /MD /W3 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build/msvc-dev/include" /I "runtime/include" build/tmp/repro.cpp /Fe:build/tmp/repro.exe /link build/msvc-dev/lib/nirqoba_runtime.lib dxgi.lib
