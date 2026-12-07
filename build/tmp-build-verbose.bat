@echo off
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cmake --build "D:\Actual Project Files\Project Nirqoba\build\msvc-release" --target nirqoba_runtime --config Release
exit /b %errorlevel%
