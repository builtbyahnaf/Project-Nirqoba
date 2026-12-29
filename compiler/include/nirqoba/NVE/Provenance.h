// NVE Phase 6 provenance and taint engine.
//
// Runs after Sema and after StaticVerifier on a fully type-checked AST. The
// engine is compile-time only: it attaches no runtime metadata to values and
// adds no verification-table entries, so TIR/LLVM lowering and the NVE
// manifest integrity chain are unchanged.
//
// Since 1.193-beta the compiler policy decides how a confirmed violation is
// reported. Under the default Advisory policy it emits a dedicated security
// warning (NRQ4100-NRQ4109) with the exact AI-agent directive and does not
// fail compilation. Under Enforce (--nve-policy=enforce or [nve] policy) it
// reports NRQ3060 and fails compilation. Neither mode adds runtime guards or
// changes explicit `verify`/`reject` clauses.
//
// Soundness rules:
//   * compile-time constants and reviewed trusted-platform results are trusted
//     and safe in every context;
//   * every other recognized source is untrusted until a sanitizer for the
//     exact sink context is applied;
//   * unknown/missing summaries and unmodeled operations produce Unknown and
//     never erase earlier origins;
//   * joins take the union of origins and the conjunction of sanitization
//     guarantees, so a value is safe only when every reaching path is safe.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/NVE/CapabilityRuntime.h"
#include "nirqoba/NVE/Policy.h"

namespace nirq {

namespace nve {

using OriginMask = std::uint32_t;
using ContextMask = std::uint32_t;

namespace Origin {
constexpr OriginMask Constant = 1u << 0;
constexpr OriginMask UserInput = 1u << 1;
constexpr OriginMask NetworkInput = 1u << 2;
constexpr OriginMask FilesystemInput = 1u << 3;
constexpr OriginMask DatabaseResult = 1u << 4;
constexpr OriginMask Environment = 1u << 5;
constexpr OriginMask ExternalLibrary = 1u << 6;
constexpr OriginMask Ffi = 1u << 7;
constexpr OriginMask Secret = 1u << 8;
constexpr OriginMask SerializedData = 1u << 9;
constexpr OriginMask ProcessOutput = 1u << 10;
constexpr OriginMask Unknown = 1u << 11;
constexpr OriginMask All = (1u << 12) - 1u;
}  // namespace Origin

namespace Context {
constexpr ContextMask SqlSyntax = 1u << 0;
constexpr ContextMask SqlIdentifier = 1u << 1;
constexpr ContextMask SqlValue = 1u << 2;
constexpr ContextMask HtmlText = 1u << 3;
constexpr ContextMask HtmlAttribute = 1u << 4;
constexpr ContextMask JavaScript = 1u << 5;
constexpr ContextMask ShellArgument = 1u << 6;
constexpr ContextMask ProcessProgram = 1u << 7;
constexpr ContextMask FilesystemPath = 1u << 8;
constexpr ContextMask NetworkDestination = 1u << 9;
constexpr ContextMask NetworkQuery = 1u << 10;
constexpr ContextMask Deserialization = 1u << 11;
constexpr ContextMask DynamicCode = 1u << 12;
constexpr ContextMask AuthBoundary = 1u << 13;
constexpr ContextMask MemoryIndex = 1u << 14;
constexpr ContextMask NetworkPath = 1u << 15;
// Untrusted input controlling a blocking or resource-consuming operation.
// Currently attached to time.sleep_ms/sleep_us; the model is deliberately
// limited to modeled standard-library sinks rather than guessed at for
// arbitrary loops.
constexpr ContextMask ResourceBudget = 1u << 16;
// An explicitly classified secret reaching a disclosure boundary (console/log
// output, file write, network send, process argument/environment, or FFI).
constexpr ContextMask SecretDisclosure = 1u << 17;
constexpr ContextMask All = (1u << 18) - 1u;
}  // namespace Context

constexpr std::size_t kContextCount = 18;

// Closed symbolic trust formula over parameters. "trusted" means the value is
// not attacker-influenced in any context (a compile-time constant, a reviewed
// platform result, or a parameter whose corresponding argument is trusted).
struct TrustFormula {
  enum class Kind { Always, Impossible, Params };
  Kind kind = Kind::Always;
  std::uint64_t params = 0;

  static TrustFormula always() { return TrustFormula{}; }
  static TrustFormula impossible() {
    TrustFormula f;
    f.kind = Kind::Impossible;
    return f;
  }
  static TrustFormula from_params(std::uint64_t mask) {
    TrustFormula f;
    f.kind = Kind::Params;
    f.params = mask;
    return f;
  }
};

// Per-context safety requirement:
//   safe = unconditional
//          || (!unsatisfiable && all safe_reqs args are safe for the context
//              && all trusted_reqs args are trusted)
struct Requirement {
  bool unconditional = true;
  bool unsatisfiable = false;
  std::uint64_t safe_reqs = 0;
  std::uint64_t trusted_reqs = 0;

