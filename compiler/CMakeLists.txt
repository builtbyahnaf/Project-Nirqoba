# compiler/CMakeLists.txt
# Builds the Nirqoba compiler library and the `nirqoba` driver executable.
#
# Layout:
#   nirqoba_compiler_lib  — all compiler stages as a static library
#   nirqoba               — thin main() wrapper around the CLI driver

cmake_minimum_required(VERSION 3.28)

# ---------------------------------------------------------------------------
# TableGen: generate C++ from the nrq dialect definition
# ---------------------------------------------------------------------------
# mlir_tablegen produces the .h.inc and .cpp.inc files the dialect headers
# include. The output lives in the build tree; the include path below exposes
# it to everything that includes NrqDialect.h or NrqOps.h.

# mlir_tablegen's first argument is the *output* file name, resolved against
# this directory's binary dir; the input .td comes from LLVM_TARGET_DEFINITIONS
# and must stay relative to this source dir. `add_public_tablegen_target` then
# publishes TABLEGEN_OUTPUT as a target the compiler library depends on.
set(LLVM_TARGET_DEFINITIONS include/nirqoba/Lowering/NrqOps.td)
set(NRQ_TABLEGEN_SUBDIR include/nirqoba/Lowering)

mlir_tablegen(${NRQ_TABLEGEN_SUBDIR}/NrqDialect.h.inc   -gen-dialect-decls)
mlir_tablegen(${NRQ_TABLEGEN_SUBDIR}/NrqDialect.cpp.inc -gen-dialect-defs)
mlir_tablegen(${NRQ_TABLEGEN_SUBDIR}/NrqOps.h.inc       -gen-op-decls)
mlir_tablegen(${NRQ_TABLEGEN_SUBDIR}/NrqOps.cpp.inc     -gen-op-defs)

add_public_tablegen_target(NrqDialectTableGen)

# ---------------------------------------------------------------------------
# Compiler library
# ---------------------------------------------------------------------------

# LLVM components the compiler needs.
if(NOT WIN32)
  find_package(Threads REQUIRED)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)")
    set(NIRQOBA_LLVM_TARGET_COMPONENTS
      aarch64codegen aarch64asmparser aarch64desc aarch64info)
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)")
    set(NIRQOBA_LLVM_TARGET_COMPONENTS
      x86codegen x86asmparser x86desc x86info)
  else()
    message(FATAL_ERROR
      "Unsupported processor '${CMAKE_SYSTEM_PROCESSOR}' for the Nirqoba compiler build "
      "(supported: x86_64, aarch64)")
  endif()
else()
  set(NIRQOBA_LLVM_TARGET_COMPONENTS
    x86codegen x86asmparser x86desc x86info)
endif()

nirqoba_llvm_components(NIRQOBA_LLVM_LIBS
  core support target passes ipo ${NIRQOBA_LLVM_TARGET_COMPONENTS}
)

# MLIR libraries needed for the nrq dialect, lowering, and LLVM IR export.
set(NIRQOBA_MLIR_LIBS
  MLIRAnalysis
  MLIRBuiltinToLLVMIRTranslation
  MLIRDialect
  MLIRFuncDialect
  MLIRFuncToLLVM
  MLIRIR
  MLIRLLVMCommonConversion
  MLIRLLVMDialect
  MLIRLLVMIRTransforms
  MLIRLLVMToLLVMIRTranslation
  MLIRParser
  MLIRPass
  MLIRReconcileUnrealizedCasts
  MLIRSupport
  MLIRTargetLLVMIRExport
  MLIRTransforms
)

