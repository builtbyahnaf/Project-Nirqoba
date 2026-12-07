@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /nologo /O2 /MD /Fe:"build\regression\02_rt371.exe" "build\regression\02_mark_and_sweep_371.obj" /link "build\msvc-dev\lib\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /Fe:"build\regression\02_rt301.exe" "build\regression\02_mark_and_sweep_371.obj" /link "build\regression\301\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /Fe:"build\regression\03_rt371.exe" "build\regression\03_cyclic_graph_reclamation_371.obj" /link "build\msvc-dev\lib\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /Fe:"build\regression\03_rt301.exe" "build\regression\03_cyclic_graph_reclamation_371.obj" /link "build\regression\301\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
echo linked all
