#include "nirqoba/Backend/LLVMEmitter.h"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "llvm/BinaryFormat/Dwarf.h"
#include "llvm/IR/DIBuilder.h"
#include "llvm/IR/DebugInfoMetadata.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/Instruction.h"
#include "llvm/IR/Metadata.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/TargetParser/Triple.h"
#include "mlir/Target/LLVMIR/Export.h"

#include "nirqoba/Backend/TargetInfo.h"
#include "nirqoba/NVE/VerificationIR.h"
#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Diagnostics/SourceLocation.h"
#include "nirqoba/Version.h"

namespace nirq {
using namespace std;

namespace {

// Splits a relocatable forward-slash path into `(filename, directory)` for
// `llvm::DIBuilder::createFile`.
pair<string, string> split_relocatable_file(const string& raw_path) {
  const string rel = relocatable_source_path(raw_path);
  if (rel.empty()) {
    return {"<unknown>.nrqba", "."};
  }
  const size_t slash = rel.find_last_of('/');
  if (slash == string::npos) {
    return {rel, "."};
  }
  const string dir = rel.substr(0, slash);
  const string file = rel.substr(slash + 1);
  return {file.empty() ? rel : file, dir.empty() ? string(".") : dir};
}

string reconstruct_di_file_path(const llvm::DIFile* di_file) {
  if (!di_file) return {};
  const string filename = di_file->getFilename().str();
  const string directory = di_file->getDirectory().str();
  if (filename.empty()) return {};
  if (directory.empty() || directory == ".") {
    return relocatable_source_path(filename);
  }
  return relocatable_source_path(directory + "/" + filename);
}

struct CapturedInstLoc {
  llvm::Instruction* inst = nullptr;
  unsigned line = 0;
  unsigned column = 0;
};

struct CapturedFunctionDebug {
  llvm::Function* fn = nullptr;
  string file_path;
  unsigned line = 1;
  vector<CapturedInstLoc> inst_locs;
};

// Materializes canonical Nirqoba LLVM debug metadata (`DICompileUnit`,
// `DISubprogram`, and `!dbg` `DILocation` nodes) using `llvm::DIBuilder`,
// preserving per-instruction `(line, column)` locations translated from MLIR
// while ensuring every function and instruction passes LLVM's debug verifier.
bool emit_llvm_debug_metadata(llvm::Module& llvm_module,
                              const LlvmEmitOptions& options,
                              DiagnosticEngine& diagnostics) {
  llvm::LLVMContext& ctx = llvm_module.getContext();
  const string primary_path =
      relocatable_source_path(options.primary_source_file);

  // Step 1: Capture per-function and per-instruction locations preserved by
  // MLIR's LLVM IR export, then strip MLIR's temporary debug nodes so
  // `DIBuilder` owns a single canonical `DICompileUnit` and `DISubprogram` set.
  vector<CapturedFunctionDebug> captured;
  for (llvm::Function& fn : llvm_module) {
    if (fn.isDeclaration()) continue;
    CapturedFunctionDebug entry;
    entry.fn = &fn;
    entry.file_path = primary_path;
    entry.line = 1;

    if (llvm::DISubprogram* mlir_sp = fn.getSubprogram()) {
      const string sp_file = reconstruct_di_file_path(mlir_sp->getFile());
      if (!sp_file.empty()) entry.file_path = sp_file;
      if (mlir_sp->getLine() > 0) entry.line = mlir_sp->getLine();
      fn.setSubprogram(nullptr);
    }

    unsigned first_valid_line = 0;
    for (llvm::BasicBlock& bb : fn) {
      for (llvm::Instruction& inst : bb) {
        if (const llvm::DebugLoc& dl = inst.getDebugLoc()) {
          const unsigned line = dl.getLine();
          const unsigned col = dl.getCol();
          if (line > 0 && first_valid_line == 0) {
            first_valid_line = line;
          }
          entry.inst_locs.push_back(CapturedInstLoc{&inst, line, col});
          inst.setDebugLoc(llvm::DebugLoc());
        }
      }
    }
    if (entry.line <= 1 && first_valid_line > 0) {
      entry.line = first_valid_line;
    }
    captured.push_back(std::move(entry));
  }

  if (llvm::NamedMDNode* old_cu = llvm_module.getNamedMetadata("llvm.dbg.cu")) {
    llvm_module.eraseNamedMetadata(old_cu);
  }

  // Step 2: Instantiate `llvm::DIBuilder` and create the root `DICompileUnit`
  // mapped to the primary `.nrqba` source file.
  llvm::DIBuilder di_builder(llvm_module);
  unordered_map<string, llvm::DIFile*> file_cache;
  auto get_or_create_file = [&](const string& path) -> llvm::DIFile* {
    const string key = path.empty() ? primary_path : path;
    const auto found = file_cache.find(key);
    if (found != file_cache.end()) return found->second;
    const auto [filename, directory] = split_relocatable_file(key);
    llvm::DIFile* di_file = di_builder.createFile(filename, directory);
    file_cache.emplace(key, di_file);
    return di_file;
  };

  llvm::DIFile* cu_file = get_or_create_file(primary_path);
  const string producer = string("Nirqoba ") + NIRQOBA_VERSION_LABEL;
  di_builder.createCompileUnit(
      llvm::DISourceLanguageName(llvm::dwarf::DW_LANG_C), cu_file, producer,
      options.is_optimized, /*Flags=*/"", /*RV=*/0, /*SplitName=*/"",
      llvm::DICompileUnit::LineTablesOnly);

  if (!llvm_module.getModuleFlag("Debug Info Version")) {
    llvm_module.addModuleFlag(llvm::Module::Warning, "Debug Info Version",
                              llvm::DEBUG_METADATA_VERSION);
  }
  if (!llvm_module.getModuleFlag("Dwarf Version")) {
    llvm_module.addModuleFlag(llvm::Module::Warning, "Dwarf Version", 4);
  }
  // A Windows target writes its debug information as CodeView: that is what
  // lld-link turns into a .pdb and what WinDbg and the Visual Studio debugger
  // read. The DWARF version flag alongside it is inert, so stating only DWARF
  // left `--debug` producing no readable symbols for any Windows debugger.
  // The module often carries no triple of its own until code generation sets
  // one, so fall back to the triple this build targets.
  const string module_triple = llvm_module.getTargetTriple().str();
  const string debug_triple =
      module_triple.empty() ? default_target_triple() : module_triple;
  if (llvm::Triple(debug_triple).isOSWindows() &&
      !llvm_module.getModuleFlag("CodeView")) {
    llvm_module.addModuleFlag(llvm::Module::Warning, "CodeView", 1);
  }

  // Step 3: Generate and attach `DISubprogram` scopes for every defined
  // function and bind every instruction's `!dbg` location to its enclosing
  // subprogram so LLVM optimization passes (including inlining) and the
  // internal LLVM verifier never encounter scope mismatches.
  llvm::DISubroutineType* sp_type =
      di_builder.createSubroutineType(di_builder.getOrCreateTypeArray({}));

  for (CapturedFunctionDebug& entry : captured) {
    llvm::Function& fn = *entry.fn;
    llvm::DIFile* fn_file = get_or_create_file(entry.file_path);
    llvm::DISubprogram::DISPFlags sp_flags =
        llvm::DISubprogram::SPFlagDefinition;
    if (fn.hasLocalLinkage()) {
      sp_flags |= llvm::DISubprogram::SPFlagLocalToUnit;
    }
    if (options.is_optimized) {
      sp_flags |= llvm::DISubprogram::SPFlagOptimized;
    }

    llvm::DISubprogram* sp = di_builder.createFunction(
        fn_file, fn.getName(), fn.getName(), fn_file, entry.line, sp_type,
        entry.line, llvm::DINode::FlagPrototyped, sp_flags);
    fn.setSubprogram(sp);

    unordered_map<llvm::Instruction*, pair<unsigned, unsigned>> loc_by_inst;
    loc_by_inst.reserve(entry.inst_locs.size());
    for (const CapturedInstLoc& loc : entry.inst_locs) {
      loc_by_inst.emplace(loc.inst, make_pair(loc.line, loc.column));
    }

    llvm::DILocation* synthetic_loc =
        llvm::DILocation::get(ctx, 0, 0, sp);
    for (llvm::BasicBlock& bb : fn) {
      for (llvm::Instruction& inst : bb) {
        const auto it = loc_by_inst.find(&inst);
        if (it != loc_by_inst.end() && it->second.first > 0) {
          inst.setDebugLoc(
              llvm::DILocation::get(ctx, it->second.first, it->second.second, sp));
        } else {
          inst.setDebugLoc(synthetic_loc);
        }
      }
    }
    di_builder.finalizeSubprogram(sp);
  }

  di_builder.finalize();

  // Step 4: Verify the generated debug metadata and scopes against LLVM's
  // internal verifier before handing the module to the optimizer / codegen.
  string verify_errors;
  llvm::raw_string_ostream verify_stream(verify_errors);
  if (llvm::verifyModule(llvm_module, &verify_stream)) {
    verify_stream.flush();
    diagnostics.error(diag::kInternalError, SourceLocation{},
                      "LLVM debug metadata verification failed:\n" +
                          verify_errors);
    return false;
  }
  return true;
}

}  // namespace

unique_ptr<llvm::Module> translate_mlir_to_llvm_ir(
    mlir::ModuleOp mlir_module,
    llvm::LLVMContext& llvm_context,
    const LlvmEmitOptions& options,
    DiagnosticEngine& diagnostics) {
  unique_ptr<llvm::Module> llvm_module =
      mlir::translateModuleToLLVMIR(mlir_module, llvm_context);
  if (!llvm_module) {
    diagnostics.error(diag::kInternalError, SourceLocation{},
                      "failed to translate MLIR to LLVM IR");
    return nullptr;
  }

  // Durable NVE verification metadata: the MLIR module manifest travels into
  // LLVM IR as a named metadata string, which LLVM passes preserve and the
  // driver re-checks after optimization.
  if (auto manifest =
          mlir_module.getOperation()->getAttrOfType<mlir::StringAttr>(
              "nirqoba.nve_manifest")) {
    llvm::NamedMDNode* metadata =
        llvm_module->getOrInsertNamedMetadata("nirqoba.nve");
    metadata->addOperand(llvm::MDNode::get(
        llvm_context,
        {llvm::MDString::get(llvm_context, manifest.getValue())}));
  }

  // Production path: bypass DIBuilder and debug metadata emission completely.
  if (!options.emit_debug_info) {
    return llvm_module;
  }

  if (!emit_llvm_debug_metadata(*llvm_module, options, diagnostics)) {
    return nullptr;
  }
  return llvm_module;
}

}  // namespace nirq