add_library(nirqoba_compiler_lib STATIC
  # Common
  lib/Common/Type.cpp

  # Diagnostics
  lib/Diagnostics/DiagnosticEngine.cpp
  lib/Diagnostics/DiagnosticRenderer.cpp

  # Frontend
  lib/Frontend/SourceFile.cpp
  lib/Frontend/Token.cpp
  lib/Frontend/Lexer.cpp
  lib/Frontend/AstPrinter.cpp
  lib/Frontend/Parser.cpp

  # Sema
  lib/Sema/SymbolTable.cpp
  lib/Sema/GenericInstantiation.cpp
  lib/Sema/TypeChecker.cpp
  lib/Sema/Comptime.cpp

  # NVE (verification IR, integer domain, static verifier)
  lib/NVE/VerificationIR.cpp
  lib/NVE/Assurance.cpp
  lib/NVE/IntegerDomain.cpp
  lib/NVE/StaticVerifier.cpp
  lib/NVE/Provenance.cpp
  lib/NVE/MemorySafety.cpp
  lib/NVE/ResourceGuarantees.cpp
  lib/NVE/ConcurrencyVerifier.cpp
  lib/NVE/ProgressVerifier.cpp
  lib/NVE/ConstantTimeVerifier.cpp
  lib/NVE/FfiTrustVerifier.cpp
  lib/NVE/Policy.cpp
  lib/NVE/CapabilityRuntime.cpp
  lib/NVE/ProofCache.cpp
  lib/NVE/ProofGenerator.cpp

  # TIR
  lib/TIR/IR.cpp
  lib/TIR/Builder.cpp
  lib/TIR/Printing.cpp
  lib/TIR/BorrowFlow.cpp
  lib/TIR/LifetimeAnalysis.cpp
  lib/TIR/Verifier.cpp

  # Lowering (nrq dialect + TIR→MLIR + passes)
  lib/Lowering/DataLayout.cpp
  lib/Lowering/NrqDialect.cpp
  lib/Lowering/NrqToLLVMPass.cpp
  lib/Lowering/PassPipeline.cpp
  lib/Lowering/TirToMlir.cpp

  # Platform model (target-aware compilation)
  lib/Platform/TargetPlatform.cpp

  # Backend
  lib/Backend/LLVMEmitter.cpp
  lib/Backend/ObjectEmitter.cpp
  lib/Backend/Optimization.cpp
  lib/Backend/TargetInfo.cpp

  # Project graph and manifest
  lib/Project/Manifest.cpp
  lib/Project/ProjectGraph.cpp

  # Driver
  lib/Driver/LinkerEnvironment.cpp
  lib/Driver/ProcessRunner.cpp
  lib/Driver/CompilationPipeline.cpp
  lib/Driver/ModuleResolver.cpp
  lib/Driver/TemporaryArtifact.cpp

  # CLI
  lib/CLI/Driver.cpp
)

add_dependencies(nirqoba_compiler_lib NrqDialectTableGen)

target_include_directories(nirqoba_compiler_lib
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_BINARY_DIR}/include"   # generated Version.h and TableGen .inc
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/include"
)

target_link_libraries(nirqoba_compiler_lib
  PUBLIC
    ${NIRQOBA_MLIR_LIBS}
    ${NIRQOBA_LLVM_LIBS}
)
if(NOT WIN32)
  target_link_libraries(nirqoba_compiler_lib
    PUBLIC
      Threads::Threads
      ${CMAKE_DL_LIBS}
      m
  )
  if(DEFINED LLVM_SYSTEM_LIBS)
    target_link_libraries(nirqoba_compiler_lib PUBLIC ${LLVM_SYSTEM_LIBS})
  endif()
endif()

# Official LLVM/MLIR SDK builds (including the Linux 23.1.4 SDK) disable RTTI.
# Translation units that derive from LLVM/MLIR polymorphic bases must match that
# setting or their vtables reference typeinfo symbols absent from the SDK.
if(NOT LLVM_ENABLE_RTTI AND NOT MSVC)
  set_source_files_properties(
    lib/Lowering/NrqDialect.cpp
    lib/Lowering/NrqToLLVMPass.cpp
    lib/Lowering/PassPipeline.cpp
    lib/Backend/Optimization.cpp
    PROPERTIES COMPILE_OPTIONS "-fno-rtti")
endif()

set_property(TARGET nirqoba_compiler_lib PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_compiler_lib PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba_compiler_lib PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba_compiler_lib)

