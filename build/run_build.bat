@echo off
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cmake --build "D:\Actual Project Files\Project Nirqoba\build\msvc-dev" --target nirqoba_unit_tests nirqoba
exit /b %errorlevel%
