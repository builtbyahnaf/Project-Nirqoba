@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
rem Link the SAME 0.371-compiled benchmark object against each runtime library.
cl /nologo /O2 /MD /Fe:"build\regression\01_rt371.exe" "build\regression\01_371.obj" /link "build\msvc-dev\lib\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /Fe:"build\regression\01_rt301.exe" "build\regression\01_371.obj" /link "build\regression\301\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
if errorlevel 1 exit /b 1
echo linked
