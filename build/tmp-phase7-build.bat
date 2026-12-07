@echo off
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cmake -S "D:\Actual Project Files\Project Nirqoba" -B "D:\Actual Project Files\Project Nirqoba\build\msvc-dev" >nul
if errorlevel 1 exit /b 1
cmake --build "D:\Actual Project Files\Project Nirqoba\build\msvc-dev" --target nirqoba_unit_tests nirqoba nirqoba_phase7_benchmark nirqoba_phase5_benchmark
exit /b %errorlevel%
