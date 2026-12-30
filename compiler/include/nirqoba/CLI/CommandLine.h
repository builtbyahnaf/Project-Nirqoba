#pragma once

#include <string>
#include <vector>

#include "nirqoba/Backend/Optimization.h"
#include "nirqoba/Driver/CompilationPipeline.h"
#include "nirqoba/NVE/CapabilityRuntime.h"
#include "nirqoba/NVE/FfiTrust.h"
#include "nirqoba/NVE/Policy.h"

namespace nirq {

enum class CommandKind {
  Build,
  Run,
  Check,
  Test,
  New,
  Target,
  Version,
  Help,
  // S6 supply-chain commands.
  Lock,
  Sign,
  Verify,
  Unknown
};

struct CommandLineOptions {
  CommandKind command = CommandKind::Unknown;
  // Root source files named on the command line. Imported modules are found
  // through `import` declarations, not listed here.
  std::vector<std::string> source_paths;
  std::vector<std::string> module_paths;
  // Name-to-file mappings from the project graph. A path dependency's module
  // is resolved by its name before any directory is searched.
  std::vector<ModuleMapping> module_mappings;
  std::string project_dir;  // For `nirqoba new <dir>`
  std::string output_path;
  std::string out_dir = ".";
  // `--dep-info <path>` writes the files read by module resolution.
  std::string dep_info_path;
  // `--message-format=json` renders diagnostics as newline-delimited JSON.
  bool json_diagnostics = false;
  std::string help_topic;
  EmitKind emit = EmitKind::Exe;
  bool emit_specified = false;
  bool verbose = false;
  // Compiler optimization and target selection. The defaults preserve a
  // portable release build while allowing debug builds and host tuning.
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
  // capability set of the resolved target.
  std::vector<std::string> capability_overrides;
  // `--cfg-symbol=<name>` configuration symbols read by `@cfg(config("..."))`.
  // They are a compile-time input of their own: they never change the target
  // triple, OS, architecture, ABI or capability set.
  std::vector<std::string> cfg_symbols;
  // True when the user named a profile (including through --native). The
  // parser uses this to distinguish an inferred profile from a requested one
  // when rejecting contradictory flags.
  bool target_profile_specified = false;
  bool native_profile_requested = false;
  // `--remarks` prints LLVM optimization remarks (vectorization, unrolling,
  // inlining) to stderr; `--remarks=missed` prints only declined/analysis ones.
  bool emit_remarks = false;
  bool remarks_missed_only = false;
  std::string remark_filter;
  // `--fast-math` allows reassociation and FMA contraction of floating-point
  // arithmetic so reductions can vectorize; the default keeps strict semantics.
  bool fast_math = false;
  // `--inspect-cdmm` reports every automated memory decision: the site, the
  // strategy chosen for it and the fact that chose it. The report is diagnostic,
  // so it goes to stderr and changes nothing about what is emitted.
  bool inspect_cdmm = false;
  // Warning selection and High-severity confirmation policy. Defaults show
  // every catalog warning; `Auto` prompts only when stdin is a terminal.
  WarningFilter warning_filter;
  WarningConfirmation warning_confirmation = WarningConfirmation::Auto;
  // `--ignore-warnings` hides Warning-severity presentation on the human
  // console for this invocation only. It does not change `warning_filter`, so
  // diagnostics remain recorded and JSON output stays complete.
  bool ignore_warnings = false;
  // Compiler-only NVE reporting policy. Default is Advisory; `--nve-policy`
  // overrides a project manifest's `[nve] policy`. It never changes explicit
  // source verification clauses or adds runtime guards.
  nve::NvePolicy nve_policy;
  // Compiler-only NVE Phase 12 FFI and dependency trust policy.
  nve::ffi::TrustPolicy nve_trust_policy;
  // Explicit opt-in runtime capability enforcement selection. Default keeps
  // static-only protected operations free of runtime checks.
  nve::CapabilityRuntimePolicy capability_runtime;
  // `--debug` enables LLVM debug metadata translation (DICompileUnit,
  // DISubprogram, and !dbg locations) along with relocatable TIR/MLIR locations
  // and Rust-style diagnostics. Omitting it leaves the production path pristine.
  bool emit_debug_info = false;
  // `--debug-enabled` selects the development configuration: the compiler links
  // the debug runtime library and emits the instrumentation its extra entry
  // points consume (allocation-site tags, event emission). The default is the
  // production path, which contains none of it.
  bool debug_enabled = false;
  // `run` normally removes the executable and object it generated; this keeps
  // them at their final paths for inspection. `build` already keeps them.
  bool keep_artifacts = false;
  // Extra libraries (`--link-lib <name>`) and raw linker flags (`--link-arg <arg>`)
  // appended to the final system linker invocation.
  std::vector<std::string> link_libs;
  std::vector<std::string> link_search_paths;
  std::vector<std::string> link_args;
  std::vector<std::string> trailing_args;  // For `nirqoba run ... -- args`

  // S6 supply-chain evidence. For `build` these name outputs written after a
  // successful build; for `verify` they name inputs to check. `sign` writes a
  // signature envelope over one payload file named with -o.
  std::string provenance_path;
  std::string attestation_path;
  std::string signature_path;
  std::string key_file_path;
  std::string trust_store_path;
  std::string policy_path;
  // `--lockfile <path>`: output for `lock`, input to verify for build/verify.
  std::string lockfile_path;
  bool require_lockfile = false;
  std::string rollback_state_path;
  // Candidate identity for rollback checks; empty means the compiler's
  // defaults (product "nirqoba", version from the provenance or build label).
  std::string rollback_product;
  std::string rollback_version;
};

}  // namespace nirq
