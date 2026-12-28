#include "nirqoba/NVE/TVChecker.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/NVE/TVArtifacts.h"
#include "nirqoba/NVE/TVSerializer.h"

namespace nirq::nve::tv {
namespace {

constexpr std::string_view kExpectedTriple = "x86_64-pc-windows-msvc";
constexpr const char* kRuntimeGuardGenericMarker =
    "kind=runtime condition=\"guard failed\" location=runtime";
constexpr const char* kRejectMessage = "NRQ_NVE: Operation rejected.";
constexpr std::uint16_t kCoffAmd64 = 0x8664;

struct CheckOutcome {
  Status status = Status::Proven;
  std::string detail;
};

CheckOutcome pass() { return {}; }

CheckOutcome fail(std::string detail, Status status = Status::Disproven) {
  return CheckOutcome{status, std::move(detail)};
}

CheckOutcome unsupported(std::string detail) {
  return fail(std::move(detail), Status::Unsupported);
}

CheckOutcome unproven(std::string detail) {
  return fail(std::move(detail), Status::Unproven);
}

std::string status_prefix(Status status) {
  switch (status) {
  case Status::Proven: return "";
  case Status::Disproven: return "disproven: ";
  case Status::Unproven: return "unproven: ";
  case Status::Unsupported: return "unsupported: ";
  case Status::InvalidCertificate: return "invalid-certificate: ";
  case Status::ResourceLimit: return "resource-limit: ";
  }
  return "";
}

// Combine statuses with a fixed deterministic precedence: a concrete
// behavioral violation outranks inability to finish/resource limits, then
// invalid evidence, unsupported constructs, and missing evidence.
void merge_status(Status& current, Status incoming) {
  if (incoming == Status::Proven) return;
  auto rank = [](Status s) {
    switch (s) {
    case Status::Proven: return 0;
    case Status::Unproven: return 1;
    case Status::Unsupported: return 2;
    case Status::InvalidCertificate: return 3;
    case Status::ResourceLimit: return 4;
    case Status::Disproven: return 5;
    }
    return 0;
  };
  if (current == Status::Proven || rank(incoming) > rank(current))
    current = incoming;
}

void append_detail(std::string& out, const std::string& piece) {
  if (piece.empty()) return;
  if (!out.empty()) out += "; ";
  out += piece;
}

std::string join_names(const std::vector<std::string>& names) {
  std::string out;
  for (std::size_t i = 0; i < names.size(); ++i) {
    if (i) out += ", ";
    out += names[i];
  }
  return out;
}

std::string join_set(const std::set<std::string>& names) {
  std::vector<std::string> items(names.begin(), names.end());
  return join_names(items);
}

CheckOutcome compare_name_sets(const std::set<std::string>& expected,
                               const std::set<std::string>& actual,
                               const std::string& expected_label,
                               const std::string& actual_label) {
  std::vector<std::string> missing;
  std::vector<std::string> extra;
  for (const std::string& name : expected)
    if (!actual.count(name)) missing.push_back(name);
  for (const std::string& name : actual)
    if (!expected.count(name)) extra.push_back(name);
  if (missing.empty() && extra.empty()) return pass();
  std::string detail;
  if (!missing.empty())
    detail += "missing from " + actual_label + ": [" + join_names(missing) + "]";
  if (!extra.empty()) {
    if (!detail.empty()) detail += "; ";
    detail += "unexpected in " + actual_label + ": [" + join_names(extra) + "]";
  }
  (void)expected_label;
  return fail(detail);
}

std::set<std::string> map_keys(
    const std::map<std::string, FunctionSig>& functions) {
  std::set<std::string> keys;
  for (const auto& entry : functions) keys.insert(entry.first);
  return keys;
}

CheckOutcome compare_function_inventories(
    const std::map<std::string, FunctionSig>& expected,
    const std::map<std::string, FunctionSig>& actual,
    const std::string& expected_label, const std::string& actual_label) {
  if (expected.empty() || actual.empty())
    return fail(expected_label + " or " + actual_label +
                " has no defined functions in the modeled artifact");
  return compare_name_sets(map_keys(expected), map_keys(actual), expected_label,
                           actual_label);
}

struct NormSig {
  std::string return_type;
  std::vector<std::string> param_types;
  std::string calling_convention;
};

bool normalize_signature(const FunctionSig& sig, bool ast_style,
                         const std::set<std::string>& structs,
                         const std::string& label, NormSig& out,
                         std::string& error) {
  auto normalize_one = [&](const std::string& type, std::string& result) -> bool {
    result = ast_style ? normalize_ast_type(type, structs)
                       : normalize_ir_type(type);
    if (result.empty()) {
      error = "unsupported " + label + " type '" + type + "' in function '" +
              sig.name + "'";
      return false;
    }
    return true;
  };
  if (!normalize_one(sig.return_type, out.return_type)) return false;
  out.param_types.clear();
  for (const std::string& param : sig.param_types) {
    std::string norm;
    if (!normalize_one(param, norm)) return false;
    out.param_types.push_back(std::move(norm));
  }
  out.calling_convention = sig.calling_convention;
  return true;
}

CheckOutcome compare_signature_pair(const FunctionSig& expected_sig,
                                    bool expected_ast,
                                    const std::set<std::string>& expected_structs,
                                    const std::string& expected_label,
                                    const FunctionSig& actual_sig,
                                    bool actual_ast,
                                    const std::set<std::string>& actual_structs,
                                    const std::string& actual_label) {
  NormSig expected, actual;
  std::string error;
  if (!normalize_signature(expected_sig, expected_ast, expected_structs,
                           expected_label, expected, error))
    return unsupported(error);
  if (!normalize_signature(actual_sig, actual_ast, actual_structs, actual_label,
                           actual, error))
    return unsupported(error);
  bool same = expected.return_type == actual.return_type &&
              expected.param_types == actual.param_types &&
              expected.calling_convention == actual.calling_convention;
  if (!same) {
    std::ostringstream detail;
    detail << "signature of '" << expected_sig.name << "' changed from "
           << expected_label << " (" << expected.return_type << "(";
    for (std::size_t i = 0; i < expected.param_types.size(); ++i) {
      if (i) detail << ", ";
      detail << expected.param_types[i];
    }
    detail << "), " << expected.calling_convention << ") to " << actual_label
           << " (" << actual.return_type << "(";
    for (std::size_t i = 0; i < actual.param_types.size(); ++i) {
      if (i) detail << ", ";
      detail << actual.param_types[i];
    }
    detail << "), " << actual.calling_convention << ")";
    return fail(detail.str());
  }
  return pass();
}

CheckOutcome compare_signature_maps(
    const std::map<std::string, FunctionSig>& expected, bool expected_ast,
    const std::set<std::string>& expected_structs,
    const std::string& expected_label,
    const std::map<std::string, FunctionSig>& actual, bool actual_ast,
    const std::set<std::string>& actual_structs,
    const std::string& actual_label) {
  if (expected.empty() || actual.empty())
    return fail("cannot compare empty function signature sets");
  for (const auto& entry : expected) {
    const auto it = actual.find(entry.first);
    if (it == actual.end())
      return fail("function '" + entry.first + "' missing from " +
                  actual_label);
    CheckOutcome outcome = compare_signature_pair(
        entry.second, expected_ast, expected_structs, expected_label, it->second,
        actual_ast, actual_structs, actual_label);
    if (outcome.status != Status::Proven) return outcome;
  }
  for (const auto& entry : actual) {
    if (!expected.count(entry.first))
      return fail("function '" + entry.first + "' not present in " +
                  expected_label);
  }
  return pass();
}

CheckOutcome compare_sig_any(const FunctionSig& a, bool a_ast,
                             const std::set<std::string>& a_structs,
                             const std::string& a_label, const FunctionSig& b,
                             bool b_ast,
                             const std::set<std::string>& b_structs,
                             const std::string& b_label) {
  return compare_signature_pair(a, a_ast, a_structs, a_label, b, b_ast,
                                b_structs, b_label);
}

using ObligationKey =
    std::tuple<std::string, std::string, std::string, std::string,
               std::string, std::string, std::string>;

ObligationKey obligation_key(const ObligationRecord& rec) {
  return ObligationKey{rec.function, normalize_clause_kind(rec.kind), rec.state,
                       rec.contract, rec.scope, rec.trust,
                       normalize_clause_text(rec.text)};
}

std::string obligation_text(const ObligationKey& key) {
  const auto& [function, kind, state, contract, scope, trust, text] = key;
  return "function=" + function + " kind=" + kind + " state=" + state +
         " contract=" + contract + " scope=" + scope + " trust=" + trust +
         " text=\"" + text + "\"";
}

CheckOutcome compare_obligation_multisets(
    const std::vector<ObligationRecord>& expected,
    const std::vector<ObligationRecord>& actual,
    const std::string& expected_label, const std::string& actual_label) {
  std::map<ObligationKey, int> counts;
  for (const ObligationRecord& rec : expected) ++counts[obligation_key(rec)];
  for (const ObligationRecord& rec : actual) --counts[obligation_key(rec)];
  for (const auto& entry : counts) {
    if (entry.second != 0) {
      std::string detail = "obligation differs between " + expected_label +
                           " and " + actual_label + ": " +
                           obligation_text(entry.first);
      if (entry.second > 0) detail += " (missing from " + actual_label + ")";
      else detail += " (unexpected in " + actual_label + ")";
      return fail(detail);
    }
  }
  return pass();
}

bool recognized_state(std::string_view state) {
  return state == "proven" || state == "contradicted" || state == "unproven" ||
         state == "unsupported" || state == "runtime_enforced";
}

CheckOutcome check_ast_to_tir_obligations(const ArtifactSummary& ast,
                                          const ArtifactSummary& tir) {
  std::vector<bool> used(tir.obligations.size(), false);
  for (const AstClause& clause : ast.ast_clauses) {
    int match = -1;
    int incompatible = -1;
    std::string incompatible_detail;
    for (std::size_t i = 0; i < tir.obligations.size(); ++i) {
      if (used[i]) continue;
      const ObligationRecord& rec = tir.obligations[i];
      if (rec.function != clause.function) continue;
      if (normalize_clause_kind(rec.kind) != clause.kind) continue;
      if (normalize_clause_text(rec.text) != clause.text) continue;
      if (!recognized_state(rec.state)) {
        return unsupported("unknown proof state '" + rec.state +
                           "' for obligation in function '" + rec.function +
                           "'");
      }
      if (clause.mode == "verify runtime" || clause.mode == "reject runtime") {
        if (rec.state != "runtime_enforced") {
          if (incompatible < 0) {
            incompatible = static_cast<int>(i);
            incompatible_detail =
                "runtime clause (" + clause.kind + " \"" + clause.text +
                "\") in function '" + clause.function + "' lowered to state '" +
                rec.state + "' instead of runtime_enforced";
          }
          continue;
        }
      } else if (clause.mode == "verify hybrid") {
        // Hybrid verification may either establish the clause statically or
        // fall back to the mandatory runtime guard.
      } else {
        // Static clauses must never silently acquire a runtime guard.
        if (rec.state == "runtime_enforced") {
          if (incompatible < 0) {
            incompatible = static_cast<int>(i);
            incompatible_detail =
                "static clause (" + clause.kind + " \"" + clause.text +
                "\") in function '" + clause.function +
                "' became runtime_enforced in TIR";
          }
          continue;
        }
      }
      match = static_cast<int>(i);
      break;
    }
    if (match < 0) {
      if (incompatible >= 0) return fail(incompatible_detail);
      return fail("AST clause missing from TIR: function=" + clause.function +
                  " mode=" + clause.mode + " kind=" + clause.kind + " text=\"" +
                  clause.text + "\"");
    }
    used[static_cast<std::size_t>(match)] = true;
  }
  for (std::size_t i = 0; i < tir.obligations.size(); ++i) {
    if (used[i]) continue;
    const ObligationRecord& rec = tir.obligations[i];
    if (rec.scope == "call-site" || rec.scope == "memory") continue;
    if (rec.scope == "function" || rec.scope == "scoped" ||
        rec.scope == "loop" || rec.scope == "object") {
      return fail("TIR contains an obligation not present in AST: " +
                  obligation_text(obligation_key(rec)));
    }
    return unsupported("unsupported obligation scope '" + rec.scope +
                       "' in function '" + rec.function + "'");
  }
  return pass();
}

CheckOutcome check_tir_to_mlir_obligations(const ArtifactSummary& tir,
                                           const ParsedArtifact& mlir) {
  CheckOutcome unlowered = compare_obligation_multisets(
      tir.obligations, mlir.mlir.unlowered.manifest_records, "TIR",
      "unlowered MLIR manifest");
  if (unlowered.status != Status::Proven) return unlowered;
  CheckOutcome lowered = compare_obligation_multisets(
      tir.obligations, mlir.mlir.lowered.manifest_records, "TIR",
      "lowered MLIR manifest");
  if (lowered.status != Status::Proven) return lowered;

  std::map<std::string, std::vector<ObligationRecord>> per_function;
  for (const ObligationRecord& rec : tir.obligations)
    per_function[rec.function].push_back(rec);

  for (const auto& side :
       std::vector<std::pair<std::string, const ArtifactSummary*>>{
           {"unlowered MLIR", &mlir.mlir.unlowered},
           {"lowered MLIR", &mlir.mlir.lowered}}) {
    for (const auto& entry : per_function) {
      const auto attr = side.second->function_obligation_attrs.find(entry.first);
      if (attr == side.second->function_obligation_attrs.end())
        return fail("missing nirqoba.nve_obligations attribute for function '" +
                    entry.first + "' in " + side.first);
      std::vector<ObligationRecord> attr_records;
      std::string error;
      if (!parse_manifest(attr->second, attr_records, error))
        return fail("malformed nirqoba.nve_obligations attribute for '" +
                    entry.first + "' in " + side.first + ": " + error);
      CheckOutcome outcome = compare_obligation_multisets(
          entry.second, attr_records, "TIR obligations of '" + entry.first + "'",
          side.first + " attribute of '" + entry.first + "'");
      if (outcome.status != Status::Proven) return outcome;
    }
    for (const auto& attr : side.second->function_obligation_attrs) {
      if (per_function.count(attr.first)) continue;
      std::vector<ObligationRecord> attr_records;
      std::string error;
      if (!parse_manifest(attr.second, attr_records, error))
        return fail("malformed nirqoba.nve_obligations attribute for '" +
                    attr.first + "' in " + side.first + ": " + error);
      if (!attr_records.empty())
        return fail("unexpected obligations attributed to function '" +
                    attr.first + "' in " + side.first);
    }
  }
  return pass();
}

CheckOutcome check_mlir_to_llvm_obligations(const ParsedArtifact& mlir,
                                            const ArtifactSummary& llvm) {
  CheckOutcome lowered = compare_obligation_multisets(
      mlir.mlir.lowered.manifest_records, llvm.manifest_records,
      "lowered MLIR manifest", "LLVM manifest");
  if (lowered.status != Status::Proven) return lowered;
  return compare_obligation_multisets(
      mlir.mlir.unlowered.manifest_records, llvm.manifest_records,
      "unlowered MLIR manifest", "LLVM manifest");
}

CheckOutcome check_manifest_integrity(
    const std::vector<std::pair<std::string, const ArtifactSummary*>>& sides) {
  if (sides.size() < 2) return fail("manifest integrity requires two stages");
  const std::string& reference = sides.front().second->manifest;
  if (reference.empty())
    return fail("missing NVE-MANIFEST-V5 in " + sides.front().first);
  for (std::size_t i = 1; i < sides.size(); ++i) {
    if (sides[i].second->manifest.empty())
      return fail("missing NVE-MANIFEST-V5 in " + sides[i].first);
    if (sides[i].second->manifest != reference)
      return fail("NVE manifest changed between " + sides.front().first +
                  " and " + sides[i].first);
    CheckOutcome records = compare_obligation_multisets(
        sides.front().second->manifest_records,
        sides[i].second->manifest_records, sides.front().first + " manifest",
        sides[i].first + " manifest");
    if (records.status != Status::Proven) return records;
  }
  return pass();
}

std::size_t count_for(const std::map<std::string, std::size_t>& counts,
                      const std::string& key) {
  const auto it = counts.find(key);
  return it == counts.end() ? 0 : it->second;
}

CheckOutcome compare_count_maps(const std::map<std::string, std::size_t>& expected,
                                const std::map<std::string, std::size_t>& actual,
                                const std::string& label) {
  std::set<std::string> keys;
  for (const auto& entry : expected) keys.insert(entry.first);
  for (const auto& entry : actual) keys.insert(entry.first);
  for (const std::string& key : keys) {
    const std::size_t e = count_for(expected, key);
    const std::size_t a = count_for(actual, key);
    if (e != a)
      return fail(label + " for '" + key + "' changed from " +
                  std::to_string(e) + " to " + std::to_string(a));
  }
  return pass();
}

CheckOutcome compare_guard_callees(std::map<std::string, std::size_t> expected,
                                   const std::map<std::string, std::size_t>& actual_mlir,
                                   const std::map<std::string, std::size_t>& actual_llvm,
                                   const std::string& phase) {
  std::map<std::string, std::size_t> to_mlir;
  std::map<std::string, std::size_t> to_llvm;
  auto put = [](std::map<std::string, std::size_t>& map, const std::string& key,
                std::size_t value) {
    if (value != 0) map[key] = value;
  };
  const std::size_t runtime_guards = count_for(expected, "nve.runtime_guard");
  const std::size_t reject_guards = count_for(expected, "nve.reject_guard");
  put(to_mlir, "nrq_nve_guard", runtime_guards);
  put(to_mlir, "nrq_nve_reject_guard", reject_guards);
  put(to_llvm, "nrq_nve_guard", runtime_guards);
  put(to_llvm, "nrq_nve_reject_guard", reject_guards);
  if (!actual_mlir.empty()) {
    CheckOutcome m = compare_count_maps(to_mlir, actual_mlir, phase + " MLIR guard calls");
    if (m.status != Status::Proven) return m;
  }
  if (!actual_llvm.empty()) {
    CheckOutcome l = compare_count_maps(to_llvm, actual_llvm, phase + " LLVM guard calls");
    if (l.status != Status::Proven) return l;
  }
  return pass();
}

std::map<std::string, std::size_t> mlir_guard_callees(
    const ArtifactSummary& mlir) {
  std::map<std::string, std::size_t> out;
  for (const auto& entry : mlir.guard_callee_counts)
    if (entry.second != 0) out[entry.first] = entry.second;
  return out;
}

CheckOutcome check_tir_to_mlir_runtime_guards(const ArtifactSummary& tir,
                                              const ParsedArtifact& mlir) {
  for (const ObligationRecord& rec : tir.obligations) {
    if (!recognized_state(rec.state))
      return unsupported("unknown proof state '" + rec.state + "'");
  }
  std::map<std::string, std::size_t> runtime_obligations;
  for (const ObligationRecord& rec : tir.obligations) {
    if (rec.state == "runtime_enforced") ++runtime_obligations[rec.function];
  }
  CheckOutcome obligation_vs_guards = compare_count_maps(
      runtime_obligations, tir.guard_counts,
      "TIR runtime_enforced obligations vs runtime guard calls");
  if (obligation_vs_guards.status != Status::Proven)
    return obligation_vs_guards;

  std::map<std::string, std::size_t> tir_to_mlir_counts;
  for (const auto& entry : tir.guard_callee_counts) {
    if (entry.second == 0) continue;
    if (entry.first == "nve.runtime_guard")
      tir_to_mlir_counts["nrq_nve_guard"] += entry.second;
    else if (entry.first == "nve.reject_guard")
      tir_to_mlir_counts["nrq_nve_reject_guard"] += entry.second;
    else
      return unsupported("unknown TIR guard callee '" + entry.first + "'");
  }
  for (const auto& side :
       std::vector<std::pair<std::string, const ArtifactSummary*>>{
           {"unlowered MLIR", &mlir.mlir.unlowered},
           {"lowered MLIR", &mlir.mlir.lowered}}) {
    CheckOutcome callees = compare_count_maps(
        tir_to_mlir_counts, mlir_guard_callees(*side.second),
        "TIR guard callees vs " + side.first);
    if (callees.status != Status::Proven) return callees;
    CheckOutcome per_func = compare_count_maps(
        tir.guard_counts, side.second->guard_counts,
        "runtime guard calls per function in " + side.first);
    if (per_func.status != Status::Proven) return per_func;
  }
  return pass();
}

CheckOutcome check_mlir_to_llvm_runtime_guards(const ParsedArtifact& mlir,
                                               const ArtifactSummary& llvm) {
  CheckOutcome callees = compare_count_maps(
      mlir_guard_callees(mlir.mlir.lowered), mlir_guard_callees(llvm),
      "MLIR vs LLVM guard callees");
  if (callees.status != Status::Proven) return callees;
  CheckOutcome per_func = compare_count_maps(
      mlir.mlir.lowered.guard_counts, llvm.guard_counts,
      "guard calls per function from lowered MLIR to LLVM");
  if (per_func.status != Status::Proven) return per_func;
  CheckOutcome unlowered = compare_count_maps(
      mlir_guard_callees(mlir.mlir.unlowered), mlir_guard_callees(llvm),
      "unlowered MLIR vs LLVM guard callees");
  return unlowered;
}

std::vector<std::string> sorted_strings(std::vector<std::string> values) {
  std::sort(values.begin(), values.end());
  return values;
}

CheckOutcome compare_guard_metadata(const std::vector<std::string>& expected,
                                    const std::vector<std::string>& actual,
                                    const std::string& expected_label,
                                    const std::string& actual_label) {
  std::vector<std::string> e = sorted_strings(expected);
  std::vector<std::string> a = sorted_strings(actual);
  if (e == a) return pass();
  std::vector<std::string> missing;
  std::vector<std::string> extra;
  std::size_t i = 0, j = 0;
  while (i < e.size() && j < a.size()) {
    if (e[i] == a[j]) { ++i; ++j; }
    else if (e[i] < a[j]) { missing.push_back(e[i++]); }
    else { extra.push_back(a[j++]); }
  }
  while (i < e.size()) missing.push_back(e[i++]);
  while (j < a.size()) extra.push_back(a[j++]);
  std::string detail = "runtime guard metadata differs between " +
                       expected_label + " and " + actual_label;
  if (!missing.empty()) detail += "; missing: " + join_names(missing);
  if (!extra.empty()) detail += "; unexpected: " + join_names(extra);
  return fail(detail);
}

CheckOutcome check_llvm_optimize_runtime_guards(const ArtifactSummary& raw,
                                                const ArtifactSummary& opt) {
  CheckOutcome callees = compare_count_maps(
      mlir_guard_callees(raw), mlir_guard_callees(opt),
      "LLVM guard callees after optimization");
  if (callees.status != Status::Proven) return callees;
  if (raw.total_guard_calls != opt.total_guard_calls)
    return fail("runtime guard calls changed during optimization from " +
                std::to_string(raw.total_guard_calls) + " to " +
                std::to_string(opt.total_guard_calls));
  return compare_guard_metadata(raw.guard_strings, opt.guard_strings,
                                "pre-optimization LLVM",
                                "post-optimization LLVM");
}

CheckOutcome check_llvm_to_object_runtime_guards(const ArtifactSummary& llvm,
                                                 const ArtifactSummary& object) {
  const std::size_t runtime_calls = count_for(llvm.guard_callee_counts, "nrq_nve_guard");
  const std::size_t reject_calls = count_for(llvm.guard_callee_counts, "nrq_nve_reject_guard");
  const bool has_runtime_symbol = object.undefined_symbols.count("nrq_nve_guard") != 0;
  const bool has_reject_symbol = object.undefined_symbols.count("nrq_nve_reject_guard") != 0;
  if ((runtime_calls > 0) != has_runtime_symbol)
    return fail(std::string("COFF object ") +
                (has_runtime_symbol ? "unexpectedly references" : "lost") +
                " nrq_nve_guard while LLVM has " +
                std::to_string(runtime_calls) + " guard calls");
  if ((reject_calls > 0) != has_reject_symbol)
    return fail(std::string("COFF object ") +
                (has_reject_symbol ? "unexpectedly references" : "lost") +
                " nrq_nve_reject_guard while LLVM has " +
                std::to_string(reject_calls) + " reject guard calls");
  return compare_guard_metadata(llvm.guard_strings, object.guard_markers,
                                "LLVM guard string constants",
                                "COFF object guard metadata");
}

bool contains_bytes(std::string_view bytes, std::string_view needle) {
  return bytes.size() >= needle.size() &&
         bytes.find(needle) != std::string_view::npos;
}

CheckOutcome check_object_to_executable_runtime_guards(
    const ArtifactSummary& object, const ArtifactSummary& executable,
    std::string_view executable_bytes) {
  const bool object_runtime = object.undefined_symbols.count("nrq_nve_guard") != 0;
  const bool object_reject = object.undefined_symbols.count("nrq_nve_reject_guard") != 0;
  if (object_runtime && object.guard_markers.empty())
    return fail("COFF object references nrq_nve_guard but carries no guard metadata");

  std::map<std::string, std::size_t> remaining;
  for (const std::string& marker : executable.guard_markers) ++remaining[marker];
  for (const std::string& marker : object.guard_markers) {
    auto it = remaining.find(marker);
    if (it == remaining.end() || it->second == 0)
      return fail("executable lost runtime guard metadata: " + marker);
    --it->second;
  }
  for (const auto& entry : remaining) {
    if (entry.second == 0) continue;
    if (entry.first != kRuntimeGuardGenericMarker)
      return fail("executable contains guard metadata not present in object: " +
                  entry.first);
  }
  const bool reject_message = contains_bytes(executable_bytes, kRejectMessage);
  if (object_reject != reject_message)
    return fail(std::string("executable ") +
                (reject_message ? "contains" : "lost") +
                " the runtime reject message while COFF object " +
                (object_reject ? "references" : "does not reference") +
                " nrq_nve_reject_guard");
  return pass();
}

CheckOutcome check_module_qualification(const ArtifactSummary& ast,
                                        const ArtifactSummary& tir) {
  if (ast.modules.empty())
    return fail("AST output has no module headers");
  if (ast.entry_module.empty())
    return fail("AST output has no entry module");
  for (const auto& entry : ast.functions) {
    const auto module_it = ast.function_module.find(entry.first);
    if (module_it == ast.function_module.end())
      return fail("AST function '" + entry.first + "' has no module attribution");
    const std::string& module = module_it->second;
    if (module == ast.entry_module) {
      if (entry.first.find('.') != std::string::npos)
        return fail("entry-module function '" + entry.first +
                    "' must not be module-qualified");
    } else {
      const std::string prefix = module + ".";
      if (entry.first.size() <= prefix.size() ||
          entry.first.compare(0, prefix.size(), prefix) != 0)
        return fail("imported function '" + entry.first +
                    "' is not qualified with module '" + module + "'");
    }
    if (!tir.functions.count(entry.first))
      return fail("qualified AST function '" + entry.first + "' missing from TIR");
  }
  for (const auto& entry : tir.functions) {
    const std::string prefix = ast.entry_module + ".";
    if (entry.first.size() > prefix.size() &&
        entry.first.compare(0, prefix.size(), prefix) == 0)
      return fail("entry-module function '" + entry.first +
                  "' was unexpectedly module-qualified in TIR");
  }
  return pass();
}

CheckOutcome check_entry_signature(const FunctionSig& sig,
                                   const std::set<std::string>& structs,
                                   bool ast_style, const std::string& label) {
  NormSig norm;
  std::string error;
  if (!normalize_signature(sig, ast_style, structs, label, norm, error))
    return unsupported(error);
  if (!norm.param_types.empty() || norm.return_type != "i64")
    return fail("entry point 'main' in " + label +
                " is outside the supported subset (expected int main())");
  return pass();
}

CheckOutcome require_main(const ArtifactSummary& summary, bool ast_style,
                          const std::set<std::string>& structs,
                          const std::string& label) {
  const auto it = summary.functions.find("main");
  if (it == summary.functions.end())
    return fail("entry point 'main' missing from " + label);
  return check_entry_signature(it->second, structs, ast_style, label);
}

CheckOutcome compare_internal_calls(const ArtifactSummary& expected,
                                    const ArtifactSummary& actual,
                                    const std::string& expected_label,
                                    const std::string& actual_label) {
  std::set<std::string> function_names = map_keys(expected.functions);
  std::set<std::string> all_names = function_names;
  for (const auto& entry : actual.functions) all_names.insert(entry.first);
  for (const std::string& function : all_names) {
    if (!expected.functions.count(function) || !actual.functions.count(function))
      return fail("function '" + function + "' missing while checking call graph");
    auto internal_edges = [&](const ArtifactSummary& summary) {
      std::map<std::string, std::size_t> counts;
      const auto call_it = summary.calls.find(function);
      if (call_it == summary.calls.end()) return counts;
      for (const std::string& callee : call_it->second) {
        if (function_names.count(callee)) ++counts[callee];
      }
      return counts;
    };
    std::map<std::string, std::size_t> e = internal_edges(expected);
    std::map<std::string, std::size_t> a = internal_edges(actual);
    std::set<std::string> callees;
    for (const auto& entry : e) callees.insert(entry.first);
    for (const auto& entry : a) callees.insert(entry.first);
    for (const std::string& callee : callees) {
      if (count_for(e, callee) != count_for(a, callee)) {
        return fail("internal call edge '" + function + "' -> '" + callee +
                    "' changed from " + std::to_string(count_for(e, callee)) +
                    " in " + expected_label + " to " +
                    std::to_string(count_for(a, callee)) + " in " +
                    actual_label);
      }
    }
  }
  return pass();
}

CheckOutcome check_tir_to_mlir_drop_lowering(const ParsedArtifact& tir,
                                             const ParsedArtifact& mlir,
                                             std::string_view mlir_bytes) {
  if (!tir.summary.has_drop) return pass();
  if (contains_bytes(mlir_bytes, "tir.drop"))
    return fail("residual tir.drop operation survived into MLIR output");
  std::set<std::string> mlir_callees;
  for (const auto& side : {&mlir.mlir.unlowered, &mlir.mlir.lowered}) {
    for (const auto& entry : side->calls)
      for (const std::string& callee : entry.second) mlir_callees.insert(callee);
  }
  auto marker_only_release = [](const std::string& name) {
    if (name.empty()) return true;
    constexpr const char* prefixes[] = {
        "memory.", "aggregate.", "file.", "os.", "io.", "process.",
        "net.", "task.", "text.", "vector.", "map.", "pool.", "__iface_"};
    for (const char* prefix : prefixes) {
      if (name.rfind(prefix, 0) == 0) return true;
    }
    return false;
  };
  for (const std::string& release : tir.summary.drop_release_callees) {
    if (marker_only_release(release)) continue;
    if (!mlir_callees.count(release))
      return fail("TIR drop release callee '" + release +
                  "' has no corresponding call in MLIR");
  }
  return pass();
}

std::set<std::string> public_defined_symbols(const ArtifactSummary& llvm) {
  std::set<std::string> names;
  for (const auto& entry : llvm.functions) {
    const FunctionSig& sig = entry.second;
    if (sig.is_public && !sig.is_internal && !sig.is_extern)
      names.insert(entry.first);
  }
  return names;
}

CheckOutcome check_llvm_optimize_exported(const ArtifactSummary& raw,
                                          const ArtifactSummary& opt) {
  return compare_name_sets(public_defined_symbols(raw),
                           public_defined_symbols(opt),
                           "pre-optimization LLVM",
                           "post-optimization LLVM");
}

CheckOutcome check_llvm_optimize_signatures(const ArtifactSummary& raw,
                                            const ArtifactSummary& opt) {
  if (raw.functions.empty() || opt.functions.empty())
    return fail("optimized LLVM has no functions");
  const std::set<std::string> exported = public_defined_symbols(raw);
  for (const std::string& name : exported) {
    if (!opt.functions.count(name))
      return fail("exported function '" + name +
                  "' disappeared during optimization");
  }
  for (const auto& entry : raw.functions) {
    const auto it = opt.functions.find(entry.first);
    if (it == opt.functions.end()) {
      if (exported.count(entry.first))
        return fail("exported function '" + entry.first +
                    "' missing after optimization");
      continue;
    }
    CheckOutcome outcome = compare_sig_any(
        entry.second, false, {}, "pre-optimization LLVM", it->second, false, {},
        "post-optimization LLVM");
    if (outcome.status != Status::Proven) return outcome;
  }
  for (const auto& entry : opt.functions) {
    if (raw.functions.count(entry.first)) continue;
    if (exported.count(entry.first) == 0) {
      // New internal helpers or cloned functions are allowed by the optimizer;
      // a new exported symbol is caught by exported-symbols.
      continue;
    }
  }
  return pass();
}

CheckOutcome check_llvm_target_abi(const ArtifactSummary& llvm,
                                   const std::string& label,
                                   const ArtifactSummary* input = nullptr) {
  if (llvm.target_triple != kExpectedTriple)
    return fail(label + " target triple is '" + llvm.target_triple +
                "', expected '" + std::string(kExpectedTriple) + "'");
  if (llvm.target_meta_triple != kExpectedTriple)
    return fail(label + " nrqoba.target.triple metadata is '" +
                llvm.target_meta_triple + "', expected '" +
                std::string(kExpectedTriple) + "'");
  // A pre-optimization module may be target-neutral (no declared triple), but
  // when it does declare a target it must already be the target the optimized
  // module claims, otherwise the transformation silently retargeted the code.
  if (input != nullptr) {
    if (!input->target_triple.empty() &&
        input->target_triple != llvm.target_triple)
      return fail("pre-optimization target triple '" + input->target_triple +
                  "' disagrees with post-optimization target triple '" +
                  llvm.target_triple + "'");
    if (!input->target_meta_triple.empty() &&
        input->target_meta_triple != llvm.target_meta_triple)
      return fail(
          "pre-optimization nrqoba.target.triple metadata '" +
          input->target_meta_triple +
          "' disagrees with post-optimization metadata '" +
          llvm.target_meta_triple + "'");
  }
  auto check_ccc = [&](const std::map<std::string, FunctionSig>& map) -> CheckOutcome {
    for (const auto& entry : map) {
      if (entry.second.calling_convention != "ccc")
        return unsupported(label + " function '" + entry.first +
                           "' uses unsupported calling convention '" +
                           entry.second.calling_convention +
                           "' (expected default C calling convention)");
    }
    return pass();
  };
  CheckOutcome defs = check_ccc(llvm.functions);
  if (defs.status != Status::Proven) return defs;
  return check_ccc(llvm.declarations);
}

CheckOutcome check_object_target_abi(const ArtifactSummary& object,
                                     const ArtifactSummary& llvm) {
  CheckOutcome abi = check_llvm_target_abi(llvm, "LLVM input");
  if (abi.status != Status::Proven) return abi;
  if (object.machine != kCoffAmd64)
    return fail("COFF machine is 0x" +
                [&] {
                  std::ostringstream s;
                  s << std::hex << object.machine;
                  return s.str();
                }() + ", expected 0x8664 (x86_64)");
  return pass();
}

CheckOutcome check_executable_target_abi(const ArtifactSummary& object,
                                         const ArtifactSummary& executable) {
  if (object.machine != kCoffAmd64)
    return fail("input COFF machine is not 0x8664 (x86_64)");
  if (executable.machine != kCoffAmd64)
    return fail("PE machine is not 0x8664 (x86_64)");
  return pass();
}

CheckOutcome check_llvm_to_object_symbols(const ArtifactSummary& llvm,
                                          const ArtifactSummary& object) {
  const std::set<std::string> expected = public_defined_symbols(llvm);
  if (expected.empty())
    return fail("LLVM input has no externally defined symbol");
  return compare_name_sets(expected, object.defined_symbols,
                           "LLVM exported definitions",
                           "COFF defined external symbols");
}

CheckOutcome check_llvm_to_object_exported(const ArtifactSummary& llvm,
                                           const ArtifactSummary& object) {
  const std::set<std::string> expected = public_defined_symbols(llvm);
  std::vector<std::string> missing;
  for (const std::string& name : expected)
    if (!object.defined_symbols.count(name)) missing.push_back(name);
  if (!missing.empty())
    return fail("COFF object lost exported symbol(s): [" + join_names(missing) + "]");
  return pass();
}

CheckOutcome run_check(CheckKind kind, TransformationKind trans,
                       const ParsedArtifact& in, const ParsedArtifact& out,
                       std::string_view in_bytes, std::string_view out_bytes) {
  (void)in_bytes;
  switch (kind) {
  case CheckKind::FunctionInventory:
    if (trans == TransformationKind::AstToTir)
      return compare_function_inventories(in.summary.functions,
                                          out.summary.functions, "AST", "TIR");
    if (trans == TransformationKind::TirToMlir) {
      CheckOutcome u = compare_function_inventories(
          in.summary.functions, out.mlir.unlowered.functions, "TIR",
          "unlowered MLIR");
      if (u.status != Status::Proven) return u;
      return compare_function_inventories(in.summary.functions,
                                          out.mlir.lowered.functions, "TIR",
                                          "lowered MLIR");
    }
    if (trans == TransformationKind::MlirToLlvmRaw)
      return compare_function_inventories(in.mlir.lowered.functions,
                                          out.summary.functions, "lowered MLIR",
                                          "LLVM raw");
    return unsupported("function-inventory check is not defined for this transformation");

  case CheckKind::SignaturePreservation:
    if (trans == TransformationKind::AstToTir) {
      const std::set<std::string> empty;
      return compare_signature_maps(in.summary.functions, true,
                                    in.summary.struct_names, "AST",
                                    out.summary.functions, false, empty, "TIR");
    }
    if (trans == TransformationKind::TirToMlir) {
      const std::set<std::string> empty;
      CheckOutcome u = compare_signature_maps(
          in.summary.functions, false, empty, "TIR",
          out.mlir.unlowered.functions, false, empty, "unlowered MLIR");
      if (u.status != Status::Proven) return u;
      return compare_signature_maps(in.summary.functions, false, empty, "TIR",
                                    out.mlir.lowered.functions, false, empty,
                                    "lowered MLIR");
    }
    if (trans == TransformationKind::MlirToLlvmRaw) {
      const std::set<std::string> empty;
      return compare_signature_maps(in.mlir.lowered.functions, false, empty,
                                    "lowered MLIR", out.summary.functions, false,
                                    empty, "LLVM raw");
    }
    if (trans == TransformationKind::LlvmOptimize)
      return check_llvm_optimize_signatures(in.summary, out.summary);
    return unsupported("signature-preservation check is not defined for this transformation");

  case CheckKind::VerificationObligations:
    if (trans == TransformationKind::AstToTir)
      return check_ast_to_tir_obligations(in.summary, out.summary);
    if (trans == TransformationKind::TirToMlir)
      return check_tir_to_mlir_obligations(in.summary, out);
    if (trans == TransformationKind::MlirToLlvmRaw)
      return check_mlir_to_llvm_obligations(in, out.summary);
    return unsupported("verification-obligations check is not defined for this transformation");

  case CheckKind::ModuleQualification:
    if (trans == TransformationKind::AstToTir)
      return check_module_qualification(in.summary, out.summary);
    return unsupported("module-qualification check is not defined for this transformation");

  case CheckKind::EntryPoint:
    if (trans == TransformationKind::AstToTir) {
      if (in.summary.entry_module.empty())
        return fail("AST output has no entry module");
      CheckOutcome a = require_main(in.summary, true, in.summary.struct_names, "AST");
      if (a.status != Status::Proven) return a;
      return require_main(out.summary, false, {}, "TIR");
    }
    if (trans == TransformationKind::TirToMlir) {
      CheckOutcome t = require_main(in.summary, false, {}, "TIR");
      if (t.status != Status::Proven) return t;
      CheckOutcome u = require_main(out.mlir.unlowered, false, {},
                                    "unlowered MLIR");
      if (u.status != Status::Proven) return u;
      return require_main(out.mlir.lowered, false, {}, "lowered MLIR");
    }
    if (trans == TransformationKind::MlirToLlvmRaw) {
      CheckOutcome m = require_main(in.mlir.lowered, false, {},
                                    "lowered MLIR");
      if (m.status != Status::Proven) return m;
      return require_main(out.summary, false, {}, "LLVM raw");
    }
    if (trans == TransformationKind::LlvmOptimize) {
      CheckOutcome r = require_main(in.summary, false, {},
                                    "pre-optimization LLVM");
      if (r.status != Status::Proven) return r;
      return require_main(out.summary, false, {}, "post-optimization LLVM");
    }
    if (trans == TransformationKind::ObjectToExecutable) {
      if (!in.summary.defined_symbols.count("main"))
        return fail("COFF object does not define external symbol 'main'");
      if (!out.summary.pe_entry_in_executable)
        return fail("PE entry point is not inside an executable section");
      return pass();
    }
    return unsupported("entry-point check is not defined for this transformation");

  case CheckKind::RuntimeGuards:
    if (trans == TransformationKind::TirToMlir)
      return check_tir_to_mlir_runtime_guards(in.summary, out);
    if (trans == TransformationKind::MlirToLlvmRaw)
      return check_mlir_to_llvm_runtime_guards(in, out.summary);
    if (trans == TransformationKind::LlvmOptimize)
      return check_llvm_optimize_runtime_guards(in.summary, out.summary);
    if (trans == TransformationKind::LlvmToObject)
      return check_llvm_to_object_runtime_guards(in.summary, out.summary);
    if (trans == TransformationKind::ObjectToExecutable)
      return check_object_to_executable_runtime_guards(in.summary, out.summary,
                                                       out_bytes);
    return unsupported("runtime-guards check is not defined for this transformation");

  case CheckKind::ManifestIntegrity:
    if (trans == TransformationKind::TirToMlir)
      return check_manifest_integrity(
          {{"unlowered MLIR", &out.mlir.unlowered},
           {"lowered MLIR", &out.mlir.lowered}});
    if (trans == TransformationKind::MlirToLlvmRaw)
      return check_manifest_integrity(
          {{"unlowered MLIR", &in.mlir.unlowered},
           {"lowered MLIR", &in.mlir.lowered},
           {"LLVM raw", &out.summary}});
    if (trans == TransformationKind::LlvmOptimize)
      return check_manifest_integrity(
          {{"pre-optimization LLVM", &in.summary},
           {"post-optimization LLVM", &out.summary}});
    return unsupported("manifest-integrity check is not defined for this transformation");

  case CheckKind::CallGraphPreservation:
    if (trans == TransformationKind::TirToMlir) {
      CheckOutcome u = compare_internal_calls(
          in.summary, out.mlir.unlowered, "TIR", "unlowered MLIR");
      if (u.status != Status::Proven) return u;
      return compare_internal_calls(in.summary, out.mlir.lowered, "TIR",
                                    "lowered MLIR");
    }
    if (trans == TransformationKind::MlirToLlvmRaw)
      return compare_internal_calls(in.mlir.lowered, out.summary,
                                    "lowered MLIR", "LLVM raw");
    return unsupported("call-graph-preservation check is not defined for this transformation");

  case CheckKind::DropLowering:
    if (trans == TransformationKind::TirToMlir)
      return check_tir_to_mlir_drop_lowering(in, out, out_bytes);
    return unsupported("drop-lowering check is not defined for this transformation");

  case CheckKind::ExportedSymbols:
    if (trans == TransformationKind::LlvmOptimize)
      return check_llvm_optimize_exported(in.summary, out.summary);
    if (trans == TransformationKind::LlvmToObject)
      return check_llvm_to_object_exported(in.summary, out.summary);
    return unsupported("exported-symbols check is not defined for this transformation");

  case CheckKind::TargetAbi:
    if (trans == TransformationKind::LlvmOptimize)
      return check_llvm_target_abi(out.summary, "post-optimization LLVM",
                                   &in.summary);
    if (trans == TransformationKind::LlvmToObject)
      return check_object_target_abi(out.summary, in.summary);
    if (trans == TransformationKind::ObjectToExecutable)
      return check_executable_target_abi(in.summary, out.summary);
    return unsupported("target-abi check is not defined for this transformation");

  case CheckKind::ObjectSymbols:
    if (trans == TransformationKind::LlvmToObject)
      return check_llvm_to_object_symbols(in.summary, out.summary);
    return unsupported("object-symbols check is not defined for this transformation");

  case CheckKind::ExecutableStructure:
    if (trans == TransformationKind::ObjectToExecutable) {
      if (!out.summary.pe_entry_in_executable)
        return fail("PE32+ executable has no entry point in an executable section");
      return pass();
    }
    return unsupported("executable-structure check is not defined for this transformation");
  }
  return unsupported("unknown mandatory check");
}

std::string descriptor_text(const ArtifactDescriptor& desc) {
  return std::string(artifact_kind_name(desc.kind)) + ":" + desc.sha256 + ":" +
         std::to_string(desc.size);
}

struct VerifyShared {
  const TVLimits* limits = nullptr;
  const std::map<std::string, std::string_view>* payloads = nullptr;
  const std::map<std::string, std::string_view>* dep_bundles = nullptr;
  std::vector<std::string> used_dependencies;
  std::vector<std::string> unresolved;
  std::map<std::string, Status> cache_status;
  std::map<std::string, std::string> cache_detail;
  std::map<std::string, TVBundle> cache_bundle;
  std::size_t nodes_verified = 0;
};

struct NodeResult {
  Status status = Status::Proven;
  std::string detail;
  TVBundle bundle;
  bool has_bundle = false;
};

void fill_failed_checks(TVReport* report, TransformationKind trans,
                        const std::string& detail, Status status) {
  if (!report) return;
  report->checks.clear();
  for (CheckKind check : mandatory_checks(trans)) {
    TVCheckResult result;
    result.kind = check;
    result.passed = false;
    result.detail = status_prefix(status) + detail;
    report->checks.push_back(std::move(result));
  }
}

NodeResult verify_node(std::string_view bundle_bytes, const std::string& self_sha,
                       std::size_t depth, bool top, TVReport* report,
                       VerifyShared& shared) {
  NodeResult result;
  if (depth > shared.limits->max_dependency_depth) {
    result.status = Status::ResourceLimit;
    result.detail = "dependency depth exceeds max_dependency_depth";
    return result;
  }
  if (shared.nodes_verified >= shared.limits->max_dependencies + 1) {
    result.status = Status::ResourceLimit;
    result.detail = "dependency verification count exceeds max_dependencies";
    return result;
  }
  ++shared.nodes_verified;

  if (!top) {
    const auto cached = shared.cache_status.find(self_sha);
    if (cached != shared.cache_status.end()) {
      result.status = cached->second;
      result.detail = shared.cache_detail[self_sha];
      const auto bundle_it = shared.cache_bundle.find(self_sha);
      if (bundle_it != shared.cache_bundle.end()) {
        result.bundle = bundle_it->second;
        result.has_bundle = true;
      }
      return result;
    }
  }

  TVBundle bundle;
  std::string parse_error;
  Status parse_status =
      deserialize_bundle(bundle_bytes, bundle, *shared.limits, parse_error);
  if (parse_status != Status::Proven) {
    result.status = parse_status;
    result.detail = parse_error;
    if (!top) {
      shared.cache_status[self_sha] = parse_status;
      shared.cache_detail[self_sha] = parse_error;
    }
    return result;
  }
  result.bundle = bundle;
  result.has_bundle = true;

  if (report) {
    report->transformation = std::string(transformation_name(bundle.transformation));
    report->spec_id = bundle.spec_id;
    report->spec_sha256 = bundle.spec_sha256;
    report->input = bundle.input;
    report->output = bundle.output;
    report->producer_kind = bundle.producer_kind;
    report->generator_trusted = false;
  }

  auto missing_artifact = [&](const ArtifactDescriptor& desc) {
    shared.unresolved.push_back("artifact:" + desc.sha256);
  };

  auto get_artifact = [&](const ArtifactDescriptor& desc,
                          std::string_view& out) -> Status {
    if (desc.size > shared.limits->max_artifact_bytes) {
      result.detail = "declared artifact size exceeds max_artifact_bytes";
      return Status::ResourceLimit;
    }
    const auto it = shared.payloads->find(desc.sha256);
    if (it == shared.payloads->end()) {
      missing_artifact(desc);
      result.detail = "missing artifact " + descriptor_text(desc);
      return Status::Unproven;
    }
    if (it->second.size() != desc.size) {
      result.detail = "artifact size mismatch for " + descriptor_text(desc) +
                      " (supplied " + std::to_string(it->second.size()) +
                      " bytes)";
      return Status::InvalidCertificate;
    }
    out = it->second;
    return Status::Proven;
  };

  std::string_view in_bytes;
  std::string_view out_bytes;
  Status input_status = get_artifact(bundle.input, in_bytes);
  Status output_status = get_artifact(bundle.output, out_bytes);
  Status artifact_status = Status::Proven;
  merge_status(artifact_status, input_status);
  merge_status(artifact_status, output_status);
  if (artifact_status != Status::Proven) {
    if (artifact_status == Status::ResourceLimit) {
      fill_failed_checks(report, bundle.transformation, result.detail,
                         artifact_status);
    } else {
      fill_failed_checks(report, bundle.transformation, result.detail,
                         artifact_status);
    }
    result.status = artifact_status;
    if (!top) {
      shared.cache_status[self_sha] = result.status;
      shared.cache_detail[self_sha] = result.detail;
      shared.cache_bundle[self_sha] = bundle;
    }
    return result;
  }

  ParsedArtifact in_parsed;
  ParsedArtifact out_parsed;
  parse_artifact(bundle.input.kind, in_bytes, *shared.limits, in_parsed);
  parse_artifact(bundle.output.kind, out_bytes, *shared.limits, out_parsed);

  Status parse_status_combined = Status::Proven;
  std::string parse_detail;
  auto consider_parsed = [&](const ParsedArtifact& parsed,
                             const std::string& label) {
    if (parsed.resource_limit) {
      merge_status(parse_status_combined, Status::ResourceLimit);
      append_detail(parse_detail, label + ": " +
                                     (parsed.error.empty() ? "resource limit" : parsed.error));
    } else if (!parsed.well_formed) {
      merge_status(parse_status_combined, Status::Disproven);
      append_detail(parse_detail, label + " malformed: " +
                                     (parsed.error.empty() ? "parser rejected output" : parsed.error));
    } else if (!parsed.supported) {
      merge_status(parse_status_combined, Status::Unsupported);
      append_detail(parse_detail, label + " unsupported: " +
                                     (parsed.error.empty() ? "construct outside modeled subset" : parsed.error));
    }
  };
  consider_parsed(in_parsed, std::string(artifact_kind_name(bundle.input.kind)));
  consider_parsed(out_parsed, std::string(artifact_kind_name(bundle.output.kind)));
  if (parse_status_combined != Status::Proven) {
    fill_failed_checks(report, bundle.transformation, parse_detail,
                       parse_status_combined);
    result.status = parse_status_combined;
    result.detail = parse_detail;
    if (!top) {
      shared.cache_status[self_sha] = result.status;
      shared.cache_detail[self_sha] = result.detail;
      shared.cache_bundle[self_sha] = bundle;
    }
    return result;
  }

  Status combined = Status::Proven;
  std::string failure_detail;
  std::vector<TVCheckResult> results;
  const std::vector<CheckKind> checks = mandatory_checks(bundle.transformation);
  for (CheckKind check : checks) {
    CheckOutcome outcome = run_check(check, bundle.transformation, in_parsed,
                                     out_parsed, in_bytes, out_bytes);
    merge_status(combined, outcome.status);
    TVCheckResult check_result;
    check_result.kind = check;
    check_result.passed = outcome.status == Status::Proven;
    check_result.detail = outcome.status == Status::Proven
                              ? std::string()
                              : status_prefix(outcome.status) + outcome.detail;
    if (!check_result.passed) {
      append_detail(failure_detail,
                    std::string(check_kind_name(check)) + ": " + check_result.detail);
    }
    results.push_back(std::move(check_result));
  }
  if (report) report->checks = results;

  // Recursively validate predecessor evidence bundles and their chain links.
  for (const std::string& dep_sha : bundle.dependencies) {
    if (dep_sha == self_sha) {
      merge_status(combined, Status::InvalidCertificate);
      append_detail(failure_detail,
                    "bundle lists itself as a dependency: " + dep_sha);
      continue;
    }
    const auto dep_it = shared.dep_bundles->find(dep_sha);
    if (dep_it == shared.dep_bundles->end()) {
      shared.unresolved.push_back("dependency:" + dep_sha);
      merge_status(combined, Status::Unproven);
      append_detail(failure_detail,
                    "missing dependency bundle: " + dep_sha);
      continue;
    }
    shared.used_dependencies.push_back(dep_sha);
    NodeResult child = verify_node(dep_it->second, dep_sha, depth + 1, false,
                                   nullptr, shared);
    if (child.status == Status::Proven) {
      if (!child.has_bundle ||
          !(child.bundle.output == bundle.input)) {
        merge_status(combined, Status::InvalidCertificate);
        append_detail(failure_detail,
                      "dependency " + dep_sha +
                          " output does not match this bundle's input");
      }
    } else {
      merge_status(combined, child.status);
      append_detail(failure_detail, "dependency " + dep_sha + ": " +
                                        std::string(proof::proof_status_name(child.status)) +
                                        (child.detail.empty() ? "" : " - " + child.detail));
    }
  }

  result.status = combined;
  result.detail = failure_detail;
  if (report) report->detail = failure_detail;
  if (!top) {
    shared.cache_status[self_sha] = result.status;
    shared.cache_detail[self_sha] = result.detail;
    shared.cache_bundle[self_sha] = bundle;
  }
  return result;
}

}  // namespace

TVReport check_evidence(const TVCheckRequest& request) {
  TVReport report;
  report.status = Status::Unproven;
  report.tcb_components = tcb_components();
  report.generator_trusted = false;
  const TVLimits& limits = request.limits;

  if (request.bundle_bytes.size() > limits.max_bundle_bytes) {
    report.status = Status::ResourceLimit;
    report.detail = "top bundle exceeds max_bundle_bytes";
    return report;
  }

  // Validate supplied artifact payload bindings before any bundle-driven work.
  if (request.artifacts.size() > limits.max_artifacts) {
    report.status = Status::ResourceLimit;
    report.detail = "supplied artifact count exceeds max_artifacts";
    return report;
  }
  std::map<std::string, std::string_view> payloads;
  for (const TVArtifactInput& input : request.artifacts) {
    if (input.bytes.size() > limits.max_artifact_bytes) {
      report.status = Status::ResourceLimit;
      report.detail = "supplied artifact exceeds max_artifact_bytes";
      return report;
    }
    const std::string actual = proof::sha256_hex(input.bytes);
    if (!input.claimed_sha256.empty()) {
      if (!is_sha256_hex(input.claimed_sha256)) {
        report.status = Status::InvalidCertificate;
        report.detail = "malformed claimed artifact digest";
        return report;
      }
      if (!proof::constant_time_equal(actual, input.claimed_sha256)) {
        report.status = Status::InvalidCertificate;
        report.detail = "supplied artifact digest mismatch (claimed " +
                        input.claimed_sha256 + ", actual " + actual + ")";
        return report;
      }
    }
    const auto existing = payloads.find(actual);
    if (existing != payloads.end() && existing->second != std::string_view(input.bytes)) {
      report.status = Status::InvalidCertificate;
      report.detail = "conflicting artifact payloads for digest " + actual;
      return report;
    }
    payloads[actual] = input.bytes;
  }

  if (request.dependency_bundles.size() > limits.max_dependencies) {
    report.status = Status::ResourceLimit;
    report.detail = "supplied dependency bundle count exceeds max_dependencies";
    return report;
  }
  std::map<std::string, std::string_view> dep_bundles;
  for (const std::string& bytes : request.dependency_bundles) {
    if (bytes.size() > limits.max_bundle_bytes) {
      report.status = Status::ResourceLimit;
      report.detail = "dependency bundle exceeds max_bundle_bytes";
      return report;
    }
    const std::string digest = proof::sha256_hex(bytes);
    const auto existing = dep_bundles.find(digest);
    if (existing != dep_bundles.end() &&
        existing->second != std::string_view(bytes)) {
      report.status = Status::InvalidCertificate;
      report.detail = "conflicting dependency bundles for digest " + digest;
      return report;
    }
    dep_bundles[digest] = bytes;
  }

  VerifyShared shared;
  shared.limits = &limits;
  shared.payloads = &payloads;
  shared.dep_bundles = &dep_bundles;
  const std::string top_sha = proof::sha256_hex(request.bundle_bytes);
  NodeResult top = verify_node(request.bundle_bytes, top_sha, 0, true,
                               &report, shared);
  report.status = top.status;
  report.detail = top.detail;
  report.generator_trusted = false;
  report.tcb_components = tcb_components();
  report.dependencies_used = sorted_strings(shared.used_dependencies);
  report.dependencies_used.erase(
      std::unique(report.dependencies_used.begin(), report.dependencies_used.end()),
      report.dependencies_used.end());
  report.unresolved = sorted_strings(shared.unresolved);
  report.unresolved.erase(
      std::unique(report.unresolved.begin(), report.unresolved.end()),
      report.unresolved.end());
  return report;
}

}  // namespace nirq::nve::tv
