@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
if not exist "build\regression\301\obj" mkdir "build\regression\301\obj"
set INC=/I "build\regression\301\runtime\include" /I "build\regression\301\runtime\src"
set FLAGS=/nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN
for %%S in (allocator_windows args_windows fatal_windows file_windows gc gc_debug io_windows mapping_windows math runtime_abi runtime_version sync_windows system_windows) do (
  cl %FLAGS% %INC% /Fo:"build\regression\301\obj\%%S.obj" "build\regression\301\runtime\src\%%S.cpp"
  if errorlevel 1 exit /b 1
)
lib /nologo /OUT:"build\regression\301\nirqoba_runtime.lib" "build\regression\301\obj\*.obj"
if errorlevel 1 exit /b 1
echo 301 runtime built
