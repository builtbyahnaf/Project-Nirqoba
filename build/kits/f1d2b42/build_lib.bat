@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\allocator_windows.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\allocator_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\args_windows.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\args_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\fatal_windows.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\fatal_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\file_windows.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\file_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\gc.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\gc.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\gc_debug.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\gc_debug.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\io_windows.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\io_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\mapping_windows.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\mapping_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\math.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\math.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\runtime_abi.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\runtime_abi.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\runtime_version.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\runtime_version.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\sync_windows.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\sync_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\f1d2b42\runtime\include" /I "build\bottleneck_discovery\f1d2b42\runtime\src" /Fo"build\kits\f1d2b42\system_windows.cpp.obj" "build\bottleneck_discovery\f1d2b42\runtime\src\system_windows.cpp"
if errorlevel 1 exit /b 1
lib /nologo /OUT:"build\kits\f1d2b42\nirqoba_runtime.lib" "build\kits\f1d2b42\allocator_windows.cpp.obj" "build\kits\f1d2b42\args_windows.cpp.obj" "build\kits\f1d2b42\fatal_windows.cpp.obj" "build\kits\f1d2b42\file_windows.cpp.obj" "build\kits\f1d2b42\gc.cpp.obj" "build\kits\f1d2b42\gc_debug.cpp.obj" "build\kits\f1d2b42\io_windows.cpp.obj" "build\kits\f1d2b42\mapping_windows.cpp.obj" "build\kits\f1d2b42\math.cpp.obj" "build\kits\f1d2b42\runtime_abi.cpp.obj" "build\kits\f1d2b42\runtime_version.cpp.obj" "build\kits\f1d2b42\sync_windows.cpp.obj" "build\kits\f1d2b42\system_windows.cpp.obj"
if errorlevel 1 exit /b 1
