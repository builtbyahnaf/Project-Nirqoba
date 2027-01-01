cmake_minimum_required(VERSION 3.28)

# ---------------------------------------------------------------------------
# Project declaration
# ---------------------------------------------------------------------------
project(nirqoba VERSION 0.431.0 LANGUAGES C CXX)

# Human-readable release label shown by the compiler and the runtime. The
# canonical numeric version lives in the project() call above; this label adds
# the pre-release channel (e.g. -beta) that the numeric form cannot express.
set(NIRQOBA_VERSION_LABEL "1.289-beta")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Project-wide options and helpers
# ---------------------------------------------------------------------------
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(NirqobaOptions)
include(NirqobaLLVMTargets)

# <windows.h> defines min()/max() as macros, which breaks any translation unit
# that also includes LLVM headers (std::min/std::max become syntax errors).
if(MSVC)
  add_compile_definitions(NOMINMAX)
endif()

# Expose POSIX/Linux declarations (pipe2, renameat2, MADV_DONTNEED, readlink, ...).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_compile_definitions(_GNU_SOURCE)
endif()

# ---------------------------------------------------------------------------
# LLVM / MLIR SDK
# ---------------------------------------------------------------------------
# The SDK path is passed by build.ps1 via -DMLIR_DIR and -DLLVM_DIR.
# Using CONFIG mode ensures we pick up MLIRConfig.cmake / LLVMConfig.cmake
# from the extracted tarball, not from a system installation.

find_package(LLVM "23.1" REQUIRED CONFIG)
find_package(MLIR REQUIRED CONFIG)

message(STATUS "LLVM ${LLVM_PACKAGE_VERSION} found at ${LLVM_DIR}")
message(STATUS "MLIR found at ${MLIR_DIR}")

# Pull in LLVM/MLIR CMake utilities: AddLLVM, AddMLIR, TableGen.
list(APPEND CMAKE_MODULE_PATH "${LLVM_CMAKE_DIR}")
list(APPEND CMAKE_MODULE_PATH "${MLIR_CMAKE_DIR}")
include(AddLLVM)
include(AddMLIR)
include(HandleLLVMOptions)

# ---------------------------------------------------------------------------
# Compiler definitions required by LLVM headers
# ---------------------------------------------------------------------------
add_definitions(${LLVM_DEFINITIONS})

# The LLVM/MLIR SDK is built with RTTI disabled (LLVM_ENABLE_RTTI=OFF). Targets
# that derive from MLIR/LLVM polymorphic classes must also disable RTTI or the
# linker looks for typeinfo symbols the SDK does not contain.
if(NOT MSVC)
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>)
endif()

# ---------------------------------------------------------------------------
# MLIR / LLVM include directories (available to all targets below)
# ---------------------------------------------------------------------------
include_directories(SYSTEM
  ${LLVM_INCLUDE_DIRS}
  ${MLIR_INCLUDE_DIRS}
)

# ---------------------------------------------------------------------------
# Generated Version header
# ---------------------------------------------------------------------------
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/compiler/include/nirqoba/Version.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/include/nirqoba/Version.h"
  @ONLY
)
include_directories("${CMAKE_CURRENT_BINARY_DIR}/include")

# ---------------------------------------------------------------------------
# Sub-projects
# ---------------------------------------------------------------------------
enable_testing()

add_subdirectory(runtime)
add_subdirectory(compiler)
add_subdirectory(tests)
add_subdirectory(benchmarks/aor/phase4)
add_subdirectory(benchmarks/aor/phase5)
add_subdirectory(benchmarks/aor/phase7)
add_subdirectory(benchmarks/aor/phase8)
add_subdirectory(benchmarks/capability_runtime)
add_subdirectory(benchmarks/audit_s5)
add_subdirectory(benchmarks/isolation_runtime)
add_subdirectory(benchmarks/ipc)
