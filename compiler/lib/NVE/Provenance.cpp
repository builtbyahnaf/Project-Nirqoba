#include "nirqoba/NVE/Provenance.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace nirq {

namespace nve {

namespace {

constexpr std::size_t kSecretDisclosureIndex = 17;
static_assert(kContextCount == kSecretDisclosureIndex + 1,
              "secret disclosure context index must track kContextCount");

constexpr std::uint64_t bit_for(std::size_t index) {
  return index < 64 ? (1ULL << index) : 0ULL;
}

std::uint64_t bits_of(std::uint64_t mask) { return mask; }

std::string join_names(const std::vector<std::string>& parts,
                       const std::string& sep) {
  std::string out;
  for (const std::string& part : parts) {
    if (part.empty()) continue;
    if (!out.empty()) out += sep;
    out += part;
  }
  return out;
}

std::string context_name(ContextMask ctx) {
  if (ctx == Context::SqlSyntax) return "SQL syntax";
  if (ctx == Context::SqlIdentifier) return "SQL identifier";
  if (ctx == Context::SqlValue) return "SQL value";
  if (ctx == Context::HtmlText) return "HTML text";
  if (ctx == Context::HtmlAttribute) return "HTML attribute";
  if (ctx == Context::JavaScript) return "JavaScript";
  if (ctx == Context::ShellArgument) return "shell argument";
  if (ctx == Context::ProcessProgram) return "process program";
  if (ctx == Context::FilesystemPath) return "filesystem path";
  if (ctx == Context::NetworkDestination) return "network destination";
  if (ctx == Context::NetworkQuery) return "network query";
  if (ctx == Context::Deserialization) return "deserialization";
  if (ctx == Context::DynamicCode) return "dynamic code";
  if (ctx == Context::AuthBoundary) return "authentication boundary";
  if (ctx == Context::MemoryIndex) return "memory index";
  if (ctx == Context::NetworkPath) return "network path";
  if (ctx == Context::ResourceBudget) return "resource budget";
  if (ctx == Context::SecretDisclosure) return "explicit secret disclosure clearance";
  return "sensitive context";
}

std::vector<std::string> context_names(ContextMask mask) {
  std::vector<std::string> names;
  for (int i = 0; i < static_cast<int>(kContextCount); ++i) {
    const ContextMask bit = 1u << i;
    if ((mask & bit) != 0) names.push_back(context_name(bit));
  }
  return names;
}

std::string contexts_to_string(ContextMask mask) {
  std::vector<std::string> names = context_names(mask);
  if (names.empty()) return "sensitive context";
  if (names.size() == 1) return names[0];
  return join_names(names, " or ");
}

std::string origins_to_string(OriginMask mask) {
  static const std::pair<OriginMask, const char*> names[] = {
      {Origin::Constant, "constant"},
      {Origin::UserInput, "user input"},
      {Origin::NetworkInput, "network input"},
      {Origin::FilesystemInput, "filesystem input"},
      {Origin::DatabaseResult, "database result"},
      {Origin::Environment, "environment"},
      {Origin::ExternalLibrary, "external library"},
      {Origin::Ffi, "FFI"},
      {Origin::Secret, "secret"},
      {Origin::SerializedData, "serialized data"},
      {Origin::ProcessOutput, "process output"},
      {Origin::Unknown, "unknown"},
  };
  std::vector<std::string> parts;
  const OriginMask meaningful = mask & ~Origin::Constant;
  const OriginMask shown = meaningful != 0 ? meaningful : (mask & Origin::All);
  for (const auto& entry : names) {
    if ((shown & entry.first) != 0) parts.push_back(entry.second);
  }
  if (parts.empty()) return "untrusted input";
  return join_names(parts, ", ");
}

std::string build_trace(const Provenance& p) {
  if (p.trace.empty()) return "value";
  return p.trace;
}

std::string append_trace(const std::string& trace, const std::string& step) {
  if (step.empty()) return trace;
  if (trace.empty()) return step;
  if (trace == step) return trace;
  if (trace.size() + step.size() + 3 > 150) return "multiple transformations";
  return trace + " + " + step;
}

std::string merge_traces(const std::string& a, const std::string& b) {
  if (a.empty()) return b;
  if (b.empty()) return a;
  if (a == b) return a;
  if (a.find(b) != std::string::npos) return a;
  if (b.find(a) != std::string::npos) return b;
  if (a.size() + b.size() + 3 > 150) return "multiple transformations";
  return a + " + " + b;
}

Requirement normalize_requirement(Requirement r) {
  if (!r.unconditional && !r.unsatisfiable && r.safe_reqs == 0 &&
      r.trusted_reqs == 0) {
    r.unconditional = true;
  }
  return r;
}

Requirement and_req(const Requirement& a_in, const Requirement& b_in) {
  Requirement a = normalize_requirement(a_in);
  Requirement b = normalize_requirement(b_in);
  if (a.unconditional) return b;
  if (b.unconditional) return a;
  if (a.unsatisfiable || b.unsatisfiable) {
    return Requirement::unsatisfiable_req();
  }
  Requirement out;
  out.unconditional = false;
  out.unsatisfiable = false;
  out.safe_reqs = a.safe_reqs | b.safe_reqs;
  out.trusted_reqs = a.trusted_reqs | b.trusted_reqs;
  return normalize_requirement(out);
}

Requirement or_req_alternatives(const Requirement& a, const Requirement& b) {
  // Not used as a requirement operation: sink alternatives are evaluated
  // separately. Kept here for completeness of the algebra only if needed.
  (void)a;
  (void)b;
  return Requirement::unsatisfiable_req();
}

TrustFormula trust_and(const TrustFormula& a, const TrustFormula& b) {
  if (a.kind == TrustFormula::Kind::Impossible ||
      b.kind == TrustFormula::Kind::Impossible) {
    return TrustFormula::impossible();
  }
  if (a.kind == TrustFormula::Kind::Params &&
      b.kind == TrustFormula::Kind::Params) {
    return TrustFormula::from_params(a.params | b.params);
  }
  if (a.kind == TrustFormula::Kind::Params) return a;
  if (b.kind == TrustFormula::Kind::Params) return b;
  return TrustFormula::always();
}

Requirement trust_to_req(const TrustFormula& trust) {
  switch (trust.kind) {
    case TrustFormula::Kind::Always:
      return Requirement::unconditional_req();
    case TrustFormula::Kind::Impossible:
      return Requirement::unsatisfiable_req();
    case TrustFormula::Kind::Params:
      return normalize_requirement(Requirement::trusted_from(trust.params));
  }
  return Requirement::unsatisfiable_req();
}

Provenance join_provenance(const Provenance& a, const Provenance& b);

void join_into(Provenance& into, const Provenance& other) {
  into = join_provenance(into, other);
}

Provenance make_constant_value(const std::string& what) {
  Provenance p;
  p.origins = Origin::Constant;
  p.origin_deps = 0;
  p.trust = TrustFormula::always();
  for (Requirement& req : p.reqs) req = Requirement::unconditional_req();
  p.unknown = false;
  p.sensitive = false;
  p.trace = what.empty() ? "constant" : what;
  return p;
}

Provenance make_source_value(OriginMask origin, const std::string& what) {
  Provenance p;
  p.origins = origin;
  p.origin_deps = 0;
  p.trust = TrustFormula::impossible();
  for (Requirement& req : p.reqs) req = Requirement::unsatisfiable_req();
  p.unknown = origin == Origin::Unknown;
  p.sensitive = (origin & (Origin::Secret | Origin::DatabaseResult |
                           Origin::UserInput | Origin::NetworkInput)) != 0;
  p.trace = what.empty() ? origins_to_string(origin) : what;
  return p;
}

Provenance make_unknown_value(const std::string& what) {
  Provenance p = make_source_value(Origin::Unknown, what);
  p.unknown = true;
  return p;
}

std::optional<Provenance> find_field(const Provenance& p,
                                     const std::string& key) {
  for (const auto& field : p.fields) {
    if (field.first == key) return field.second;
  }
  return std::nullopt;
}

void set_field(Provenance& p, const std::string& key, Provenance value) {
  for (auto& field : p.fields) {
    if (field.first == key) {
      field.second = std::move(value);
      return;
    }
  }
  p.fields.emplace_back(key, std::move(value));
}

// ------------------------------------------------- capability token algebra (8.3)

std::vector<std::string> capability_intersect(
    const std::vector<std::string>& a, const std::vector<std::string>& b) {
  std::vector<std::string> out;
  for (const std::string& name : a) {
    if (std::find(b.begin(), b.end(), name) != b.end() &&
        std::find(out.begin(), out.end(), name) == out.end()) {
      out.push_back(name);
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

bool capability_contains(const std::vector<std::string>& set,
                         const std::string& name) {
  return std::find(set.begin(), set.end(), name) != set.end();
}

std::string join_capability_names(const std::vector<std::string>& set) {
  if (set.empty()) return "none";
  std::string out;
  for (const std::string& name : set) {
    if (!out.empty()) out += ", ";
    out += name;
  }
  return out;
}

std::string capability_recommendation(const std::string& capability) {
  return "Supply a capability token acquired for \"" + capability +
         "\" (capability.acquire(\"" + capability +
         "\")) or add @requires(\"" + capability +
         "\") to the function and @capability(\"" + capability +
         "\") to its module so the authority is explicit.";
}

std::string capability_suggestion(const std::string& capability) {
  return "@requires(\"" + capability + "\") ...;  // or use " +
         "capability.use(capability.acquire(\"" + capability + "\"), \"" +
         capability + "\")";
}

// Control-flow join of capability authority: guaranteed names are the
// intersection of both reaching paths; parameter dependencies are unioned; a
// token joined with a non-token or unknown value has unknown authority.
void join_capability(const Provenance& a, const Provenance& b,
                     Provenance& out) {
  const std::uint64_t deps =
      a.capability_param_deps | b.capability_param_deps;
  if (a.capability_unknown || b.capability_unknown) {
    out.capability_token = a.capability_token || b.capability_token;
    out.capability_unknown = out.capability_token;
    out.capability_param_deps = deps;
    out.capabilities.clear();
  } else if (a.capability_token && b.capability_token) {
    out.capability_token = true;
    out.capability_unknown = false;
    out.capability_param_deps = deps;
    out.capabilities = capability_intersect(a.capabilities, b.capabilities);
  } else if (a.capability_token || b.capability_token) {
    out.capability_token = true;
    out.capability_unknown = true;
    out.capability_param_deps = deps;
    out.capabilities.clear();
  } else {
    out.capability_token = false;
    out.capability_unknown = false;
    out.capability_param_deps = 0;
    out.capabilities.clear();
  }
}

Provenance transform_value(const Provenance& input, const std::string& what) {
  Provenance out = input;
  for (std::size_t i = 0; i < kContextCount; ++i) {
    out.reqs[i] = and_req(input.reqs[i], trust_to_req(input.trust));
  }
  out.trace = append_trace(input.trace, what);
  out.fields.clear();
  out.targets.clear();
  return out;
}

Provenance concat_values(const std::vector<Provenance>& values,
                         const std::string& what, bool add_trust_req) {
  if (values.empty()) return make_constant_value(what);
  Provenance out;
  out.origins = 0;
  out.origin_deps = 0;
  out.trust = TrustFormula::always();
  for (Requirement& req : out.reqs) req = Requirement::unconditional_req();
  out.unknown = false;
  out.sensitive = false;
  std::string trace;
  // Aggregate/container construction carries authority with the value. The
  // aggregate-level guaranteed set is the intersection of the authority sets
  // of the token parts (a capability is guaranteed only if every token part
  // carries it); field-sensitive extraction still reads the selected field's
  // exact authority, and control-flow joins use join_capability().
  bool capability_seen = false;
  std::uint64_t capability_deps = 0;
  std::vector<std::string> capability_names;
  bool capability_unknown = false;
  for (const Provenance& value : values) {
    if (value.capability_token) {
      if (!capability_seen) {
        capability_names = value.capabilities;
        capability_seen = true;
      } else {
        capability_names =
            capability_intersect(capability_names, value.capabilities);
      }
      capability_deps |= value.capability_param_deps;
      if (value.capability_unknown) capability_unknown = true;
    }
    out.origins |= value.origins;
    out.origin_deps |= value.origin_deps;
    out.trust = trust_and(out.trust, value.trust);
    for (std::size_t i = 0; i < kContextCount; ++i) {
      out.reqs[i] = and_req(out.reqs[i], value.reqs[i]);
      if (add_trust_req) {
        out.reqs[i] = and_req(out.reqs[i], trust_to_req(value.trust));
      }
    }
    out.unknown = out.unknown || value.unknown;
    out.sensitive = out.sensitive || value.sensitive;
    for (int target : value.targets) {
      if (std::find(out.targets.begin(), out.targets.end(), target) ==
          out.targets.end()) {
        out.targets.push_back(target);
      }
    }
    trace = merge_traces(trace, value.trace);
  }
  if ((out.origins & ~Origin::Constant) == 0) out.origins = Origin::Constant;
  if (capability_seen) {
    out.capability_token = true;
    out.capability_unknown = capability_unknown;
    out.capability_param_deps = capability_deps;
    out.capabilities = std::move(capability_names);
  }
  out.trace = append_trace(trace, what);
  return out;
}

Provenance sanitize_value(const Provenance& input, ContextMask ctx,
                          const std::string& name) {
  Provenance out = input;
  for (std::size_t i = 0; i < kContextCount; ++i) {
    // Context-specific sanitization never declassifies an explicitly
    // classified secret. Only secret.declassify releases SecretDisclosure.
    if (i == kSecretDisclosureIndex) {
      out.reqs[i] = input.reqs[i];
      continue;
    }
    if (i < 32 && (ctx & (1u << i)) != 0) {
      out.reqs[i] = Requirement::unconditional_req();
    } else {
      out.reqs[i] = normalize_requirement(trust_to_req(input.trust));
    }
  }
  out.trust = input.trust;
  out.trace = append_trace(input.trace, name);
  out.fields.clear();
  out.targets.clear();
  return out;
}

// Explicit secret classification is an analysis fact, not runtime metadata.
// Mark the value, nested aggregate fields and every reachable nested value so
// aggregate copies and field extraction cannot silently drop classification.
Provenance mark_secret_value(Provenance value) {
  value.origins &= ~Origin::Constant;
  value.origins |= Origin::Secret;
  value.sensitive = true;
  value.trace = append_trace(value.trace, "explicit secret classification");
  value.reqs[kSecretDisclosureIndex] = Requirement::unsatisfiable_req();
  for (auto& field : value.fields) {
    field.second = mark_secret_value(std::move(field.second));
  }
  return value;
}

// Explicit declassification releases only secret classification. Independent
// untrusted-input origins and their per-context requirements remain intact.
Provenance clear_secret_value(Provenance value) {
  value.origins &= ~Origin::Secret;
  if ((value.origins & ~Origin::Constant) == 0 && value.origin_deps == 0) {
    value.origins = Origin::Constant;
  }
  value.sensitive = (value.origins & (Origin::DatabaseResult |
                                      Origin::UserInput |
                                      Origin::NetworkInput)) != 0;
  value.reqs[kSecretDisclosureIndex] = Requirement::unconditional_req();
  for (auto& field : value.fields) {
    field.second = clear_secret_value(std::move(field.second));
  }
  return value;
}

bool is_secret_value(const Provenance& value) {
  if ((value.origins & Origin::Secret) != 0) return true;
  if (!value.reqs[kSecretDisclosureIndex].unconditional) return true;
  for (const auto& field : value.fields) {
    if (is_secret_value(field.second)) return true;
  }
  return false;
}

// Explicit secret-disclosure checking applies to values carrying the explicit
// secret classification/source origin, not to ordinary untrusted input that
// merely has an unsatisfied per-context requirement. Ordinary flows continue
// to be classified by their operation-specific contexts (SQL, process, path,
// network, deserialization, etc.).
bool has_secret_origin_value(const Provenance& value) {
  if ((value.origins & Origin::Secret) != 0) return true;
  for (const auto& field : value.fields) {
    if (has_secret_origin_value(field.second)) return true;
  }
  return false;
}

bool same_provenance(const Provenance& a, const Provenance& b) {
  if (a.origins != b.origins || a.origin_deps != b.origin_deps ||
      a.unknown != b.unknown || a.sensitive != b.sensitive ||
      a.trace != b.trace || a.function_reference != b.function_reference ||
      a.function_symbol != b.function_symbol ||
      a.secure_allocation_bytes != b.secure_allocation_bytes) {
    return false;
  }
  if (a.capability_token != b.capability_token ||
      a.capability_unknown != b.capability_unknown ||
      a.capability_param_deps != b.capability_param_deps ||
      a.capabilities != b.capabilities) {
    return false;
  }
  if (a.trust.kind != b.trust.kind || a.trust.params != b.trust.params) {
    return false;
  }
  for (std::size_t i = 0; i < kContextCount; ++i) {
    const Requirement& x = a.reqs[i];
    const Requirement& y = b.reqs[i];
    if (x.unconditional != y.unconditional || x.unsatisfiable != y.unsatisfiable ||
        x.safe_reqs != y.safe_reqs || x.trusted_reqs != y.trusted_reqs) {
      return false;
    }
  }
  if (a.targets != b.targets) return false;
  if (a.fields.size() != b.fields.size()) return false;
  for (std::size_t i = 0; i < a.fields.size(); ++i) {
    if (a.fields[i].first != b.fields[i].first ||
        !same_provenance(a.fields[i].second, b.fields[i].second)) {
      return false;
    }
  }
  if (static_cast<bool>(a.closure) != static_cast<bool>(b.closure)) return false;
  if (a.closure) {
    if (a.closure->generated_symbol != b.closure->generated_symbol ||
        a.closure->c_function_symbol != b.closure->c_function_symbol ||
        a.closure->owner != b.closure->owner ||
        a.closure->captures.size() != b.closure->captures.size()) {
      return false;
    }
    for (std::size_t i = 0; i < a.closure->captures.size(); ++i) {
      const ClosureBinding& x = a.closure->captures[i];
      const ClosureBinding& y = b.closure->captures[i];
      if (x.name != y.name || x.field_name != y.field_name ||
          x.slot != y.slot || x.by_cell != y.by_cell) {
        return false;
      }
    }
  }
  return true;
}

Provenance join_provenance(const Provenance& a, const Provenance& b) {
  Provenance out;
  out.origins = a.origins | b.origins;
  out.origin_deps = a.origin_deps | b.origin_deps;
  out.trust = trust_and(a.trust, b.trust);
  for (std::size_t i = 0; i < kContextCount; ++i) {
    out.reqs[i] = and_req(a.reqs[i], b.reqs[i]);
  }
  out.unknown = a.unknown || b.unknown;
  out.sensitive = a.sensitive || b.sensitive;
  out.trace = merge_traces(a.trace, b.trace);
  if (a.secure_allocation_bytes && b.secure_allocation_bytes &&
      *a.secure_allocation_bytes == *b.secure_allocation_bytes) {
    out.secure_allocation_bytes = a.secure_allocation_bytes;
  }
  join_capability(a, b, out);
  for (int target : a.targets) out.targets.push_back(target);
  for (int target : b.targets) {
    if (std::find(out.targets.begin(), out.targets.end(), target) ==
        out.targets.end()) {
      out.targets.push_back(target);
    }
  }
  // Field merge: fields present on both sides join; fields present on only one
  // side are joined with the other value's overall provenance conservatively.
  for (const auto& field : a.fields) {
    const auto other = find_field(b, field.first);
    if (other) {
      set_field(out, field.first, join_provenance(field.second, *other));
    } else {
      set_field(out, field.first, join_provenance(field.second, b));
    }
  }
  for (const auto& field : b.fields) {
    if (find_field(a, field.first)) continue;
    set_field(out, field.first, join_provenance(a, field.second));
  }
  const bool same_closure =
      a.closure && b.closure &&
      a.closure->generated_symbol == b.closure->generated_symbol &&
      a.closure->c_function_symbol == b.closure->c_function_symbol;
  if (a.closure && b.closure) {
    if (same_closure) out.closure = a.closure;
  } else if (a.closure) {
    out.closure = a.closure;
  } else if (b.closure) {
    out.closure = b.closure;
  }
  if ((a.closure && !b.closure) || (b.closure && !a.closure) ||
      (a.closure && b.closure && !same_closure)) {
    out.closure.reset();
    out.origins |= Origin::Unknown;
    out.unknown = true;
    out.trust = TrustFormula::impossible();
    for (Requirement& req : out.reqs) req = Requirement::unsatisfiable_req();
  }
  if (a.function_reference && b.function_reference &&
      a.function_symbol == b.function_symbol) {
    out.function_reference = true;
    out.function_symbol = a.function_symbol;
  } else if (a.function_reference != b.function_reference ||
             (a.function_reference && b.function_reference &&
              a.function_symbol != b.function_symbol)) {
    out.function_reference = false;
    out.function_symbol.clear();
    out.origins |= Origin::Unknown;
    out.unknown = true;
    out.trust = TrustFormula::impossible();
    for (Requirement& req : out.reqs) req = Requirement::unsatisfiable_req();
  }
  if ((out.origins & ~Origin::Constant) == 0) out.origins = Origin::Constant;
  return out;
}

Requirement substitute_requirement(const Requirement& formal, ContextMask ctx,
                                   const std::array<Requirement, kContextCount>&)
{
  (void)ctx;
  return normalize_requirement(formal);
}

Requirement instantiate_requirement(
    const Requirement& formal, std::size_t ctx_index,
    const std::vector<Provenance>& actuals) {
  Requirement result = normalize_requirement(formal);
  if (result.unconditional) return result;
  if (result.unsatisfiable) return result;
  Requirement out = Requirement::unconditional_req();
  bool any = false;
  for (std::size_t i = 0; i < actuals.size() && i < 64; ++i) {
    const std::uint64_t bit = 1ULL << i;
    if ((result.safe_reqs & bit) != 0) {
      out = and_req(out, actuals[i].reqs[ctx_index]);
      any = true;
    }
    if ((result.trusted_reqs & bit) != 0) {
      out = and_req(out, trust_to_req(actuals[i].trust));
      any = true;
    }
  }
  if (!any) return Requirement::unconditional_req();
  return normalize_requirement(out);
}

}  // namespace

Provenance::Provenance() = default;

Provenance Provenance::constant(const std::string& what) {
  return make_constant_value(what);
}

Provenance Provenance::source(OriginMask origin, const std::string& what) {
  return make_source_value(origin, what);
}

Provenance Provenance::unknown_value(const std::string& what) {
  return make_unknown_value(what);
}

Provenance Provenance::parameter(std::size_t index, const std::string& name) {
  Provenance p;
  p.origins = 0;
  p.origin_deps = bit_for(index);
  p.trust = TrustFormula::from_params(bit_for(index));
  for (Requirement& req : p.reqs) req = Requirement::safe_from(bit_for(index));
  p.unknown = false;
  p.sensitive = false;
  p.trace = name.empty() ? ("parameter #" + std::to_string(index))
                         : ("parameter '" + name + "'");
  return p;
}

// ----------------------------------------------------------------- contract catalog

namespace {

struct SinkSpec {
  int arg = 0;  // -1 means the method receiver.
  ContextMask ctx = 0;
};

struct MutationSpec {
  enum class Kind { Append, Set, Reset, Invalidate };
  int target = 0;  // -1 receiver
  int value = -1;  // -1 receiver, -2 none
  Kind kind = Kind::Append;
  // Target provenance names storage pointed at by a pointer argument. Never
  // fall back to the pointer variable's own lvalue slot when targets are empty.
  bool pointee_target = false;
  // Call-argument index holding the literal byte count for a count-sensitive
  // reset, or -1 when the operation has no byte-count argument.
  int count_arg = -1;
  // Reset pointee classification only when the literal count matches the
  // tracked allocation size (partial/zero/unknown clear attempts preserve it).
  bool require_full_count = false;
};

struct Contract {
  enum class ResultKind {
    Constant,
    PassArg,
    PassPointeeArg,
    ConcatArgs,
    TransformArgs,
    Source,
    Sanitize,
    SecretClassify,
    SecretDeclassify,
    SecretRequirePublic,
    // Secure storage lifecycle: allocate a fresh secret-classified pointee and
    // return a pointer naming it, or duplicate an existing secure pointee into
    // a fresh one. The source of a duplication stays classified and unchanged.
    SecretStorageAcquire,
    SecretStorageDuplicate,
    // NVE Phase 8.3 capability token API.
    CapabilityAcquire,
    CapabilityUse,
    CapabilityAttenuate,
    CapabilityRevoke,
    // S2 explicit runtime capability API.
    CapabilityRuntimeBind,
    CapabilityRuntimeUse,
    CapabilityRuntimeAttenuate,
    CapabilityRuntimeRevoke,
  };
  ResultKind result = ResultKind::Constant;
  int pass_arg = 0;
  // Call-argument index holding the literal byte size of a secure allocation.
  int size_arg = -1;
  OriginMask source_origin = 0;
  ContextMask sanitize_ctx = 0;
  // Capabilities consumed by this catalog operation (rule 2). Empty for pure
  // operations and for the token API, which is checked by its own contract.
  std::vector<std::string> capabilities;
  std::vector<SinkSpec> sinks;
  std::vector<MutationSpec> mutations;
};

Contract constant_contract() {
  Contract c;
  c.result = Contract::ResultKind::Constant;
  return c;
}

Contract transform_contract() {
  Contract c;
  c.result = Contract::ResultKind::TransformArgs;
  return c;
}

Contract pass_arg_contract(int arg) {
  Contract c;
  c.result = Contract::ResultKind::PassArg;
  c.pass_arg = arg;
  return c;
}

Contract pass_pointee_contract(int arg) {
  Contract c;
  c.result = Contract::ResultKind::PassPointeeArg;
  c.pass_arg = arg;
  return c;
}

Contract concat_contract() {
  Contract c;
  c.result = Contract::ResultKind::ConcatArgs;
  return c;
}

Contract source_contract(OriginMask origin) {
  Contract c;
  c.result = Contract::ResultKind::Source;
  c.source_origin = origin;
  return c;
}

Contract sanitize_contract(ContextMask ctx) {
  Contract c;
  c.result = Contract::ResultKind::Sanitize;
  c.sanitize_ctx = ctx;
  return c;
}

Contract secret_contract(Contract::ResultKind kind) {
  Contract c;
  c.result = kind;
  return c;
}

Contract& sink(Contract& c, int arg, ContextMask ctx) {
  c.sinks.push_back(SinkSpec{arg, ctx});
  return c;
}

Contract& mutate(Contract& c, int target, int value,
                 MutationSpec::Kind kind = MutationSpec::Kind::Append,
                 bool pointee_target = false, int count_arg = -1,
                 bool require_full_count = false) {
  c.mutations.push_back(MutationSpec{target, value, kind, pointee_target,
                                     count_arg, require_full_count});
  return c;
}

std::string normalize_symbol_suffix(std::string symbol) {
  for (char& ch : symbol) {
    if (ch == '/') ch = '.';
    if (ch == ':') ch = '.';
  }
  // Strip a generic instance suffix such as `list_push__uint8` or
  // `list_push<uint8>`.
  const std::size_t angle = symbol.find('<');
  if (angle != std::string::npos) symbol = symbol.substr(0, angle);
  const std::size_t double_under = symbol.find("__");
  if (double_under != std::string::npos) {
    symbol = symbol.substr(0, double_under);
  }
  return symbol;
}

// Human-readable function name for capability diagnostics: generic instances
// carry a mangled suffix (e.g. `main.read_env__3_i64`) and closures have
// generated symbols that should be shown unchanged.
std::string capability_display_name(const FunctionDecl* decl,
                                    const std::string& fallback) {
  std::string name = decl != nullptr && !decl->name().empty()
                         ? decl->name()
                         : fallback;
  if (name.rfind("__nrq_", 0) == 0) return name;
  name = normalize_symbol_suffix(name);
  const std::size_t dot = name.rfind('.');
  if (dot != std::string::npos) name = name.substr(dot + 1);
  return name;
}

std::string replace_last_dot(std::string symbol, char ch) {
  const std::size_t dot = symbol.rfind('.');
  if (dot != std::string::npos) symbol[dot] = ch;
  return symbol;
}

std::string replace_all_dots(std::string symbol, char ch) {
  for (char& c : symbol) {
    if (c == '.') c = ch;
  }
  return symbol;
}

std::string last_segment(const std::string& symbol) {
  const std::size_t dot = symbol.rfind('.');
  return dot == std::string::npos ? symbol : symbol.substr(dot + 1);
}

// S2 explicit runtime operation catalog. These names are the exact grant
// operation identities understood by runtime/src/capability_runtime.cpp.
const char* capability_for_runtime_operation(const std::string& operation) {
  static const std::pair<const char*, const char*> kOperations[] = {
      {"fs.read_text", "fs.read"},
      {"fs.write_text", "fs.write"},
      {"env.var", "env.read"},
      {"env.exists", "env.read"},
      {"env.set", "env.write"},
      {"env.remove", "env.write"},
      {"net.tcp_connect", "net.connect"},
      {"tls.connect", "net.connect"},
      {"process.run", "process.exec"},
      {"process.run.isolated", "process.exec"},
      {"process.run.secure", "process.exec"},
      {"audit.configure", "audit.admin"},
      {"audit.read", "audit.read"},
      {"audit.status", "audit.read"},
      {"ipc.listen", "ipc.listen"},
      {"ipc.connect", "ipc.connect"},
  };
  for (const auto& entry : kOperations) {
    if (operation == entry.first) return entry.second;
  }
  return nullptr;
}

// Standard-library entry points that carry an explicit runtime authority
// handle. Under capability runtime mode require these are the only protected
// catalog operations permitted; static-only variants fail closed.
bool is_runtime_mediated_call(const std::string& name) {
  static const char* const kMediated[] = {
      "fs.read_text_runtime",   "fs.write_text_runtime",
      "env.var_runtime",        "env.exists_runtime",
      "env.set_runtime",        "env.remove_runtime",
      "net.tcp_connect_runtime", "tls.TlsStream_connect_runtime",
      "tls.connect_runtime", "process.run_runtime",
      "audit.configure_runtime", "audit.read_runtime",
      "audit.status_runtime", "ipc.Server_create_runtime",
      "ipc.connect_runtime",
  };
  for (const char* entry : kMediated) {
    if (name == entry) return true;
  }
  return false;
}

// Fixed capability catalog (NVE Phase 8.3, design section 2). Maps an
// operation name in the provenance contract catalog to the authority it
// consumes. Operations not listed here are pure with respect to capabilities
// (a documented trust assumption about the reviewed standard library).
std::vector<std::string> capabilities_for_operation(const std::string& name) {
  std::vector<std::string> caps;
  auto add = [&](const char* cap) {
    if (std::find(caps.begin(), caps.end(), cap) == caps.end()) {
      caps.push_back(cap);
    }
  };
  if (name.rfind("sqlite.", 0) == 0) add("db.access");
  static const char* const kFsRead[] = {
      "fs.read_text", "fs.read_text_runtime", "fs.read_bytes", "fs.list_dir",
      "fs.walk",
      "fs.read_dir", "fs.File_read_chunk", "fs.open_file", "fs.File_open",
      "fs.File_open_existing", "fs.exists", "fs.is_file", "fs.is_dir",
      "fs.link_count", "fs.metadata", "fs.modified_time_ms",
      "fs.file_type", "fs.same_file", "fs.copy_file", "json.parse_file",
      "tomlsupport.parse_file", "tomlsupport.load_file",
      "tomlsupport.load_file_with_depth", "archive.open_archive",
      "archive.list_archive_file", "archive.ArchiveReader_open",
      "archive.extract_archive_file", "compression.gzip_decompress_file",
      "compression.gzip_decompress_file_with_limit", "hash.sha256_file",
      "hash.sha256_file_with_buffer", "hash.sha512_file",
      "hash.sha512_file_with_buffer", "gpu_shader.load_shader_module_file",
      "gpu_shader.read_shader_cache_file"};
  static const char* const kFsWrite[] = {
      "fs.write_text", "fs.write_text_runtime", "fs.write_bytes",
      "fs.write_atomic",
      "fs.write_text_atomic", "fs.append_text", "fs.append_bytes",
      "fs.remove_file", "fs.remove_dir", "fs.remove_dir_all",
      "fs.create_dir", "fs.create_dir_all", "fs.create_temp_file",
      "fs.create_temp_dir", "fs.set_readonly", "fs.truncate", "fs.rename",
      "fs.move_file", "fs.copy_file", "fs.File_write_text",
      "fs.File_write_bytes", "http.download_to_file",
      "archive.ArchiveReader_extract_to", "archive.recover_extraction",
      "archive.ArchiveWriter_write_to_file",
      "archive.ArchiveWriter_write_new_file", "archive.extract_archive_file",
      "archive.extract_archive_bytes", "compression.gzip_compress_file",
      "compression.gzip_compress_file_with_buffer",
      "gpu_shader.write_shader_source", "gpu_shader.write_shader_cache_file"};
  static const char* const kNetConnect[] = {
      "net.TcpStream_connect", "net.tcp_connect", "net.tcp_connect_timeout",
      "net.tcp_connect_runtime",
      "net.UdpSocket_send_to", "net.UdpSocket_send_text_to", "net.resolve",
      "net.resolve_family", "tls.connect", "tls.connect_with_config",
      "tls.TlsStream_connect", "tls.TlsStream_connect_default",
      "tls.TlsStream_connect_runtime", "tls.connect_runtime", "http.get",
      "http.post_text", "http.send", "http.Client_send", "http.open",
      "http.open_with_client", "http.HttpStream_open",
      "http.download_to_file", "http.upload_file"};
  static const char* const kNetListen[] = {
      "net.TcpListener_bind", "net.UdpSocket_bind", "net.TcpListener_accept"};
  static const char* const kProcessExec[] = {
      "process.run", "process.run_runtime", "process.Command_new",
      "process.Command_run",
      "process.Command_spawn", "process.Process_terminate",
      "process.Process_terminate_tree"};
  static const char* const kEnvRead[] = {
      "env.args", "env.entries", "env.var", "env.var_runtime", "env.get",
      "env.exists", "env.exists_runtime"};
  static const char* const kEnvWrite[] = {
      "env.set", "env.set_runtime", "env.remove", "env.remove_runtime",
      "env.exit"};
  static const char* const kDynamicCode[] = {
      "gpu_shader.compile_glsl_file", "gpu_shader.compile_glsl_to_module"};
  for (const char* op : kFsRead) {
    if (name == op) add("fs.read");
  }
  for (const char* op : kFsWrite) {
    if (name == op) add("fs.write");
  }
  for (const char* op : kNetConnect) {
    if (name == op) add("net.connect");
  }
  for (const char* op : kNetListen) {
    if (name == op) add("net.listen");
  }
  for (const char* op : kProcessExec) {
    if (name == op) add("process.exec");
  }
  for (const char* op : kEnvRead) {
    if (name == op) add("env.read");
  }
  for (const char* op : kEnvWrite) {
    if (name == op) add("env.write");
  }
  for (const char* op : kDynamicCode) {
    if (name == op) add("dynamic.code");
  }
  if (name == "secret.declassify") add("secret.declassify");
  if (name == "audit.configure_runtime") add("audit.admin");
  if (name == "audit.read_runtime" || name == "audit.status_runtime") {
    add("audit.read");
  }
  if (name == "ipc.Server_create_runtime") add("ipc.listen");
  if (name == "ipc.connect_runtime") add("ipc.connect");
  std::sort(caps.begin(), caps.end());
  return caps;
}

std::unordered_map<std::string, Contract> build_contracts() {
  std::unordered_map<std::string, Contract> table;
  auto add = [&](const std::string& name, Contract contract) {
    table[name] = std::move(contract);
  };
  auto add_transform = [&](const std::string& name) {
    add(name, transform_contract());
  };
  auto add_constant = [&](const std::string& name) {
    add(name, constant_contract());
  };
  auto add_pass = [&](const std::string& name, int arg) {
    add(name, pass_arg_contract(arg));
  };
  auto add_sanitize = [&](const std::string& name, ContextMask ctx) {
    add(name, sanitize_contract(ctx));
  };

  // Explicit secret classification, controlled declassification and the
  // source-level public-value guarantee. These are stdlib module functions;
  // the contracts keep their runtime bodies identity operations while the
  // compile-time analysis tracks classification.
  add("secret.classify",
      secret_contract(Contract::ResultKind::SecretClassify));
  add("secret.declassify",
      secret_contract(Contract::ResultKind::SecretDeclassify));
  add("secret.require_public",
      secret_contract(Contract::ResultKind::SecretRequirePublic));
  add_constant("secret.redact");

  // S4 provider-backed cryptography. CSPRNG output and newly created or
  // derived key handles are secret sources: they become secret-classified when
  // unwrapped and stay secret through transforms, containers and key-bound
  // operations until an explicit reviewed `secret.declassify` boundary.
  // Cryptographic transforms are never sanitizers; provider/key metadata
  // queries are ordinary public values. Provider failures are normal enum
  // values, never secret payloads.
  for (const char* name : {"crypto.random_bytes", "crypto.random_nonce",
                           "crypto.new_aead_nonce", "crypto.random_u64",
                           "random.secure_bytes", "random.secure_nonce",
                           "random.secure_u64"}) {
    add(name, source_contract(Origin::Secret));
  }
  for (const char* name : {"crypto.Key_generate", "crypto.Key_from_bytes",
                           "crypto.Key_derive_hkdf", "crypto.Key_rotate"}) {
    add(name, source_contract(Origin::Secret));
  }
  for (const char* name : {
           "crypto.hmac_sha256", "crypto.hmac_sha512", "crypto.hkdf_sha256",
           "crypto.aead_aes256_gcm_seal", "crypto.aead_aes256_gcm_open",
           "crypto.constant_time_equal", "crypto.verify_certificate",
           "crypto.verify_rsa_pss_sha256", "crypto.Key_export_bytes",
           "crypto.Key_fingerprint_sha256", "crypto.Key_hmac_sha256",
           "crypto.Key_hmac_sha512", "crypto.Key_aead_seal",
           "crypto.Key_aead_open"}) {
    add_transform(name);
  }
  for (const char* name : {
           "crypto.provider_id", "crypto.provider_name",
           "crypto.provider_capabilities", "crypto.has_random",
           "crypto.has_sha256", "crypto.has_sha512",
           "crypto.has_hmac_sha256", "crypto.has_hmac_sha512",
           "crypto.has_hkdf_sha256", "crypto.has_aead_aes256_gcm",
           "crypto.has_constant_time_equal", "crypto.has_key_lifecycle",
           "crypto.has_certificate_verification",
           "crypto.has_rsa_pss_sha256_verification",
           "crypto.key_algorithm_aes256_gcm",
           "crypto.key_algorithm_hmac_sha256",
           "crypto.key_algorithm_hmac_sha512", "crypto.error_name",
           "crypto.Key_status", "crypto.Key_revoke", "crypto.Key_destroy",
           "crypto.key_status_active", "crypto.key_status_expired",
           "crypto.key_status_revoked", "crypto.key_status_destroyed"}) {
    add_constant(name);
  }

  // S5 structured audit. Runtime-mediated read/status return log/status data;
  // configuration takes a filesystem path and key material that must never be
  // disclosed to logs or sinks. Application emission takes a correlation-free
  // event description whose resource is hashed by the runtime.
  add_constant("audit.available");
  add_constant("audit.status_runtime");
  {
    Contract c = source_contract(Origin::FilesystemInput);
    add("audit.read_runtime", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 1, Context::FilesystemPath);
    sink(c, 2, Context::SecretDisclosure);
    sink(c, 4, Context::SecretDisclosure);
    add("audit.configure_runtime", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 1, Context::SecretDisclosure);
    sink(c, 3, Context::SecretDisclosure);
    sink(c, 4, Context::FilesystemPath);
    add("audit.emit_application", c);
  }

  // Secure storage lifecycle. The compiler builtins and the stdlib secret
  // wrappers share one set of contracts so both spellings get the same
  // storage tracking: an allocation produces a fresh secret-classified
  // pointee and a pointer naming it, a zero clears that pointee to a constant
  // non-secret state, a release invalidates it, and a duplication copies the
  // source into a fresh secret pointee without touching the source.
  {
    Contract c = secret_contract(Contract::ResultKind::SecretStorageAcquire);
    c.size_arg = 0;
    add("memory.secure_allocate", c);
    add("secret.acquire", c);
  }
  {
    Contract c = secret_contract(Contract::ResultKind::SecretStorageDuplicate);
    c.size_arg = 1;
    add("memory.secure_duplicate", c);
    add("secret.duplicate", c);
  }
  {
    Contract c = constant_contract();
    mutate(c, 0, -2, MutationSpec::Kind::Reset, true, 1, true);
    add("memory.secure_zero", c);
    add("secret.zero", c);
  }
  {
    Contract c = constant_contract();
    mutate(c, 0, -2, MutationSpec::Kind::Invalidate, true);
    add("memory.secure_release", c);
    add("secret.release", c);
  }

  // Context-specific sanitizers.
  add_sanitize("sanitize.html_text", Context::HtmlText);
  add_sanitize("sanitize.html_attribute", Context::HtmlAttribute);
  add_sanitize("sanitize.js_string", Context::JavaScript);
  add_sanitize("sanitize.sql_identifier", Context::SqlIdentifier);
  add_sanitize("sanitize.path_segment", Context::FilesystemPath);
  add_sanitize("sanitize.shell_argument", Context::ShellArgument);
  add_sanitize("sanitize.url_query_value", Context::NetworkQuery);
  add_sanitize("sanitize.url_path_segment", Context::NetworkPath);

  // SQLite database and statement operations.
  {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    add("sqlite.Database_open", c);
  }
  add_constant("sqlite.Database_open_memory");
  {
    Contract c = constant_contract();
    sink(c, 0, Context::SqlSyntax | Context::SqlIdentifier);
    add("sqlite.Database_exec", c);
    add("sqlite.Database_prepare", c);
  }
  add_constant("sqlite.Database_begin_tx");
  add_constant("sqlite.Database_commit");
  add_constant("sqlite.Database_rollback");
  add_constant("sqlite.Database_last_insert_rowid");
  add_constant("sqlite.Database_changes");
  add_constant("sqlite.Database_close");
  add_constant("sqlite.Database_drop");
  for (const char* name : {
           "sqlite.Statement_bind_int", "sqlite.Statement_bind_int64",
           "sqlite.Statement_bind_double", "sqlite.Statement_bind_text",
           "sqlite.Statement_bind_blob", "sqlite.Statement_bind_null",
           "sqlite.Statement_bind_text_copy", "sqlite.Statement_bind_int32",
           "sqlite.Statement_bind_bool", "sqlite.Statement_step",
           "sqlite.Statement_reset", "sqlite.Statement_clear_bindings",
           "sqlite.Statement_finalize", "sqlite.Statement_drop"}) {
    add_constant(name);
  }
  for (const char* name : {
           "sqlite.Statement_col_count", "sqlite.Statement_col_name",
           "sqlite.Statement_col_is_null", "sqlite.Statement_col_int",
           "sqlite.Statement_col_int32", "sqlite.Statement_col_int64",
           "sqlite.Statement_col_double", "sqlite.Statement_col_text",
           "sqlite.Statement_col_blob", "sqlite.Statement_col_bytes"}) {
    add(name, source_contract(Origin::DatabaseResult));
  }

  // Process creation and output.
  {
    Contract c = constant_contract();
    sink(c, 0, Context::ProcessProgram | Context::SecretDisclosure);
    add("process.Command_new", c);
  }
  add_constant("process.current_executable");
  add_constant("process.stdio_inherit");
  add_constant("process.stdio_pipe");
  add_constant("process.stdio_null");
  add_constant("process.stdio_stream");
  add_constant("process.stream_stdin");
  add_constant("process.stream_stdout");
  add_constant("process.stream_stderr");
  // Process arguments are passed directly as argv by CreateProcessW with the
  // runtime's argv quoting rules. They are ordinary data, not shell words and
  // not executable code, so they are not checked against ShellArgument or
  // ProcessProgram. Only Command_new selects the executable program.
  for (const char* name : {"process.Command_arg", "process.Command_args",
                           "process.Command_set_env"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::SecretDisclosure);
    sink(c, 1, Context::SecretDisclosure);
    sink(c, 2, Context::SecretDisclosure);
    add(name, c);
  }
  add_constant("process.Command_inherit_environment");
  add_constant("process.Command_remove_env");
  add_constant("process.Command_set_stdio");
  add_constant("process.Command_clear_stdin");
  add_constant("process.Command_spawn");
  add("process.Command_run", source_contract(Origin::ProcessOutput));
  add_pass("process.Command_output_file", -1);
  add("process.Command_output_file_path", pass_arg_contract(-1));
  {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    add("process.Command_working_directory", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 1, Context::FilesystemPath);
    add("process.Command_set_output_file", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    add("process.Command_redirect_stdout", c);
    add("process.Command_redirect_stderr", c);
  }
  add("process.run", source_contract(Origin::ProcessOutput));
  {
    Contract c = source_contract(Origin::ProcessOutput);
    sink(c, 1, Context::ProcessProgram | Context::SecretDisclosure);
    add("process.run_runtime", c);
  }
  add("process_contract_dummy", constant_contract());
  for (const char* name : {
           "process.Process_stdout_text", "process.Process_stderr_text",
           "process.Process_stdout_bytes", "process.Process_stderr_bytes",
           "process.Process_read_stream_bytes", "process.Process_read_stdout_bytes",
           "process.Process_read_stderr_bytes", "process.Output_stdout",
           "process.Output_stderr", "process.Output_stdout_bytes",
           "process.Output_stderr_bytes", "process.StreamChunk_byte_at",
           "process.StreamChunk_bytes", "process.Process_read_stream_text"}) {
    add(name, source_contract(Origin::ProcessOutput));
  }
  for (const char* name : {"process.Process_write_stdin",
                           "process.Process_write_stdin_text",
                           "process.Process_write_stdin_timeout",
                           "process.Process_write_stdin_text_timeout"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::SecretDisclosure);
    sink(c, 1, Context::SecretDisclosure);
    add(name, c);
  }
  for (const char* name : {
           "process.Process_wait", "process.Process_wait_timeout",
           "process.Process_is_running", "process.Process_exit_status",
           "process.Process_terminate", "process.Process_terminate_tree",
           "process.Process_close_stdin", "process.Process_close",
           "process.Process_stdout_truncated", "process.Process_stderr_truncated",
           "process.ExitStatus_success", "process.StreamChunk_length",
           "process.Process_stdin", "process.Process_stdout", "process.Process_stderr"}) {
    add_constant(name);
  }

  // Filesystem sources and path sinks.
  for (const char* name : {"fs.read_text", "fs.read_bytes", "fs.list_dir",
                           "fs.walk", "fs.read_dir",
                           "fs.File_read_chunk"}) {
    Contract c = source_contract(Origin::FilesystemInput);
    if (std::string(name) != "fs.File_read_chunk") {
      sink(c, 0, Context::FilesystemPath);
    }
    add(name, c);
  }
  {
    Contract c = source_contract(Origin::FilesystemInput);
    sink(c, 1, Context::FilesystemPath);
    add("fs.read_text_runtime", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 1, Context::FilesystemPath);
    sink(c, 2, Context::SecretDisclosure);
    add("fs.write_text_runtime", c);
  }
  add_constant("fs.current_dir");
  add_constant("fs.temp_dir");
  add_constant("fs.create_temp_dir");
  {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    add("fs.create_temp_file", c);
  }
  for (const char* name : {
           "fs.write_text", "fs.write_bytes", "fs.write_atomic",
           "fs.write_text_atomic", "fs.append_text", "fs.append_bytes",
           "fs.remove_file", "fs.remove_dir", "fs.remove_dir_all",
           "fs.create_dir", "fs.create_dir_all", "fs.exists", "fs.is_file",
           "fs.is_dir", "fs.link_count", "fs.metadata", "fs.modified_time_ms",
           "fs.set_readonly", "fs.file_type", "fs.open_file",
           "fs.File_open", "fs.File_open_existing", "fs.truncate"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    const std::string fname(name);
    if (fname == "fs.write_text" || fname == "fs.write_bytes" ||
        fname == "fs.write_atomic" || fname == "fs.write_text_atomic" ||
        fname == "fs.append_text" || fname == "fs.append_bytes") {
      sink(c, 1, Context::SecretDisclosure);
    }
    add(name, c);
  }
  for (const char* name : {"fs.File_write_text", "fs.File_write_bytes"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::SecretDisclosure);
    sink(c, 1, Context::SecretDisclosure);
    add(name, c);
  }
  for (const char* name : {"fs.rename", "fs.copy_file", "fs.move_file",
                           "fs.same_file"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    sink(c, 1, Context::FilesystemPath);
    add(name, c);
  }

  // Environment.
  add("env.args", source_contract(Origin::Environment));
  add("env.entries", source_contract(Origin::Environment));
  add("env.var", source_contract(Origin::Environment));
  add("env.var_runtime", source_contract(Origin::Environment));
  add("env.get", source_contract(Origin::Environment));
  add_constant("env.exists");
  add_constant("env.exists_runtime");
  {
    Contract c = constant_contract();
    sink(c, 0, Context::SecretDisclosure);
    sink(c, 1, Context::SecretDisclosure);
    add("env.set", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 1, Context::SecretDisclosure);
    sink(c, 2, Context::SecretDisclosure);
    add("env.set_runtime", c);
  }
  add_constant("env.remove");
  add_constant("env.remove_runtime");
  add_constant("env.exit");

  // HTTP client and server.
  {
    // Convenience helpers construct the Request from the URL argument.
    Contract c = source_contract(Origin::NetworkInput);
    sink(c, 0, Context::NetworkDestination);
    add("http.get", c);
    sink(c, 1, Context::SecretDisclosure);
    sink(c, 2, Context::SecretDisclosure);
    add("http.post_text", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 1, Context::NetworkDestination);
    add("http.request_create", c);
    add("http.Request_create", c);
  }
  {
    // Sending/opening consumes a Request. A Request built by a reviewed
    // constructor starts trusted; direct mutation through public target fields
    // taints the request value and is rejected here.
    Contract c = source_contract(Origin::NetworkInput);
    sink(c, 0, Context::NetworkDestination);
    sink(c, 0, Context::SecretDisclosure);
    sink(c, 1, Context::SecretDisclosure);
    add("http.send", c);
    add("http.Client_send", c);
    add("http.open", c);
    add("http.open_with_client", c);
    add("http.HttpStream_open", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    add("http.Request_set_body_file", c);
  }
  for (const char* name : {"http.Request_set_body_text",
                           "http.Request_set_body_bytes"}) {
    Contract c = constant_contract();
    mutate(c, -1, 0, MutationSpec::Kind::Append);
    add(name, c);
  }
  for (const char* name : {"http.Request_add_query",
                           "http.Request_set_header",
                           "http.Request_add_header"}) {
    Contract c = constant_contract();
    // Header and query helpers take (name, value); track both arguments so a
    // classified name or value is carried into the Request and checked at
    // http.send/open.
    mutate(c, -1, 0, MutationSpec::Kind::Append);
    mutate(c, -1, 1, MutationSpec::Kind::Append);
    add(name, c);
  }
  add_constant("http.Request_set_follow_redirects");
  add_constant("http.Request_set_max_redirects");
  add_constant("http.Request_set_limits");
  add_constant("http.Request_set_timeouts");
  add_constant("http.Headers_create");
  for (const char* name : {"http.Headers_add", "http.Headers_set"}) {
    Contract c = constant_contract();
    mutate(c, -1, 0, MutationSpec::Kind::Append);
    mutate(c, -1, 1, MutationSpec::Kind::Append);
    add(name, c);
  }
  add_constant("http.Client_create");
  add_constant("http.Client_create_with_custom_ca");
  add_constant("http.Client_close");
  for (const char* name : {
           "http.Response_text", "http.Response_header",
           "http.Response_header_value_at", "http.Response_header_name_at",
           "http.Response_status_code", "http.Response_reason_phrase",
           "http.Response_final_url_text", "http.Response_body_bytes",
           "http.Response_copy_body", "http.Response_is_success",
           "http.Response_is_redirect", "http.Response_header_count",
           "http.HttpStream_read_chunk", "http.HttpStream_read_all",
           "http.HttpStream_status_code", "http.HttpStream_header",
           "http.DownloadResult_path", "http.bytes_to_text"}) {
    add(name, source_contract(Origin::NetworkInput));
  }
  {
    Contract c = source_contract(Origin::NetworkInput);
    sink(c, 0, Context::NetworkDestination);
    sink(c, 2, Context::FilesystemPath);
    add("http.download_to_file", c);
  }
  {
    Contract c = source_contract(Origin::NetworkInput);
    sink(c, 1, Context::NetworkDestination);
    sink(c, 2, Context::FilesystemPath);
    add("http.upload_file", c);
  }
  add_constant("http.is_valid_header_name");
  add_constant("http.is_valid_header_value");
  add_constant("http.is_supported_method");

  // Network sockets and destinations. Host and port are both destination
  // components; parsing/validating an address is not itself a sink.
  for (const char* name : {
           "net.TcpStream_connect", "net.TcpListener_bind", "net.UdpSocket_bind",
           "net.tcp_connect", "net.tcp_connect_timeout"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::NetworkDestination);
    sink(c, 1, Context::NetworkDestination);
    add(name, c);
  }
  {
    Contract c = constant_contract();
    sink(c, 1, Context::NetworkDestination);
    sink(c, 2, Context::NetworkDestination);
    add("net.tcp_connect_runtime", c);
  }
  for (const char* name : {"net.UdpSocket_send_to",
                           "net.UdpSocket_send_text_to"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::NetworkDestination);
    sink(c, 1, Context::NetworkDestination);
    // The payload argument is an external network disclosure boundary.
    sink(c, 1, Context::SecretDisclosure);
    sink(c, 2, Context::SecretDisclosure);
    add(name, c);
  }
  for (const char* name : {"net.resolve", "net.resolve_family"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::NetworkDestination);
    add(name, c);
  }
  add_transform("net.parse_socket_address");
  for (const char* name : {
           "net.TcpStream_read", "net.TcpStream_read_with_timeout",
           "net.UdpSocket_receive_from", "net.UdpSocket_receive_text_from",
           "net.TcpStream_peer_address"}) {
    add(name, source_contract(Origin::NetworkInput));
  }
  for (const char* name : {"net.TcpStream_write",
                           "net.TcpStream_write_text"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::SecretDisclosure);
    sink(c, 1, Context::SecretDisclosure);
    add(name, c);
  }
  for (const char* name : {
           "net.TcpStream_close", "net.UdpSocket_close",
           "net.TcpStream_is_open", "net.TcpListener_accept"}) {
    add_constant(name);
  }

  // TLS network destinations and stream reads. CA trust configuration is not
  // modeled as an authentication decision yet; see THREAT_MODEL limitations.
  for (const char* name : {
           "tls.connect", "tls.connect_with_config",
           "tls.TlsStream_connect", "tls.TlsStream_connect_default"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::NetworkDestination);
    sink(c, 1, Context::NetworkDestination);
    add(name, c);
  }
  for (const char* name : {"tls.TlsStream_connect_runtime",
                           "tls.connect_runtime"}) {
    Contract c = constant_contract();
    sink(c, 1, Context::NetworkDestination);
    sink(c, 2, Context::NetworkDestination);
    add(name, c);
  }
  for (const char* name : {"tls.TlsStream_read",
                           "tls.TlsStream_read_with_timeout"}) {
    add(name, source_contract(Origin::NetworkInput));
  }
  for (const char* name : {"tls.TlsStream_write",
                           "tls.TlsStream_write_with_timeout",
                           "tls.TlsStream_write_text"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::SecretDisclosure);
    add(name, c);
  }

  // JSON serialization and accessors. The parser entry points treat their
  // input as an untrusted deserialization boundary: unvalidated input reaching
  // them is reported as a deserialization obligation, and every parsed value
  // still carries the untrusted SerializedData origin.
  for (const char* name : {"json.parse", "json.parse_with_depth"}) {
    Contract c = source_contract(Origin::SerializedData);
    sink(c, 0, Context::Deserialization);
    add(name, c);
  }
  {
    Contract c = source_contract(Origin::SerializedData);
    sink(c, 0, Context::FilesystemPath);
    add("json.parse_file", c);
  }
  add_constant("json.JsonDocument_create");
  add_constant("json.JsonDocument_make_null");
  add_constant("json.JsonDocument_make_array");
  add_constant("json.JsonDocument_make_object");
  auto add_doc_value_mutator = [&](const char* name, int value_arg) {
    Contract c = constant_contract();
    mutate(c, -1, value_arg, MutationSpec::Kind::Append);
    add(name, c);
  };
  add_doc_value_mutator("json.JsonDocument_make_string", 0);
  add_doc_value_mutator("json.JsonDocument_make_string_owned", 0);
  add_doc_value_mutator("json.JsonDocument_make_int", 0);
  add_doc_value_mutator("json.JsonDocument_make_number", 0);
  add_doc_value_mutator("json.JsonDocument_make_bool", 0);
  {
    Contract c = constant_contract();
    mutate(c, -1, 1, MutationSpec::Kind::Append);
    add("json.JsonDocument_array_push", c);
    add("json.JsonDocument_object_set", c);
    add("json.JsonDocument_object_set_owned", c);
  }
  for (const char* name : {
           "json.JsonDocument_root", "json.JsonDocument_node_count",
           "json.JsonDocument_kind", "json.JsonDocument_is_null",
           "json.JsonDocument_is_bool", "json.JsonDocument_is_number",
           "json.JsonDocument_is_integer", "json.JsonDocument_is_string",
           "json.JsonDocument_is_array", "json.JsonDocument_is_object",
           "json.JsonDocument_as_bool", "json.JsonDocument_as_number",
           "json.JsonDocument_as_int", "json.JsonDocument_as_string",
           "json.JsonDocument_len", "json.JsonDocument_first_child_of",
           "json.JsonDocument_next_sibling_of", "json.JsonDocument_entry_key",
           "json.JsonDocument_get", "json.JsonDocument_has_key",
           "json.JsonDocument_at", "json.JsonDocument_key_at",
           "json.JsonDocument_value_at", "json.JsonDocument_stringify",
           "json.JsonDocument_stringify_node", "json.JsonDocument_stringify_pretty",
           "json.JsonDocument_try_stringify"}) {
    add(name, pass_arg_contract(-1));
  }
  // Free serializer helpers take the document as argument 0; returning that
  // provenance keeps parsed or untrusted document data tainted.
  for (const char* name : {"json.stringify", "json.stringify_pretty",
                           "json.stringify_node", "json.try_stringify"}) {
    add(name, pass_pointee_contract(0));
  }
  add_constant("json.JsonDocument_set_root");
  add_constant("json.JsonDocument_object_remove");

  // TOML deserialization, accessors and serialization. Parsing never grants
  // trust: every result carries the untrusted SerializedData origin.
  for (const char* name : {"tomlsupport.parse", "tomlsupport.parse_with_depth"}) {
    Contract c = source_contract(Origin::SerializedData);
    sink(c, 0, Context::Deserialization);
    add(name, c);
  }
  for (const char* name : {"tomlsupport.parse_file", "tomlsupport.load_file",
                           "tomlsupport.load_file_with_depth"}) {
    Contract c = source_contract(Origin::SerializedData);
    sink(c, 0, Context::FilesystemPath);
    add(name, c);
  }
  for (const char* name : {
           "tomlsupport.TomlDocument_root", "tomlsupport.TomlDocument_node_count",
           "tomlsupport.TomlDocument_kind",
           "tomlsupport.TomlDocument_is_string",
           "tomlsupport.TomlDocument_is_integer",
           "tomlsupport.TomlDocument_is_float",
           "tomlsupport.TomlDocument_is_bool",
           "tomlsupport.TomlDocument_is_datetime",
           "tomlsupport.TomlDocument_is_array",
           "tomlsupport.TomlDocument_is_table",
           "tomlsupport.TomlDocument_as_string",
           "tomlsupport.TomlDocument_text_of",
           "tomlsupport.TomlDocument_as_integer",
           "tomlsupport.TomlDocument_as_float",
           "tomlsupport.TomlDocument_as_bool",
           "tomlsupport.TomlDocument_as_datetime",
           "tomlsupport.TomlDocument_len",
           "tomlsupport.TomlDocument_first_child_of",
           "tomlsupport.TomlDocument_last_child_of",
           "tomlsupport.TomlDocument_next_sibling_of",
           "tomlsupport.TomlDocument_entry_key",
           "tomlsupport.TomlDocument_get",
           "tomlsupport.TomlDocument_has_key",
           "tomlsupport.TomlDocument_at",
           "tomlsupport.TomlDocument_key_at",
           "tomlsupport.TomlDocument_line_of",
           "tomlsupport.TomlDocument_column_of",
           "tomlsupport.TomlDocument_stringify",
           "tomlsupport.TomlDocument_try_stringify"}) {
    add(name, pass_arg_contract(-1));
  }
  for (const char* name : {
           "tomlsupport.stringify", "tomlsupport.try_stringify",
           "tomlsupport.root_section",
           "tomlsupport.optional_string", "tomlsupport.optional_integer",
           "tomlsupport.optional_float", "tomlsupport.optional_bool",
           "tomlsupport.optional_datetime", "tomlsupport.optional_array",
           "tomlsupport.optional_array_of_tables", "tomlsupport.optional_table",
           "tomlsupport.require_string", "tomlsupport.require_integer",
           "tomlsupport.require_float", "tomlsupport.require_bool",
           "tomlsupport.require_datetime", "tomlsupport.require_array",
           "tomlsupport.require_array_of_tables", "tomlsupport.require_table",
           "tomlsupport.element_section", "tomlsupport.element_table",
           "tomlsupport.value_string", "tomlsupport.value_integer",
           "tomlsupport.value_float", "tomlsupport.value_bool",
           "tomlsupport.value_datetime",
           "tomlsupport.validate_allowed_keys"}) {
    add(name, pass_pointee_contract(0));
  }
  add("tomlsupport.section", pass_arg_contract(0));

  // Archive readers are deserialization sources. Parsing or listing an
  // archive does not make entry names, metadata or contents trusted.
  for (const char* name : {"archive.open_archive", "archive.list_archive_file",
                           "archive.ArchiveReader_open"}) {
    Contract c = source_contract(Origin::SerializedData);
    sink(c, 0, Context::FilesystemPath);
    add(name, c);
  }
  for (const char* name : {"archive.open_archive_bytes",
                           "archive.list_archive_bytes",
                           "archive.ArchiveReader_from_bytes",
                           "archive.ArchiveReader_create"}) {
    Contract c = source_contract(Origin::SerializedData);
    sink(c, 0, Context::Deserialization);
    add(name, c);
  }
  for (const char* name : {
           "archive.ArchiveReader_format",
           "archive.ArchiveReader_entry_count",
           "archive.ArchiveReader_entry_at",
           "archive.ArchiveReader_names",
           "archive.ArchiveReader_contains",
           "archive.ArchiveReader_info",
           "archive.ArchiveReader_read_entry"}) {
    add(name, pass_arg_contract(-1));
  }
  {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    add("archive.ArchiveReader_extract_to", c);
    add("archive.recover_extraction", c);
    add("archive.ArchiveWriter_write_to_file", c);
    add("archive.ArchiveWriter_write_new_file", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 1, Context::FilesystemPath);
    add("archive.ArchiveWriter_add_file_from_path", c);
    add("archive.ArchiveWriter_add_fs_file", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 1, Context::FilesystemPath);
    add("archive.extract_archive_bytes", c);
  }
  {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    sink(c, 1, Context::FilesystemPath);
    add("archive.extract_archive_file", c);
  }

  // Compression decoders produce untrusted SerializedData; compression is a
  // transform and never a sanitizer.
  for (const char* name : {"compression.inflate",
                           "compression.inflate_with_limit",
                           "compression.gzip_decompress",
                           "compression.gzip_decompress_with_limit"}) {
    Contract c = source_contract(Origin::SerializedData);
    sink(c, 0, Context::Deserialization);
    add(name, c);
  }
  for (const char* name : {"compression.gzip_decompress_file",
                           "compression.gzip_decompress_file_with_limit"}) {
    Contract c = source_contract(Origin::SerializedData);
    sink(c, 0, Context::FilesystemPath);
    sink(c, 1, Context::FilesystemPath);
    add(name, c);
  }
  for (const char* name : {"compression.gzip_compress_file",
                           "compression.gzip_compress_file_with_buffer"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    sink(c, 1, Context::FilesystemPath);
    add(name, c);
  }

  // Containers and builders.
  add_constant("list.list_new");
  add_constant("list.list_grow");
  add_constant("list.list_len");
  add_constant("list.list_capacity");
  add_constant("list.list_is_empty");
  add_constant("list.list_free");
  {
    Contract c = constant_contract();
    mutate(c, 0, 1, MutationSpec::Kind::Append);
    add("list.list_push", c);
    add("list.list_insert", c);
    add("list.list_extend", c);
  }
  {
    Contract c = constant_contract();
    mutate(c, 0, 2, MutationSpec::Kind::Append);
    add("list.list_set", c);
  }
  {
    Contract c = constant_contract();
    mutate(c, 0, -2, MutationSpec::Kind::Reset);
    add("list.list_clear", c);
  }
  for (const char* name : {"list.list_get", "list.list_get_checked",
                           "list.list_index_of", "list.list_at",
                           "list.list_first", "list.list_last", "list.list_pop",
                           "list.list_remove"}) {
    add(name, pass_pointee_contract(0));
  }
  add_constant("string_builder.new");
  add_constant("string_builder.free");
  {
    Contract c = constant_contract();
    mutate(c, 0, 1, MutationSpec::Kind::Append);
    add("string_builder.append", c);
    add("string_builder.append_range", c);
    add("string_builder.append_byte", c);
  }
  {
    Contract c = constant_contract();
    mutate(c, 0, 1, MutationSpec::Kind::Append);
    add("string_builder.push_byte", c);
  }
  add("string_builder.build", pass_arg_contract(0));

  // GPU shader compilation is a real external-code compilation boundary.
  // Source path and entry point are dynamic-code inputs; output path is a
  // filesystem path. Parsing SPIR-V or loading shader files produces
  // untrusted serialized/filesystem data rather than trust.
  {
    Contract c = source_contract(Origin::ProcessOutput);
    sink(c, 0, Context::DynamicCode);
    sink(c, 2, Context::DynamicCode);
    sink(c, 3, Context::FilesystemPath);
    add("gpu_shader.compile_glsl_file", c);
    add("gpu_shader.compile_glsl_to_module", c);
  }
  for (const char* name : {"gpu_shader.parse_spirv_words",
                           "gpu_shader.parse_spirv_bytes"}) {
    Contract c = source_contract(Origin::SerializedData);
    sink(c, 0, Context::Deserialization);
    add(name, c);
  }
  for (const char* name : {"gpu_shader.load_shader_module_file",
                           "gpu_shader.read_shader_cache_file"}) {
    Contract c = source_contract(Origin::SerializedData);
    sink(c, 0, Context::FilesystemPath);
    add(name, c);
  }
  for (const char* name : {"gpu_shader.write_shader_source",
                           "gpu_shader.write_shader_cache_file",
                           "gpu_shader.ShaderHotReloader_create",
                           "gpu_shader.ShaderDependencySet_add_file",
                           "gpu_shader.load_shader_source"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    add(name, c);
  }

  // URL construction has distinct destination, path and query boundary
  // contexts. A full URL is a NetworkDestination; dynamic query/path data
  // needs the matching component sanitizer instead of destination trust.
  {
    Contract c = constant_contract();
    sink(c, 0, Context::NetworkDestination);
    sink(c, 1, Context::NetworkDestination);
    sink(c, 2, Context::NetworkDestination);
    sink(c, 3, Context::NetworkPath);
    sink(c, 4, Context::NetworkQuery);
    add("url.from_parts", c);
  }
  for (const char* name : {
           "hash.sha256_file", "hash.sha256_file_with_buffer",
           "hash.sha512_file", "hash.sha512_file_with_buffer"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::FilesystemPath);
    add(name, c);
  }
  // Digest rendering reads the digest pointee; a secret input hashed into a
  // digest stays classified because hashing is a transformation, not an
  // automatic declassification boundary.
  for (const char* name : {"hash.digest_hex", "hash.digest_bytes",
                           "hash.hex_encode"}) {
    add(name, pass_pointee_contract(0));
  }

  // Text and path helpers are transformations, never sanitizers.
  add("string.join", concat_contract());
  add("path.join", concat_contract());
  add("path.join_all", concat_contract());
  for (const char* name : {
           "string.trim_start", "string.trim_end", "string.substring",
           "string.to_lower", "string.to_upper", "string.replace",
           "string.split", "string.index_of", "string.starts_with",
           "string.ends_with", "string.parse_int", "string.parse_float",
           "string.code_points", "string.code_points_owned",
           "string.at", "string.from_int", "string.from_float",
           "string.from_bool", "string.from_char", "string.from_code_point",
           "path.normalize", "path.basename", "path.dirname", "path.stem",
           "path.extension", "path.with_extension", "path.absolute",
           "path.relative", "path.drive", "path.is_absolute", "path.is_unc",
           "url.percent_encode", "url.percent_encode_path",
           "url.percent_encode_query", "url.percent_decode", "url.parse",
           "url.parse_with_depth", "url.format",
           "url.resolve", "url.is_valid_host", "url.clone",
           "text_codec.sanitize_utf8", "text_codec.valid_utf8",
           "result.result_unwrap_or", "option.option_unwrap_or",
           "result.unwrap_or", "option.unwrap_or"}) {
    add_transform(name);
  }
  add("string.at", pass_pointee_contract(0));
  // Blocking work driven by untrusted input can exhaust time or thread
  // budgets. Only the modeled sleep entry points are sinks; ordinary loops are
  // not guessed at (resource/concurrency coverage beyond these sinks is an NCA
  // advisory concern, not a provenance claim).
  for (const char* name : {"time.sleep_ms", "time.sleep_ms_u32",
                           "time.sleep_us"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::ResourceBudget);
    add(name, c);
  }
  add_constant("time.now_ms");
  add_constant("time.monotonic_ms");
  for (const char* name : {"print", "println", "io.write_stdout",
                           "io.write_stderr", "terminal.Terminal_write_ansi"}) {
    Contract c = constant_contract();
    sink(c, 0, Context::SecretDisclosure);
    add(name, c);
  }
  add("input", source_contract(Origin::UserInput));
  add_constant("static_assert");
  add_constant("gc.collect");
  add_constant("process_contract_dummy");

  // Capability token API (NVE Phase 8.3). Recognized like secret.*: the
  // runtime bodies stay trivial operations while compile-time analysis tracks
  // token authority.
  {
    Contract c;
    c.result = Contract::ResultKind::CapabilityAcquire;
    add("capability.acquire", c);
  }
  {
    Contract c;
    c.result = Contract::ResultKind::CapabilityUse;
    add("capability.use", c);
  }
  {
    Contract c;
    c.result = Contract::ResultKind::CapabilityAttenuate;
    add("capability.attenuate", c);
  }
  {
    Contract c;
    c.result = Contract::ResultKind::CapabilityRevoke;
    add("capability.revoke", c);
  }
  // S2 explicit runtime capability API. Literal validation and token
  // provenance checks happen in apply_contract; the contracts add no runtime
  // metadata.
  {
    Contract c;
    c.result = Contract::ResultKind::CapabilityRuntimeBind;
    add("capability.bind", c);
  }
  {
    Contract c;
    c.result = Contract::ResultKind::CapabilityRuntimeUse;
    add("capability.use_runtime", c);
  }
  {
    Contract c;
    c.result = Contract::ResultKind::CapabilityRuntimeAttenuate;
    add("capability.attenuate_runtime", c);
  }
  {
    Contract c;
    c.result = Contract::ResultKind::CapabilityRuntimeRevoke;
    add("capability.revoke_runtime", c);
  }
  add_constant("capability.runtime_supported");
  add_constant("capability.status");
  add_constant("capability.release");
  add_constant("capability.runtime_handle");
  for (auto& entry : table) {
    entry.second.capabilities = capabilities_for_operation(entry.first);
  }
  return table;
}

}  // namespace


// ----------------------------------------------------------------- engine state

struct Binding {
  int slot = -1;
  Type type;
};

struct Scope {
  std::unordered_map<std::string, Binding> bindings;
  std::vector<const Expr*> cleanups;
};

struct State {
  std::vector<Provenance> slots;
  std::vector<Provenance> pointees;
  std::vector<Scope> scopes;
  bool reachable = true;
};

struct AliasRef {
  std::vector<int> storages;
  std::vector<std::string> path;
  bool valid = false;
};

struct ClosureShape {
  std::vector<ClosureBinding> captures;
  bool has_env = false;
};

struct LoopFrame {
  bool is_loop = false;
  std::vector<State> break_states;
  std::vector<State> continue_states;
};

struct AttemptFrame {
  bool is_group = false;
  bool has_value = false;
  Provenance value;
  std::vector<State> resolved_states;
  bool has_bubbled = false;
  Provenance bubbled_error;
  std::vector<State> bubbled_states;
};

struct ProvenanceEngine::Impl {
  DiagnosticEngine& diagnostics;
  std::unordered_map<std::string, const FunctionDecl*> symbols;
  std::unordered_map<const FunctionDecl*, std::string> declaration_symbols;
  std::unordered_map<std::string, Contract> contracts;
  std::unordered_map<const FunctionDecl*, FunctionSummary> summaries;
  std::unordered_set<const FunctionDecl*> analyzing;
  std::unordered_map<std::string, ClosureShape> closure_shapes;
  std::unordered_set<const FunctionDecl*> summaries_without_shape;
  std::unordered_set<std::string> reported;
  std::unordered_set<const FunctionDecl*> called_decls;
  std::unordered_map<const FunctionDecl*, std::unordered_set<const FunctionDecl*>>
      call_edges;
  std::size_t functions_analyzed = 0;
  std::size_t summaries_computed = 0;
  std::size_t summary_cache_hits = 0;
  std::size_t violations_reported = 0;
  std::size_t advisory_warnings_reported = 0;
  std::size_t diagnostics_checked = 0;
  double elapsed_ms = 0.0;
  NvePolicy policy;
  // NVE Phase 8.3: capability checking is skipped entirely for ordinary code.
  bool capability_active = false;
  // S2 deployment selection for explicit runtime capability enforcement.
  CapabilityRuntimePolicy capability_runtime_policy;
  bool capability_runtime_target_available = false;
  std::string capability_runtime_target_name;
  std::unordered_map<const FunctionDecl*, const Program*> decl_programs;
  std::unordered_map<std::string, const Program*> module_programs;

  struct Analyzer;

  Impl(DiagnosticEngine& diagnostics_in,
       std::unordered_map<std::string, const FunctionDecl*> symbols_in,
       std::unordered_map<const FunctionDecl*, std::string> symbols_by_decl)
      : diagnostics(diagnostics_in),
        symbols(std::move(symbols_in)),
        declaration_symbols(std::move(symbols_by_decl)),
        contracts(build_contracts()) {}

  const FunctionDecl* declaration_for(const std::string& symbol,
                                      const std::string& spelling) const;
  const Contract* find_contract(const std::string& symbol,
                                const std::string& spelling) const;
  static bool is_library_decl(const FunctionDecl* decl);
  std::string symbol_of(const FunctionDecl* decl) const;
  FunctionSummary ensure_summary(const FunctionDecl* decl,
                                 const std::string& hint_symbol);
  void record_edge(const FunctionDecl* caller, const FunctionDecl* callee);
  void report_violation(const SinkObligation& obligation,
                        const SourceLocation& location, bool muted);
  void report_explicit_secret_failure(const std::string& function_name,
                                      const SourceLocation& location,
                                      const std::string& value_trace);
  std::string format_message(const SinkObligation& obligation) const;
  void report_root_obligation(const SinkObligation& obligation,
                              const std::string& function_name);
  bool is_generated_symbol(const std::string& symbol) const;
  // NVE Phase 8.3 capability authority checks.
  bool is_capability_entry(const FunctionDecl* decl) const;
  const Program* program_for(const FunctionDecl* decl) const;
  void report_capability(const SourceLocation& location,
                         const std::string& dedup_key,
                         const std::string& detail,
                         const std::string& recommendation,
                         const std::string& suggestion);
  void check_capability_operation(const FunctionDecl* decl,
                                  const SourceLocation& location,
                                  const std::string& operation,
                                  const std::string& capability);
  void report_runtime_capability_error(const char* code,
                                       const SourceLocation& location,
                                       const std::string& detail);
  void check_runtime_require_policy(const SourceLocation& location,
                                    const std::string& operation,
                                    const std::string& capability_list);
  void run(std::vector<Program*> programs);
  void fill_obligation_metadata(SinkObligation& obligation,
                                const Provenance& value,
                                const std::string& sink_name,
                                const SourceLocation& location) const;
};

namespace {

constexpr int kReceiverArg = -1;

bool type_is_pointer_like(const Type& type) {
  return type.is_pointer() || type.is_readonly_reference() ||
         type.is_managed_pointer();
}

bool type_needs_pointer_effect(const Parameter& parameter) {
  return type_is_pointer_like(parameter.type) || parameter.borrowed ||
         parameter.mutable_borrow || parameter.shared || parameter.out;
}

// True when the type is the opaque stdlib capability token `Capability`
// (possibly module-qualified). This is a compile-time provenance marker only;
// the runtime representation is an ordinary struct.
bool type_is_capability(const Type& type) {
  if (!type.is_valid() || !type.is_struct()) return false;
  const std::string& name = type.struct_name();
  if (name == "Capability" || name == "capability.Capability") return true;
  const std::string suffix = ".Capability";
  return name.size() > suffix.size() &&
         name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string variant_name_for_tag(const Type& type, int tag) {
  if (!type.is_valid() || !type.is_adt()) return {};
  for (const AdtVariant& variant : type.adt_variants()) {
    if (variant.tag == tag) return variant.name;
  }
  return {};
}

std::string payload_field_name(const std::string& variant, int index) {
  return variant + ":" + std::to_string(index);
}

std::string upper_ascii(std::string text) {
  for (char& ch : text) {
    ch = static_cast<char>(
        std::toupper(static_cast<unsigned char>(ch)));
  }
  return text;
}

bool looks_secret_name(const std::string& name) {
  const std::string upper = upper_ascii(name);
  static const char* markers[] = {"SECRET", "TOKEN", "PASSWORD",
                                  "PASSWD", "CREDENTIAL", "PRIVATE"};
  for (const char* marker : markers) {
    if (upper.find(marker) != std::string::npos) return true;
  }
  return false;
}

Provenance without_fields(const Provenance& value) {
  Provenance out = value;
  out.fields.clear();
  return out;
}

Provenance join_overall_keep_fields(const Provenance& base,
                                    const Provenance& added,
                                    std::vector<std::pair<std::string, Provenance>> fields) {
  Provenance out = join_provenance(without_fields(base), without_fields(added));
  out.fields = std::move(fields);
  // Writing into a known secure allocation must not erase its tracked size.
  out.secure_allocation_bytes = base.secure_allocation_bytes;
  if (base.closure) out.closure = base.closure;
  if (base.function_reference) {
    out.function_reference = base.function_reference;
    out.function_symbol = base.function_symbol;
  }
  if (added.closure && !base.closure) {
    out.closure = added.closure;
    out.origins |= Origin::Unknown;
    out.unknown = true;
  }
  if (added.function_reference && !base.function_reference) {
    out.function_reference = added.function_reference;
    out.function_symbol = added.function_symbol;
  }
  for (int target : base.targets) {
    if (std::find(out.targets.begin(), out.targets.end(), target) ==
        out.targets.end()) {
      out.targets.push_back(target);
    }
  }
  return out;
}

Provenance read_field_path(const Provenance& base,
                           const std::vector<std::string>& path,
                           std::size_t index) {
  if (index >= path.size()) return base;
  const std::string& key = path[index];
  if (key == "elem:*") {
    Provenance joined = Provenance::constant("element");
    bool any = false;
    for (const auto& field : base.fields) {
      if (field.first.rfind("elem:", 0) == 0) {
        joined = any ? join_provenance(joined, field.second) : field.second;
        any = true;
      }
    }
    if (!any) joined = transform_value(base, "element access");
    return read_field_path(joined, path, index + 1);
  }
  auto found = find_field(base, key);
  Provenance next = found ? *found
                          : transform_value(base, "member '" + key + "'");
  return read_field_path(next, path, index + 1);
}

Provenance write_field_path(const Provenance& base,
                            const std::vector<std::string>& path,
                            std::size_t index, const Provenance& value) {
  if (index >= path.size()) return value;
  const std::string& key = path[index];
  std::vector<std::pair<std::string, Provenance>> fields = base.fields;
  if (key == "elem:*") {
    bool any = false;
    for (auto& field : fields) {
      if (field.first.rfind("elem:", 0) == 0) {
        field.second = write_field_path(field.second, path, index + 1, value);
        any = true;
      }
    }
    if (!any) {
      fields.emplace_back("elem:*", write_field_path(
                                        Provenance::constant("element"), path,
                                        index + 1, value));
    }
  } else {
    bool updated = false;
    for (auto& field : fields) {
      if (field.first == key) {
        field.second = write_field_path(field.second, path, index + 1, value);
        updated = true;
        break;
      }
    }
    if (!updated) {
      fields.emplace_back(key, write_field_path(Provenance::constant("field"),
                                                path, index + 1, value));
    }
  }
  return join_overall_keep_fields(base, value, std::move(fields));
}

}  // namespace

const FunctionDecl* ProvenanceEngine::Impl::declaration_for(
    const std::string& symbol, const std::string& spelling) const {
  auto try_lookup = [&](const std::string& key) -> const FunctionDecl* {
    if (key.empty()) return nullptr;
    auto it = symbols.find(key);
    if (it != symbols.end()) return it->second;
    return nullptr;
  };
  if (const FunctionDecl* decl = try_lookup(symbol)) return decl;
  if (const FunctionDecl* decl = try_lookup(spelling)) return decl;
  const std::string ns = normalize_symbol_suffix(symbol);
  const std::string np = normalize_symbol_suffix(spelling);
  if (const FunctionDecl* decl = try_lookup(ns)) return decl;
  if (const FunctionDecl* decl = try_lookup(np)) return decl;
  if (const FunctionDecl* decl = try_lookup(replace_last_dot(ns, '_')))
    return decl;
  if (const FunctionDecl* decl = try_lookup(replace_all_dots(ns, '_')))
    return decl;
  if (const FunctionDecl* decl = try_lookup(replace_last_dot(np, '_')))
    return decl;
  if (const FunctionDecl* decl = try_lookup(replace_all_dots(np, '_')))
    return decl;
  if (const FunctionDecl* decl = try_lookup(last_segment(ns))) return decl;
  if (const FunctionDecl* decl = try_lookup(last_segment(np))) return decl;
  return nullptr;
}

const Contract* ProvenanceEngine::Impl::find_contract(
    const std::string& symbol, const std::string& spelling) const {
  auto try_lookup = [&](const std::string& key) -> const Contract* {
    if (key.empty()) return nullptr;
    auto it = contracts.find(key);
    if (it != contracts.end()) return &it->second;
    return nullptr;
  };
  if (const Contract* c = try_lookup(symbol)) return c;
  if (const Contract* c = try_lookup(spelling)) return c;
  const std::string ns = normalize_symbol_suffix(symbol);
  const std::string np = normalize_symbol_suffix(spelling);
  if (const Contract* c = try_lookup(ns)) return c;
  if (const Contract* c = try_lookup(np)) return c;
  if (const Contract* c = try_lookup(replace_last_dot(ns, '_'))) return c;
  if (const Contract* c = try_lookup(replace_all_dots(ns, '_'))) return c;
  if (const Contract* c = try_lookup(replace_last_dot(np, '_'))) return c;
  if (const Contract* c = try_lookup(replace_all_dots(np, '_'))) return c;
  if (const Contract* c = try_lookup(last_segment(ns))) return c;
  if (const Contract* c = try_lookup(last_segment(np))) return c;
  return nullptr;
}

bool ProvenanceEngine::Impl::is_library_decl(const FunctionDecl* decl) {
  if (decl == nullptr) return false;
  std::string file = decl->location().file;
  for (char& ch : file) {
    if (ch == '\\') ch = '/';
  }
  // Match a lib/ path segment at any depth so absolute Windows/POSIX
  // source paths to lib/std, lib/sqlite, lib/gpu and other shipped modules
  // are all recognized as reviewed library declarations.
  return file.find("/lib/") != std::string::npos ||
         file.rfind("lib/", 0) == 0;
}

std::string ProvenanceEngine::Impl::symbol_of(
    const FunctionDecl* decl) const {
  if (decl == nullptr) return {};
  auto it = declaration_symbols.find(decl);
  if (it != declaration_symbols.end()) return it->second;
  if (decl->has_link_symbol()) return decl->link_symbol();
  return decl->name();
}

bool ProvenanceEngine::Impl::is_generated_symbol(
    const std::string& symbol) const {
  return symbol.rfind("__nrq_closure_", 0) == 0 ||
         symbol.rfind("__nrq_fn_thunk_", 0) == 0 ||
         symbol.rfind("__nrq_async_", 0) == 0;
}

const Program* ProvenanceEngine::Impl::program_for(
    const FunctionDecl* decl) const {
  if (decl == nullptr) return nullptr;
  auto it = decl_programs.find(decl);
  if (it != decl_programs.end()) return it->second;
  // Fallback for cloned or generated declarations not listed directly in a
  // program: match the symbol's module prefix against program module names.
  const std::string symbol = symbol_of(decl);
  std::size_t dot = symbol.rfind('.');
  while (dot != std::string::npos) {
    auto found = module_programs.find(symbol.substr(0, dot));
    if (found != module_programs.end()) return found->second;
    if (dot == 0) break;
    dot = symbol.rfind('.', dot - 1);
  }
  return nullptr;
}

bool ProvenanceEngine::Impl::is_capability_entry(
    const FunctionDecl* decl) const {
  if (decl == nullptr) return false;
  // `main` and compiler-generated closures/thunks whose enclosing function is
  // exempt are entries: they are checked against the module ceiling but do not
  // need a `@requires` declaration of their own.
  return decl->capability_exempt() || decl->name() == "main";
}

void ProvenanceEngine::Impl::report_capability(
    const SourceLocation& location, const std::string& dedup_key,
    const std::string& detail, const std::string& recommendation,
    const std::string& suggestion) {
  std::string key = "capability:" + location.file + ":" +
                    std::to_string(location.offset) + ":" +
                    std::to_string(location.line) + ":" +
                    std::to_string(location.column) + ":" + dedup_key;
  if (!reported.insert(key).second) return;
  ++diagnostics_checked;
  ++violations_reported;
  const std::string base = "capability violation: " + detail;
  if (policy.mode == NvePolicyMode::Enforce) {
    diagnostics.error(diag::kCapabilityViolation, location, base);
    return;
  }
  const std::string scope_limit =
      "Capability analysis is compile-time only and covers modeled "
      "standard-library operations and explicit declarations; it is not an OS "
      "sandbox or a runtime permission registry and does not cover native code "
      "or runtime attacks. This finding adds no runtime guard and does not "
      "change program semantics.";
  std::string message = std::string(diag::kSecurityBaselineMessage) +
                        ": Capability authority check: " + detail +
                        " Under-declared or missing authority can be used "
                        "beyond the intended least privilege.";
  std::string limits =
      std::string(diag::kSecurityLimitsDisclosure) + " " + scope_limit;
  diagnostics.security_warning(diag::kSecurityAdvisoryCapability, location,
                               std::move(message), recommendation,
                               suggestion, std::move(limits));
  ++advisory_warnings_reported;
}

void ProvenanceEngine::Impl::check_capability_operation(
    const FunctionDecl* decl, const SourceLocation& location,
    const std::string& operation, const std::string& capability) {
  if (!capability_active || decl == nullptr || !location.is_valid()) return;
  const Program* program = program_for(decl);
  static const std::vector<std::string> kEmpty;
  const std::vector<std::string>& ceiling =
      program != nullptr ? program->capability_ceiling() : kEmpty;
  const std::string module_name =
      program != nullptr && !program->module_name().empty()
          ? program->module_name()
          : "<module>";
  const std::string recommendation =
      "Declare the minimal authority: add \"" + capability +
      "\" to the module's @capability(...) ceiling and add @requires(\"" +
      capability + "\") to each non-entry function that performs the "
      "operation (or remove the operation).";
  const std::string suggestion =
      "@capability(\"" + capability + "\") module ...;\n@requires(\"" +
      capability + "\") ... function ...";
  const bool in_ceiling =
      std::find(ceiling.begin(), ceiling.end(), capability) != ceiling.end();
  if (program != nullptr && !in_ceiling) {
    std::string detail = "operation '" + operation + "' requires capability '" +
                         capability + "' but module '" + module_name + "' ";
    if (program->has_capability_annotation()) {
      detail += "declares @capability(" + join_capability_names(ceiling) +
                ") which does not include it";
    } else {
      detail += "declares no @capability(...) ceiling";
    }
    report_capability(location,
                      "ceiling:" + operation + ":" + capability, detail,
                      recommendation, suggestion);
  }
  if (!is_capability_entry(decl)) {
    const std::vector<std::string>& declared =
        decl->requires_capabilities();
    if (std::find(declared.begin(), declared.end(), capability) ==
        declared.end()) {
      std::string detail =
          "function '" + capability_display_name(decl, "") + "' performs '" +
          operation + "' requiring capability '" +
                           capability +
                           "' but does not declare '@requires(\"" +
                           capability + "\")'";
      report_capability(location,
                        "requires:" + operation + ":" + capability, detail,
                        recommendation, suggestion);
    }
  }
}

void ProvenanceEngine::Impl::report_runtime_capability_error(
    const char* code, const SourceLocation& location,
    const std::string& detail) {
  ++diagnostics_checked;
  diagnostics.error(code, location, "runtime capability violation: " + detail);
}

void ProvenanceEngine::Impl::check_runtime_require_policy(
    const SourceLocation& location, const std::string& operation,
    const std::string& capability_list) {
  if (capability_runtime_policy.mode != CapabilityRuntimeMode::Require) return;
  if (operation.empty() || is_runtime_mediated_call(operation)) return;
  report_runtime_capability_error(
      diag::kCapabilityRuntimeRequired, location,
      "protected operation '" + operation + "' requires capability [" +
          capability_list +
          "] but has no runtime-mediated variant; capability runtime mode "
          "'require' fails closed instead of silently using a static-only "
          "path. Use the runtime-mediated operation with an authority handle "
          "or select mode 'optional'.");
}

void ProvenanceEngine::Impl::fill_obligation_metadata(
    SinkObligation& obligation, const Provenance& value,
    const std::string& sink_name, const SourceLocation& location) const {
  obligation.sink = sink_name;
  obligation.value_trace = build_trace(value);
  obligation.value_origins = value.origins;
  obligation.value_param_deps = value.origin_deps;
  obligation.explicit_secret = has_secret_origin_value(value);
  obligation.location = location;
}

std::string ProvenanceEngine::Impl::format_message(
    const SinkObligation& obligation) const {
  std::string sources = origins_to_string(obligation.value_origins);
  if ((obligation.value_origins & ~Origin::Constant) == 0 &&
      obligation.value_param_deps != 0) {
    sources = "untrusted input";
  }
  std::string contexts = obligation.context_name.empty()
                             ? contexts_to_string(obligation.context)
                             : obligation.context_name;
  std::string trace = obligation.value_trace.empty()
                          ? "value"
                          : obligation.value_trace;
  if ((obligation.context & Context::SecretDisclosure) != 0) {
    return "provenance violation: " + sources + " source reaches sink '" +
           obligation.sink + "' through " + trace +
           " without explicit declassification or redaction "
           "(missing secret disclosure clearance)";
  }
  return "provenance violation: " + sources + " source reaches sink '" +
         obligation.sink + "' through " + trace + " without a " + contexts +
         " sanitizer (missing " + contexts + " sanitizer guarantee)";
}

namespace {

struct SecurityAdvisoryInfo {
  const char* code = diag::kSecurityAdvisoryGeneric;
  const char* operation = "Sensitive operation";
  const char* risk = "";
  const char* recommendation = "";
  const char* suggestion = "";
  const char* scope_limit = "";
};

// Chooses the dedicated advisory family from the failing context and origins.
// A concrete operation context wins over the generic secret-origin tag only
// when no operation context is present; a secret value crossing any sensitive
// sink is reported as a secrets/sensitive-flow advisory so the message names
// the exposure risk rather than diluting it into an injection warning.
SecurityAdvisoryInfo classify_security_advisory(const SinkObligation& obligation) {
  const ContextMask ctx = obligation.context;
  auto has = [&](ContextMask bit) { return (ctx & bit) != 0; };
  SecurityAdvisoryInfo info;
  if (has(Context::SecretDisclosure)) {
    info.code = diag::kSecurityAdvisorySecretDisclosure;
    info.operation = "Explicit secret disclosure boundary";
    info.risk =
        "Explicitly classified secret data can be exposed through console or "
        "log output, files, network requests, process arguments/environment "
        "or FFI calls.";
    info.recommendation =
        "Keep classified values out of disclosure boundaries. Use "
        "secret.redact for output, or call secret.declassify only at a "
        "reviewed disclosure point and confirm it with secret.require_public; "
        "enable --nve-policy=enforce to reject proven leaks.";
    info.suggestion =
        "print(secret.redact(secret_value));  // or secret.require_public("
        "secret.declassify(secret_value)) at an explicit disclosure point";
    info.scope_limit =
        "Secret-flow analysis tracks values through modeled assignments, "
        "aggregates, containers, closures, function summaries, modules and "
        "FFI calls. It cannot claim universal erasure or prevent leakage "
        "through copies, registers, stack spills, allocator caches, OS "
        "facilities, hardware or unmodeled external code.";
    return info;
  }
  if ((obligation.value_origins & Origin::Secret) != 0) {
    info.code = diag::kSecurityAdvisorySecrets;
    info.operation = "Secret/sensitive data flow";
    info.risk =
        "Sensitive data reaching a sink can leak through logs, errors, "
        "network responses or persisted state.";
    info.recommendation =
        "Keep secrets out of general data flow: load them only where needed, "
        "redact them before output, and add an explicit NVE verify/reject "
        "clause that enforces the trust and egress rule.";
    info.suggestion =
        "verify runtime { require secret_is_redacted; }  // or keep the "
        "secret inside the trusted boundary";
    info.scope_limit =
        "Secret detection is name-based for environment lookups (SECRET, "
        "TOKEN, PASSWORD, PASSWD, CREDENTIAL, PRIVATE); values from other "
        "sources are not recognized as secrets.";
  } else if (has(Context::SqlSyntax) || has(Context::SqlIdentifier) ||
             has(Context::SqlValue)) {
    info.code = diag::kSecurityAdvisorySql;
    info.operation = "SQL/database operation";
    info.risk =
        "Untrusted text in SQL statement text or an identifier can change the "
        "query structure (SQL injection).";
    info.recommendation =
        "Use constant SQL text with bound parameters (sqlite.Statement_bind_* "
        "/ prepared statements), validate identifiers, and add an explicit NVE "
        "verify/reject clause or enable --nve-policy=enforce.";
    info.suggestion =
        "verify runtime { require query_is_constant_or_bound; }  // prefer "
        "sqlite.Statement_bind_* for values";
    info.scope_limit =
        "Only calls in the provenance contract table are analyzed; SQL built "
        "inside unanalyzed library functions or native FFI is not covered.";
  } else if (has(Context::ShellArgument) || has(Context::ProcessProgram)) {
    info.code = diag::kSecurityAdvisoryProcess;
    info.operation = "Shell/process operation";
    info.risk =
        "Untrusted input selecting a program or shell context can execute "
        "attacker-chosen commands.";
    info.recommendation =
        "Use a fixed executable and pass data as argv entries "
        "(process.Command_arg) instead of shell text, and add an explicit NVE "
        "verify/reject clause or enable --nve-policy=enforce.";
    info.suggestion =
        "verify runtime { require program_is_trusted; }  // pass arguments "
        "as argv, never as shell text";
    info.scope_limit =
        "The analysis covers modeled process/shell sinks; child processes "
        "remain outside this compiler's control and trust boundary.";
  } else if (has(Context::NetworkDestination) || has(Context::NetworkQuery) ||
             has(Context::NetworkPath)) {
    info.code = diag::kSecurityAdvisoryNetwork;
    info.operation = "Network/protocol operation";
    info.risk =
        "Untrusted input controlling a destination, query or path can redirect "
        "requests, inject protocol data or enable SSRF-style access.";
    info.recommendation =
        "Allow-list destinations or encode components with the matching "
        "sanitizer (url.percent_encode* or sanitize.url_*), and add an "
        "explicit NVE verify/reject clause or enable --nve-policy=enforce.";
    info.suggestion =
        "verify runtime { require destination_is_allowed; }  // validate host "
        "and encode path/query components";
    info.scope_limit =
        "Destination and encoding contracts are modeled for shipped HTTP, "
        "socket, TLS and URL helpers; custom protocol text is not parsed.";
  } else if (has(Context::Deserialization)) {
    info.code = diag::kSecurityAdvisoryDeserialization;
    info.operation = "Deserialization/untrusted parsing boundary";
    info.risk =
        "Untrusted serialized input can trigger malformed structures, resource "
        "exhaustion or logic that assumes trusted fields.";
    info.recommendation =
        "Parse with bounded depth and size limits, validate every field before "
        "use, and add an explicit NVE verify/reject clause or enable "
        "--nve-policy=enforce.";
    info.suggestion =
        "verify runtime { require parsed_value_is_valid; }  // bound depth and "
        "input size before parsing";
    info.scope_limit =
        "Parsing results are tainted by contract; the analysis does not prove "
        "that schema validation inside application code is complete.";
  } else if (has(Context::FilesystemPath)) {
    info.code = diag::kSecurityAdvisoryFilesystem;
    info.operation = "Filesystem path operation";
    info.risk =
        "Untrusted input in a path can escape the intended directory or touch "
        "files the program is not meant to access.";
    info.recommendation =
        "Normalize and confine paths to a trusted root, validate every segment "
        "(sanitize.path_segment), and add an explicit NVE verify/reject clause "
        "or enable --nve-policy=enforce.";
    info.suggestion =
        "verify runtime { require path_stays_within_root; }  // join only "
        "validated path segments";
    info.scope_limit =
        "Path contracts cover shipped filesystem, archive and file helpers; "
        "symlink and operating-system policy effects remain your responsibility.";
  } else if (has(Context::AuthBoundary)) {
    info.code = diag::kSecurityAdvisoryAuth;
    info.operation = "Authentication/authorization boundary";
    info.risk =
        "Untrusted input crossing an auth boundary can bypass identity or "
        "permission checks if it is trusted without verification.";
    info.recommendation =
        "Validate credentials and decisions at the boundary, fail closed, and "
        "add an explicit NVE verify/reject clause that names the required "
        "check.";
    info.suggestion =
        "verify runtime { require identity_is_verified; }  // fail closed on "
        "missing or invalid credentials";
    info.scope_limit =
        "No shipped standard-library authentication API is modeled yet; this "
        "advisory only fires for flows explicitly reaching an AuthBoundary "
        "contract.";
  } else if (has(Context::ResourceBudget)) {
    info.code = diag::kSecurityAdvisoryResource;
    info.operation = "Resource exhaustion/concurrency operation";
    info.risk =
        "Untrusted input controlling blocking or resource-consuming work can "
        "stall the program or exhaust time/worker budgets.";
    info.recommendation =
        "Clamp untrusted durations or counts to a trusted bound, prefer "
        "deadlines/timeouts, and add an explicit NVE verify/reject clause or "
        "enable --nve-policy=enforce.";
    info.suggestion =
        "verify runtime { require duration_within_budget; }  // clamp sleep or "
        "work counts to a fixed maximum";
    info.scope_limit =
        "Provenance models only the listed sleep entry points here; arbitrary "
        "loops, allocations and concurrency remain NCA advisory concerns and "
        "are not claimed covered.";
  } else if (has(Context::MemoryIndex) ||
             (obligation.value_origins & Origin::Ffi) != 0) {
    info.code = diag::kSecurityAdvisoryFfiUnsafe;
    info.operation = "FFI/unsafe memory operation";
    info.risk =
        "Untrusted values used as memory indexes or derived from FFI can cause "
        "out-of-bounds access or corrupt state.";
    info.recommendation =
        "Bounds-check indexes, validate FFI results at the boundary, and add "
        "an explicit NVE verify/reject clause or enable --nve-policy=enforce.";
    info.suggestion =
        "verify runtime { require index < length; }  // validate FFI results "
        "before use";
    info.scope_limit =
        "Memory-index obligations are checked only where provenance models the "
        "indexed access; native code inside FFI is outside NVE's guarantees.";
  } else {
    info.code = diag::kSecurityAdvisoryGeneric;
    info.operation = "Sensitive operation";
    info.risk =
        "Untrusted input reaches a sensitive sink without a matching "
        "sanitizer or explicit NVE guarantee.";
    info.recommendation =
        "Validate or sanitize the value for this sink, then add an explicit "
        "NVE verify/reject clause or enable --nve-policy=enforce.";
    info.suggestion =
        "verify runtime { require input_is_validated; }  // or apply the "
        "sink-specific sanitizer";
    info.scope_limit =
        "This generic advisory covers modeled sensitive sinks without a more "
        "specific operation family.";
  }
  return info;
}

}  // namespace

void ProvenanceEngine::Impl::report_violation(
    const SinkObligation& obligation_in, const SourceLocation& location,
    bool muted) {
  if (muted) return;
  SinkObligation obligation = obligation_in;
  if ((obligation.context & Context::SecretDisclosure) != 0 &&
      !obligation.explicit_secret) {
    obligation.context &= ~static_cast<ContextMask>(Context::SecretDisclosure);
    if (obligation.context == 0) return;
  }
  const SourceLocation& loc =
      location.is_valid() ? location : obligation.location;
  std::string key = loc.file + ":" + std::to_string(loc.offset) + ":" +
                    std::to_string(loc.line) + ":" +
                    std::to_string(loc.column) + ":" + obligation.sink + ":" +
                    std::to_string(obligation.context);
  if (!reported.insert(key).second) return;
  ++diagnostics_checked;
  ++violations_reported;
  if (policy.mode == NvePolicyMode::Enforce) {
    std::string message = format_message(obligation);
    if ((obligation.context & Context::SecretDisclosure) != 0) {
      message +=
          " (explicit secret disclosure: use secret.redact for output or "
          "secret.declassify only at a reviewed disclosure boundary)";
    }
    diagnostics.error(diag::kProvenanceViolation, loc, std::move(message));
    return;
  }
  // Advisory policy: compile-time warning only. No runtime guard, metadata
  // or verification-table entry is produced for this finding.
  const SecurityAdvisoryInfo info = classify_security_advisory(obligation);
  std::string detail = format_message(obligation);
  const std::string prefix = "provenance violation: ";
  if (detail.rfind(prefix, 0) == 0) detail.erase(0, prefix.size());
  if (!detail.empty() && detail.back() != '.') detail += ".";
  std::string message = std::string(diag::kSecurityBaselineMessage) + ": " +
                        info.operation + ": " + detail + " " + info.risk;
  std::string limits = std::string(diag::kSecurityLimitsDisclosure) + " " +
                       info.scope_limit +
                       " This advisory is compile-time only: it adds no "
                       "runtime guard and does not change program semantics.";
  diagnostics.security_warning(info.code, loc, std::move(message),
                               info.recommendation, info.suggestion,
                               std::move(limits));
  ++advisory_warnings_reported;
}

void ProvenanceEngine::Impl::report_explicit_secret_failure(
    const std::string& function_name, const SourceLocation& location,
    const std::string& value_trace) {
  const std::string key =
      "explicit-secret:" + location.file + ":" + std::to_string(location.offset) +
      ":" + std::to_string(location.line) + ":" +
      std::to_string(location.column) + ":" + function_name;
  if (!reported.insert(key).second) return;
  std::string message =
      "explicit secret guarantee '" + function_name +
      "' failed: value";
  if (!value_trace.empty()) message += " ('" + value_trace + "')";
  message +=
      " is still secret-classified; declassify it explicitly only after a "
      "reviewed disclosure decision or redact it instead";
  diagnostics.error(diag::kSecretGuaranteeViolation, location,
                    std::move(message));
}

void ProvenanceEngine::Impl::record_edge(const FunctionDecl* caller,
                                         const FunctionDecl* callee) {
  if (caller == nullptr || callee == nullptr) return;
  called_decls.insert(callee);
  call_edges[caller].insert(callee);
}

void ProvenanceEngine::Impl::report_root_obligation(
    const SinkObligation& obligation, const std::string& function_name) {
  SinkObligation copy = obligation;
  if ((copy.value_origins & ~Origin::Constant) == 0) {
    copy.value_origins = 0;
    if (copy.value_param_deps == 0) copy.value_param_deps = ~std::uint64_t{0};
    if (copy.value_trace.empty() ||
        copy.value_trace.find("parameter") == std::string::npos) {
      copy.value_trace = "parameter input of '" + function_name + "'";
    }
  }
  // Any parameter bit that reaches a sink is untrusted for a root function.
  for (std::size_t i = 0; i < kContextCount; ++i) {
    if (copy.context & (1u << i)) {
      Requirement& req = copy.reqs[i];
      if (!req.unconditional) {
        copy.value_param_deps |= req.safe_reqs | req.trusted_reqs;
      }
    }
  }
  report_violation(copy, copy.location, false);
}


struct ProvenanceEngine::Impl::Analyzer {
  Impl& owner;
  const FunctionDecl* decl = nullptr;
  std::string symbol;
  State state;
  std::size_t next_slot = 0;
  std::size_t next_pointee = 0;
  Provenance return_acc;
  bool has_return = false;
  bool return_is_void = false;
  std::vector<SinkObligation> obligations;
  // NVE Phase 8.3: checked capability uses whose token authority depends on
  // formal parameters; resolved at each call site (or propagated outward).
  std::vector<CapabilityDemand> capability_demands;
  std::size_t fixed_violations = 0;
  bool muted = false;
  std::vector<LoopFrame*> loop_frames;
  std::vector<AttemptFrame*> attempt_frames;
  bool saw_goto = false;
  bool goto_conservative = false;
  std::unordered_map<const void*, int> decl_slots;
  std::unordered_map<std::string, std::vector<State>> goto_label_states;
  std::vector<Provenance> initial_slots;
  std::vector<Provenance> initial_pointees;
  ClosureShape* shape = nullptr;

  Analyzer(Impl& owner_in, const FunctionDecl* decl_in, std::string symbol_in);

  void ensure_state(State& s);
  int new_slot();
  int new_pointee();
  Binding* lookup_binding(State& s, const std::string& name);
  int slot_for_decl(const void* key);
  void bind_new(State& s, const void* key, const std::string& name,
                const Provenance& value, const Type& type);
  void bind_existing(State& s, const std::string& name, int slot,
                     const Type& type);
  void push_scope(State& s);
  void pop_scope(State& s);
  Provenance storage_value(State& s, int id);
  void storage_assign(State& s, int id, const Provenance& value);
  void join_state(State& target, const State& other);
  bool states_equal(const State& a, const State& b) const;
  bool constant_int(const Expr& expr, long long& out) const;
  bool literal_string(const Expr& expr, std::string& out) const;
  bool is_constant_value(const Provenance& value) const;

  AliasRef resolve_lvalue(const Expr& expr, State& s);
  AliasRef deref_alias(const AliasRef& operand_lv, State& s);
  Provenance read_lvalue(const AliasRef& lv, State& s);
  void write_lvalue(const AliasRef& lv, const Provenance& value, State& s,
                    bool strong = true);
  Provenance deref_prov(const Provenance& value, State& s);
  Provenance make_pointer(const AliasRef& lv);

  Provenance eval_expr(const Expr& expr, State& s);
  Provenance eval_binary(const BinaryExpr& expr, State& s);
  Provenance eval_member(const MemberAccessExpr& expr, State& s);
  Provenance eval_index(const IndexExpr& expr, State& s);
  Provenance eval_closure(const ClosureExpr& expr, State& s);
  Provenance eval_match_expr(const MatchExpr& expr, State& s);
  Provenance eval_attempt_expr(const AttemptExpr& expr, State& s);
  Provenance eval_arm_body(const Stmt* body, State& s);

  Provenance eval_call(const CallExpr& call, State& s);
  Provenance apply_contract(const CallExpr& call, const Contract& contract,
                            const std::vector<Provenance>& explicit_args,
                            const Provenance& receiver,
                            bool runtime_receiver,
                            const std::vector<AliasRef>& explicit_lvalues,
                            const AliasRef& receiver_lvalue, State& s);
  void apply_mutation(const MutationSpec& mutation, int target_expr,
                      bool receiver_target,
                      const std::vector<Provenance>& explicit_args,
                      const Provenance& receiver,
                      const std::vector<AliasRef>& explicit_lvalues,
                      const AliasRef& receiver_lvalue, State& s,
                      const Provenance& appended, bool has_appended,
                      const std::optional<std::uint64_t>& full_count);
  Provenance call_user(const CallExpr& call, const FunctionDecl* callee,
                       const std::string& callee_symbol,
                       std::vector<Provenance>& actuals,
                       std::vector<std::vector<int>>& actual_targets,
                       State& s,
                       const std::vector<ClosureBinding>* closure_captures,
                       const AliasRef* closure_lvalue);
  struct FreshPointeeContext {
    State* state = nullptr;
    const FunctionSummary* summary = nullptr;
    // Caller-local storage id per callee fresh pointee index; 0 means the
    // caller has not allocated storage for that pointee yet.
    std::vector<int> mapped;
  };
  Provenance instantiate_provenance(
      const Provenance& formal, const std::vector<Provenance>& actuals,
      const std::string& callee_symbol,
      FreshPointeeContext* fresh = nullptr);
  SinkObligation instantiate_obligation(
      const SinkObligation& formal, const std::vector<Provenance>& actuals,
      bool& satisfied) const;
  void apply_summary_effects(
      const FunctionSummary& summary,
      const std::vector<Provenance>& actuals,
      const std::vector<std::vector<int>>& actual_targets, State& s,
      const std::vector<ClosureBinding>* closure_captures,
      const AliasRef* closure_lvalue);
  void check_sink(const Provenance& value, ContextMask mask,
                  const std::string& sink_name,
                  const SourceLocation& location);
  // NVE Phase 8.3: verify that a token's static authority includes
  // 'capability', recording a parameter-dependent demand when the authority
  // is supplied by the function's own formal parameters.
  void check_token_authority(const Provenance& token,
                             const std::string& capability,
                             const SourceLocation& location,
                             const std::string& context);

  void bind_pattern(const Pattern* pattern, const Provenance& subject,
                    State& s);
  void bind_is_bindings(const IsExpr& test, const Provenance& subject,
                        State& s);
  void exec_stmt(const Stmt& stmt, State& s);
  void exec_block(const BlockStmt& block, State& s);
  FunctionSummary finish();
};

ProvenanceEngine::Impl::Analyzer::Analyzer(Impl& owner_in,
                                           const FunctionDecl* decl_in,
                                           std::string symbol_in)
    : owner(owner_in), decl(decl_in), symbol(std::move(symbol_in)) {
  state.scopes.emplace_back();
  return_is_void = decl != nullptr && decl->return_type().is_void();

  auto shape_lookup = [&](const std::string& key) -> ClosureShape* {
    if (key.empty()) return nullptr;
    auto it = owner.closure_shapes.find(key);
    return it == owner.closure_shapes.end() ? nullptr : &it->second;
  };
  if (decl != nullptr) {
    shape = shape_lookup(symbol);
    if (shape == nullptr) shape = shape_lookup(decl->name());
    if (shape == nullptr && decl->has_link_symbol()) {
      shape = shape_lookup(decl->link_symbol());
    }
  }

  if (decl != nullptr) {
    const std::size_t parameter_count = decl->parameters().size();
    for (std::size_t i = 0; i < parameter_count; ++i) {
      const Parameter& parameter = decl->parameters()[i];
      Provenance prov = Provenance::parameter(i, parameter.name);
      if (type_is_capability(parameter.type)) {
        // A Capability-typed formal parameter is a token whose authority is
        // supplied by the actual argument through summary instantiation.
        prov.capability_token = true;
        prov.capability_param_deps = bit_for(i);
      }
      int slot = new_slot();
      state.slots[slot] = prov;
      // Allocate one pointee slot per parameter position so that a negative
      // target id -(i + 1) always denotes parameter i's pointee and maps to
      // the i-th actual argument when a summary is instantiated.
      int pid = new_pointee();
      if (type_needs_pointer_effect(parameter)) {
        Provenance pointee = prov;
        if (i == 0 && shape != nullptr && shape->has_env) {
          std::vector<std::pair<std::string, Provenance>> fields;
          for (std::size_t fi = 0; fi < shape->captures.size(); ++fi) {
            const ClosureBinding& capture = shape->captures[fi];
            Provenance capture_param = Provenance::parameter(
                parameter_count + fi, capture.name);
            capture_param.capability_token = true;
            capture_param.capability_param_deps = bit_for(parameter_count + fi);
            Provenance field_value = capture_param;
            if (capture.by_cell) {
              field_value = Provenance::constant("capture cell");
              set_field(field_value, "pointee", capture_param);
            }
            fields.emplace_back(capture.field_name, field_value);
            fields.emplace_back("capture:" + capture.field_name, field_value);
          }
          pointee.fields = std::move(fields);
        }
        state.pointees[-pid - 1] = pointee;
        prov.targets.push_back(pid);
        state.slots[slot] = prov;
      }
      bind_existing(state, parameter.name, slot, parameter.type);
    }
  }
  initial_slots = state.slots;
  initial_pointees = state.pointees;
}

void ProvenanceEngine::Impl::Analyzer::ensure_state(State& s) {
  if (s.slots.size() < next_slot) {
    s.slots.resize(next_slot, Provenance::constant("uninitialized"));
  }
  if (s.pointees.size() < next_pointee) {
    s.pointees.resize(next_pointee, Provenance::constant("uninitialized"));
  }
}

int ProvenanceEngine::Impl::Analyzer::new_slot() {
  int id = static_cast<int>(next_slot++);
  ensure_state(state);
  state.slots[id] = Provenance::constant("uninitialized");
  return id;
}

int ProvenanceEngine::Impl::Analyzer::new_pointee() {
  std::size_t index = next_pointee++;
  ensure_state(state);
  state.pointees[index] = Provenance::constant("uninitialized");
  return -static_cast<int>(index) - 1;
}

Binding* ProvenanceEngine::Impl::Analyzer::lookup_binding(
    State& s, const std::string& name) {
  for (auto it = s.scopes.rbegin(); it != s.scopes.rend(); ++it) {
    auto found = it->bindings.find(name);
    if (found != it->bindings.end()) return &found->second;
  }
  return nullptr;
}

int ProvenanceEngine::Impl::Analyzer::slot_for_decl(const void* key) {
  auto found = decl_slots.find(key);
  if (found != decl_slots.end()) return found->second;
  int id = new_slot();
  decl_slots.emplace(key, id);
  return id;
}

void ProvenanceEngine::Impl::Analyzer::bind_new(State& s, const void* key,
                                                const std::string& name,
                                                const Provenance& value,
                                                const Type& type) {
  int slot = slot_for_decl(key);
  ensure_state(s);
  if (static_cast<std::size_t>(slot) < s.slots.size()) {
    s.slots[slot] = value;
  }
  bind_existing(s, name, slot, type);
}

void ProvenanceEngine::Impl::Analyzer::bind_existing(State& s,
                                                     const std::string& name,
                                                     int slot,
                                                     const Type& type) {
  if (s.scopes.empty()) s.scopes.emplace_back();
  s.scopes.back().bindings[name] = Binding{slot, type};
}

void ProvenanceEngine::Impl::Analyzer::push_scope(State& s) {
  s.scopes.emplace_back();
}

void ProvenanceEngine::Impl::Analyzer::pop_scope(State& s) {
  if (s.scopes.empty()) return;
  std::vector<const Expr*> cleanups = std::move(s.scopes.back().cleanups);
  for (auto it = cleanups.rbegin(); it != cleanups.rend(); ++it) {
    if (*it != nullptr) (void)eval_expr(**it, s);
  }
  if (s.scopes.size() > 1) s.scopes.pop_back();
}

Provenance ProvenanceEngine::Impl::Analyzer::storage_value(State& s, int id) {
  ensure_state(s);
  if (id >= 0) {
    if (static_cast<std::size_t>(id) >= s.slots.size()) {
      return Provenance::constant("uninitialized");
    }
    return s.slots[id];
  }
  std::size_t index = static_cast<std::size_t>(-id - 1);
  if (index >= s.pointees.size()) {
    return Provenance::constant("uninitialized");
  }
  return s.pointees[index];
}

void ProvenanceEngine::Impl::Analyzer::storage_assign(State& s, int id,
                                                      const Provenance& value) {
  ensure_state(s);
  if (id >= 0) {
    if (static_cast<std::size_t>(id) < s.slots.size()) {
      s.slots[id] = value;
    }
    return;
  }
  std::size_t index = static_cast<std::size_t>(-id - 1);
  if (index < s.pointees.size()) s.pointees[index] = value;
}

void ProvenanceEngine::Impl::Analyzer::join_state(State& target,
                                                  const State& other_in) {
  if (!other_in.reachable) return;
  ensure_state(target);
  State other = other_in;
  ensure_state(other);
  if (!target.reachable) {
    auto scopes = target.scopes;
    target = other;
    if (!scopes.empty()) target.scopes = scopes;
    return;
  }
  for (std::size_t i = 0; i < target.slots.size(); ++i) {
    if (i < other.slots.size()) {
      target.slots[i] = join_provenance(target.slots[i], other.slots[i]);
    }
  }
  for (std::size_t i = 0; i < target.pointees.size(); ++i) {
    if (i < other.pointees.size()) {
      target.pointees[i] =
          join_provenance(target.pointees[i], other.pointees[i]);
    }
  }
  target.reachable = true;
}

bool ProvenanceEngine::Impl::Analyzer::states_equal(const State& a,
                                                    const State& b) const {
  if (a.slots.size() != b.slots.size() ||
      a.pointees.size() != b.pointees.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.slots.size(); ++i) {
    if (!same_provenance(a.slots[i], b.slots[i])) return false;
  }
  for (std::size_t i = 0; i < a.pointees.size(); ++i) {
    if (!same_provenance(a.pointees[i], b.pointees[i])) return false;
  }
  return true;
}

bool ProvenanceEngine::Impl::Analyzer::constant_int(const Expr& expr,
                                                    long long& out) const {
  if (expr.kind() == Expr::Kind::IntegerLiteral) {
    out = static_cast<const IntegerLiteralExpr&>(expr).value();
    return true;
  }
  if (expr.kind() == Expr::Kind::Name) {
    const auto& name = static_cast<const NameExpr&>(expr);
    if (name.folded_constant().kind == FoldedConstant::Kind::Int) {
      out = name.folded_constant().int_value;
      return true;
    }
  }
  if (expr.kind() == Expr::Kind::MemberAccess) {
    const auto& member = static_cast<const MemberAccessExpr&>(expr);
    if (member.folded_constant().kind == FoldedConstant::Kind::Int) {
      out = member.folded_constant().int_value;
      return true;
    }
  }
  return false;
}

bool ProvenanceEngine::Impl::Analyzer::literal_string(
    const Expr& expr, std::string& out) const {
  if (expr.kind() == Expr::Kind::StringLiteral) {
    out = static_cast<const StringLiteralExpr&>(expr).value();
    return true;
  }
  if (expr.kind() == Expr::Kind::Name) {
    const auto& name = static_cast<const NameExpr&>(expr);
    if (name.folded_constant().kind == FoldedConstant::Kind::String) {
      out = name.folded_constant().string_value;
      return true;
    }
  }
  if (expr.kind() == Expr::Kind::MemberAccess) {
    const auto& member = static_cast<const MemberAccessExpr&>(expr);
    if (member.folded_constant().kind == FoldedConstant::Kind::String) {
      out = member.folded_constant().string_value;
      return true;
    }
  }
  return false;
}

bool ProvenanceEngine::Impl::Analyzer::is_constant_value(
    const Provenance& value) const {
  return (value.origins & ~Origin::Constant) == 0 &&
         value.origin_deps == 0 &&
         value.trust.kind == TrustFormula::Kind::Always && !value.unknown;
}

AliasRef ProvenanceEngine::Impl::Analyzer::resolve_lvalue(const Expr& expr,
                                                          State& s) {
  AliasRef out;
  switch (expr.kind()) {
    case Expr::Kind::Name: {
      const auto& name = static_cast<const NameExpr&>(expr);
      if (Binding* binding = lookup_binding(s, name.name())) {
        out.storages.push_back(binding->slot);
        out.valid = true;
      }
      return out;
    }
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      if (unary.op() == UnaryOp::Dereference) {
        AliasRef operand_lv = resolve_lvalue(unary.operand(), s);
        if (operand_lv.valid) return deref_alias(operand_lv, s);
        Provenance pointer = eval_expr(unary.operand(), s);
        auto pointee = find_field(pointer, "pointee");
        if (pointee) return out;
        if (!pointer.targets.empty()) {
          out.storages = pointer.targets;
          out.valid = true;
        }
        return out;
      }
      if (unary.op() == UnaryOp::AddressOf) return out;
      break;
    }
    case Expr::Kind::MemberAccess: {
      const auto& member = static_cast<const MemberAccessExpr&>(expr);
      AliasRef base = resolve_lvalue(member.base(), s);
      if (!base.valid) return out;
      const bool pointer_base =
          member.is_deref_access() || member.base().type().is_pointer() ||
          member.base().type().is_readonly_reference() ||
          member.base().type().is_managed_pointer();
      if (pointer_base) {
        base = deref_alias(base, s);
        if (!base.valid) return out;
      }
      if (member.is_tuple_access()) {
        base.path.push_back("elem:" + std::to_string(member.tuple_index()));
      } else {
        base.path.push_back(member.member());
      }
      return base;
    }
    case Expr::Kind::Index: {
      const auto& index = static_cast<const IndexExpr&>(expr);
      AliasRef base = resolve_lvalue(index.base(), s);
      if (!base.valid) return out;
      const bool pointer_base = index.base().type().is_pointer() ||
                                index.base().type().is_readonly_reference() ||
                                index.base().type().is_managed_pointer();
      if (pointer_base) {
        base = deref_alias(base, s);
        if (!base.valid) return out;
      }
      long long value = 0;
      if (constant_int(index.index(), value)) {
        base.path.push_back("elem:" + std::to_string(value));
      } else {
        base.path.push_back("elem:*");
        (void)eval_expr(index.index(), s);
      }
      return base;
    }
    case Expr::Kind::Readonly:
      return resolve_lvalue(static_cast<const ReadonlyExpr&>(expr).operand(), s);
    case Expr::Kind::Old:
      return resolve_lvalue(static_cast<const OldExpr&>(expr).operand(), s);
    default:
      break;
  }
  return out;
}

AliasRef ProvenanceEngine::Impl::Analyzer::deref_alias(
    const AliasRef& operand_lv, State& s) {
  AliasRef out;
  if (!operand_lv.valid) return out;
  Provenance value = read_lvalue(operand_lv, s);
  if (find_field(value, "pointee")) {
    out = operand_lv;
    out.path.push_back("pointee");
    out.valid = true;
    return out;
  }
  if (!value.targets.empty()) {
    out.storages = value.targets;
    out.valid = true;
  }
  return out;
}

Provenance ProvenanceEngine::Impl::Analyzer::read_lvalue(const AliasRef& lv,
                                                         State& s) {
  if (!lv.valid || lv.storages.empty()) {
    return Provenance::constant("uninitialized");
  }
  Provenance result;
  bool first = true;
  for (int id : lv.storages) {
    Provenance value = storage_value(s, id);
    value = read_field_path(value, lv.path, 0);
    result = first ? value : join_provenance(result, value);
    first = false;
  }
  return result;
}

void ProvenanceEngine::Impl::Analyzer::write_lvalue(const AliasRef& lv,
                                                    const Provenance& value,
                                                    State& s, bool strong) {
  if (!lv.valid || lv.storages.empty()) return;
  const bool single = lv.storages.size() == 1 && strong;
  for (int id : lv.storages) {
    Provenance old = storage_value(s, id);
    // Secret classification attaches to the classified storage, not only to
    // the value that happened to seed it: storing into a field or element of
    // secret-classified storage cannot make that part of the storage public.
    Provenance written = value;
    if (!lv.path.empty() && (old.origins & Origin::Secret) != 0) {
      written = mark_secret_value(value);
    }
    if (single) {
      if (lv.path.empty()) {
        storage_assign(s, id, written);
      } else {
        Provenance updated = write_field_path(old, lv.path, 0, written);
        storage_assign(s, id, updated);
      }
    } else {
      Provenance updated;
      if (lv.path.empty()) {
        updated = join_provenance(old, written);
      } else {
        Provenance field_updated = write_field_path(old, lv.path, 0, written);
        updated = join_provenance(old, field_updated);
      }
      storage_assign(s, id, updated);
    }
  }
}

Provenance ProvenanceEngine::Impl::Analyzer::make_pointer(const AliasRef& lv) {
  Provenance pointer = Provenance::constant("address");
  if (lv.valid) pointer.targets = lv.storages;
  return pointer;
}

Provenance ProvenanceEngine::Impl::Analyzer::deref_prov(
    const Provenance& value, State& s) {
  auto pointee = find_field(value, "pointee");
  if (pointee) return *pointee;
  if (!value.targets.empty()) {
    Provenance result;
    bool first = true;
    for (int id : value.targets) {
      Provenance target = storage_value(s, id);
      result = first ? target : join_provenance(result, target);
      first = false;
    }
    return result;
  }
  return transform_value(value, "dereference");
}

Provenance ProvenanceEngine::Impl::Analyzer::eval_binary(
    const BinaryExpr& expr, State& s) {
  if (expr.has_desugared()) {
    return eval_expr(expr.desugared(), s);
  }
  Provenance lhs = eval_expr(expr.lhs(), s);
  Provenance rhs = eval_expr(expr.rhs(), s);
  if (is_constant_value(lhs) && is_constant_value(rhs)) {
    return Provenance::constant("expression");
  }
  if (expr.op() == BinaryOp::Add && expr.type().is_string() &&
      (expr.lhs().type().is_string() || expr.rhs().type().is_string())) {
    return concat_values({lhs, rhs}, "concatenation", false);
  }
  return transform_value(join_provenance(lhs, rhs), "binary operation");
}

Provenance ProvenanceEngine::Impl::Analyzer::eval_member(
    const MemberAccessExpr& expr, State& s) {
  if (expr.is_enum_variant() || expr.is_adt_unit_variant()) {
    return Provenance::constant("enum variant");
  }
  if (expr.folded_constant().is_valid()) {
    return Provenance::constant("constant");
  }
  Provenance base = eval_expr(expr.base(), s);
  if (expr.is_deref_access() || expr.base().type().is_pointer() ||
      expr.base().type().is_readonly_reference() ||
      expr.base().type().is_managed_pointer()) {
    base = deref_prov(base, s);
  }
  std::string key = expr.is_tuple_access()
                        ? ("elem:" + std::to_string(expr.tuple_index()))
                        : expr.member();
  return read_field_path(base, {key}, 0);
}

Provenance ProvenanceEngine::Impl::Analyzer::eval_index(const IndexExpr& expr,
                                                        State& s) {
  Provenance base = eval_expr(expr.base(), s);
  if (expr.base().type().is_pointer() ||
      expr.base().type().is_readonly_reference() ||
      expr.base().type().is_managed_pointer()) {
    base = deref_prov(base, s);
  }
  Provenance index = eval_expr(expr.index(), s);
  check_sink(index, Context::MemoryIndex, "memory index", expr.index().location());
  long long value = 0;
  if (constant_int(expr.index(), value)) {
    return read_field_path(base, {"elem:" + std::to_string(value)}, 0);
  }
  return read_field_path(base, {"elem:*"}, 0);
}

Provenance ProvenanceEngine::Impl::Analyzer::eval_closure(
    const ClosureExpr& expr, State& s) {
  auto info = std::make_shared<ClosureInfo>();
  info->generated_symbol = expr.generated_symbol();
  info->c_function_symbol = expr.c_function_symbol();
  info->owner = 0;
  ClosureShape closure_shape;
  closure_shape.has_env = !expr.captures().empty();
  Provenance out = Provenance::constant("closure");
  out.closure = info;
  for (const ClosureExpr::Capture& capture : expr.captures()) {
    ClosureBinding binding;
    binding.name = capture.name;
    binding.field_name = capture.field_name;
    binding.by_cell = capture.by_cell;
    binding.slot = -1;
    Provenance captured = Provenance::unknown_value("capture '" +
                                                    capture.name + "'");
    if (Binding* found = lookup_binding(s, capture.name)) {
      binding.slot = found->slot;
      captured = storage_value(s, found->slot);
    }
    Provenance field_value = captured;
    if (capture.by_cell) {
      field_value = Provenance::constant("capture cell");
      field_value.targets = captured.targets;
      set_field(field_value, "pointee", captured);
    }
    info->captures.push_back(binding);
    closure_shape.captures.push_back(binding);
    set_field(out, capture.field_name, field_value);
    set_field(out, "capture:" + capture.field_name, field_value);
  }
  if (!expr.generated_symbol().empty()) {
    owner.closure_shapes[expr.generated_symbol()] = closure_shape;
  }
  if (!expr.c_function_symbol().empty()) {
    owner.closure_shapes[expr.c_function_symbol()] = closure_shape;
  }
  return out;
}

void ProvenanceEngine::Impl::Analyzer::bind_pattern(const Pattern* pattern,
                                                    const Provenance& subject,
                                                    State& s) {
  if (pattern == nullptr) return;
  switch (pattern->kind) {
    case PatternKind::Binding: {
      Provenance value = subject;
      if (pattern->subpattern) {
        bind_pattern(pattern->subpattern.get(), value, s);
      }
      if (!pattern->binding.name.empty()) {
        const Type type = pattern->binding.type.is_valid()
                              ? pattern->binding.type
                              : pattern->resolved_type;
        bind_new(s, pattern, pattern->binding.name, value, type);
      }
      return;
    }
    case PatternKind::Variant: {
      const std::string variant = pattern->pattern_variant_name;
      for (std::size_t i = 0; i < pattern->elements.size(); ++i) {
        const std::string key = payload_field_name(variant, static_cast<int>(i));
        auto found = find_field(subject, key);
        Provenance payload =
            found ? *found : transform_value(subject, "variant payload");
        bind_pattern(pattern->elements[i].get(), payload, s);
      }
      return;
    }
    case PatternKind::Struct: {
      for (const PatternField& field : pattern->fields) {
        auto found = find_field(subject, field.name);
        Provenance value =
            found ? *found : transform_value(subject, "field '" + field.name + "'");
        bind_pattern(field.pattern.get(), value, s);
      }
      return;
    }
    case PatternKind::Tuple:
    case PatternKind::Array: {
      for (std::size_t i = 0; i < pattern->elements.size(); ++i) {
        if (pattern->elements[i]->kind == PatternKind::Rest) continue;
        const std::string key = "elem:" + std::to_string(i);
        auto found = find_field(subject, key);
        Provenance value =
            found ? *found : transform_value(subject, "element");
        bind_pattern(pattern->elements[i].get(), value, s);
      }
      return;
    }
    case PatternKind::Or: {
      if (!pattern->elements.empty()) {
        bind_pattern(pattern->elements.front().get(), subject, s);
      }
      return;
    }
    default:
      return;
  }
}

void ProvenanceEngine::Impl::Analyzer::bind_is_bindings(
    const IsExpr& test, const Provenance& subject, State& s) {
  const std::string variant = test.variant_name();
  for (std::size_t i = 0; i < test.bindings().size(); ++i) {
    const SwitchPatternBinding& binding = test.bindings()[i];
    if (binding.name.empty()) continue;
    auto found = find_field(subject,
                            payload_field_name(variant, static_cast<int>(i)));
    Provenance value =
        found ? *found : transform_value(subject, "variant payload");
    bind_new(s, &binding, binding.name, value, binding.type);
  }
}

Provenance ProvenanceEngine::Impl::Analyzer::eval_arm_body(const Stmt* body,
                                                           State& s) {
  if (body == nullptr) return Provenance::constant("arm");
  exec_stmt(*body, s);
  return Provenance::constant("arm");
}

Provenance ProvenanceEngine::Impl::Analyzer::eval_match_expr(
    const MatchExpr& expr, State& s) {
  Provenance subject = eval_expr(expr.subject(), s);
  Provenance result;
  bool first = true;
  for (const MatchArm& arm : expr.arms()) {
    State arm_state = state;
    push_scope(arm_state);
    if (arm.pattern) {
      bind_pattern(arm.pattern.get(), subject, arm_state);
    } else {
      for (std::size_t i = 0; i < arm.pattern_bindings.size(); ++i) {
        const MatchPatternBinding& binding = arm.pattern_bindings[i];
        if (binding.name.empty()) continue;
        std::string variant = arm.pattern_variant_name;
        auto found = find_field(subject,
                                payload_field_name(variant, static_cast<int>(i)));
        Provenance value =
            found ? *found : transform_value(subject, "variant payload");
        bind_new(arm_state, &binding, binding.name, value, binding.type);
      }
    }
    if (arm.guard) (void)eval_expr(*arm.guard, arm_state);
    Provenance arm_value = arm.body ? eval_expr(*arm.body, arm_state)
                                    : Provenance::constant("arm");
    pop_scope(arm_state);
    join_state(s, arm_state);
    result = first ? arm_value : join_provenance(result, arm_value);
    first = false;
  }
  if (first) return Provenance::constant("match");
  return result;
}

Provenance ProvenanceEngine::Impl::Analyzer::eval_attempt_expr(
    const AttemptExpr& expr, State& s) {
  if (expr.form() == AttemptForm::Grouped) {
    AttemptFrame frame;
    frame.is_group = true;
    attempt_frames.push_back(&frame);
    State body_state = s;
    exec_block(expr.body(), body_state);
    attempt_frames.pop_back();

    // Every path that bubbled an error enters each handler arm. The arms are
    // analysed against a snapshot of the bubbling state so mutations in one
    // arm cannot hide taint seen by another.
    for (const State& bubbled : frame.bubbled_states) {
      for (const AttemptArm& arm : expr.arms()) {
        State arm_state = bubbled;
        push_scope(arm_state);
        if (expr.error_type().is_valid()) {
          Provenance error = frame.has_bubbled
                                 ? frame.bubbled_error
                                 : Provenance::unknown_value("attempt error");
          bind_new(arm_state, &arm, "error", error, expr.error_type());
        }
        AttemptFrame arm_frame;
        attempt_frames.push_back(&arm_frame);
        if (arm.body) exec_stmt(*arm.body, arm_state);
        attempt_frames.pop_back();
        pop_scope(arm_state);
        if (arm_frame.has_value) {
          frame.value = frame.has_value
                            ? join_provenance(frame.value, arm_frame.value)
                            : arm_frame.value;
          frame.has_value = true;
        }
        for (const State& resolved : arm_frame.resolved_states) {
          frame.resolved_states.push_back(resolved);
        }
        if (arm_state.reachable) frame.resolved_states.push_back(arm_state);
      }
    }

    Provenance result = frame.has_value
                            ? frame.value
                            : Provenance::constant("attempt group");
    if (body_state.reachable) {
      result = join_provenance(result,
                               Provenance::constant("attempt group body"));
    }
    State out;
    out.reachable = false;
    if (body_state.reachable) join_state(out, body_state);
    for (const State& resolved : frame.resolved_states) {
      join_state(out, resolved);
    }
    if (out.reachable) {
      out.scopes = s.scopes;
      s = out;
    } else {
      s.reachable = false;
    }
    return result;
  }

  Provenance subject = eval_expr(expr.subject(), s);
  Provenance ok_value = transform_value(subject, "attempt success");
  Provenance error_value = transform_value(subject, "attempt error");
  auto ok = find_field(subject, "Ok:0");
  if (!ok) ok = find_field(subject, "Some:0");
  if (ok) ok_value = *ok;
  auto err = find_field(subject, "Err:0");
  if (!err) err = find_field(subject, "None:0");
  if (err) error_value = *err;

  if (expr.form() == AttemptForm::Bubble) {
    for (auto it = attempt_frames.rbegin(); it != attempt_frames.rend(); ++it) {
      AttemptFrame* frame = *it;
      if (!frame->is_group) continue;
      if (frame->has_bubbled) {
        frame->bubbled_error =
            join_provenance(frame->bubbled_error, error_value);
      } else {
        frame->bubbled_error = error_value;
        frame->has_bubbled = true;
      }
      frame->bubbled_states.push_back(s);
      break;
    }
    return ok_value;
  }

  // Inline form: success yields the unwrapped value; an error runs the arms.
  Provenance result = ok_value;
  for (const AttemptArm& arm : expr.arms()) {
    State arm_state = s;
    push_scope(arm_state);
    if (expr.error_type().is_valid()) {
      bind_new(arm_state, &arm, "error", error_value, expr.error_type());
    }
    AttemptFrame frame;
    attempt_frames.push_back(&frame);
    if (arm.body) exec_stmt(*arm.body, arm_state);
    attempt_frames.pop_back();
    pop_scope(arm_state);
    if (frame.has_value) result = join_provenance(result, frame.value);
    for (const State& resolved : frame.resolved_states) {
      join_state(s, resolved);
    }
    if (arm_state.reachable) {
      // An arm that does not leave control is conservatively treated as
      // producing the error value itself.
      join_state(s, arm_state);
      result = join_provenance(result, error_value);
    }
  }
  return result;
}

Provenance ProvenanceEngine::Impl::Analyzer::eval_expr(const Expr& expr,
                                                       State& s) {
  switch (expr.kind()) {
    case Expr::Kind::IntegerLiteral:
    case Expr::Kind::FloatLiteral:
    case Expr::Kind::CharLiteral:
    case Expr::Kind::StringLiteral:
    case Expr::Kind::BoolLiteral:
      return Provenance::constant("literal");
    case Expr::Kind::ArrayLiteral: {
      const auto& literal = static_cast<const ArrayLiteralExpr&>(expr);
      std::vector<Provenance> elements;
      std::vector<std::pair<std::string, Provenance>> fields;
      for (std::size_t i = 0; i < literal.elements().size(); ++i) {
        Provenance value = eval_expr(*literal.elements()[i], s);
        elements.push_back(value);
        fields.emplace_back("elem:" + std::to_string(i), value);
      }
      Provenance out = elements.empty()
                           ? Provenance::constant("array")
                           : concat_values(elements, "array", false);
      out.fields = std::move(fields);
      return out;
    }
    case Expr::Kind::TupleLiteral: {
      const auto& literal = static_cast<const TupleLiteralExpr&>(expr);
      std::vector<Provenance> elements;
      std::vector<std::pair<std::string, Provenance>> fields;
      for (std::size_t i = 0; i < literal.elements().size(); ++i) {
        Provenance value = eval_expr(*literal.elements()[i], s);
        elements.push_back(value);
        fields.emplace_back("elem:" + std::to_string(i), value);
      }
      Provenance out = elements.empty()
                           ? Provenance::constant("tuple")
                           : concat_values(elements, "tuple", false);
      out.fields = std::move(fields);
      return out;
    }
    case Expr::Kind::StructInit: {
      const auto& init = static_cast<const StructInitExpr&>(expr);
      std::vector<Provenance> values;
      std::vector<std::pair<std::string, Provenance>> fields;
      for (const auto& field : init.field_inits()) {
        Provenance value = eval_expr(*field.second, s);
        values.push_back(value);
        fields.emplace_back(field.first, value);
      }
      for (std::size_t i = 0; i < init.positional_inits().size(); ++i) {
        Provenance value = eval_expr(*init.positional_inits()[i], s);
        values.push_back(value);
        fields.emplace_back("elem:" + std::to_string(i), value);
      }
      Provenance out = values.empty()
                           ? Provenance::constant("struct")
                           : concat_values(values, "struct", false);
      out.fields = std::move(fields);
      return out;
    }
    case Expr::Kind::Name: {
      const auto& name = static_cast<const NameExpr&>(expr);
      AliasRef lv = resolve_lvalue(expr, s);
      if (lv.valid) return read_lvalue(lv, s);
      if (name.is_function_ref()) {
        Provenance ref = Provenance::constant("function reference");
        ref.function_reference = true;
        ref.function_symbol = name.function_ref_symbol();
        return ref;
      }
      if (name.folded_constant().is_valid()) {
        return Provenance::constant("constant");
      }
      return Provenance::unknown_value("unknown name '" + name.name() + "'");
    }
    case Expr::Kind::Index:
      return eval_index(static_cast<const IndexExpr&>(expr), s);
    case Expr::Kind::MemberAccess:
      return eval_member(static_cast<const MemberAccessExpr&>(expr), s);
    case Expr::Kind::Call:
      return eval_call(static_cast<const CallExpr&>(expr), s);
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      if (unary.op() == UnaryOp::AddressOf) {
        AliasRef lv = resolve_lvalue(unary.operand(), s);
        if (lv.valid) {
          Provenance pointer = make_pointer(lv);
          (void)read_lvalue(lv, s);
          return pointer;
        }
        Provenance value = eval_expr(unary.operand(), s);
        return transform_value(value, "address of");
      }
      if (unary.op() == UnaryOp::Dereference) {
        Provenance pointer = eval_expr(unary.operand(), s);
        return deref_prov(pointer, s);
      }
      if (unary.op() == UnaryOp::PreIncrement ||
          unary.op() == UnaryOp::PreDecrement ||
          unary.op() == UnaryOp::PostIncrement ||
          unary.op() == UnaryOp::PostDecrement) {
        AliasRef lv = resolve_lvalue(unary.operand(), s);
        Provenance old = lv.valid ? read_lvalue(lv, s)
                                  : eval_expr(unary.operand(), s);
        Provenance updated = transform_value(old, "increment");
        if (lv.valid) write_lvalue(lv, updated, s);
        return (unary.op() == UnaryOp::PreIncrement ||
                unary.op() == UnaryOp::PreDecrement)
                   ? updated
                   : old;
      }
      Provenance operand = eval_expr(unary.operand(), s);
      if (is_constant_value(operand)) {
        return Provenance::constant("expression");
      }
      return transform_value(operand, "unary operation");
    }
    case Expr::Kind::Binary:
      return eval_binary(static_cast<const BinaryExpr&>(expr), s);
    case Expr::Kind::Cast: {
      const auto& cast = static_cast<const CastExpr&>(expr);
      Provenance operand = eval_expr(cast.operand(), s);
      const Type target = cast.target_type().is_valid()
                              ? cast.target_type()
                              : expr.type();
      const Type source = cast.operand().type();
      if (source.is_string() && target.is_string()) return operand;
      Provenance out = transform_value(operand, "conversion");
      if (target.is_pointer() || source.is_pointer() ||
          target.is_readonly_reference() || source.is_readonly_reference()) {
        out.targets = operand.targets;
        auto pointee = find_field(operand, "pointee");
        if (pointee) set_field(out, "pointee", *pointee);
      }
      return out;
    }
    case Expr::Kind::Conditional: {
      const auto& conditional = static_cast<const ConditionalExpr&>(expr);
      (void)eval_expr(conditional.condition(), s);
      State then_state = s;
      State else_state = s;
      Provenance then_value = eval_expr(conditional.then_value(), then_state);
      Provenance else_value = eval_expr(conditional.else_value(), else_state);
      join_state(s, then_state);
      join_state(s, else_state);
      return join_provenance(then_value, else_value);
    }
    case Expr::Kind::Await:
      return eval_expr(static_cast<const AwaitExpr&>(expr).operand(), s);
    case Expr::Kind::Propagate: {
      const auto& propagate = static_cast<const PropagateExpr&>(expr);
      Provenance operand = eval_expr(propagate.operand(), s);
      auto ok = find_field(operand, "Ok:0");
      if (!ok) ok = find_field(operand, "Some:0");
      auto err = find_field(operand, "Err:0");
      if (!err) err = find_field(operand, "None:0");
      Provenance failure = err ? *err : transform_value(operand, "propagated error");
      if (!muted) {
        return_acc = has_return ? join_provenance(return_acc, failure) : failure;
        has_return = true;
      }
      return ok ? *ok : transform_value(operand, "propagate success");
    }
    case Expr::Kind::Launch: {
      const auto& launch = static_cast<const LaunchExpr&>(expr);
      return eval_call(launch.call(), s);
    }
    case Expr::Kind::Closure:
      return eval_closure(static_cast<const ClosureExpr&>(expr), s);
    case Expr::Kind::Is: {
      const auto& test = static_cast<const IsExpr&>(expr);
      Provenance subject = eval_expr(test.subject(), s);
      if (is_constant_value(subject)) return Provenance::constant("true");
      return transform_value(subject, "type test");
    }
    case Expr::Kind::Attempt:
      return eval_attempt_expr(static_cast<const AttemptExpr&>(expr), s);
    case Expr::Kind::Match:
      return eval_match_expr(static_cast<const MatchExpr&>(expr), s);
    case Expr::Kind::Readonly:
      return eval_expr(static_cast<const ReadonlyExpr&>(expr).operand(), s);
    case Expr::Kind::Old:
      return eval_expr(static_cast<const OldExpr&>(expr).operand(), s);
    case Expr::Kind::Result:
      return Provenance::constant("result");
  }
  return Provenance::unknown_value("unsupported expression");
}


Provenance ProvenanceEngine::Impl::Analyzer::apply_contract(
    const CallExpr& call, const Contract& contract,
    const std::vector<Provenance>& explicit_args, const Provenance& receiver,
    bool runtime_receiver, const std::vector<AliasRef>& explicit_lvalues,
    const AliasRef& receiver_lvalue, State& s) {
  const std::string display =
      call.has_resolved_symbol() && !call.resolved_symbol().empty()
          ? call.resolved_symbol()
          : call.callee();
  auto arg_prov = [&](int index) -> Provenance {
    if (index == kReceiverArg) return receiver;
    if (index >= 0 && static_cast<std::size_t>(index) < explicit_args.size()) {
      return explicit_args[static_cast<std::size_t>(index)];
    }
    return Provenance::constant("missing argument");
  };
  auto arg_lvalue = [&](int index) -> AliasRef {
    if (index == kReceiverArg) return receiver_lvalue;
    if (index >= 0 && static_cast<std::size_t>(index) < explicit_lvalues.size()) {
      return explicit_lvalues[static_cast<std::size_t>(index)];
    }
    return AliasRef{};
  };
  (void)arg_lvalue;
  // Allocates a fresh storage slot owned by this function state and returns
  // its negative storage id. Every alias of a pointer naming it reads and
  // writes the same storage.
  auto allocate_fresh_pointee = [&](Provenance seed) -> int {
    const std::size_t index = next_pointee++;
    ensure_state(s);
    if (s.pointees.size() < next_pointee) {
      s.pointees.resize(next_pointee, Provenance::constant("uninitialized"));
    }
    s.pointees[index] = seed;
    if (&s != &state) {
      ensure_state(state);
      if (state.pointees.size() < next_pointee) {
        state.pointees.resize(next_pointee,
                              Provenance::constant("uninitialized"));
      }
      state.pointees[index] = std::move(seed);
    }
    return -static_cast<int>(index) - 1;
  };

  const std::string capability_operation = normalize_symbol_suffix(display);
  if (!contract.capabilities.empty()) {
    owner.check_runtime_require_policy(
        call.location(), capability_operation,
        join_names(contract.capabilities, ", "));
  }

  auto require_runtime_target = [&](const char* api) -> bool {
    if (owner.capability_runtime_target_available) return true;
    owner.report_runtime_capability_error(
        diag::kCapabilityRuntimeUnsupported, call.location(),
        std::string("capability.") + api +
            " requires explicit runtime capability enforcement, but target '" +
            owner.capability_runtime_target_name +
            "' has no qualified runtime capability implementation; only "
            "Windows x86_64 is qualified");
    return false;
  };
  auto check_runtime_literal = [&](const char* api, std::size_t index,
                                   std::string& operation,
                                   std::string& capability) -> bool {
    if (!require_runtime_target(api)) return false;
    if (index >= call.arguments().size() ||
        !literal_string(*call.arguments()[index], operation)) {
      owner.report_runtime_capability_error(
          diag::kCapabilityRuntimeInvalid, call.location(),
          std::string("capability.") + api +
              " requires a string literal operation name; a computed operation "
              "cannot be enforced at run time");
      return false;
    }
    const char* mapped = capability_for_runtime_operation(operation);
    if (mapped == nullptr) {
      owner.report_runtime_capability_error(
          diag::kCapabilityRuntimeInvalid, call.location(),
          std::string("capability.") + api + " names unknown runtime operation '" +
              operation +
              "'; expected one of fs.read_text, fs.write_text, env.var, "
              "env.exists, env.set, env.remove, net.tcp_connect, tls.connect, "
              "process.run, process.run.isolated, process.run.secure, "
              "audit.configure, audit.read, audit.status, "
              "ipc.listen, ipc.connect");
      return false;
    }
    capability = mapped;
    return true;
  };

  if (owner.capability_active) {
    // Report the base operation name (strip generic-instance mangling) so the
    // diagnostic names e.g. 'secret.declassify' rather than an instance symbol.
    for (const std::string& capability : contract.capabilities) {
      owner.check_capability_operation(decl, call.location(),
                                       capability_operation, capability);
    }
  }

  for (const SinkSpec& sink : contract.sinks) {
    Provenance checked = arg_prov(sink.arg);
    auto pointee = find_field(checked, "pointee");
    if (pointee) checked = join_provenance(checked, *pointee);
    if (!checked.targets.empty()) {
      for (int id : checked.targets) {
        checked = join_provenance(checked, storage_value(s, id));
      }
    }
    check_sink(checked, sink.ctx, display, call.location());
  }

  Provenance result = Provenance::constant("call '" + display + "'");
  switch (contract.result) {
    case Contract::ResultKind::Constant:
      result = Provenance::constant("call '" + display + "'");
      break;
    case Contract::ResultKind::PassArg:
      result = arg_prov(contract.pass_arg);
      break;
    case Contract::ResultKind::PassPointeeArg: {
      Provenance value = arg_prov(contract.pass_arg);
      auto pointee = find_field(value, "pointee");
      if (pointee) {
        result = *pointee;
      } else if (!value.targets.empty()) {
        bool first = true;
        for (int id : value.targets) {
          Provenance target = storage_value(s, id);
          result = first ? target : join_provenance(result, target);
          first = false;
        }
      } else {
        result = transform_value(value, "pointee of call '" + display + "'");
      }
      break;
    }
    case Contract::ResultKind::ConcatArgs: {
      std::vector<Provenance> values;
      if (runtime_receiver) values.push_back(receiver);
      for (const Provenance& value : explicit_args) values.push_back(value);
      result = values.empty()
                   ? Provenance::constant("call '" + display + "'")
                   : concat_values(values, "call '" + display + "'", false);
      break;
    }
    case Contract::ResultKind::TransformArgs: {
      std::vector<Provenance> values;
      if (runtime_receiver) values.push_back(receiver);
      for (const Provenance& value : explicit_args) values.push_back(value);
      if (values.empty()) {
        result = Provenance::constant("call '" + display + "'");
      } else {
        Provenance joined = values.front();
        for (std::size_t i = 1; i < values.size(); ++i) {
          joined = join_provenance(joined, values[i]);
        }
        result = transform_value(joined, "call '" + display + "'");
      }
      break;
    }
    case Contract::ResultKind::Source: {
      OriginMask origin = contract.source_origin;
      if (call.callee() == "env.var" || call.callee() == "env.get" ||
          display == "env.var" || normalize_symbol_suffix(display) == "env.var") {
        std::string name;
        if (!call.arguments().empty() &&
            literal_string(*call.arguments()[0], name) &&
            looks_secret_name(name)) {
          origin = Origin::Secret;
        }
      }
      result = Provenance::source(origin,
                                  display.empty() ? "source" : display);
      break;
    }
    case Contract::ResultKind::Sanitize: {
      result = sanitize_value(arg_prov(0), contract.sanitize_ctx, display);
      break;
    }
    case Contract::ResultKind::SecretClassify: {
      result = mark_secret_value(arg_prov(0));
      // Classifying a pointer or reference also marks the reachable storage so
      // aliases and later dereferences keep the classification.
      for (int id : result.targets) {
        storage_assign(s, id, mark_secret_value(storage_value(s, id)));
      }
      break;
    }
    case Contract::ResultKind::SecretDeclassify: {
      Provenance input = arg_prov(0);
      result = clear_secret_value(input);
      // Explicit declassification of a pointer/reference clears secret marking
      // on reachable storage while preserving independent untrusted origins.
      for (int id : input.targets) {
        storage_assign(s, id, clear_secret_value(storage_value(s, id)));
      }
      break;
    }
    case Contract::ResultKind::SecretRequirePublic: {
      Provenance input = arg_prov(0);
      Provenance checked = input;
      auto pointee = find_field(checked, "pointee");
      if (pointee) checked = join_provenance(checked, *pointee);
      for (int id : input.targets) {
        checked = join_provenance(checked, storage_value(s, id));
      }
      if (is_secret_value(checked)) {
        owner.report_explicit_secret_failure(normalize_symbol_suffix(display),
                                             call.location(), checked.trace);
      }
      result = input;
      break;
    }
    case Contract::ResultKind::SecretStorageAcquire: {
      // A fresh allocation is its own storage: every alias of the returned
      // pointer names this pointee, and no other allocation shares it.
      std::optional<std::uint64_t> secure_bytes;
      if (contract.size_arg >= 0 &&
          static_cast<std::size_t>(contract.size_arg) < call.arguments().size()) {
        long long count = 0;
        if (constant_int(*call.arguments()[contract.size_arg], count) &&
            count > 0) {
          secure_bytes = static_cast<std::uint64_t>(count);
        }
      }
      Provenance seed = mark_secret_value(Provenance::constant("secure storage"));
      seed.secure_allocation_bytes = secure_bytes;
      const int pid = allocate_fresh_pointee(std::move(seed));
      result = mark_secret_value(Provenance::constant("secure allocation"));
      result.secure_allocation_bytes = secure_bytes;
      result.targets.push_back(pid);
      break;
    }
    case Contract::ResultKind::SecretStorageDuplicate: {
      // Explicit duplication is the only sanctioned copy of owned secret
      // storage. The copy is a separate fresh secret pointee; the source
      // remains classified and unchanged.
      std::optional<std::uint64_t> secure_bytes;
      if (contract.size_arg >= 0 &&
          static_cast<std::size_t>(contract.size_arg) < call.arguments().size()) {
        long long count = 0;
        if (constant_int(*call.arguments()[contract.size_arg], count) &&
            count > 0) {
          secure_bytes = static_cast<std::uint64_t>(count);
        }
      }
      Provenance source_value;
      auto pointee = find_field(arg_prov(0), "pointee");
      if (pointee) {
        source_value = *pointee;
      } else if (!arg_prov(0).targets.empty()) {
        bool first = true;
        for (int id : arg_prov(0).targets) {
          Provenance target = storage_value(s, id);
          source_value = first ? target : join_provenance(source_value, target);
          first = false;
        }
      } else {
        source_value = transform_value(arg_prov(0), "secure source");
      }
      // The destination may be a bounded prefix of the source; track the
      // destination's own requested size, never the source allocation size.
      source_value.secure_allocation_bytes = secure_bytes;
      const int pid =
          allocate_fresh_pointee(mark_secret_value(std::move(source_value)));
      result = mark_secret_value(Provenance::constant("secure duplication"));
      result.secure_allocation_bytes = secure_bytes;
      result.targets.push_back(pid);
      break;
    }
    case Contract::ResultKind::CapabilityAcquire: {
      std::string name;
      const bool has_name = !call.arguments().empty() &&
                            literal_string(*call.arguments()[0], name);
      result = Provenance::constant("capability token");
      result.capability_token = true;
      if (!has_name) {
        result.capability_unknown = true;
        if (owner.capability_active) {
          owner.report_capability(
              call.location(), "acquire-literal",
              "capability.acquire requires a string literal capability name; "
              "a computed name cannot be verified statically",
              "Pass a string literal capability name to capability.acquire.",
              "capability.acquire(\"db.access\")");
        }
      } else {
        result.capabilities.push_back(name);
        owner.check_capability_operation(decl, call.location(),
                                         normalize_symbol_suffix(display),
                                         name);
      }
      break;
    }
    case Contract::ResultKind::CapabilityUse: {
      std::string name;
      const bool has_name = call.arguments().size() >= 2 &&
                            literal_string(*call.arguments()[1], name);
      if (!has_name) {
        if (owner.capability_active) {
          owner.report_capability(
              call.location(), "use-literal",
              "capability.use requires a string literal capability name; a "
              "computed name cannot be verified statically",
              "Pass a string literal capability name to capability.use.",
              "capability.use(token, \"db.access\")");
        }
      } else {
        Provenance token = arg_prov(0);
        const std::string context =
            token.trace.empty() ? std::string("token") : token.trace;
        check_token_authority(token, name, call.location(), context);
      }
      result = Provenance::constant("true");
      break;
    }
    case Contract::ResultKind::CapabilityAttenuate: {
      std::string name;
      const bool has_name = call.arguments().size() >= 2 &&
                            literal_string(*call.arguments()[1], name);
      result = arg_prov(0);
      if (!has_name) {
        result.capability_token = true;
        result.capability_unknown = true;
        result.capability_param_deps = 0;
        result.capabilities.clear();
        if (owner.capability_active) {
          owner.report_capability(
              call.location(), "attenuate-literal",
              "capability.attenuate requires a string literal capability name; "
              "a computed name cannot be verified statically",
              "Pass a string literal capability name to capability.attenuate.",
              "capability.attenuate(token, \"db.access\")");
        }
      } else if (result.capability_token) {
        const std::vector<std::string> narrowed{name};
        if (result.capability_param_deps != 0) {
          std::vector<std::string> filter =
              result.capabilities.empty()
                  ? narrowed
                  : capability_intersect(result.capabilities, narrowed);
          if (filter.empty()) {
            // Intersecting with the filter yields no authority on any path.
            result.capability_param_deps = 0;
            result.capabilities.clear();
          } else {
            result.capabilities = filter;
          }
        } else if (!result.capability_unknown) {
          result.capabilities =
              capability_intersect(result.capabilities, narrowed);
        }
      }
      break;
    }
    case Contract::ResultKind::CapabilityRevoke: {
      result = arg_prov(0);
      // Revocation keeps the value a token but removes all authority.
      result.capability_token = true;
      result.capability_unknown = false;
      result.capability_param_deps = 0;
      result.capabilities.clear();
      break;
    }
    case Contract::ResultKind::CapabilityRuntimeBind: {
      result = Provenance::constant("runtime capability");
      std::string operation;
      std::string capability;
      if (check_runtime_literal("bind", 0, operation, capability)) {
        owner.check_capability_operation(
            decl, call.location(), "capability.bind(" + operation + ")",
            capability);
      }
      break;
    }
    case Contract::ResultKind::CapabilityRuntimeUse: {
      result = Provenance::constant("runtime capability");
      std::string operation;
      std::string capability;
      if (check_runtime_literal("use_runtime", 1, operation, capability)) {
        Provenance token = arg_prov(0);
        const std::string context =
            token.trace.empty() ? std::string("token") : token.trace;
        check_token_authority(token, capability, call.location(), context);
        owner.check_capability_operation(
            decl, call.location(),
            "capability.use_runtime(" + operation + ")", capability);
      }
      break;
    }
    case Contract::ResultKind::CapabilityRuntimeAttenuate: {
      result = Provenance::constant("runtime capability");
      std::string operation;
      std::string capability;
      // Attenuation may only narrow the parent grant. The runtime enforces
      // same-operation/resource and no expiry extension; the compiler still
      // rejects computed or unknown operation literals fail-closed.
      check_runtime_literal("attenuate_runtime", 1, operation, capability);
      break;
    }
    case Contract::ResultKind::CapabilityRuntimeRevoke: {
      result = Provenance::constant("0");
      break;
    }
  }

  for (const MutationSpec& mutation : contract.mutations) {
    const int value_index = mutation.value;
    bool has_appended = value_index != -2;
    Provenance appended = Provenance::constant("value");
    if (value_index == kReceiverArg) {
      appended = receiver;
    } else if (value_index >= 0 &&
               static_cast<std::size_t>(value_index) < explicit_args.size()) {
      appended = explicit_args[static_cast<std::size_t>(value_index)];
    }
    std::optional<std::uint64_t> full_count;
    if (mutation.count_arg >= 0) {
      const std::size_t index = static_cast<std::size_t>(mutation.count_arg);
      if (index < call.arguments().size()) {
        long long count = 0;
        if (constant_int(*call.arguments()[index], count) && count > 0) {
          full_count = static_cast<std::uint64_t>(count);
        }
      }
    }
    apply_mutation(mutation, mutation.target,
                   mutation.target == kReceiverArg, explicit_args, receiver,
                   explicit_lvalues, receiver_lvalue, s, appended,
                   has_appended, full_count);
  }
  return result;
}

void ProvenanceEngine::Impl::Analyzer::apply_mutation(
    const MutationSpec& mutation, int target_expr, bool receiver_target,
    const std::vector<Provenance>& explicit_args, const Provenance& receiver,
    const std::vector<AliasRef>& explicit_lvalues,
    const AliasRef& receiver_lvalue, State& s, const Provenance& appended,
    bool has_appended, const std::optional<std::uint64_t>& full_count) {
  AliasRef lv;
  if (receiver_target) {
    if (!receiver.targets.empty()) {
      lv.storages = receiver.targets;
      lv.valid = true;
    } else if (!mutation.pointee_target && receiver_lvalue.valid) {
      lv = receiver_lvalue;
    }
  } else if (target_expr >= 0 &&
             static_cast<std::size_t>(target_expr) < explicit_args.size()) {
    const std::size_t index = static_cast<std::size_t>(target_expr);
    if (!explicit_args[index].targets.empty()) {
      lv.storages = explicit_args[index].targets;
      lv.valid = true;
    } else if (!mutation.pointee_target && explicit_lvalues[index].valid) {
      // Direct container/value mutations (for example list.list_clear) reset
      // the argument binding itself. Pointee operations must never rewrite
      // the pointer variable slot when their tracked pointee is unknown.
      lv = explicit_lvalues[index];
    }
  }
  if (!lv.valid) return;
  Provenance old = read_lvalue(lv, s);
  Provenance updated = old;
  if (mutation.kind == MutationSpec::Kind::Reset) {
    if (mutation.require_full_count) {
      std::optional<std::uint64_t> tracked = old.secure_allocation_bytes;
      if (!tracked) {
        if (receiver_target) {
          tracked = receiver.secure_allocation_bytes;
        } else if (target_expr >= 0 &&
                   static_cast<std::size_t>(target_expr) <
                       explicit_args.size()) {
          tracked =
              explicit_args[static_cast<std::size_t>(target_expr)]
                  .secure_allocation_bytes;
        }
      }
      // A partial, zero-length, oversized or non-literal clear cannot prove
      // that the whole classified allocation was erased. Preserve the prior
      // provenance and Origin::Secret instead of declassifying it.
      if (!tracked || !full_count || *full_count != *tracked) return;
      updated = Provenance::constant("cleared");
      updated.secure_allocation_bytes = tracked;
    } else {
      updated = Provenance::constant("cleared");
    }
  } else if (mutation.kind == MutationSpec::Kind::Invalidate) {
    updated = Provenance::constant("released");
  } else if (has_appended) {
    if (mutation.kind == MutationSpec::Kind::Set) {
      updated = join_overall_keep_fields(old, appended, old.fields);
    } else {
      updated = concat_values({old, appended}, "append", false);
      updated.fields = old.fields;
    }
  }
  write_lvalue(lv, updated, s, true);
}

Provenance ProvenanceEngine::Impl::Analyzer::instantiate_provenance(
    const Provenance& formal, const std::vector<Provenance>& actuals,
    const std::string& callee_symbol, FreshPointeeContext* fresh) {
  Provenance out = formal;
  out.origins = formal.origins;
  out.origin_deps = 0;
  std::string actual_trace;
  for (std::size_t i = 0; i < actuals.size() && i < 64; ++i) {
    if ((formal.origin_deps & (1ULL << i)) != 0) {
      out.origins |= actuals[i].origins;
      out.origin_deps |= actuals[i].origin_deps;
      actual_trace = merge_traces(actual_trace, actuals[i].trace);
    }
  }
  if (formal.origin_deps != 0 && !actual_trace.empty()) {
    if (formal.trace.empty() || formal.trace == "value") {
      out.trace = actual_trace;
    } else {
      out.trace = append_trace(actual_trace, formal.trace);
    }
  }
  // Propagate a known allocation byte size through parameter-dependent
  // summaries only when every contributing actual agrees on it.
  if (!out.secure_allocation_bytes && formal.origin_deps != 0) {
    bool any_contributor = false;
    bool all_known = true;
    std::optional<std::uint64_t> joined_size;
    for (std::size_t i = 0; i < 64; ++i) {
      if ((formal.origin_deps & (1ULL << i)) == 0) continue;
      if (i >= actuals.size() || !actuals[i].secure_allocation_bytes) {
        all_known = false;
        break;
      }
      if (!any_contributor) {
        joined_size = actuals[i].secure_allocation_bytes;
        any_contributor = true;
      } else if (*joined_size != *actuals[i].secure_allocation_bytes) {
        all_known = false;
        break;
      }
    }
    if (all_known && any_contributor) out.secure_allocation_bytes = joined_size;
  }
  if (formal.trust.kind == TrustFormula::Kind::Params) {
    TrustFormula trust = TrustFormula::always();
    for (std::size_t i = 0; i < actuals.size() && i < 64; ++i) {
      if ((formal.trust.params & (1ULL << i)) != 0) {
        trust = trust_and(trust, actuals[i].trust);
      }
    }
    out.trust = trust;
  }
  for (std::size_t i = 0; i < kContextCount; ++i) {
    out.reqs[i] = instantiate_requirement(formal.reqs[i], i, actuals);
  }
  std::vector<int> new_targets;
  for (int target : formal.targets) {
    if (target >= 0) {
      new_targets.push_back(target);
      continue;
    }
    std::size_t index = static_cast<std::size_t>(-target - 1);
    // A callee-local pointee at or beyond its parameter pointees is storage
    // the callee allocated itself (for example a returned secure buffer). The
    // caller gets its own pointee seeded from the callee's final contents so
    // dereferences and early cleanup in the caller keep tracking that storage.
    if (fresh != nullptr && fresh->summary != nullptr &&
        index >= fresh->summary->parameter_count) {
      const std::size_t fresh_index =
          index - fresh->summary->parameter_count;
      if (fresh_index >= fresh->summary->fresh_pointees.size() ||
          fresh->state == nullptr) {
        continue;
      }
      if (fresh->mapped.size() <= fresh_index) {
        fresh->mapped.resize(fresh_index + 1, 0);
      }
      int mapped = fresh->mapped[fresh_index];
      if (mapped == 0) {
        const std::size_t pointee_index = next_pointee++;
        ensure_state(*fresh->state);
        mapped = -static_cast<int>(pointee_index) - 1;
        fresh->mapped[fresh_index] = mapped;
        Provenance seed = instantiate_provenance(
            fresh->summary->fresh_pointees[fresh_index], actuals,
            callee_symbol, fresh);
        ensure_state(*fresh->state);
        if (fresh->state->pointees.size() < next_pointee) {
          fresh->state->pointees.resize(
              next_pointee, Provenance::constant("uninitialized"));
        }
        fresh->state->pointees[pointee_index] = seed;
        if (fresh->state != &state) {
          ensure_state(state);
          if (state.pointees.size() < next_pointee) {
            state.pointees.resize(next_pointee,
                                  Provenance::constant("uninitialized"));
          }
          state.pointees[pointee_index] = std::move(seed);
        }
      }
      if (std::find(new_targets.begin(), new_targets.end(), mapped) ==
          new_targets.end()) {
        new_targets.push_back(mapped);
      }
      continue;
    }
    if (index < actuals.size() && !actuals[index].targets.empty()) {
      for (int mapped : actuals[index].targets) {
        if (std::find(new_targets.begin(), new_targets.end(), mapped) ==
            new_targets.end()) {
          new_targets.push_back(mapped);
        }
      }
    }
  }
  out.targets = std::move(new_targets);
  out.fields.clear();
  for (const auto& field : formal.fields) {
    out.fields.emplace_back(
        field.first,
        instantiate_provenance(field.second, actuals, callee_symbol, fresh));
  }
  // Resolve parameter-dependent token authority from the actual arguments.
  if (formal.capability_token) {
    out.capability_token = true;
    out.capability_unknown = formal.capability_unknown;
    out.capability_param_deps = formal.capability_param_deps;
    out.capabilities = formal.capabilities;
    if (formal.capability_param_deps != 0) {
      std::uint64_t resolved_deps = 0;
      bool unknown = formal.capability_unknown;
      bool any_actual = false;
      bool filter_set = !formal.capabilities.empty();
      std::vector<std::string> filter = formal.capabilities;
      for (std::size_t i = 0; i < actuals.size() && i < 64; ++i) {
        if ((formal.capability_param_deps & (1ULL << i)) == 0) continue;
        any_actual = true;
        const Provenance& actual = actuals[i];
        if (!actual.capability_token || actual.capability_unknown) {
          unknown = true;
          continue;
        }
        if (actual.capability_param_deps != 0) {
          resolved_deps |= actual.capability_param_deps;
          if (!actual.capabilities.empty()) {
            filter = filter_set
                         ? capability_intersect(filter, actual.capabilities)
                         : actual.capabilities;
            filter_set = true;
          }
        } else {
          filter = filter_set
                       ? capability_intersect(filter, actual.capabilities)
                       : actual.capabilities;
          filter_set = true;
        }
      }
      if (!any_actual || unknown) {
        out.capability_unknown = true;
        out.capability_param_deps = 0;
        out.capabilities.clear();
      } else if (filter_set && filter.empty()) {
        out.capability_unknown = false;
        out.capability_param_deps = 0;
        out.capabilities.clear();
      } else {
        out.capability_unknown = false;
        out.capability_param_deps = resolved_deps;
        out.capabilities = filter;
      }
    }
  }
  if ((out.origins & ~Origin::Constant) == 0 && out.origin_deps == 0) {
    out.origins = Origin::Constant;
  }
  return out;
}

SinkObligation ProvenanceEngine::Impl::Analyzer::instantiate_obligation(
    const SinkObligation& formal, const std::vector<Provenance>& actuals,
    bool& satisfied) const {
  SinkObligation out = formal;
  out.context = 0;
  std::uint64_t involved = formal.value_param_deps;
  for (std::size_t i = 0; i < kContextCount; ++i) {
    const ContextMask bit = 1u << i;
    if ((formal.context & bit) == 0) continue;
    Requirement req = instantiate_requirement(formal.reqs[i], i, actuals);
    req = normalize_requirement(req);
    if (req.unconditional) continue;
    out.context |= bit;
    out.reqs[i] = req;
    involved |= req.safe_reqs | req.trusted_reqs;
  }
  OriginMask origins = 0;
  std::uint64_t deps = 0;
  std::string trace;
  bool any = false;
  bool any_secret = formal.explicit_secret ||
                    (formal.value_origins & Origin::Secret) != 0;
  for (std::size_t i = 0; i < actuals.size() && i < 64; ++i) {
    if ((involved & (1ULL << i)) == 0) continue;
    origins |= actuals[i].origins;
    deps |= actuals[i].origin_deps;
    trace = merge_traces(trace, actuals[i].trace);
    any = true;
    if (has_secret_origin_value(actuals[i])) any_secret = true;
  }
  if (any_secret) origins |= Origin::Secret;
  out.explicit_secret = any_secret;
  if ((out.context & Context::SecretDisclosure) != 0 && !any_secret) {
    out.context &= ~static_cast<ContextMask>(Context::SecretDisclosure);
  }
  if (out.context == 0) {
    satisfied = true;
    return out;
  }
  satisfied = false;
  if (any) {
    out.value_origins = origins;
    out.value_param_deps = deps;
    out.value_trace = trace.empty() ? formal.value_trace : trace;
  }
  bool any_unsat = false;
  for (std::size_t i = 0; i < kContextCount; ++i) {
    if ((out.context & (1u << i)) != 0 && out.reqs[i].unsatisfiable) {
      any_unsat = true;
    }
  }
  out.has_failure_evidence = any_unsat;
  return out;
}

void ProvenanceEngine::Impl::Analyzer::apply_summary_effects(
    const FunctionSummary& summary,
    const std::vector<Provenance>& actuals,
    const std::vector<std::vector<int>>& actual_targets, State& s,
    const std::vector<ClosureBinding>* closure_captures,
    const AliasRef* closure_lvalue) {
  FreshPointeeContext fresh;
  fresh.state = &s;
  fresh.summary = &summary;
  auto apply_effect = [&](const Provenance& effect,
                          const std::vector<int>& targets) {
    for (int target : targets) {
      Provenance old = storage_value(s, target);
      storage_assign(s, target, join_provenance(old, effect));
    }
  };
  const std::size_t effect_count =
      std::max(summary.parameter_effects.size(),
               summary.has_pointee_effects.size());
  for (std::size_t i = 0; i < effect_count; ++i) {
    const bool has_slot =
        i < summary.has_parameter_effects.size() &&
        summary.has_parameter_effects[i];
    const bool has_pointee = i < summary.has_pointee_effects.size() &&
                             summary.has_pointee_effects[i];
    if (!has_slot && !has_pointee) continue;
    if (closure_captures != nullptr && i == 0) {
      // The closure environment is a pointer-like parameter whose pointee
      // holds the capture fields, so a captured mutation can appear as either
      // a slot or a pointee effect; both are read back from the field map.
      bool has_effect = false;
      Provenance effect;
      if (has_slot) {
        effect = instantiate_provenance(
            summary.parameter_effects[i], actuals, summary.symbol, &fresh);
        has_effect = true;
      }
      if (has_pointee) {
        Provenance pointee_effect = instantiate_provenance(
            summary.pointee_effects[i], actuals, summary.symbol, &fresh);
        effect = has_effect ? join_provenance(effect, pointee_effect)
                            : pointee_effect;
        has_effect = true;
      }
      if (!has_effect) continue;
      for (const ClosureBinding& capture : *closure_captures) {
        auto field = find_field(effect, capture.field_name);
        if (!field) field = find_field(effect, "capture:" + capture.field_name);
        if (!field) continue;
        Provenance value = *field;
        if (capture.by_cell) {
          auto pointee = find_field(value, "pointee");
          if (pointee) value = *pointee;
        }
        if (Binding* binding = lookup_binding(s, capture.name)) {
          storage_assign(s, binding->slot, value);
        }
        if (closure_lvalue != nullptr && closure_lvalue->valid) {
          Provenance old = read_lvalue(*closure_lvalue, s);
          Provenance field_value = value;
          if (capture.by_cell) {
            field_value = Provenance::constant("capture cell");
            set_field(field_value, "pointee", value);
          }
          set_field(old, capture.field_name, field_value);
          set_field(old, "capture:" + capture.field_name, field_value);
          write_lvalue(*closure_lvalue, old, s, true);
        }
      }
      continue;
    }
    if (has_pointee) {
      // The effect describes the storage a pointer-like argument names. Map
      // it onto the actual argument's pointee targets so aliases in the
      // caller observe the change; fall back to the argument slot only when
      // the actual addresses no tracked pointee.
      Provenance effect = instantiate_provenance(
          summary.pointee_effects[i], actuals, summary.symbol, &fresh);
      if (!effect.secure_allocation_bytes && i < actuals.size()) {
        effect.secure_allocation_bytes = actuals[i].secure_allocation_bytes;
      }
      std::vector<int> targets;
      if (i < actuals.size()) targets = actuals[i].targets;
      if (targets.empty() && i < actual_targets.size()) {
        targets = actual_targets[i];
      }
      apply_effect(effect, targets);
    }
    if (has_slot) {
      Provenance effect = instantiate_provenance(
          summary.parameter_effects[i], actuals, summary.symbol, &fresh);
      std::vector<int> targets;
      if (i < actual_targets.size()) targets = actual_targets[i];
      if (targets.empty() && i < actuals.size()) targets = actuals[i].targets;
      apply_effect(effect, targets);
    }
  }
}

Provenance ProvenanceEngine::Impl::Analyzer::call_user(
    const CallExpr& call, const FunctionDecl* callee,
    const std::string& callee_symbol, std::vector<Provenance>& actuals,
    std::vector<std::vector<int>>& actual_targets, State& s,
    const std::vector<ClosureBinding>* closure_captures,
    const AliasRef* closure_lvalue) {
  (void)call;
  FunctionSummary summary = owner.ensure_summary(callee, callee_symbol);
  owner.record_edge(decl, callee);
  if (owner.capability_active && callee != nullptr) {
    const std::string callee_name =
        capability_display_name(callee, callee_symbol);
    // Rule 2: calling a function that requires a capability requires that
    // capability in the caller's own `@requires` set (and module ceiling).
    for (const std::string& capability : callee->requires_capabilities()) {
      owner.check_capability_operation(decl, call.location(),
                                       "call to '" + callee_name + "'",
                                       capability);
    }
    // Resolve token-authority demands recorded in the callee against the
    // actual arguments, forwarding parameter-dependent authority outward.
    for (const CapabilityDemand& demand : summary.capability_demands) {
      bool failed = false;
      bool has_unknown = false;
      bool param_dependent = false;
      std::uint64_t caller_deps = 0;
      std::string failure_detail;
      std::string actual_traces;
      for (std::size_t i = 0; i < 64; ++i) {
        if ((demand.param_deps & (1ULL << i)) == 0) continue;
        if (i >= actuals.size()) {
          has_unknown = true;
          continue;
        }
        const Provenance& actual = actuals[i];
        actual_traces = merge_traces(actual_traces, actual.trace);
        if (!actual.capability_token || actual.capability_unknown) {
          has_unknown = true;
          continue;
        }
        if (actual.capability_param_deps != 0) {
          if (!actual.capabilities.empty() &&
              !capability_contains(actual.capabilities,
                                   demand.capability)) {
            failed = true;
            failure_detail = "the token argument's authority is limited to " +
                             join_capability_names(actual.capabilities);
          } else {
            param_dependent = true;
            caller_deps |= actual.capability_param_deps;
          }
          continue;
        }
        if (!capability_contains(actual.capabilities, demand.capability)) {
          failed = true;
          failure_detail = "the token argument's authority is " +
                           join_capability_names(actual.capabilities);
        }
      }
      if (failed || has_unknown) {
        const std::string detail =
            "call to '" + callee_name + "' checks capability '" +
            demand.capability +
            "' on a token supplied by the caller, but " +
            (failed ? failure_detail
                    : std::string("the token argument's authority is unknown "
                                  "at this call site"));
        owner.report_capability(
            call.location(),
            "param-token:" + callee_name + ":" + demand.capability, detail,
            capability_recommendation(demand.capability),
            capability_suggestion(demand.capability));
      } else if (param_dependent) {
        CapabilityDemand forwarded;
        forwarded.param_deps = caller_deps;
        forwarded.capability = demand.capability;
        forwarded.trace = merge_traces(demand.trace, actual_traces);
        forwarded.location = call.location();
        capability_demands.push_back(forwarded);
      }
    }
  }
  FreshPointeeContext return_fresh;
  return_fresh.state = &s;
  return_fresh.summary = &summary;
  Provenance result = instantiate_provenance(
      summary.return_value, actuals, callee_symbol, &return_fresh);
  for (const SinkObligation& obligation : summary.obligations) {
    bool satisfied = false;
    SinkObligation instantiated =
        instantiate_obligation(obligation, actuals, satisfied);
    if (satisfied) continue;
    bool concrete_failure = false;
    for (std::size_t i = 0; i < kContextCount; ++i) {
      if ((instantiated.context & (1u << i)) != 0 &&
          instantiated.reqs[i].unsatisfiable) {
        concrete_failure = true;
      }
    }
    if (concrete_failure) {
      if (!muted) {
        owner.report_violation(instantiated, instantiated.location, false);
        ++fixed_violations;
      }
    } else if (!muted) {
      obligations.push_back(instantiated);
    }
  }
  apply_summary_effects(summary, actuals, actual_targets, s,
                        closure_captures, closure_lvalue);
  return result;
}

void ProvenanceEngine::Impl::Analyzer::check_sink(const Provenance& value,
                                                  ContextMask mask,
                                                  const std::string& sink_name,
                                                  const SourceLocation& location) {
  if (muted || mask == 0) return;
  ContextMask failing = 0;
  std::array<Requirement, kContextCount> reqs;
  for (Requirement& req : reqs) req = Requirement::unconditional_req();
  bool any_unsaturated = false;
  const bool secret_origin = has_secret_origin_value(value);
  const bool has_secret_context = (mask & Context::SecretDisclosure) != 0;
  for (std::size_t i = 0; i < kContextCount; ++i) {
    const ContextMask bit = 1u << i;
    if ((mask & bit) == 0) continue;
    Requirement req = normalize_requirement(value.reqs[i]);
    if (req.unconditional) {
      if (!has_secret_context) return;
      continue;
    }
    failing |= bit;
    reqs[i] = req;
    if (req.unsatisfiable) any_unsaturated = true;
  }
  if (failing == 0) return;
  if (any_unsaturated && (failing & Context::SecretDisclosure) != 0 &&
      !secret_origin) {
    failing &= ~static_cast<ContextMask>(Context::SecretDisclosure);
  }
  if (failing == 0) return;
  SinkObligation obligation;
  obligation.context = failing;
  obligation.reqs = reqs;
  owner.fill_obligation_metadata(obligation, value, sink_name, location);
  obligation.has_failure_evidence = any_unsaturated;
  if (any_unsaturated) {
    owner.report_violation(obligation, location, false);
    ++fixed_violations;
  } else {
    obligations.push_back(obligation);
  }
}

void ProvenanceEngine::Impl::Analyzer::check_token_authority(
    const Provenance& token, const std::string& capability,
    const SourceLocation& location, const std::string& context) {
  if (!owner.capability_active || !location.is_valid()) return;
  const std::string recommendation =
      capability_recommendation(capability);
  const std::string suggestion = capability_suggestion(capability);
  const std::string key = "use:" + capability + ":" + context;
  if (token.capability_param_deps != 0) {
    // The token's authority is supplied by this function's own formal
    // parameters. If a filter is already present and excludes the checked
    // name, the use is definitely unauthorized; otherwise record a demand for
    // the call site to resolve against the actual arguments.
    if (!token.capabilities.empty() &&
        !capability_contains(token.capabilities, capability)) {
      owner.report_capability(
          location, key,
          "checked use of capability '" + capability + "' on token '" +
              context + "' whose authority is statically limited to " +
              join_capability_names(token.capabilities),
          recommendation, suggestion);
      return;
    }
    CapabilityDemand demand;
    demand.param_deps = token.capability_param_deps;
    demand.capability = capability;
    demand.trace = context;
    demand.location = location;
    capability_demands.push_back(demand);
    return;
  }
  if (token.capability_token && !token.capability_unknown &&
      capability_contains(token.capabilities, capability)) {
    return;
  }
  std::string detail;
  if (!token.capability_token) {
    detail = "checked use of capability '" + capability + "' on value '" +
             context + "' that is not a capability token";
  } else if (token.capability_unknown) {
    detail = "checked use of capability '" + capability + "' on token '" +
             context + "' whose authority is unknown";
  } else {
    detail = "checked use of capability '" + capability + "' on token '" +
             context + "' whose authority is " +
             join_capability_names(token.capabilities);
  }
  owner.report_capability(location, key, detail, recommendation, suggestion);
}

Provenance ProvenanceEngine::Impl::Analyzer::eval_call(const CallExpr& call,
                                                       State& s) {
  // Built-in ADT helpers.
  if (call.is_adt_builtin_method()) {
    const std::string& method = call.adt_builtin_method();
    Provenance receiver = call.receiver() ? eval_expr(*call.receiver(), s)
                                          : Provenance::constant("receiver");
    std::vector<Provenance> args;
    for (const ExprPtr& arg : call.arguments()) {
      args.push_back(eval_expr(*arg, s));
    }
    if (method == "is_ok" || method == "is_err" || method == "is_some" ||
        method == "is_none") {
      if (is_constant_value(receiver)) return Provenance::constant("true");
      return transform_value(receiver, method);
    }
    if (method == "unwrap" || method == "unwrap_err" || method == "expect" ||
        method == "expect_err") {
      auto ok = find_field(receiver, "Ok:0");
      if (!ok) ok = find_field(receiver, "Some:0");
      auto err = find_field(receiver, "Err:0");
      if (!err) err = find_field(receiver, "None:0");
      if (method == "unwrap" || method == "expect") {
        return ok ? *ok : transform_value(receiver, method);
      }
      return err ? *err : transform_value(receiver, method);
    }
    std::vector<Provenance> values{receiver};
    for (const Provenance& value : args) values.push_back(value);
    return concat_values(values, method, false);
  }

  // ADT variant constructors.
  if (call.is_adt_constructor()) {
    std::vector<Provenance> values;
    std::vector<std::pair<std::string, Provenance>> fields;
    std::string variant = variant_name_for_tag(call.adt_type(),
                                               call.adt_variant_tag());
    if (variant.empty()) variant = "Variant";
    for (std::size_t i = 0; i < call.arguments().size(); ++i) {
      Provenance value = eval_expr(*call.arguments()[i], s);
      values.push_back(value);
      fields.emplace_back(payload_field_name(variant, static_cast<int>(i)),
                          value);
    }
    Provenance out = values.empty() ? Provenance::constant("variant")
                                    : concat_values(values, "variant", false);
    out.fields = std::move(fields);
    return out;
  }

  const bool is_indirect = call.is_indirect_call();
  Provenance receiver = Provenance::constant("receiver");
  AliasRef receiver_lvalue;
  bool runtime_receiver = false;
  if (call.receiver() != nullptr) {
    bool static_receiver = false;
    if (call.receiver()->kind() == Expr::Kind::Name) {
      const auto& name = static_cast<const NameExpr&>(*call.receiver());
      if (lookup_binding(s, name.name()) == nullptr) static_receiver = true;
    }
    runtime_receiver = call.is_method_call() || !static_receiver;
    if (runtime_receiver) {
      receiver = eval_expr(*call.receiver(), s);
      receiver_lvalue = resolve_lvalue(*call.receiver(), s);
      if (call.is_method_call() && receiver_lvalue.valid &&
          receiver.targets.empty()) {
        receiver.targets = receiver_lvalue.storages;
      }
    }
  }

  std::vector<Provenance> explicit_args;
  std::vector<AliasRef> explicit_lvalues;
  explicit_args.reserve(call.arguments().size());
  explicit_lvalues.reserve(call.arguments().size());
  for (const ExprPtr& argument : call.arguments()) {
    explicit_args.push_back(eval_expr(*argument, s));
    explicit_lvalues.push_back(resolve_lvalue(*argument, s));
  }

  const std::string spelling = call.callee();
  const std::string symbol =
      call.has_resolved_symbol() ? call.resolved_symbol() : spelling;
  const FunctionDecl* target = owner.declaration_for(symbol, spelling);
  const Contract* contract = owner.find_contract(symbol, spelling);
  if (contract != nullptr && target != nullptr &&
      !Impl::is_library_decl(target)) {
    contract = nullptr;
  }

  if (is_indirect) {
    Provenance callee_value =
        call.callee_expr() ? eval_expr(*call.callee_expr(), s)
                           : Provenance::unknown_value("indirect callee");
    const FunctionDecl* closure_decl = nullptr;
    std::string closure_symbol;
    const std::vector<ClosureBinding>* closure_captures = nullptr;
    AliasRef closure_lvalue;
    if (callee_value.closure) {
      const auto& info = *callee_value.closure;
      closure_symbol = !info.generated_symbol.empty()
                           ? info.generated_symbol
                           : info.c_function_symbol;
      closure_decl =
          owner.declaration_for(closure_symbol, closure_symbol);
      if (closure_decl == nullptr && !info.c_function_symbol.empty()) {
        closure_decl = owner.declaration_for(info.c_function_symbol,
                                             info.c_function_symbol);
      }
      closure_captures = &info.captures;
      if (!closure_symbol.empty() &&
          owner.closure_shapes.find(closure_symbol) ==
              owner.closure_shapes.end()) {
        ClosureShape shape;
        shape.has_env = !info.captures.empty();
        shape.captures = info.captures;
        owner.closure_shapes[closure_symbol] = shape;
      }
      if (call.callee_expr()) {
        closure_lvalue = resolve_lvalue(*call.callee_expr(), s);
      }
    } else if (callee_value.function_reference) {
      closure_symbol = callee_value.function_symbol;
      closure_decl = owner.declaration_for(closure_symbol, closure_symbol);
    }
    if (closure_decl != nullptr && closure_decl->has_body() &&
        !Impl::is_library_decl(closure_decl)) {
      std::vector<Provenance> actuals;
      std::vector<std::vector<int>> actual_targets;
      bool has_env = callee_value.closure &&
                     callee_value.closure->captures.size() > 0;
      auto shape_it = owner.closure_shapes.find(closure_symbol);
      if (shape_it != owner.closure_shapes.end()) {
        has_env = shape_it->second.has_env;
      }
      if (has_env) {
        Provenance env_actual = callee_value;
        if (callee_value.closure) {
          for (const ClosureBinding& capture : callee_value.closure->captures) {
            auto field = find_field(callee_value, capture.field_name);
            if (!field) field = find_field(callee_value,
                                           "capture:" + capture.field_name);
            if (!field) continue;
            Provenance capture_value = *field;
            if (capture.by_cell) {
              auto pointee = find_field(capture_value, "pointee");
              if (pointee) capture_value = *pointee;
            }
            env_actual = join_provenance(env_actual, capture_value);
          }
        }
        actuals.push_back(env_actual);
        actual_targets.push_back(callee_value.targets);
      }
      for (std::size_t i = 0; i < explicit_args.size(); ++i) {
        actuals.push_back(explicit_args[i]);
        if (explicit_lvalues[i].valid) {
          actual_targets.push_back(explicit_lvalues[i].storages);
        } else {
          actual_targets.push_back(explicit_args[i].targets);
        }
      }
      if (has_env && callee_value.closure) {
        for (const ClosureBinding& capture : callee_value.closure->captures) {
          auto field = find_field(callee_value, capture.field_name);
          if (!field) field = find_field(callee_value,
                                         "capture:" + capture.field_name);
          actuals.push_back(field ? *field
                                  : Provenance::unknown_value("capture"));
          actual_targets.emplace_back();
        }
      }
      return call_user(call, closure_decl, closure_symbol, actuals,
                       actual_targets, s, closure_captures,
                       closure_lvalue.valid ? &closure_lvalue : nullptr);
    }
    // NVE Phase 8.3: an indirect call resolved to a native C-ABI function
    // requires 'ffi.call'; a resolved library contract consumes its catalog
    // capabilities; any unresolved target requires 'call.unknown'.
    bool indirect_external = false;
    bool indirect_resolved = false;
    if (owner.capability_active && closure_decl != nullptr) {
      if (closure_decl->is_external()) {
        indirect_external = true;
        owner.check_capability_operation(decl, call.location(),
                                         "indirect FFI call '" + spelling + "'",
                                         "ffi.call");
      } else if (Impl::is_library_decl(closure_decl)) {
        indirect_resolved = true;
        if (const Contract* indirect_contract =
                owner.find_contract(closure_symbol, closure_symbol)) {
          for (const std::string& capability :
               indirect_contract->capabilities) {
            owner.check_capability_operation(
                decl, call.location(),
                "indirect call '" + closure_symbol + "'", capability);
          }
        }
      }
    }
    if (owner.capability_active && !indirect_external && !indirect_resolved) {
      owner.check_capability_operation(decl, call.location(),
                                       "unresolved indirect call '" + spelling +
                                           "'",
                                       "call.unknown");
    }
    if (owner.capability_runtime_policy.mode ==
        CapabilityRuntimeMode::Require) {
      if (closure_decl != nullptr && closure_decl->is_external()) {
        owner.report_runtime_capability_error(
            diag::kCapabilityRuntimeRequired, call.location(),
            "indirect FFI call '" + spelling +
                "' bypasses runtime capability mediation; capability runtime "
                "mode 'require' fails closed");
      } else if (closure_decl != nullptr &&
                 Impl::is_library_decl(closure_decl)) {
        if (const Contract* indirect_contract =
                owner.find_contract(closure_symbol, closure_symbol)) {
          if (!indirect_contract->capabilities.empty()) {
            owner.check_runtime_require_policy(
                call.location(), normalize_symbol_suffix(closure_symbol),
                join_names(indirect_contract->capabilities, ", "));
          }
        }
      } else if (closure_decl == nullptr || !closure_decl->has_body()) {
        owner.report_runtime_capability_error(
            diag::kCapabilityRuntimeRequired, call.location(),
            "unresolved indirect call '" + spelling +
                "' cannot be verified as runtime-mediated; capability runtime "
                "mode 'require' fails closed");
      }
    }
    std::vector<Provenance> values{callee_value};
    for (const Provenance& value : explicit_args) values.push_back(value);
    Provenance unknown = Provenance::unknown_value("indirect call");
    values.push_back(unknown);
    Provenance out = concat_values(values, "indirect call", false);
    out.origins |= Origin::Unknown;
    out.unknown = true;
    out.trust = TrustFormula::impossible();
    for (Requirement& req : out.reqs) req = Requirement::unsatisfiable_req();
    return out;
  }

  // External ABI calls: return FFI-influenced data and write FFI data through
  // out parameters or pointer arguments.
  const bool external =
      call.is_external_call() || (target != nullptr && target->is_external());
  if (external) {
    if (owner.capability_runtime_policy.mode ==
        CapabilityRuntimeMode::Require) {
      owner.report_runtime_capability_error(
          diag::kCapabilityRuntimeRequired, call.location(),
          "FFI call '" + spelling +
              "' bypasses runtime capability mediation; capability runtime "
              "mode 'require' fails closed");
    }
    // NVE Phase 8.3: crossing into native code requires 'ffi.call'.
    owner.check_capability_operation(decl, call.location(),
                                     "FFI call '" + spelling + "'",
                                     "ffi.call");
    for (std::size_t i = 0; i < call.arguments().size(); ++i) {
      // A classified secret passed across the FFI boundary is a disclosure
      // risk even when the native callee copies or transforms the value.
      Provenance checked = explicit_args[i];
      auto pointee = find_field(checked, "pointee");
      if (pointee) checked = join_provenance(checked, *pointee);
      for (int id : explicit_args[i].targets) {
        checked = join_provenance(checked, storage_value(s, id));
      }
      check_sink(checked, Context::SecretDisclosure,
                 "FFI call '" + spelling + "'", call.location());
      bool is_out = call.is_external_out_parameter(i);
      // Only an explicit `out` argument, an address-of/pointer value, or a
      // pointer-derived target can be written through by the callee. A plain
      // variable argument passed by value (including an owned string handed to
      // a C `ptr byte` input parameter such as CreateFileA's path) is an
      // lvalue expression but is not an output slot, so it must not be tainted.
      const Type& argument_type = call.arguments()[i]->type();
      bool pointer_arg = type_is_pointer_like(argument_type) ||
                         !explicit_args[i].targets.empty();
      if (!is_out && !pointer_arg) continue;
      Provenance ffi_value = Provenance::source(Origin::Ffi | Origin::Unknown,
                                                "FFI output");
      AliasRef lv = explicit_lvalues[i];
      if (!explicit_args[i].targets.empty()) {
        lv.storages = explicit_args[i].targets;
        lv.path.clear();
        lv.valid = true;
      }
      if (lv.valid) {
        write_lvalue(lv, join_provenance(read_lvalue(lv, s), ffi_value), s,
                     true);
      }
    }
    std::vector<Provenance> values;
    if (runtime_receiver) values.push_back(receiver);
    for (const Provenance& value : explicit_args) values.push_back(value);
    values.push_back(
        Provenance::source(Origin::Ffi | Origin::Unknown,
                           "FFI call '" + spelling + "'"));
    Provenance out = concat_values(values, "FFI call '" + spelling + "'", false);
    out.origins |= Origin::Ffi | Origin::Unknown;
    out.unknown = true;
    out.trust = TrustFormula::impossible();
    for (Requirement& req : out.reqs) req = Requirement::unsatisfiable_req();
    return out;
  }

  // A thread body is compiled as a separate closure function, so its
  // disclosure obligations sit in that function's summary. Apply them at the
  // spawn site against the actual payload arguments; otherwise a secret
  // handed to a thread closure would escape provenance checking. The C-ABI
  // entry symbol carries the payload parameters directly.
  if (!is_indirect && normalize_symbol_suffix(spelling) == "thread.spawn" &&
      !explicit_args.empty() &&
      (explicit_args[0].closure || explicit_args[0].function_reference)) {
    std::string worker_symbol;
    if (explicit_args[0].closure) {
      const auto& info = *explicit_args[0].closure;
      worker_symbol = !info.c_function_symbol.empty() ? info.c_function_symbol
                                                      : info.generated_symbol;
    } else {
      worker_symbol = explicit_args[0].function_symbol;
    }
    const FunctionDecl* worker_decl =
        owner.declaration_for(worker_symbol, worker_symbol);
    if (worker_decl != nullptr && worker_decl->has_body()) {
      std::vector<Provenance> payload;
      std::vector<std::vector<int>> payload_targets;
      for (std::size_t i = 1; i < explicit_args.size(); ++i) {
        payload.push_back(explicit_args[i]);
        payload_targets.push_back(explicit_lvalues[i].valid
                                       ? explicit_lvalues[i].storages
                                       : explicit_args[i].targets);
      }
      (void)call_user(call, worker_decl, worker_symbol, payload,
                      payload_targets, s, nullptr, nullptr);
    }
  }

  if (contract != nullptr) {
    return apply_contract(call, *contract, explicit_args, receiver,
                          runtime_receiver, explicit_lvalues, receiver_lvalue,
                          s);
  }

  if (target != nullptr) {
    if (Impl::is_library_decl(target)) {
      std::vector<Provenance> values;
      if (runtime_receiver) values.push_back(receiver);
      for (const Provenance& value : explicit_args) values.push_back(value);
      if (values.empty()) return Provenance::constant("library call");
      Provenance joined = values.front();
      for (std::size_t i = 1; i < values.size(); ++i) {
        joined = join_provenance(joined, values[i]);
      }
      return transform_value(joined, "library call '" + symbol + "'");
    }
    if (!target->has_body()) {
      std::vector<Provenance> values;
      if (runtime_receiver) values.push_back(receiver);
      for (const Provenance& value : explicit_args) values.push_back(value);
      if (values.empty()) return Provenance::constant("call");
      Provenance joined = values.front();
      for (std::size_t i = 1; i < values.size(); ++i) {
        joined = join_provenance(joined, values[i]);
      }
      return transform_value(joined, "call '" + symbol + "'");
    }

    std::vector<Provenance> actuals;
    std::vector<std::vector<int>> actual_targets;
    if (call.is_method_call() && runtime_receiver) {
      actuals.push_back(receiver);
      actual_targets.push_back(receiver_lvalue.valid
                                   ? receiver_lvalue.storages
                                   : receiver.targets);
    } else if (call.is_method_call() && target->parameters().size() > 0 &&
               target->parameters().front().name == "self") {
      actuals.push_back(receiver);
      actual_targets.push_back(receiver.targets);
    }
    for (std::size_t i = 0; i < explicit_args.size(); ++i) {
      actuals.push_back(explicit_args[i]);
      if (explicit_lvalues[i].valid) {
        actual_targets.push_back(explicit_lvalues[i].storages);
      } else {
        actual_targets.push_back(explicit_args[i].targets);
      }
    }
    for (std::size_t i = 0; i < target->parameters().size() && i < actuals.size();
         ++i) {
      if (type_needs_pointer_effect(target->parameters()[i]) &&
          actuals[i].targets.empty()) {
        std::vector<int> targets;
        if (i < actual_targets.size()) targets = actual_targets[i];
        if (targets.empty() && call.is_method_call() && i == 0) {
          targets = receiver_lvalue.valid ? receiver_lvalue.storages
                                          : receiver.targets;
        }
        if (!targets.empty()) actuals[i].targets = targets;
      }
    }
    return call_user(call, target, symbol, actuals, actual_targets, s,
                     nullptr, nullptr);
  }

  // Unresolved direct builtin or compiler intrinsic: transform its inputs so
  // taint is never erased by an unknown implementation.
  std::vector<Provenance> values;
  if (runtime_receiver) values.push_back(receiver);
  for (const Provenance& value : explicit_args) values.push_back(value);
  if (values.empty()) return Provenance::constant("call '" + spelling + "'");
  Provenance joined = values.front();
  for (std::size_t i = 1; i < values.size(); ++i) {
    joined = join_provenance(joined, values[i]);
  }
  return transform_value(joined, "call '" + spelling + "'");
}
void ProvenanceEngine::Impl::Analyzer::exec_block(const BlockStmt& block,
                                                  State& s) {
  push_scope(s);
  for (const StmtPtr& stmt : block.statements()) {
    if (!stmt) continue;
    if (!s.reachable) break;
    exec_stmt(*stmt, s);
  }
  pop_scope(s);
}

void ProvenanceEngine::Impl::Analyzer::exec_stmt(const Stmt& stmt, State& s) {
  if (!s.reachable) return;
  switch (stmt.kind()) {
    case Stmt::Kind::Block:
      exec_block(static_cast<const BlockStmt&>(stmt), s);
      return;
    case Stmt::Kind::Seal:
      // Sealing changes mutability, not the value's provenance; the binding
      // keeps the provenance recorded for its initialization.
      return;
    case Stmt::Kind::VariableDeclaration: {
      const auto& decl_stmt = static_cast<const VariableDeclarationStmt&>(stmt);
      const Expr& init = decl_stmt.initializer();
      Provenance value = eval_expr(init, s);
      if (goto_conservative) {
        value = Provenance::unknown_value("goto-altered variable");
      }
      const Type type = decl_stmt.has_annotation() ? decl_stmt.annotation()
                                                   : init.type();
      bind_new(s, &decl_stmt, decl_stmt.name(), value, type);
      return;
    }
    case Stmt::Kind::Assignment: {
      const auto& assign = static_cast<const AssignmentStmt&>(stmt);
      Provenance value = eval_expr(assign.value(), s);
      if (goto_conservative) {
        value = Provenance::unknown_value("goto-altered variable");
      }
      AliasRef lv = resolve_lvalue(assign.target(), s);
      if (lv.valid) {
        write_lvalue(lv, value, s);
      } else {
        (void)eval_expr(assign.target(), s);
      }
      return;
    }
    case Stmt::Kind::CompoundAssignment: {
      const auto& assign = static_cast<const CompoundAssignmentStmt&>(stmt);
      AliasRef lv = resolve_lvalue(assign.target(), s);
      Provenance old = lv.valid ? read_lvalue(lv, s)
                                : eval_expr(assign.target(), s);
      Provenance rhs = eval_expr(assign.value(), s);
      Provenance updated;
      if (goto_conservative) {
        updated = Provenance::unknown_value("goto-altered variable");
      } else if (assign.op() == BinaryOp::Add &&
                 assign.target().type().is_string()) {
        updated = concat_values({old, rhs}, "concatenation", false);
      } else {
        updated = transform_value(join_provenance(old, rhs),
                                  "compound assignment");
      }
      if (lv.valid) write_lvalue(lv, updated, s);
      return;
    }
    case Stmt::Kind::Destructuring: {
      const auto& destructure = static_cast<const DestructuringStmt&>(stmt);
      Provenance value = eval_expr(destructure.value(), s);
      if (goto_conservative) {
        value = Provenance::unknown_value("goto-altered variable");
      }
      if (destructure.pattern_ptr() != nullptr) {
        bind_pattern(destructure.pattern_ptr(), value, s);
      } else {
        const auto& names = destructure.names();
        for (std::size_t i = 0; i < names.size(); ++i) {
          const std::string key = "elem:" + std::to_string(i);
          auto found = find_field(value, key);
          Provenance element =
              found ? *found : transform_value(value, "element");
          bind_new(s, &names[i], names[i], element,
                   destructure.value().type());
        }
      }
      return;
    }
    case Stmt::Kind::If: {
      const auto& if_stmt = static_cast<const IfStmt&>(stmt);
      State original = s;
      const Expr& condition = if_stmt.condition();
      const IsExpr* is_test = nullptr;
      Provenance subject;
      if (condition.kind() == Expr::Kind::Is) {
        is_test = static_cast<const IsExpr*>(&condition);
        subject = eval_expr(is_test->subject(), s);
      } else {
        (void)eval_expr(condition, s);
      }
      State after_condition = s;
      State then_state = after_condition;
      push_scope(then_state);
      if (is_test != nullptr) {
        if (is_test->pattern() != nullptr) {
          bind_pattern(is_test->pattern(), subject, then_state);
        } else {
          bind_is_bindings(*is_test, subject, then_state);
        }
      }
      exec_block(if_stmt.then_branch(), then_state);
      pop_scope(then_state);
      State else_state = after_condition;
      if (if_stmt.has_else()) {
        const Stmt* else_branch = if_stmt.else_branch();
        if (else_branch->kind() == Stmt::Kind::Block) {
          exec_block(static_cast<const BlockStmt&>(*else_branch), else_state);
        } else {
          exec_stmt(*else_branch, else_state);
        }
      }
      State out = then_state;
      if (out.reachable) {
        if (else_state.reachable) join_state(out, else_state);
      } else if (else_state.reachable) {
        out = else_state;
      }
      if (out.reachable || then_state.reachable || else_state.reachable) {
        out.scopes = original.scopes;
      }
      s = out;
      return;
    }
    case Stmt::Kind::While: {
      const auto& loop = static_cast<const WhileStmt&>(stmt);
      State entry = s;
      State head = entry;
      const bool saved_muted = muted;
      for (int iter = 0; iter < 24; ++iter) {
        State before = head;
        State iter_state = head;
        muted = true;
        (void)eval_expr(loop.condition(), iter_state);
        LoopFrame frame;
        frame.is_loop = true;
        loop_frames.push_back(&frame);
        State body_state = iter_state;
        exec_block(loop.body(), body_state);
        loop_frames.pop_back();
        muted = saved_muted;
        State combined = before;
        join_state(combined, iter_state);
        if (body_state.reachable) join_state(combined, body_state);
        for (const State& cs : frame.continue_states) join_state(combined, cs);
        if (states_equal(before, combined)) {
          head = combined;
          break;
        }
        head = combined;
      }
      State after_cond = head;
      (void)eval_expr(loop.condition(), after_cond);
      LoopFrame final_frame;
      final_frame.is_loop = true;
      loop_frames.push_back(&final_frame);
      State body_final = after_cond;
      exec_block(loop.body(), body_final);
      loop_frames.pop_back();
      State exit_state = after_cond;
      for (const State& bs : final_frame.break_states) join_state(exit_state, bs);
      exit_state.scopes = entry.scopes;
      s = exit_state;
      return;
    }
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(stmt);
      State entry = s;
      push_scope(s);
      if (loop.has_initializer()) exec_stmt(*loop.initializer(), s);
      State base = s;
      State head = base;
      const bool saved_muted = muted;
      for (int iter = 0; iter < 24; ++iter) {
        State before = head;
        State iter_state = head;
        muted = true;
        if (loop.has_condition()) {
          (void)eval_expr(*loop.condition(), iter_state);
        }
        LoopFrame frame;
        frame.is_loop = true;
        loop_frames.push_back(&frame);
        State body_state = iter_state;
        exec_block(loop.body(), body_state);
        loop_frames.pop_back();
        muted = saved_muted;
        State combined = before;
        join_state(combined, iter_state);
        if (body_state.reachable) {
          if (loop.has_step()) exec_stmt(*loop.step(), body_state);
          if (body_state.reachable) join_state(combined, body_state);
        }
        for (State cs : frame.continue_states) {
          if (!cs.reachable) continue;
          if (loop.has_step()) exec_stmt(*loop.step(), cs);
          if (cs.reachable) join_state(combined, cs);
        }
        if (states_equal(before, combined)) {
          head = combined;
          break;
        }
        head = combined;
      }
      State after_cond = head;
      if (loop.has_condition()) {
        (void)eval_expr(*loop.condition(), after_cond);
      }
      LoopFrame final_frame;
      final_frame.is_loop = true;
      loop_frames.push_back(&final_frame);
      State body_final = after_cond;
      exec_block(loop.body(), body_final);
      if (body_final.reachable && loop.has_step()) {
        exec_stmt(*loop.step(), body_final);
      }
      for (State cs : final_frame.continue_states) {
        if (cs.reachable && loop.has_step()) exec_stmt(*loop.step(), cs);
      }
      loop_frames.pop_back();
      State exit_state = after_cond;
      for (const State& bs : final_frame.break_states) join_state(exit_state, bs);
      exit_state.scopes = entry.scopes;
      s = exit_state;
      return;
    }
    case Stmt::Kind::ForIn:
    case Stmt::Kind::StreamFor: {
      const bool is_for_in = stmt.kind() == Stmt::Kind::ForIn;
      const BlockStmt* body = nullptr;
      const Expr* container = nullptr;
      std::string item_name;
      Type item_type;
      const Stmt* key_stmt = &stmt;
      if (is_for_in) {
        const auto& loop = static_cast<const ForInStmt&>(stmt);
        body = &loop.body();
        container = &loop.container();
        item_name = loop.item_name();
        item_type = loop.element_type();
        (void)eval_expr(loop.container(), s);
      } else {
        const auto& loop = static_cast<const StreamForStmt&>(stmt);
        body = &loop.body();
        item_name = loop.item_name();
        const std::string& stream_name = loop.stream_name();
        if (Binding* binding = lookup_binding(s, stream_name)) {
          (void)storage_value(s, binding->slot);
        }
      }
      const std::string stream_name = is_for_in
          ? std::string()
          : static_cast<const StreamForStmt&>(stmt).stream_name();
      auto item_for = [&](State& state_in) -> Provenance {
        if (is_for_in) {
          Provenance container_value = eval_expr(*container, state_in);
          auto found = find_field(container_value, "elem:*");
          if (found) return *found;
          return transform_value(container_value, "iteration element");
        }
        if (Binding* binding = lookup_binding(state_in, stream_name)) {
          AliasRef lv;
          lv.storages.push_back(binding->slot);
          lv.valid = true;
          Provenance stream_value = read_lvalue(lv, state_in);
          auto found = find_field(stream_value, "elem:*");
          if (found) return *found;
          return transform_value(stream_value, "stream element");
        }
        return Provenance::unknown_value("stream element");
      };
      State entry = s;
      State head = entry;
      const bool saved_muted = muted;
      for (int iter = 0; iter < 24; ++iter) {
        State before = head;
        State iter_state = head;
        muted = true;
        LoopFrame frame;
        frame.is_loop = true;
        loop_frames.push_back(&frame);
        State body_state = iter_state;
        push_scope(body_state);
        bind_new(body_state, key_stmt, item_name, item_for(body_state),
                 item_type);
        exec_block(*body, body_state);
        pop_scope(body_state);
        loop_frames.pop_back();
        muted = saved_muted;
        State combined = before;
        if (body_state.reachable) join_state(combined, body_state);
        for (const State& cs : frame.continue_states) join_state(combined, cs);
        if (states_equal(before, combined)) {
          head = combined;
          break;
        }
        head = combined;
      }
      LoopFrame final_frame;
      final_frame.is_loop = true;
      loop_frames.push_back(&final_frame);
      State body_final = head;
      push_scope(body_final);
      bind_new(body_final, key_stmt, item_name, item_for(body_final), item_type);
      exec_block(*body, body_final);
      pop_scope(body_final);
      loop_frames.pop_back();
      State exit_state = head;
      for (const State& bs : final_frame.break_states) join_state(exit_state, bs);
      exit_state.scopes = entry.scopes;
      s = exit_state;
      return;
    }
    case Stmt::Kind::DoWhile: {
      const auto& loop = static_cast<const DoWhileStmt&>(stmt);
      State entry = s;
      State head = entry;
      const bool saved_muted = muted;
      for (int iter = 0; iter < 24; ++iter) {
        State before = head;
        State body_state = head;
        muted = true;
        LoopFrame frame;
        frame.is_loop = true;
        loop_frames.push_back(&frame);
        exec_block(loop.body(), body_state);
        loop_frames.pop_back();
        State after_cond = body_state;
        if (after_cond.reachable) {
          (void)eval_expr(loop.condition(), after_cond);
        }
        muted = saved_muted;
        State combined = before;
        if (body_state.reachable) join_state(combined, body_state);
        if (after_cond.reachable) join_state(combined, after_cond);
        for (const State& cs : frame.continue_states) join_state(combined, cs);
        if (states_equal(before, combined)) {
          head = combined;
          break;
        }
        head = combined;
      }
      LoopFrame final_frame;
      final_frame.is_loop = true;
      loop_frames.push_back(&final_frame);
      State body_final = head;
      exec_block(loop.body(), body_final);
      loop_frames.pop_back();
      State after_cond = body_final;
      if (after_cond.reachable) (void)eval_expr(loop.condition(), after_cond);
      State exit_state = after_cond;
      for (const State& bs : final_frame.break_states) join_state(exit_state, bs);
      exit_state.scopes = entry.scopes;
      s = exit_state;
      return;
    }
    case Stmt::Kind::Switch: {
      const auto& sw = static_cast<const SwitchStmt&>(stmt);
      Provenance subject = eval_expr(sw.subject(), s);
      State base = s;
      State out;
      out.reachable = false;
      for (const SwitchCase& arm : sw.cases()) {
        State arm_state = base;
        push_scope(arm_state);
        if (arm.pattern) {
          bind_pattern(arm.pattern.get(), subject, arm_state);
        } else {
          if (arm.label) (void)eval_expr(*arm.label, arm_state);
          for (std::size_t bi = 0; bi < arm.pattern_bindings.size(); ++bi) {
            const SwitchPatternBinding& binding = arm.pattern_bindings[bi];
            if (binding.name.empty()) continue;
            auto found = find_field(
                subject, payload_field_name(arm.pattern_variant_name,
                                            static_cast<int>(bi)));
            Provenance value = found ? *found
                                     : transform_value(subject, "variant payload");
            bind_new(arm_state, &binding, binding.name, value, binding.type);
          }
        }
        if (arm.guard) (void)eval_expr(*arm.guard, arm_state);
        if (arm.body) exec_block(*arm.body, arm_state);
        pop_scope(arm_state);
        if (arm_state.reachable) join_state(out, arm_state);
      }
      if (!sw.exhaustive()) join_state(out, base);
      if (!out.reachable) {
        s.reachable = false;
        return;
      }
      out.scopes = base.scopes;
      s = out;
      return;
    }
    case Stmt::Kind::Match: {
      const auto& match = static_cast<const MatchStmt&>(stmt);
      Provenance subject = eval_expr(match.subject(), s);
      State base = s;
      State out;
      out.reachable = false;
      for (const MatchStmtArm& arm : match.arms()) {
        State arm_state = base;
        push_scope(arm_state);
        if (arm.pattern) bind_pattern(arm.pattern.get(), subject, arm_state);
        if (arm.guard) (void)eval_expr(*arm.guard, arm_state);
        if (arm.body) exec_block(*arm.body, arm_state);
        pop_scope(arm_state);
        if (arm_state.reachable) join_state(out, arm_state);
      }
      if (!match.exhaustive()) join_state(out, base);
      if (!out.reachable) {
        s.reachable = false;
        return;
      }
      out.scopes = base.scopes;
      s = out;
      return;
    }
    case Stmt::Kind::Return: {
      const auto& ret = static_cast<const ReturnStmt&>(stmt);
      if (ret.has_value()) {
        Provenance value = eval_expr(*ret.value(), s);
        if (!muted) {
          return_acc = has_return ? join_provenance(return_acc, value) : value;
          has_return = true;
        }
      }
      s.reachable = false;
      return;
    }
    case Stmt::Kind::Break: {
      if (!loop_frames.empty() && loop_frames.back()->is_loop) {
        loop_frames.back()->break_states.push_back(s);
      }
      s.reachable = false;
      return;
    }
    case Stmt::Kind::Continue: {
      if (!loop_frames.empty() && loop_frames.back()->is_loop) {
        loop_frames.back()->continue_states.push_back(s);
      }
      s.reachable = false;
      return;
    }
    case Stmt::Kind::Resolve: {
      const auto& resolve = static_cast<const ResolveStmt&>(stmt);
      Provenance value = eval_expr(resolve.value(), s);
      if (!attempt_frames.empty()) {
        AttemptFrame* frame = attempt_frames.back();
        if (!frame->has_value) {
          frame->has_value = true;
          frame->value = value;
        } else {
          frame->value = join_provenance(frame->value, value);
        }
        frame->resolved_states.push_back(s);
      }
      s.reachable = false;
      return;
    }
    case Stmt::Kind::Fallback: {
      const auto& fallback = static_cast<const FallbackStmt&>(stmt);
      Provenance value = eval_expr(fallback.value(), s);
      if (!attempt_frames.empty()) {
        AttemptFrame* frame = attempt_frames.back();
        if (!frame->has_value) {
          frame->has_value = true;
          frame->value = value;
        } else {
          frame->value = join_provenance(frame->value, value);
        }
        frame->resolved_states.push_back(s);
      }
      s.reachable = false;
      return;
    }
    case Stmt::Kind::Goto: {
      const auto& jump = static_cast<const GotoStmt&>(stmt);
      saw_goto = true;
      goto_label_states[jump.label()].push_back(s);
      return;
    }
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(stmt);
      auto found = goto_label_states.find(label.name());
      if (found != goto_label_states.end()) {
        for (const State& from_goto : found->second) {
          if (from_goto.reachable) join_state(s, from_goto);
        }
      }
      if (label.body() != nullptr) exec_stmt(*label.body(), s);
      return;
    }
    case Stmt::Kind::DeferredCleanup: {
      const auto& cleanup = static_cast<const DeferredCleanupStmt&>(stmt);
      if (!s.scopes.empty()) {
        s.scopes.back().cleanups.push_back(&cleanup.expression());
      } else {
        State scratch = s;
        (void)eval_expr(cleanup.expression(), scratch);
      }
      return;
    }
    case Stmt::Kind::TaskScope: {
      const auto& scope = static_cast<const TaskScopeStmt&>(stmt);
      exec_block(scope.body(), s);
      return;
    }
    case Stmt::Kind::Timeout: {
      const auto& timeout = static_cast<const TimeoutStmt&>(stmt);
      (void)eval_expr(timeout.duration(), s);
      exec_block(timeout.body(), s);
      return;
    }
    case Stmt::Kind::Expression: {
      const auto& expression = static_cast<const ExprStmt&>(stmt);
      (void)eval_expr(expression.expr(), s);
      return;
    }
    case Stmt::Kind::Verify:
      return;
  }
}

FunctionSummary ProvenanceEngine::Impl::Analyzer::finish() {
  FunctionSummary summary;
  summary.analyzed = true;
  summary.symbol = symbol;
  summary.fixed_violations = fixed_violations;
  summary.obligations = obligations;
  summary.capability_demands = capability_demands;
  if (has_return) {
    summary.return_value = return_acc;
  } else {
    summary.return_value = Provenance::constant("void");
  }
  if (!return_is_void && state.reachable) {
    Provenance fallthrough = Provenance::unknown_value("fallthrough return");
    summary.return_value = has_return
                               ? join_provenance(summary.return_value, fallthrough)
                               : fallthrough;
  }
  const std::size_t count =
      decl != nullptr ? decl->parameters().size() : std::size_t{0};
  summary.parameter_count = count;
  summary.parameter_effects.resize(count);
  summary.has_parameter_effects.assign(count, false);
  summary.pointee_effects.resize(count);
  summary.has_pointee_effects.assign(count, false);
  ensure_state(state);
  if (count < state.pointees.size()) {
    summary.fresh_pointees.assign(state.pointees.begin() + count,
                                  state.pointees.end());
  }
  for (std::size_t i = 0; i < count; ++i) {
    Provenance initial = i < initial_slots.size()
                             ? initial_slots[i]
                             : Provenance::constant("parameter");
    Provenance final_slot = storage_value(state, static_cast<int>(i));
    const bool slot_changed = !same_provenance(initial, final_slot);
    bool pointee_changed = false;
    Provenance pointee_final;
    if (i < initial_pointees.size() && i < state.pointees.size()) {
      if (!same_provenance(initial_pointees[i], state.pointees[i])) {
        pointee_changed = true;
        pointee_final = state.pointees[i];
      }
    }
    // A pointee change is reported separately from a slot change: the caller
    // applies it to what the actual argument points at (its pointee storage),
    // not to the argument's pointer slot.
    if (pointee_changed) {
      summary.pointee_effects[i] = pointee_final;
      summary.has_pointee_effects[i] = true;
    }
    if (slot_changed) {
      summary.parameter_effects[i] = final_slot;
      summary.has_parameter_effects[i] = true;
    }
  }
  return summary;
}

// ------------------------------------------------------------- summary driver

FunctionSummary ProvenanceEngine::Impl::ensure_summary(
    const FunctionDecl* decl, const std::string& hint_symbol) {
  if (decl == nullptr) {
    FunctionSummary missing;
    missing.analyzed = false;
    missing.symbol = hint_symbol;
    missing.return_value = Provenance::unknown_value("missing function summary");
    return missing;
  }
  auto cached = summaries.find(decl);
  if (cached != summaries.end()) {
    bool needs_shape = summaries_without_shape.count(decl) != 0;
    if (needs_shape &&
        (closure_shapes.count(hint_symbol) != 0 ||
         closure_shapes.count(symbol_of(decl)) != 0 ||
         closure_shapes.count(decl->name()) != 0 ||
         (decl->has_link_symbol() &&
          closure_shapes.count(decl->link_symbol()) != 0))) {
      summaries.erase(cached);
      summaries_without_shape.erase(decl);
    } else {
      ++summary_cache_hits;
      return cached->second;
    }
  }
  const std::string resolved_symbol =
      hint_symbol.empty() ? symbol_of(decl) : hint_symbol;
  auto make_conservative = [&](const char* why) {
    FunctionSummary fallback;
    fallback.analyzed = false;
    fallback.symbol = resolved_symbol;
    fallback.return_value = Provenance::unknown_value(
        std::string(why) + " '" + resolved_symbol + "'");
    const std::size_t n = decl->parameters().size();
    fallback.parameter_count = n;
    fallback.parameter_effects.resize(n);
    fallback.has_parameter_effects.assign(n, false);
    fallback.pointee_effects.resize(n);
    fallback.has_pointee_effects.assign(n, false);
    for (std::size_t i = 0; i < n; ++i) {
      if (type_needs_pointer_effect(decl->parameters()[i])) {
        fallback.pointee_effects[i] = Provenance::unknown_value(
            "effect of " + resolved_symbol);
        fallback.has_pointee_effects[i] = true;
      }
    }
    return fallback;
  };

  if (analyzing.count(decl) != 0) {
    return make_conservative("recursive call to");
  }
  if (!decl->has_body() || decl->is_external() ||
      Impl::is_library_decl(decl) || decl->is_comptime() ||
      (decl->is_generic() && !decl->is_monomorphized_instance())) {
    return make_conservative("unavailable summary for");
  }

  analyzing.insert(decl);
  ++summaries_computed;
  ++functions_analyzed;
  FunctionSummary summary;
  {
    Analyzer analyzer(*this, decl, resolved_symbol);
    if (decl->has_body()) {
      analyzer.exec_block(decl->body(), analyzer.state);
    }
    if (analyzer.saw_goto && !analyzer.goto_conservative) {
      Analyzer conservative(*this, decl, resolved_symbol);
      conservative.goto_conservative = true;
      conservative.exec_block(decl->body(), conservative.state);
      summary = conservative.finish();
    } else {
      summary = analyzer.finish();
    }
  }
  analyzing.erase(decl);
  const bool closure_like =
      resolved_symbol.rfind("__nrq_closure_", 0) == 0 ||
      decl->name().rfind("__nrq_closure_", 0) == 0;
  if (closure_like &&
      closure_shapes.count(resolved_symbol) == 0 &&
      closure_shapes.count(decl->name()) == 0 &&
      (!decl->has_link_symbol() ||
       closure_shapes.count(decl->link_symbol()) == 0)) {
    summaries_without_shape.insert(decl);
  } else {
    summaries_without_shape.erase(decl);
  }
  summaries.emplace(decl, summary);
  return summary;
}

void ProvenanceEngine::Impl::run(std::vector<Program*> programs) {
  const auto start = std::chrono::steady_clock::now();
  std::vector<const FunctionDecl*> decls;
  std::unordered_set<const FunctionDecl*> seen;
  auto add_decl = [&](const FunctionDecl* decl) {
    if (decl == nullptr) return;
    if (!seen.insert(decl).second) return;
    decls.push_back(decl);
  };
  for (Program* program : programs) {
    if (program == nullptr) continue;
    for (const std::unique_ptr<FunctionDecl>& function : program->functions()) {
      add_decl(function.get());
    }
    for (const Program::MethodLink& link : program->methods()) {
      add_decl(link.declaration);
    }
    for (const Program::ImplMethodLink& link : program->impl_methods()) {
      add_decl(link.declaration);
    }
    for (const std::unique_ptr<ClassDecl>& cls : program->classes()) {
      if (!cls) continue;
      for (const std::unique_ptr<FunctionDecl>& method : cls->methods()) {
        add_decl(method.get());
      }
    }
    for (const std::unique_ptr<ImplDecl>& impl : program->impls()) {
      if (!impl) continue;
      for (const std::unique_ptr<FunctionDecl>& method : impl->methods()) {
        add_decl(method.get());
      }
    }
  }
  for (const auto& entry : declaration_symbols) {
    add_decl(entry.first);
  }
  std::sort(decls.begin(), decls.end(),
            [&](const FunctionDecl* a, const FunctionDecl* b) {
              const std::string sa = symbol_of(a);
              const std::string sb = symbol_of(b);
              if (sa != sb) return sa < sb;
              const SourceLocation& la = a->location();
              const SourceLocation& lb = b->location();
              if (la.file != lb.file) return la.file < lb.file;
              if (la.offset != lb.offset) return la.offset < lb.offset;
              return a < b;
            });

  // NVE Phase 8.3: associate every collected declaration with its program and
  // detect opt-in capability checking. Ordinary code without annotations or
  // token-API calls skips capability analysis entirely.
  for (Program* program : programs) {
    if (program == nullptr) continue;
    const std::string module_name = program->module_name();
    if (!module_name.empty() &&
        module_programs.find(module_name) == module_programs.end()) {
      module_programs.emplace(module_name, program);
    }
    auto map_decl = [&](const FunctionDecl* decl) {
      if (decl == nullptr) return;
      decl_programs.emplace(decl, program);
    };
    for (const std::unique_ptr<FunctionDecl>& function : program->functions()) {
      map_decl(function.get());
    }
    for (const Program::MethodLink& link : program->methods()) {
      map_decl(link.declaration);
    }
    for (const Program::ImplMethodLink& link : program->impl_methods()) {
      map_decl(link.declaration);
    }
    for (const std::unique_ptr<ClassDecl>& cls : program->classes()) {
      if (!cls) continue;
      for (const std::unique_ptr<FunctionDecl>& method : cls->methods()) {
        map_decl(method.get());
      }
    }
    for (const std::unique_ptr<ImplDecl>& impl : program->impls()) {
      if (!impl) continue;
      for (const std::unique_ptr<FunctionDecl>& method : impl->methods()) {
        map_decl(method.get());
      }
    }
    if (program->has_capability_annotation() ||
        program->uses_capability_token_api()) {
      capability_active = true;
    }
  }
  if (!capability_active) {
    for (const FunctionDecl* decl : decls) {
      if (decl == nullptr || Impl::is_library_decl(decl)) continue;
      if (decl->has_requires_annotation()) {
        capability_active = true;
        break;
      }
    }
  }
  if (capability_active) {
    // Rule 1: every declared requirement must be within the module ceiling.
    for (const FunctionDecl* decl : decls) {
      if (decl == nullptr || Impl::is_library_decl(decl)) continue;
      if (!decl->has_requires_annotation()) continue;
      const Program* program = program_for(decl);
      if (program == nullptr) continue;
      const std::vector<std::string>& ceiling = program->capability_ceiling();
      const std::string module_name =
          program->module_name().empty() ? std::string("<module>")
                                         : program->module_name();
      for (const std::string& capability : decl->requires_capabilities()) {
        if (std::find(ceiling.begin(), ceiling.end(), capability) !=
            ceiling.end()) {
          continue;
        }
        std::string detail =
            "function '" + capability_display_name(decl, "") +
            "' declares @requires(\"" + capability +
                             "\") but module '" + module_name + "' ";
        if (program->has_capability_annotation()) {
          detail += "declares @capability(" + join_capability_names(ceiling) +
                    ") which does not include it";
        } else {
          detail += "declares no @capability(...) ceiling";
        }
        const SourceLocation location =
            decl->requires_location().is_valid() ? decl->requires_location()
                                                 : decl->location();
        report_capability(location, "declaration:" + capability, detail,
                          capability_recommendation(capability),
                          capability_suggestion(capability));
      }
    }
  }

  auto analyzable = [&](const FunctionDecl* decl) {
    if (decl == nullptr || !decl->has_body() || decl->is_external()) return false;
    if (Impl::is_library_decl(decl)) return false;
    // A comptime function runs inside the compiler and has no runtime frame
    // (TIR lowering skips it). Its parameters carry compile-time values, not
    // attacker-controlled runtime data, so analyzing it as a runtime root
    // would report false memory-index obligations for constant indexing.
    if (decl->is_comptime()) return false;
    if (decl->is_generic() && !decl->is_monomorphized_instance()) return false;
    return true;
  };

  for (const FunctionDecl* decl : decls) {
    if (!analyzable(decl)) continue;
    // Generated closures, thunks and async wrappers are analyzed lazily at
    // resolved call sites, once an enclosing function has recorded their
    // capture shape. Analyzing them eagerly here would run before any capture
    // environment is known and would misread captured capability tokens.
    if (is_generated_symbol(symbol_of(decl))) continue;
    ensure_summary(decl, symbol_of(decl));
  }

  // Unresolved formal obligations are reported only at root functions: a
  // function with no analyzed callers. Non-root obligations have already been
  // instantiated and propagated (or proved safe) at their call sites.
  for (const FunctionDecl* decl : decls) {
    if (!analyzable(decl)) continue;
    if (called_decls.count(decl) != 0) continue;
    const std::string sym = symbol_of(decl);
    if (is_generated_symbol(sym)) continue;
    auto summary_it = summaries.find(decl);
    if (summary_it == summaries.end() || !summary_it->second.analyzed) continue;
    for (const SinkObligation& obligation : summary_it->second.obligations) {
      report_root_obligation(obligation, sym);
    }
  }

  const auto end = std::chrono::steady_clock::now();
  elapsed_ms =
      std::chrono::duration_cast<std::chrono::microseconds>(end - start)
          .count() /
      1000.0;
}

ProvenanceEngine::ProvenanceEngine(
    DiagnosticEngine& diagnostics,
    std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
    std::unordered_map<const FunctionDecl*, std::string> declaration_symbols)
    : impl_(std::make_unique<Impl>(diagnostics,
                                   std::move(symbol_declarations),
                                   std::move(declaration_symbols))) {}

void ProvenanceEngine::set_policy(NvePolicy policy) {
  if (impl_) impl_->policy = policy;
}

void ProvenanceEngine::set_capability_runtime(
    CapabilityRuntimePolicy policy, bool target_available,
    const std::string& target_name) {
  if (!impl_) return;
  impl_->capability_runtime_policy = policy;
  impl_->capability_runtime_target_available = target_available;
  impl_->capability_runtime_target_name = target_name;
}

std::size_t ProvenanceEngine::advisory_warnings_reported() const {
  return impl_ ? impl_->advisory_warnings_reported : 0;
}

ProvenanceEngine::~ProvenanceEngine() = default;

void ProvenanceEngine::run(std::vector<Program*> programs) {
  if (!impl_) return;
  impl_->run(std::move(programs));
}

std::size_t ProvenanceEngine::functions_analyzed() const {
  return impl_ ? impl_->functions_analyzed : 0;
}

std::size_t ProvenanceEngine::summaries_computed() const {
  return impl_ ? impl_->summaries_computed : 0;
}

std::size_t ProvenanceEngine::summary_cache_hits() const {
  return impl_ ? impl_->summary_cache_hits : 0;
}

std::size_t ProvenanceEngine::violations_reported() const {
  return impl_ ? impl_->violations_reported : 0;
}

std::size_t ProvenanceEngine::diagnostics_checked() const {
  return impl_ ? impl_->diagnostics_checked : 0;
}

std::size_t ProvenanceEngine::memory_entries() const {
  if (!impl_) return 0;
  return impl_->summaries.size() + impl_->closure_shapes.size() +
         impl_->reported.size() + impl_->contracts.size();
}

double ProvenanceEngine::elapsed_milliseconds() const {
  return impl_ ? impl_->elapsed_ms : 0.0;
}
}  // namespace nve
}  // namespace nirq
