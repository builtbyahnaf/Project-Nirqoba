@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
if not exist "build\regression\371memo\obj" mkdir "build\regression\371memo\obj"
set INC=/I "build\regression\371memo\include" /I "build\regression\371memo\include\nirqoba" /I "build\regression\371memo\src"
set FLAGS=/nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN
for %%S in (allocator_windows args_windows fatal_windows file_windows gc gc_debug io_windows mapping_windows math runtime_abi runtime_version sync_windows system_windows) do (
  cl %FLAGS% %INC% /Fo:"build\regression\371memo\obj\%%S.obj" "build\regression\371memo\src\%%S.cpp"
  if errorlevel 1 exit /b 1
)
lib /nologo /OUT:"build\regression\371memo\nirqoba_runtime.lib" "build\regression\371memo\obj\*.obj"
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /Fe:"build\regression\01_rtmemo.exe" "build\regression\01_371.obj" /link "build\regression\371memo\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /Fe:"build\regression\02_rtmemo.exe" "build\regression\02_mark_and_sweep_371.obj" /link "build\regression\371memo\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /Fe:"build\regression\03_rtmemo.exe" "build\regression\03_cyclic_graph_reclamation_371.obj" /link "build\regression\371memo\nirqoba_runtime.lib" dxgi.lib
if errorlevel 1 exit /b 1
echo memo variant built
