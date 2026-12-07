@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "D:/Actual Project Files/Project Nirqoba"
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\allocator_windows.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\allocator_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\args_windows.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\args_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\fatal_windows.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\fatal_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\file_windows.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\file_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\gc.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\gc.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\gc_debug.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\gc_debug.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\io_windows.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\io_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\mapping_windows.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\mapping_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\math.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\math.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\runtime_abi.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\runtime_abi.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\runtime_version.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\runtime_version.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\sync_windows.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\sync_windows.cpp"
if errorlevel 1 exit /b 1
cl /nologo /c /O2 /DNDEBUG /std:c++20 /EHsc /MD /W0 /DNRQ_RUNTIME_DEBUG_ENABLED=0 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "build\bottleneck_discovery\5d62abf\runtime\include" /I "build\bottleneck_discovery\5d62abf\runtime\src" /Fo"build\kits\5d62abf\system_windows.cpp.obj" "build\bottleneck_discovery\5d62abf\runtime\src\system_windows.cpp"
if errorlevel 1 exit /b 1
lib /nologo /OUT:"build\kits\5d62abf\nirqoba_runtime.lib" "build\kits\5d62abf\allocator_windows.cpp.obj" "build\kits\5d62abf\args_windows.cpp.obj" "build\kits\5d62abf\fatal_windows.cpp.obj" "build\kits\5d62abf\file_windows.cpp.obj" "build\kits\5d62abf\gc.cpp.obj" "build\kits\5d62abf\gc_debug.cpp.obj" "build\kits\5d62abf\io_windows.cpp.obj" "build\kits\5d62abf\mapping_windows.cpp.obj" "build\kits\5d62abf\math.cpp.obj" "build\kits\5d62abf\runtime_abi.cpp.obj" "build\kits\5d62abf\runtime_version.cpp.obj" "build\kits\5d62abf\sync_windows.cpp.obj" "build\kits\5d62abf\system_windows.cpp.obj"
if errorlevel 1 exit /b 1
