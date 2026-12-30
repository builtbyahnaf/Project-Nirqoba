// Driver/CompilationPipeline.h — orchestrates the full build pipeline.
//
// The pipeline runs: module resolution → lex/parse (per file) → sema → TIR →
// MLIR → object → link. Each stage can stop early by returning false;
// diagnostics accumulate in the engine and are rendered by the caller after the
// pipeline returns.
#pragma once

#include <string>
#include <vector>

#include "nirqoba/Backend/Optimization.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Driver/RuntimeConfiguration.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/NVE/CapabilityRuntime.h"
#include "nirqoba/NVE/FfiTrust.h"
#include "nirqoba/NVE/Policy.h"

namespace nirq {

// What the pipeline should produce; used by `--emit` to stop early.
enum class EmitKind {
  None,   // type-check only: print nothing, exit after TIR verification
  Ast,    // print AST text, exit
  Layout, // print aggregate sizes/field offsets, exit
  Tir,    // print TIR text, exit
  Mlir,   // print MLIR (before and after lowering), exit
  Llvm,   // print optimized LLVM IR text, exit
  LlvmRaw,// print LLVM IR before optimization, exit
  Obj,    // write object file, exit
  Exe,    // link to executable (default)
};

// A module a project names explicitly: a path dependency's library, or a
// module the project file tree indexes. The name is what `import <name>;`
// resolves against, and the file is loaded without a search.
struct ModuleMapping {
  std::string name;
  std::string path;
};

// Filled by run_pipeline when PipelineOptions::capture is set, so the driver
// records provenance from the actual resolved inputs instead of guessing a
// second time what the pipeline read and invoked.
struct PipelineBuildCapture {
  // Normalized, absolute, sorted and unique source paths the resolver read.
  std::vector<std::string> source_files;
  // Resolved target triple and the effective compile-time capability/cfg sets.
  std::string target_triple;
  std::vector<std::string> capabilities;
  std::vector<std::string> cfg_symbols;
  // Object written for the link step (Exe output), empty otherwise.
  std::string object_path;
  // Resolved linker executable and its library directories.
  std::string linker_path;
  std::vector<std::string> linker_lib_dirs;
  // Runtime archive linked into the executable.
  std::string runtime_library;
};

struct PipelineOptions {
  // Root source files named on the command line. Additional modules are found
  // through `import` declarations rather than being listed here.
  std::vector<std::string> source_paths;
  // Name-to-file mappings from the project graph, applied before the search
  // paths so a dependency is resolved by its name rather than by its filename.
  std::vector<ModuleMapping> module_mappings;
  // Directories searched for imported modules, in addition to the directory of
  // the importing file.
  std::vector<std::string> module_search_paths;
  std::string output_path;      // path for the final artifact (.obj or .exe)
  std::string obj_path;         // intermediate .obj (used when emit == Exe)
  // `--dep-info <path>`: when non-empty, write the normalized absolute path of
  // every source file read by module resolution (roots and transitive imports),
  // sorted and unique, one per line.
  std::string dep_info_path;
  // `--message-format=json`: render diagnostics as newline-delimited JSON.
  bool json_diagnostics = false;
  std::string toolchain_json;   // empty = use default location
  EmitKind emit = EmitKind::Exe;
  bool verbose = false;
  OptimizationLevel optimization_level = OptimizationLevel::O2;
  IpoMode ipo_mode = IpoMode::Standard;
  PgoMode pgo_mode = PgoMode::None;
  std::string pgo_profile_path;
  PgoColdMode pgo_cold_mode = PgoColdMode::Default;
  TargetProfile target_profile = TargetProfile::Portable;
  std::string target_triple;
  std::string target_cpu = "generic";
  std::string target_features;
  // `--capability=+name` / `--capability=-name` overrides for the compile-time
  // capability set. Applied after the target's default capabilities are built.
  std::vector<std::string> capability_overrides;
  // `--cfg-symbol=<name>` configuration symbols read by `@cfg(config("..."))`.
  std::vector<std::string> cfg_symbols;
  bool emit_remarks = false;
  bool remarks_missed_only = false;
  std::string remark_filter;
  bool fast_math = false;
  // Report every automated memory decision (site, strategy, rationale) to
  // stderr while the strategy audit pass runs.
  bool inspect_cdmm = false;
  // Warnings are filtered when they are reported during semantic analysis.
  WarningFilter warning_filter;
  WarningConfirmation warning_confirmation = WarningConfirmation::Auto;
  // `--ignore-warnings` suppresses human warning presentation only. Analysis,
  // recorded diagnostics, JSON output and all errors are unchanged.
  bool ignore_warnings = false;
  // Compiler-only NVE policy for provenance findings. Advisory (default) emits
  // security warnings; Enforce emits NRQ3060 errors. Explicit source verify and
  // reject clauses are enforced independently of this setting.
  nve::NvePolicy nve_policy;
  // Compiler-only NVE Phase 12 FFI and dependency trust policy.
  nve::ffi::TrustPolicy nve_trust_policy;
  // Explicit opt-in runtime capability enforcement selection.
  nve::CapabilityRuntimePolicy capability_runtime;
  // Emit LLVM debug metadata (DICompileUnit, DISubprogram, !dbg) and
  // preserve TIR/MLIR source locations through lowering when `--debug` is set.
  bool emit_debug_info = false;
  // Extra libraries (`--link-lib`) and raw flags (`--link-arg`) appended to
  // the final system linker invocation.
  std::vector<std::string> link_libs;
  std::vector<std::string> link_search_paths;
  std::vector<std::string> link_args;
  // Selects the runtime the program is built for. One value decides what the
  // lowering emits, which ABI symbol the module requires and which library the
  // link names, so the three cannot disagree.
  RuntimeConfiguration runtime_configuration = RuntimeConfiguration::Production;
  // Optional build-input capture for supply-chain provenance. When null the
  // pipeline behaves exactly as before.
  PipelineBuildCapture* capture = nullptr;
};

// Runs the compilation pipeline as directed by `options`. Returns 0 on
// success, 1 on compile/link failure, 3 when an input file cannot be read,
// 4 for environment/toolchain errors, or 5 when the user aborts at the
// High-severity warning confirmation prompt. Diagnostics are rendered to stderr
// before returning.
int run_pipeline(const PipelineOptions& options,
                 DiagnosticEngine& diagnostics);

}  // namespace nirq
