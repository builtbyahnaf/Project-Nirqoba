@echo off
call "C:/Program Files/Microsoft Visual Studio/18/BuildTools/VC/Auxiliary/Build/vcvars64.bat"
cd /d "D:/Actual Project Files/Project Nirqoba"
cmake --preset windows-msvc-release -DLLVM_DIR=toolchain/llvm-23.1.4/lib/cmake/llvm -DMLIR_DIR=toolchain/llvm-23.1.4/lib/cmake/mlir
