@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\allocator_windows.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\allocator_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\args_windows.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\args_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\fatal_windows.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\fatal_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\file_windows.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\file_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\gc.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\gc.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\gc_debug.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\gc_debug.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\io_windows.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\io_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\mapping_windows.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\mapping_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\math.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\math.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\runtime_abi.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\runtime_abi.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\runtime_version.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\runtime_version.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\sync_windows.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\sync_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\9d5b6ac\runtime\include" /I "build\bottleneck_discovery\9d5b6ac\runtime\src" /Fo"build\kits\9d5b6ac\system_windows.cpp.obj" "build\bottleneck_discovery\9d5b6ac\runtime\src\system_windows.cpp"
if errorlevel 1 exit /b 1
lib /nologo /OUT:"build\kits\9d5b6ac\nirqoba_runtime.lib" "build\kits\9d5b6ac\allocator_windows.cpp.obj" "build\kits\9d5b6ac\args_windows.cpp.obj" "build\kits\9d5b6ac\fatal_windows.cpp.obj" "build\kits\9d5b6ac\file_windows.cpp.obj" "build\kits\9d5b6ac\gc.cpp.obj" "build\kits\9d5b6ac\gc_debug.cpp.obj" "build\kits\9d5b6ac\io_windows.cpp.obj" "build\kits\9d5b6ac\mapping_windows.cpp.obj" "build\kits\9d5b6ac\math.cpp.obj" "build\kits\9d5b6ac\runtime_abi.cpp.obj" "build\kits\9d5b6ac\runtime_version.cpp.obj" "build\kits\9d5b6ac\sync_windows.cpp.obj" "build\kits\9d5b6ac\system_windows.cpp.obj"
if errorlevel 1 exit /b 1
