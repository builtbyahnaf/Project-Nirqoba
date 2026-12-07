@echo off
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >/dev/null 2>&1 || exit /b 1
dumpbin /disasm:nobytes "D:\Actual Project Files\Project Nirqoba\benchmarks\stress_test_2\bin\obj\02_mark_and_sweep.obj" > "D:\Actual Project Files\Project Nirqoba\build\inv\02_masm.txt"
dumpbin /symbols "D:\Actual Project Files\Project Nirqoba\benchmarks\stress_test_2\bin\obj\02_mark_and_sweep.obj" > "D:\Actual Project Files\Project Nirqoba\build\inv\02_symbols.txt"
