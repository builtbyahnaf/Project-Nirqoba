// Lowering/TirToMlir.h — translates a TIR module into an MLIR module.
//
// This is the bridge between the Nirqoba-specific TIR and the generic MLIR
// world. It is invoked once per compilation after TIR verification succeeds.
#pragma once

#include <memory>

#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/IR/OwningOpRef.h"

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Driver/RuntimeConfiguration.h"
#include "nirqoba/NVE/VerificationIR.h"
#include "nirqoba/TIR/IR.h"

namespace nirq {

// Translates `tir_module` into a fresh MLIR ModuleOp owned by `context`.
// Returns nullptr and records an NRQ4xxx diagnostic if translation fails.
//
// Preconditions:
//   - `tir_module` has passed verify_tir_module() with no errors.
//   - The nrq dialect and func dialect are registered in `context`.
//
// Work done by the GC root-liveness analysis, counted so its cost can be checked
// without timing anything. The analysis is the one place where the lowering walks
// the whole function per root candidate, so these numbers are what a complexity
// change has to move.
struct GcRootAnalysisStats {
  // Functions the analysis ran on.
  std::size_t functions = 0;
  // Operations visited, summed over those functions.
  std::size_t operations = 0;
  // Stack addresses attributed to a managed slot, including derived ones.
  std::size_t slot_addresses = 0;
  // Get-element-pointer operations resolved to a slot.
  std::size_t address_derivations = 0;
  // Loads recorded against the slot they read.
  std::size_t loads = 0;
  // Slot candidates looked up in liveness at a collection point.
  std::size_t liveness_probes = 0;
  // Get-element-pointer operations revisited by the address fixpoint.
  std::size_t address_scans = 0;
};

// Totals since the last reset, for the compilation that is running now.
GcRootAnalysisStats gc_root_analysis_stats();
void reset_gc_root_analysis_stats();

// `fast_math` opts floating-point arithmetic into reassociation and FMA
// contraction; the default leaves IEEE semantics strict.
//
// `configuration` selects what the module is built for: in the development
// configuration the translator emits the observation hooks only the development
// runtime provides, and it names that runtime's ABI symbol from the entry point.
// The default emits no hook at all, so a production build has nothing to strip.
// `inspect_cdmm` records the automated memory decisions this translation makes -
// which site got which strategy and why - on the module, for the strategy audit
// pass to report. Without it nothing is recorded and the emitted program is
// identical.
// `struct_types` is the program's struct catalog. The strategy report uses it to
// say when a payload can close a cycle of owning edges and the collector was
// chosen for that reason; a caller with no catalog gets the report without that
// sentence, and no other part of the translation changes.
mlir::OwningOpRef<mlir::ModuleOp> translate_tir_to_mlir(
    const tir::Module& tir_module,
    mlir::MLIRContext& context,
    DiagnosticEngine& diagnostics,
    bool fast_math = false,
    RuntimeConfiguration configuration = RuntimeConfiguration::Production,
    bool inspect_cdmm = false,
    const StructFieldTable* struct_types = nullptr,
    bool emit_debug_info = false);

// Collects the per-function `nirqoba.nve_obligations` manifests carried as
// string attributes on MLIR function operations. Every function with at least
// one NVE obligation has exactly one attribute holding that function's
// canonical manifest. This is the per-function counterpart to the module-level
// `nirqoba.nve_manifest`: it lets the pipeline check that each function's
// obligation record survived MLIR translation and each pass pipeline, not just
// the aggregate module manifest.
std::vector<nve::FunctionVerification> collect_mlir_nve_obligations(
    mlir::ModuleOp module);

// Compares the per-function obligation attributes in `module` against
// `expected`. Returns true when every expected function has exactly one
// attribute whose decoded obligations match, and no extra attribute exists.
// On mismatch fills `difference` with the first discrepancy.
bool compare_mlir_nve_obligations(
    mlir::ModuleOp module,
    const std::vector<nve::FunctionVerification>& expected,
    std::string& difference);

}  // namespace nirq
