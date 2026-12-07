@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
cd /d "D:/Actual Project Files/Project Nirqoba"
cmake --preset windows-msvc-dev -DLLVM_DIR="D:/Actual Project Files/Project Nirqoba/toolchain/llvm-23.1.4/lib/cmake/llvm" -DMLIR_DIR="D:/Actual Project Files/Project Nirqoba/toolchain/llvm-23.1.4/lib/cmake/mlir"
