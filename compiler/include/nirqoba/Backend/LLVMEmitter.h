// Backend/LLVMEmitter.h — translates lowered MLIR into LLVM IR and emits
// LLVM debug metadata (`DICompileUnit`, `DISubprogram`, `!dbg`) on the
// `--debug` path while leaving production builds completely untouched.
#pragma once

#include <memory>
#include <string>

#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "mlir/IR/BuiltinOps.h"

#include "nirqoba/Diagnostics/DiagnosticEngine.h"

namespace nirq {

struct LlvmEmitOptions {
  // When false (production/release default), MLIR-to-LLVM translation runs
  // with zero DIBuilder overhead and emits no debug metadata.
  bool emit_debug_info = false;
  // Primary `.nrqba` source file path mapped to the root `DICompileUnit`.
  std::string primary_source_file;
  // Reflected on `DICompileUnit` and `DISubprogram` optimization flags.
  bool is_optimized = false;
};

// Translates a lowered LLVM-dialect MLIR module into an `llvm::Module`.
// When `options.emit_debug_info` is true, instantiates an `llvm::DIBuilder`,
// creates the root `DICompileUnit`, generates and attaches `DISubprogram`
// scopes to every defined function, preserves per-instruction `!dbg` line/col
// metadata translated from MLIR, and verifies the resulting module with
// `llvm::verifyModule`.
std::unique_ptr<llvm::Module> translate_mlir_to_llvm_ir(
    mlir::ModuleOp mlir_module,
    llvm::LLVMContext& llvm_context,
    const LlvmEmitOptions& options,
    DiagnosticEngine& diagnostics);

}  // namespace nirq
