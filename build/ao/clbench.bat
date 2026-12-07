@echo off
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cd /d "D:\Actual Project Files\Project Nirqoba"
cl /nologo /std:c++20 /O2 /EHsc /MD /I runtime/include build\ao\layout_bench.cpp /Fe:build/ao/layout_bench_memo.exe /link build\msvc-dev\lib\nirqoba_runtime.lib psapi.lib
