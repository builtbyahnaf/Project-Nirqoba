@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\allocator_windows.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\allocator_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\args_windows.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\args_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\fatal_windows.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\fatal_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\file_windows.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\file_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\gc.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\gc.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\gc_debug.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\gc_debug.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\io_windows.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\io_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\mapping_windows.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\mapping_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\math.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\math.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\runtime_abi.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\runtime_abi.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\runtime_version.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\runtime_version.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\sync_windows.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\sync_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\98a1099\runtime\include" /I "build\bottleneck_discovery\98a1099\runtime\src" /Fo"build\kits\98a1099\system_windows.cpp.obj" "build\bottleneck_discovery\98a1099\runtime\src\system_windows.cpp"
if errorlevel 1 exit /b 1
lib /nologo /OUT:"build\kits\98a1099\nirqoba_runtime.lib" "build\kits\98a1099\allocator_windows.cpp.obj" "build\kits\98a1099\args_windows.cpp.obj" "build\kits\98a1099\fatal_windows.cpp.obj" "build\kits\98a1099\file_windows.cpp.obj" "build\kits\98a1099\gc.cpp.obj" "build\kits\98a1099\gc_debug.cpp.obj" "build\kits\98a1099\io_windows.cpp.obj" "build\kits\98a1099\mapping_windows.cpp.obj" "build\kits\98a1099\math.cpp.obj" "build\kits\98a1099\runtime_abi.cpp.obj" "build\kits\98a1099\runtime_version.cpp.obj" "build\kits\98a1099\sync_windows.cpp.obj" "build\kits\98a1099\system_windows.cpp.obj"
if errorlevel 1 exit /b 1
