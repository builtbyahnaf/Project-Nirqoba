@echo off
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
pushd "D:\Actual Project Files\Project Nirqoba"
dumpbin /disasm:nobytes "benchmarks\stress_test_2\bin\obj\02_mark_and_sweep.obj" > "build\inv\02_masm.txt"
dumpbin /symbols "benchmarks\stress_test_2\bin\obj\02_mark_and_sweep.obj" > "build\inv\02_symbols.txt"
popd
