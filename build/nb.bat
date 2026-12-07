@echo off
rem Local build helper: enters the pinned MSVC environment and builds targets
rem from the already-configured Ninja build directory. The repository's
rem CMakePresets.json lives under residuals/, so scripts/build.ps1 cannot
rem configure from the root.
call "C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" > "%TEMP%\nrq_vc.log" 2>&1 || exit /b 1
cd /d "D:\Actual Project Files\Project Nirqoba" || exit /b 1
cmake --build "build/msvc-dev" --target %* || exit /b 1