# ---------------------------------------------------------------------------
# Minimal Trusted Proof Verification Kernel (NVE Phase 9, zero LLVM/MLIR/AI)
# ---------------------------------------------------------------------------
add_library(nirqoba_proof_kernel STATIC
  lib/NVE/ProofCrypto.cpp
  lib/NVE/ProofIR.cpp
  lib/NVE/ProofSerializer.cpp
  lib/NVE/ProofChecker.cpp
)
target_include_directories(nirqoba_proof_kernel PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
set_property(TARGET nirqoba_proof_kernel PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_proof_kernel PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba_proof_kernel PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba_proof_kernel)

add_executable(nirqoba-proof-check tools/nirqoba-proof-check/main.cpp)
target_link_libraries(nirqoba-proof-check PRIVATE nirqoba_proof_kernel)
set_property(TARGET nirqoba-proof-check PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba-proof-check PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba-proof-check PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba-proof-check)
set_target_properties(nirqoba-proof-check PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# ---------------------------------------------------------------------------
# Independent Translation-Validation Kernel (NVE Phase 10, zero LLVM/MLIR/AI)
# ---------------------------------------------------------------------------
add_library(nirqoba_tv_kernel STATIC
  lib/NVE/TVEvidence.cpp
  lib/NVE/TVSerializer.cpp
  lib/NVE/TVArtifacts.cpp
  lib/NVE/TVChecker.cpp
)
target_include_directories(nirqoba_tv_kernel PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(nirqoba_tv_kernel PUBLIC nirqoba_proof_kernel)
set_property(TARGET nirqoba_tv_kernel PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_tv_kernel PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba_tv_kernel PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba_tv_kernel)

# Untrusted producer-side bundle builder (kept separate from the checker).
add_library(nirqoba_tv_generator STATIC
  lib/NVE/TVGenerator.cpp
)
target_include_directories(nirqoba_tv_generator PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(nirqoba_tv_generator PUBLIC nirqoba_tv_kernel)
set_property(TARGET nirqoba_tv_generator PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_tv_generator PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba_tv_generator PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba_tv_generator)

add_executable(nirqoba-tv-check tools/nirqoba-tv-check/main.cpp)
target_link_libraries(nirqoba-tv-check PRIVATE nirqoba_tv_kernel)
set_property(TARGET nirqoba-tv-check PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba-tv-check PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba-tv-check PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba-tv-check)
set_target_properties(nirqoba-tv-check PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

add_executable(nirqoba-tv-gen tools/nirqoba-tv-gen/main.cpp)
target_link_libraries(nirqoba-tv-gen PRIVATE nirqoba_tv_generator)
set_property(TARGET nirqoba-tv-gen PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba-tv-gen PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba-tv-gen PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba-tv-gen)
set_target_properties(nirqoba-tv-gen PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# Reproducible Phase 9 benchmark harness (untrusted tooling, not in TCB).
add_executable(nirqoba-proof-bench
  tools/nirqoba-proof-bench/main.cpp
  lib/NVE/ProofCache.cpp
)
target_include_directories(nirqoba-proof-bench PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(nirqoba-proof-bench PRIVATE nirqoba_proof_kernel)
if(WIN32)
  target_link_libraries(nirqoba-proof-bench PRIVATE psapi)
endif()
set_property(TARGET nirqoba-proof-bench PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba-proof-bench PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba-proof-bench PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba-proof-bench)
set_target_properties(nirqoba-proof-bench PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# ---------------------------------------------------------------------------
# Phase 12 standalone dependency & FFI trust kernel + CLI verifier
# ---------------------------------------------------------------------------
add_library(nirqoba_dep_trust_kernel STATIC
  lib/NVE/FfiTrust.cpp
  lib/NVE/FfiContract.cpp
  lib/NVE/DependencyMetadata.cpp
)
target_include_directories(nirqoba_dep_trust_kernel
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(nirqoba_dep_trust_kernel PUBLIC nirqoba_proof_kernel)
set_property(TARGET nirqoba_dep_trust_kernel PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_dep_trust_kernel PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba_dep_trust_kernel PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba_dep_trust_kernel)

add_executable(nirqoba-dep-check tools/nirqoba-dep-check/main.cpp)
target_include_directories(nirqoba-dep-check PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(nirqoba-dep-check PRIVATE nirqoba_dep_trust_kernel nirqoba_proof_kernel)
set_property(TARGET nirqoba-dep-check PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba-dep-check PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba-dep-check PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba-dep-check)
set_target_properties(nirqoba-dep-check PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# ---------------------------------------------------------------------------
# S6 Supply-chain metadata kernel (zero LLVM/MLIR/AI, links proof kernel only)
# ---------------------------------------------------------------------------
add_library(nirqoba_supply_chain_kernel STATIC
  lib/SupplyChain/Canonical.cpp
  lib/SupplyChain/Digest.cpp
  lib/SupplyChain/BuildProvenance.cpp
  lib/SupplyChain/Attestation.cpp
  lib/SupplyChain/Signature.cpp
  lib/SupplyChain/Policy.cpp
  lib/SupplyChain/Lockfile.cpp
  lib/SupplyChain/RollbackState.cpp
  lib/SupplyChain/ArtifactManifest.cpp
  lib/SupplyChain/EvidenceIO.cpp
  lib/SupplyChain/AuditEmitter.cpp
)
target_include_directories(nirqoba_supply_chain_kernel PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_SOURCE_DIR}/runtime/include"
)
target_link_libraries(nirqoba_supply_chain_kernel PUBLIC nirqoba_proof_kernel)
set_property(TARGET nirqoba_supply_chain_kernel PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_supply_chain_kernel PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba_supply_chain_kernel PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba_supply_chain_kernel)

# ---------------------------------------------------------------------------
# Driver executable
# ---------------------------------------------------------------------------

add_executable(nirqoba tools/nirqoba/main.cpp)

set_property(TARGET nirqoba PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
nirqoba_set_target_warnings(nirqoba)

target_link_libraries(nirqoba
  PRIVATE
    nirqoba_compiler_lib
    nirqoba_dep_trust_kernel
    nirqoba_proof_kernel
    nirqoba_supply_chain_kernel
    nirqoba_runtime
)

# The compiler links user programs against the runtime and the opt-in static
# archives at build time. Building just the `nirqoba` target must therefore
# produce every archive the linker can request through `[build] link_libs`
# (notably `nirqoba_image`, which graphics projects pull in via lib/gpu).
add_dependencies(nirqoba
  nirqoba_runtime
  nirqoba_runtime_debug
  nirqoba_sqlite
  nirqoba_image
  nirqoba_audio
  nirqoba_font
)

# Recursive descent and the later AST walks keep hundreds of frames live while
# checking deeply nested source. Reserve a larger Windows stack so the parser,
# Sema and TIR bounds report diagnostics instead of overflowing the default
# 1 MB stack. The other hosts use the platform default and the same bounds.
if(MSVC)
  target_link_options(nirqoba PRIVATE "/STACK:33554432")
endif()

# Place the binary in build/<preset>/bin/ so scripts can find it predictably.
set_target_properties(nirqoba PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# ---------------------------------------------------------------------------
# Profile merge tool
# ---------------------------------------------------------------------------
# The pinned LLVM SDK ships the ProfileData libraries but not llvm-profdata's
# executable. Build a small merge front end next to the compiler so PGO
# round-trip tests and users can convert raw profiles with the same LLVM
# revision that produced them.
if(NOT WIN32)
  add_executable(nirqoba_llvm_profdata tools/llvm-profdata/main.cpp)
  set_property(TARGET nirqoba_llvm_profdata PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_llvm_profdata PROPERTY CXX_STANDARD_REQUIRED ON)
  set_property(TARGET nirqoba_llvm_profdata PROPERTY POSITION_INDEPENDENT_CODE ON)
  nirqoba_set_target_warnings(nirqoba_llvm_profdata)
  target_link_libraries(nirqoba_llvm_profdata
    PRIVATE
      LLVMProfileData
      LLVMSupport
  )
  if(DEFINED LLVM_SYSTEM_LIBS)
    target_link_libraries(nirqoba_llvm_profdata PRIVATE ${LLVM_SYSTEM_LIBS})
  else()
    target_link_libraries(nirqoba_llvm_profdata PRIVATE
      Threads::Threads ${CMAKE_DL_LIBS} m z)
  endif()
  set_target_properties(nirqoba_llvm_profdata PROPERTIES
    OUTPUT_NAME "llvm-profdata"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  )
endif()