  static Requirement unconditional_req() { return Requirement{}; }
  static Requirement unsatisfiable_req() {
    Requirement r;
    r.unconditional = false;
    r.unsatisfiable = true;
    return r;
  }
  static Requirement safe_from(std::uint64_t mask) {
    Requirement r;
    r.unconditional = false;
    r.safe_reqs = mask;
    return r;
  }
  static Requirement trusted_from(std::uint64_t mask) {
    Requirement r;
    r.unconditional = false;
    r.trusted_reqs = mask;
    return r;
  }
};

// Capture bindings retained on a closure value. Slots refer to the analysis
// state of the function that created the closure; by-cell captures refer to the
// original variable slot, by-value captures to a private snapshot slot.
struct ClosureBinding {
  std::string name;
  std::string field_name;
  int slot = -1;
  bool by_cell = false;
};

struct ClosureInfo {
  std::string generated_symbol;
  std::string c_function_symbol;
  // Analysis owner that created this closure value; capture slots are read
  // from that owner's state and from `Provenance.fields["capture:<field>"]`
  // everywhere else.
  int owner = -1;
  std::vector<ClosureBinding> captures;
};

// Abstract provenance of one value. This is an analysis fact, not runtime
// metadata: nothing here is emitted into TIR, MLIR or LLVM.
struct Provenance {
  OriginMask origins = Origin::Constant;
  std::uint64_t origin_deps = 0;
  TrustFormula trust = TrustFormula::always();
  std::array<Requirement, kContextCount> reqs{};
  bool unknown = false;
  bool sensitive = false;
  std::string trace;
  // Concrete variable slots this value can point at (address-of/pointers).
  std::vector<int> targets;
  // Literal byte size of the secure allocation named by this pointer/pointee
  // when known from memory.secure_allocate/secret.acquire/secret.duplicate.
  // Analysis-only: nothing here is emitted into TIR, MLIR or LLVM.
  std::optional<std::uint64_t> secure_allocation_bytes;
  // Field-sensitive members of an aggregate value.
  std::vector<std::pair<std::string, Provenance>> fields;
  // Present when the value is a closure or first-class function reference.
  std::shared_ptr<ClosureInfo> closure;
  bool function_reference = false;
  std::string function_symbol;

  // NVE Phase 8.3 capability-token authority. All fields are compile-time
  // analysis facts; nothing here is emitted as runtime data. A token's
  // `capabilities` is the exact sorted-unique guaranteed authority set when
  // `capability_param_deps == 0`. When authority depends on formal parameters
  // (bits in `capability_param_deps`), the set is a filter applied to the
  // actual arguments' authority: empty means no filter (inherit the actual's
  // full authority), non-empty means intersect with these names.
  bool capability_token = false;
  bool capability_unknown = false;
  std::uint64_t capability_param_deps = 0;
  std::vector<std::string> capabilities;

  Provenance();
  static Provenance constant(const std::string& what = "constant");
  static Provenance source(OriginMask origin, const std::string& what);
  static Provenance unknown_value(const std::string& what);
  static Provenance parameter(std::size_t index, const std::string& name);
};

struct SinkObligation {
  ContextMask context = 0;
  std::array<Requirement, kContextCount> reqs{};
  std::string sink;
  std::string context_name;
  std::string value_trace;
  OriginMask value_origins = Origin::Constant;
  // Parameter bits that specifically reached the sink (used to name the
  // untrusted input in diagnostics).
  std::uint64_t value_param_deps = 0;
  // True when the obligation comes from an explicitly secret-classified or
  // secret-source value (Origin::Secret), as opposed to ordinary untrusted
  // input with an unsatisfied per-context requirement.
  bool explicit_secret = false;
  bool has_failure_evidence = false;
  SourceLocation location;
};

// A capability checked use inside a function body whose token authority
// depends on formal parameters. The call site must verify that every actual
// argument named by `param_deps` is a known token carrying `capability`.
struct CapabilityDemand {
  std::uint64_t param_deps = 0;
  std::string capability;
  std::string trace;
  SourceLocation location;
};

struct FunctionSummary {
  bool analyzed = false;
  Provenance return_value;
  std::vector<Provenance> parameter_effects;
  std::vector<bool> has_parameter_effects;
  // Effects that target what a pointer-like parameter points at rather than
  // the argument slot itself (e.g. a callee clearing or releasing storage
  // through its pointer parameter). The caller maps these onto the actual
  // argument's pointee targets, which alias with the callee's view.
  std::vector<Provenance> pointee_effects;
  std::vector<bool> has_pointee_effects;
  // Final contents of pointees the callee allocated itself (indices at or
  // beyond the formal parameter pointees), addressed by index -
  // parameter_count. A caller that receives such a pointee through the return
  // value or an effect allocates its own storage seeded from this entry.
  std::vector<Provenance> fresh_pointees;
  std::size_t parameter_count = 0;
  std::vector<SinkObligation> obligations;
  std::vector<CapabilityDemand> capability_demands;
  std::size_t fixed_violations = 0;
  std::string symbol;
};

class ProvenanceEngine {
 public:
  ProvenanceEngine(
      DiagnosticEngine& diagnostics,
      std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
      std::unordered_map<const FunctionDecl*, std::string> declaration_symbols);
  ~ProvenanceEngine();

  ProvenanceEngine(const ProvenanceEngine&) = delete;
  ProvenanceEngine& operator=(const ProvenanceEngine&) = delete;

  // Analyzes every concrete function in the programs. Under Advisory policy
  // each confirmed source-to-sensitive-sink flow becomes a security warning;
  // under Enforce it becomes NRQ3060. Explicit verify clauses are untouched.
  void run(std::vector<Program*> programs);

  void set_policy(NvePolicy policy);

  // Deployment selection for explicit runtime capability enforcement. The
  // default optional policy keeps static-only protected operations free of
  // runtime checks. When require is selected, every protected catalog
  // operation must be runtime-mediated and FFI crossings are rejected. The
  // target availability flag makes inline runtime calls and required policy
  // fail closed on targets without a qualified runtime implementation.
  void set_capability_runtime(CapabilityRuntimePolicy policy,
                              bool target_available,
                              const std::string& target_name);

  std::size_t functions_analyzed() const;
  std::size_t summaries_computed() const;
  std::size_t summary_cache_hits() const;
  std::size_t violations_reported() const;
  std::size_t advisory_warnings_reported() const;
  std::size_t diagnostics_checked() const;
  std::size_t memory_entries() const;
  double elapsed_milliseconds() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nve

}  // namespace nirq
