@echo off
rem Incremental Release runtime rebuild plus the two stress-2 executables.
rem Used for performance experiments; not part of the normal build path.
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cmake --build "D:\Actual Project Files\Project Nirqoba\build\msvc-release" --target nirqoba_runtime --config Release >nul
if errorlevel 1 exit /b 1
cd /d "D:\Actual Project Files\Project Nirqoba\benchmarks\stress_test_2\bin\obj"
"D:\Actual Project Files\Project Nirqoba\build\msvc-release\bin\nirqoba.exe" build "..\..\nirqoba\02_mark_and_sweep.nrqba" -o "D:\Actual Project Files\Project Nirqoba\build\ab\bench02.exe" -O3 >nul
if errorlevel 1 exit /b 1
"D:\Actual Project Files\Project Nirqoba\build\msvc-release\bin\nirqoba.exe" build "..\..\nirqoba\03_cyclic_graph_reclamation.nrqba" -o "D:\Actual Project Files\Project Nirqoba\build\ab\bench03.exe" -O3 >nul
exit /b %errorlevel%
