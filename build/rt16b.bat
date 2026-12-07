@echo off
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b 1
cmake --build "D:\Actual Project Files\Project Nirqoba\build\msvc-dev" --config RelWithDebInfo --target nirqoba_runtime
exit /b %errorlevel%
