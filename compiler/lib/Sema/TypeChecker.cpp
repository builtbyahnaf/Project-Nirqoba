#include "nirqoba/Sema/TypeChecker.h"

#include <algorithm>
#include <functional>
#include <iomanip>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include <cctype>

#include "nirqoba/Driver/ModuleResolver.h"
#include "nirqoba/Sema/GenericInstantiation.h"

namespace nirq {
using namespace std;

bool readonly_trackable_type(const Type& type);
static void collect_symbolic_array_lengths(const Type& type,
                                           vector<string>& symbols,
                                           int depth = 0);

// A value a call may fail with: the built-in `Result<T, E>` box, or a declared
// payload-bearing enum whose variants include `Err`. Anything else cannot carry a
// failure for an `attempt` block to route.
static bool type_is_fallible_result(const Type& type) {
  if (type.is_result()) return true;
  if (!type.is_adt()) return false;
  for (const AdtVariant& variant : type.adt_variants())
    if (variant.name == "Err") return true;
  return false;
}

// One level of a synchronous instantiation chain. A front door holds one for the
// duration of its call, so the depth falls back on every exit path, including an
// early return after a guard or another diagnostic.
struct SynchronousInstantiationGuard {
  explicit SynchronousInstantiationGuard(int& depth) : depth_(depth) { ++depth_; }
  ~SynchronousInstantiationGuard() { --depth_; }
  SynchronousInstantiationGuard(const SynchronousInstantiationGuard&) = delete;
  SynchronousInstantiationGuard& operator=(const SynchronousInstantiationGuard&) =
      delete;

  int& depth_;
};

// How deeply a type nests its own structure: each pointer, array, container and
// type argument adds a level. Polymorphic recursion grows this without bound, so
// the guards read it before any catalog or AST work. The walk stops itself at 33
// levels, which is already past every budget: a cyclic type cannot spin it.
static int type_nesting_depth(const Type& type, int depth = 0) {
  constexpr int kGiveUpAt = 33;
  if (depth >= kGiveUpAt) return depth;
  int deepest = depth;
  const auto visit = [&](const Type& nested) {
    deepest = std::max(deepest, type_nesting_depth(nested, depth + 1));
  };
  if (type.is_pointer() || type.is_managed_pointer() || type.is_array() ||
      type.is_dynamic_array() || type.is_owned_array() || type.is_soa() ||
      type.is_task()) {
    visit(type.element_type());
  }
  for (const Type& argument : type.type_arguments()) visit(argument);
  for (const auto& field : type.struct_fields()) visit(field.second);
  for (const Type& element : type.tuple_elements()) visit(element);
  return deepest;
}

static const Symbol* find_root_symbol(const Expr& expr,
                                      const SymbolTable& symbols);

static std::string borrow_display(const std::string& owner,
                                  const std::string& path) {
  return path.empty() ? owner : owner + path;
}

static std::string borrow_display(const std::string& owner,
                                  const BorrowPathSet& paths) {
  std::string display = borrow_display(owner, paths.path);
  for (const std::string& alternative : paths.alternatives)
    display += "' or '" + borrow_display(owner, alternative);
  return display;
}

static std::string borrow_display(const Symbol& symbol) {
  const std::string owner =
      symbol.borrowed && !symbol.borrow_owner.empty() ? symbol.borrow_owner
                                                      : symbol.name;
  return borrow_display(owner, symbol.borrow_paths);
}

static std::string field_display(const std::string& path) {
  return !path.empty() && path.front() == '.' ? path.substr(1) : path;
}

static bool has_mutable_borrow_target(
    const std::vector<BorrowTarget>& borrows) {
  return std::any_of(borrows.begin(), borrows.end(),
                     [](const BorrowTarget& target) {
                       return target.mutable_borrow;
                     });
}

namespace {

constexpr const char* kPrintBuiltin = "print";

static bool type_needs_deterministic_drop(const Type& type,
                                        unordered_set<string>& active);
static bool adt_owns_resources(const Type& type,
                               unordered_set<string>& active);

static bool adt_owns_resources(const Type& type,
                               unordered_set<string>& active) {
  if (!type.is_valid()) return false;
  if (type.is_adt()) {
    const string& name = type.adt_name();
    if (!name.empty() && !active.insert(name).second) return false;
    bool found = false;
    for (const AdtVariant& variant : type.adt_variants()) {
      for (const Type& payload : variant.payload_types) {
        if (type_needs_deterministic_drop(payload, active)) {
          found = true;
          break;
        }
      }
      if (found) break;
    }
    if (!name.empty()) active.erase(name);
    return found;
  }
  if (type.is_array()) return adt_owns_resources(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (adt_owns_resources(element, active)) return true;
    return false;
  }
  if (type.is_struct() && !type.struct_fields().empty() &&
      active.insert(type.struct_name()).second) {
    bool found = false;
    for (const auto& field : type.struct_fields()) {
      if (adt_owns_resources(field.second, active)) {
        found = true;
        break;
      }
    }
    active.erase(type.struct_name());
    return found;
  }
  return false;
}

static bool adt_owns_resources(const Type& type) {
  unordered_set<string> active;
  return adt_owns_resources(type, active);
}

static bool type_needs_deterministic_drop(const Type& type,
                                        unordered_set<string>& active) {
  if (!type.is_valid()) return false;
  if (type.is_owned_string() || type.is_dynamic_array() ||
      type.is_owned_array() || type.is_owned_pointer() ||
      type.is_shared_pointer() || type.is_soa())
    return true;
  if (type.is_adt()) return adt_owns_resources(type, active);
  if (type.is_array()) return type_needs_deterministic_drop(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (type_needs_deterministic_drop(element, active)) return true;
    return false;
  }
  if (type.is_struct() && !type.struct_fields().empty() &&
      active.insert(type.struct_name()).second) {
    bool found = false;
    for (const auto& field : type.struct_fields()) {
      if (type_needs_deterministic_drop(field.second, active)) {
        found = true;
        break;
      }
    }
    active.erase(type.struct_name());
    return found;
  }
  return false;
}

static bool type_needs_deterministic_drop(const Type& type) {
  unordered_set<string> active;
  return type_needs_deterministic_drop(type, active);
}

static bool type_has_non_shared_owned_resource(const Type& type,
                                               unordered_set<string>& active) {
  if (!type.is_valid()) return false;
  if (type.is_owned_string() || type.is_dynamic_array() ||
      type.is_owned_array() || type.is_owned_pointer() || type.is_soa())
    return true;
  if (type.is_adt()) return adt_owns_resources(type, active);
  if (type.is_array())
    return type_has_non_shared_owned_resource(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (type_has_non_shared_owned_resource(element, active)) return true;
    return false;
  }
  if (type.is_struct() && !type.struct_fields().empty() &&
      active.insert(type.struct_name()).second) {
    bool found = false;
    for (const auto& field : type.struct_fields()) {
      if (type_has_non_shared_owned_resource(field.second, active)) {
        found = true;
        break;
      }
    }
    active.erase(type.struct_name());
    return found;
  }
  return false;
}

static bool type_has_non_shared_owned_resource(const Type& type) {
  unordered_set<string> active;
  return type_has_non_shared_owned_resource(type, active);
}

static bool type_has_shared_pointer_capture(const Type& type,
                                            unordered_set<string>& active) {
  if (!type.is_valid()) return false;
  if (type.is_shared_pointer()) return true;
  if (type.is_array())
    return type_has_shared_pointer_capture(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (type_has_shared_pointer_capture(element, active)) return true;
    return false;
  }
  if (type.is_struct() && !type.struct_fields().empty() &&
      active.insert(type.struct_name()).second) {
    bool found = false;
    for (const auto& field : type.struct_fields()) {
      if (type_has_shared_pointer_capture(field.second, active)) {
        found = true;
        break;
      }
    }
    active.erase(type.struct_name());
    return found;
  }
  if (type.is_adt()) {
    for (const auto& variant : type.adt_variants()) {
      for (const Type& payload : variant.payload_types) {
        if (type_has_shared_pointer_capture(payload, active)) return true;
      }
    }
  }
  return false;
}

static bool type_has_shared_pointer_capture(const Type& type) {
  unordered_set<string> active;
  return type_has_shared_pointer_capture(type, active);
}

// Detailed result for call-site type argument deduction. A conflict names the
// parameter and both concrete spellings so the diagnostic can explain which two
// arguments disagree; a shape mismatch leaves `parameter` empty.
struct GenericInferenceConflict {
  string parameter;
  Type first;
  Type second;
};

static bool unify_generic_type_impl(const Type& pattern, const Type& actual,
                                    const unordered_set<string>& params,
                                    unordered_map<string, Type>& inferred,
                                    GenericInferenceConflict* conflict) {
  if (!pattern.is_valid() || !actual.is_valid()) return false;
  if (pattern.is_struct() && !pattern.has_type_arguments() &&
      pattern.struct_fields().empty() &&
      params.count(pattern.struct_name()) != 0) {
    const string& pname = pattern.struct_name();
    auto it = inferred.find(pname);
    if (it == inferred.end()) {
      inferred.emplace(pname, actual);
      return true;
    }
    if (it->second == actual) return true;
    if (conflict != nullptr && conflict->parameter.empty()) {
      conflict->parameter = pname;
      conflict->first = it->second;
      conflict->second = actual;
    }
    return false;
  }
  if (pattern.has_type_arguments()) {
    if (actual.generic_base_name() != pattern.generic_base_name() ||
        actual.type_arguments().size() != pattern.type_arguments().size())
      return false;
    for (size_t i = 0; i < pattern.type_arguments().size(); ++i)
      if (!unify_generic_type_impl(pattern.type_arguments()[i],
                                   actual.type_arguments()[i], params,
                                   inferred, conflict))
        return false;
    return true;
  }
  // Qualifiers and ownership are part of the shape, not decoration: a generic
  // parameter written as `T` under an owned pointer has to deduce from an owned
  // pointer, and a readonly reference accepts the address of the element type.
  if (pattern.is_readonly_reference()) {
    if (!actual.is_pointer() || actual.is_c_function_pointer()) return false;
    return unify_generic_type_impl(pattern.element_type(), actual.element_type(),
                                   params, inferred, conflict);
  }
  if (pattern.is_owned_pointer()) {
    if (!actual.is_owned_pointer() ||
        pattern.resource_domain() != actual.resource_domain())
      return false;
    return unify_generic_type_impl(pattern.element_type(), actual.element_type(),
                                   params, inferred, conflict);
  }
  if (pattern.is_shared_pointer()) {
    if (!actual.is_shared_pointer()) return false;
    return unify_generic_type_impl(pattern.element_type(), actual.element_type(),
                                   params, inferred, conflict);
  }
  if (pattern.is_pointer()) {
    if (!actual.is_pointer() || actual.is_owned_pointer() ||
        actual.is_shared_pointer() || actual.is_readonly_reference())
      return false;
    if (pattern.is_c_function_pointer() || actual.is_c_function_pointer())
      return pattern == actual;
    return unify_generic_type_impl(pattern.element_type(), actual.element_type(),
                                   params, inferred, conflict);
  }
  if (pattern.is_managed_pointer()) {
    if (!actual.is_managed_pointer()) return false;
    return unify_generic_type_impl(pattern.element_type(), actual.element_type(),
                                   params, inferred, conflict);
  }
  if (pattern.is_array()) {
    if (!actual.is_array() ||
        pattern.array_length() != actual.array_length())
      return false;
    return unify_generic_type_impl(pattern.element_type(), actual.element_type(),
                                   params, inferred, conflict);
  }
  if (pattern.is_dynamic_array()) {
    if (!actual.is_dynamic_array()) return false;
    return unify_generic_type_impl(pattern.element_type(), actual.element_type(),
                                   params, inferred, conflict);
  }
  if (pattern.is_owned_array()) {
    if (!actual.is_owned_array()) return false;
    return unify_generic_type_impl(pattern.element_type(), actual.element_type(),
                                   params, inferred, conflict);
  }
  if (pattern.is_array_view()) {
    if (!actual.is_array_view()) return false;
    return unify_generic_type_impl(pattern.element_type(), actual.element_type(),
                                   params, inferred, conflict);
  }
  if (pattern.is_tuple()) {
    if (!actual.is_tuple() ||
        pattern.tuple_elements().size() != actual.tuple_elements().size())
      return false;
    for (size_t i = 0; i < pattern.tuple_elements().size(); ++i)
      if (!unify_generic_type_impl(pattern.tuple_elements()[i],
                                   actual.tuple_elements()[i], params,
                                   inferred, conflict))
        return false;
    return true;
  }
  return pattern == actual;
}

static bool unify_generic_type(const Type& pattern, const Type& actual,
                               const unordered_set<string>& params,
                               unordered_map<string, Type>& inferred) {
  return unify_generic_type_impl(pattern, actual, params, inferred, nullptr);
}

static bool contains_owned_array(const Type& type,
                                 unordered_set<string>& active_structs) {
  if (type.is_owned_array() || type.is_owned_pointer() || type.is_soa()) return true;
  if (type.is_adt()) return adt_owns_resources(type, active_structs);
  if (type.is_array() || type.is_tuple()) {
    if (type.is_array()) return contains_owned_array(type.element_type(), active_structs);
    for (const Type& element : type.tuple_elements())
      if (contains_owned_array(element, active_structs)) return true;
  }
  if (type.is_struct() && !type.struct_fields().empty() &&
      active_structs.insert(type.struct_name()).second) {
    for (const auto& field : type.struct_fields())
      if (contains_owned_array(field.second, active_structs)) {
        active_structs.erase(type.struct_name());
        return true;
      }
    active_structs.erase(type.struct_name());
  }
  return false;
}

static bool contains_owned_array(const Type& type) {
  unordered_set<string> active_structs;
  return contains_owned_array(type, active_structs);
}

// True when a variadic argument has a type C reads from the call itself: an
// integer, float, bool, char, pointer, string or C function pointer. A struct is
// not one, because C has no layout for it without a parameter to read one from.
static bool is_variadic_argument_type(const Type& type) {
  return type.is_integer() || type.is_float() || type.is_bool() ||
         type.is_char() || type.is_pointer() || type.is_managed_pointer() ||
         type.is_string() || type.is_owned_string() || type.is_function() ||
         type.is_c_function_pointer();
}

// C promotes a variadic argument with its own default rules: `float` widens to
// `double` and anything narrower than `int` widens to `int`, because no
// prototype names the parameter and reads its type.
static Type variadic_argument_type(const Type& type) {
  if (type.is_f32()) return Type::float64_type();
  if (type.is_bool() || type.is_char()) return Type::int32_type();
  if (type.is_integer() && type.bit_width() < 32) {
    return type.is_signed_integer() ? Type::int32_type() : Type::uint32_type();
  }
  return type;
}

// True when an aggregate owns reference-counted pointer fields at any depth.
// Shared fields retain on copy and release on destruction, so aggregates holding
// them are copyable rather than move-only.
static bool contains_shared_pointer(const Type& type,
                                    unordered_set<string>& active) {
  if (type.is_shared_pointer()) return true;
  if (type.is_array()) return contains_shared_pointer(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_shared_pointer(element, active)) return true;
  }
  if (type.is_struct() && !type.struct_fields().empty() &&
      active.insert(type.struct_name()).second) {
    for (const auto& field : type.struct_fields())
      if (contains_shared_pointer(field.second, active)) {
        active.erase(type.struct_name());
        return true;
      }
    active.erase(type.struct_name());
  }
  if (type.is_adt() && active.insert(type.adt_name()).second) {
    for (const AdtVariant& variant : type.adt_variants()) {
      for (const Type& payload : variant.payload_types) {
        if (contains_shared_pointer(payload, active)) {
          active.erase(type.adt_name());
          return true;
        }
      }
    }
    active.erase(type.adt_name());
  }
  return false;
}

static bool contains_shared_pointer(const Type& type) {
  unordered_set<string> active;
  return contains_shared_pointer(type, active);
}

static bool contains_array_view(const Type& type,
                                unordered_set<string>& active_structs) {
  if (type.is_array_view()) return true;
  if (type.is_owned_array() || type.is_soa())
    return contains_array_view(type.element_type(), active_structs);
  if (type.is_array()) return contains_array_view(type.element_type(), active_structs);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_array_view(element, active_structs)) return true;
  }
  if (type.is_struct() && !type.struct_fields().empty() &&
      active_structs.insert(type.struct_name()).second) {
    for (const auto& field : type.struct_fields())
      if (contains_array_view(field.second, active_structs)) {
        active_structs.erase(type.struct_name());
        return true;
      }
    active_structs.erase(type.struct_name());
  }
  if (type.is_adt() && active_structs.insert(type.adt_name()).second) {
    for (const AdtVariant& variant : type.adt_variants()) {
      for (const Type& payload : variant.payload_types) {
        if (contains_array_view(payload, active_structs)) {
          active_structs.erase(type.adt_name());
          return true;
        }
      }
    }
    active_structs.erase(type.adt_name());
  }
  return false;
}

static bool contains_array_view(const Type& type) {
  unordered_set<string> active_structs;
  return contains_array_view(type, active_structs);
}

static bool is_owned_element_type(const Type& type);

static string cleanup_for_type(const Type& type) {
  if (type.is_owned_string()) return "file.free_text";
  if (type.is_soa()) return "soa.owned_release";
  if (type.is_owned_array()) return "array.owned_release";
  // A dynamic array owns one growable buffer, released back to the array
  // allocator it came from. The mapping declares the type's place in the owned
  // family; no path installs it yet, because a binding of this type is still
  // rejected, so no dynamic array value can reach a cleanup registration.
  if (type.is_dynamic_array()) return "nrq_array_free";
  if (type.is_owned_pointer()) {
    const std::string& domain = type.resource_domain();
    if (domain == "file") return "file.close";
    if (domain == "socket") return "socket.close";
    if (domain == "mutex") return "mutex.destroy";
    if (domain == "mapping") return "memory.unmap_file";
    if (domain == "secure") return "memory.secure_release";
    return "memory.deallocate";
  }
  // A tuple is not a declared aggregate, so nothing else would give a binding
  // initialized by a call the field walk that frees its owning elements.
  if (type.is_tuple() && is_owned_element_type(type))
    return "aggregate.owned_drop";
  return contains_owned_array(type) ? "aggregate.owned_drop" : string{};
}

// `nullptr` takes its pointer type from the declaration that consumes it, so it is
// recognised by marker rather than by the integer value it is represented with.
static bool is_null_pointer_literal(const Expr& expr) {
  return expr.kind() == Expr::Kind::IntegerLiteral &&
         static_cast<const IntegerLiteralExpr&>(expr).is_null_pointer();
}

static bool has_untracked_pointer_ownership(const Type& type,
                                            ValueOwnership ownership) {
  if (type.is_shared_pointer())
    return ownership != ValueOwnership::Shared;
  if (!type.is_pointer()) return false;
  if (type.is_owned_pointer()) return ownership != ValueOwnership::Owned;
  return ownership == ValueOwnership::Owned ||
         ownership == ValueOwnership::Shared ||
         ownership == ValueOwnership::Borrowed ||
         ownership == ValueOwnership::MutableBorrowed ||
         ownership == ValueOwnership::ArenaBound;
}

// A null literal fills an owning field of any aggregate shape: the null owner
// owns nothing, so it needs no transfer and holds no resource. A compiler-built
// state machine starts every hoisted owning binding this way.
static bool is_owning_aggregate_type(const Type& type) {
  return type.is_owned_string() || type.is_owned_pointer() ||
         type.is_owned_array() || type.is_dynamic_array() ||
         type.is_soa() || type.is_adt() ||
         (type.is_struct() && type.has_type_arguments());
}

static bool statement_can_fall_through(const Stmt& stmt);

// 17.1/17.5: validate each field against its declared ownership contract. Owned and
// shared pointer fields still lack generated field destruction, so they are rejected
// with a diagnostic that names the actual missing capability instead of the old
// nested-allocation message.
static void validate_struct_field_contracts(const std::vector<Parameter>& fields,
                                            DiagnosticEngine& diagnostics,
                                            bool repr_c = false) {
  for (const Parameter& field : fields) {
    if (field.borrowed && (!field.type.is_pointer() ||
                           field.type.is_owned_pointer() ||
                           field.type.is_managed_pointer())) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "borrowed field '" + field.name +
                            "' must be a raw pointer type");
    }
    if (field.shared && !field.type.is_shared_pointer()) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "shared field '" + field.name +
                            "' must be a shared pointer type");
    }
    if (field.type.is_readonly_reference()) {
      diagnostics.error(
          diag::kTypeMismatch, field.location,
          "'readonly " + field.type.element_type().to_string() +
              "&' is only supported for local declarations and function "
              "parameters, not struct fields");
      continue;
    }
    if (!repr_c && !field.borrowed && !field.shared && field.type.is_pointer() &&
        !field.type.is_unowned_ffi_pointer() &&
        !field.type.is_owned_pointer() && !field.type.is_shared_pointer()) {
      // An unqualified raw pointer field has no tracked ownership, so it still cannot
      // be stored in an aggregate; the contract must be stated explicitly.
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "pointer field '" + field.name +
                            "' needs an ownership qualifier: declare it 'owned', "
                            "'borrow' or 'borrow mut'");
    }
    if (!field.resource_domain.empty() &&
        (!field.type.is_pointer() || field.borrowed ||
         !field.type.is_owned_pointer())) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "resource domain '" + field.resource_domain +
                            "' requires an owned pointer field");
    } else if (field.type.is_resource_pointer() &&
               field.type.resource_domain() != field.resource_domain) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "field '" + field.name + "' carries a '" +
                            field.type.resource_domain() +
                            "' resource, but is declared with domain '" +
                            field.resource_domain + "'");
    }
  }
}

// A borrowed field holds a non-owning reference, so it may only be initialized from a
// borrow. A mutable borrow may receive a mutable borrow; an immutable one may not.
static bool borrowed_field_value_violation(const Parameter& field, const Expr& value) {
  if (!field.borrowed) return false;
  // `&x` is the act of borrowing, whatever ownership the checker assigns to the
  // enclosing expression.
  if (value.kind() == Expr::Kind::Unary &&
      static_cast<const UnaryExpr&>(value).op() == UnaryOp::AddressOf)
    return false;
  const ValueOwnership ownership = value.ownership();
  if (ownership == ValueOwnership::Borrowed) return false;
  if (field.mutable_borrow && ownership == ValueOwnership::MutableBorrowed) return false;
  return true;
}

static bool expression_creates_owned_pointer(const Expr& expr) {
  // A `match` produces one of its arms' values, so it produces an owner exactly
  // when the value it yields is owned; the checker marked the expression so.
  if (expr.kind() == Expr::Kind::Match)
    return expr.ownership() == ValueOwnership::Owned;
  if (expr.kind() != Expr::Kind::Call) return false;
  const std::string& callee = static_cast<const CallExpr&>(expr).callee();
  return callee == "file.open" || callee == "memory.allocate" ||
         callee == "memory.manual_allocate" ||
         callee == "memory.secure_allocate" || callee == "memory.reallocate" ||
         callee == "memory.map_file" || callee == "memory.shared_allocate" ||
         callee == "memory.shared_retain" || callee == "mutex.create" ||
         callee == "memory.owned_array" ||
         callee == "memory.owned_soa" ||
         callee == "memory.owned_array_aligned" || callee == "socket.connect" ||
         callee == "string.concat" || callee == "string.slice" ||
         callee == "string.from_int" || callee == "string.from_float" ||
         callee == "string.trim" || callee == "string_builder.new" ||
         callee == "string_builder.build" || callee == "input";
}

static std::string cleanup_for_owner_producer(const std::string& callee,
                                             bool shared_return = false) {
  if (shared_return || callee == "memory.shared_allocate" ||
      callee == "memory.shared_retain") return "memory.shared_release";
  if (callee == "file.open") return "file.close";
  // The owned reader hands its buffer to the language, so the value's destructor
  // is the matching release; this is what makes a read inside a loop cost one
  // buffer instead of one buffer per iteration.
  if (callee == "file.read_text_owned") return "file.free_text";
  if (callee == "memory.map_file") return "memory.unmap_file";
  if (callee == "memory.secure_allocate") return "memory.secure_release";
  if (callee == "memory.manual_allocate") return "memory.manual_release";
  if (callee == "memory.allocate" || callee == "memory.reallocate")
    return "memory.deallocate";
  if (callee == "mutex.create") return "mutex.destroy";
  // A queue or lock handle owns runtime state, so its binding releases it on
  // scope exit exactly like a file handle does.
  if (callee == "channel.create") return "channel.release";
  if (callee == "stream.create") return "stream.release";
  if (callee == "Mutex.create") return "mutex.release";
  if (callee == "Semaphore.create") return "semaphore.destroy";
  // A builder owns CRT working storage that no language value aliases, so its
  // release is its own entry point rather than the owned-text release.
  if (callee == "string_builder.new") return "string_builder.free";
  if (callee == "socket.connect") return "socket.close";
  // The text constructors hand the language a fresh buffer for the same release
  // the owned reader uses, so they are producers of owned text like it is.
  if (callee == "string.concat" || callee == "string.slice" ||
      callee == "string.from_int" || callee == "string.from_float" ||
      callee == "string.trim" || callee == "string_builder.build" ||
      callee == "input")
    return "file.free_text";
  if (callee == "memory.owned_array" ||
      callee == "memory.owned_array_aligned") return "array.owned_release";
  if (callee == "memory.owned_soa") return "soa.owned_release";
  return {};
}

static std::string cleanup_for_owned_expression(const Expr& expression,
                                               const SymbolTable& symbols) {
  if (expression.kind() == Expr::Kind::Call) {
    const auto& call = static_cast<const CallExpr&>(expression);
    return cleanup_for_owner_producer(call.callee());
  }
  const Symbol* source = find_root_symbol(expression, symbols);
  if (!source || source->borrowed || source->shared_allocation) return {};
  return source->cleanup_callee.empty() && source->owns_allocation
             ? "memory.deallocate" : source->cleanup_callee;
}

// Explicit memory releases are both ordinary memory, not opaque resource
// handles. Manual storage keeps its own release spelling but participates in
// indexing, borrowing and return checks exactly like explicit owned storage.
// Owned values that are not pointer-shaped need their own call-transfer rule,
// because the pointer rule below never sees them. This is the set that can also
// be a container element, so a container of any of these kinds transfers the same
// way text does today.
static bool is_owned_element_type(const Type& type,
                                  unordered_set<string>& active) {
  if (type.is_owned_string()) return true;
  if (type.is_soa()) return true;
  if (type.is_dynamic_array()) return true;
  if (type.is_owned_array()) return is_owned_element_type(type.element_type(), active);
  if (type.is_array()) return is_owned_element_type(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (is_owned_element_type(element, active)) return true;
  }
  if (type.is_struct() && !type.struct_fields().empty() &&
      active.insert(type.struct_name()).second) {
    for (const auto& field : type.struct_fields()) {
      if (is_owned_element_type(field.second, active)) {
        active.erase(type.struct_name());
        return true;
      }
    }
    active.erase(type.struct_name());
  }
  return false;
}

static bool is_owned_element_type(const Type& type) {
  unordered_set<string> active;
  return is_owned_element_type(type, active);
}

static bool is_plain_memory_cleanup(const std::string& callee) {
  return callee == "memory.deallocate" || callee == "memory.manual_release" ||
         callee == "file.free_text";
}

static std::string cleanup_for_borrow_domain(const std::string& domain) {
  if (domain == "file") return "file.close";
  if (domain == "socket") return "socket.close";
  if (domain == "mutex") return "mutex.destroy";
  if (domain == "mapping") return "memory.unmap_file";
  if (domain == "secure") return "memory.secure_release";
  return {};
}

static std::string cleanup_for_return_domain(const std::string& domain) {
  return cleanup_for_borrow_domain(domain);
}

static bool is_resource_cleanup(const std::string& cleanup) {
  return cleanup == "file.close" || cleanup == "socket.close" ||
         cleanup == "mutex.destroy" || cleanup == "memory.unmap_file" ||
         cleanup == "memory.secure_release";
}

static std::string resource_domain_of_cleanup(const std::string& cleanup) {
  if (cleanup == "file.close") return "file";
  if (cleanup == "socket.close") return "socket";
  if (cleanup == "mutex.destroy") return "mutex";
  if (cleanup == "memory.unmap_file") return "mapping";
  if (cleanup == "memory.secure_release") return "secure";
  return {};
}

// A resource-domain field accepts only a value that owns that exact domain,
// while a plain owned pointer field must not swallow a domain resource (its
// generated destructor would free a file/socket token with memory.deallocate).
static bool resource_field_value_matches(const Type& field_type,
                                         const Expr& value,
                                         const SymbolTable& symbols) {
  if (!field_type.is_owned_pointer()) return true;
  if (value.type().is_owned_pointer())
    return value.type().resource_domain() == field_type.resource_domain();
  const std::string actual = cleanup_for_owned_expression(value, symbols);
  if (field_type.resource_domain().empty()) return !is_resource_cleanup(actual);
  return actual == cleanup_for_return_domain(field_type.resource_domain());
}

static void check_resource_field_value(const Parameter& field,
                                       const Type& field_type,
                                       const Expr& value,
                                       const SymbolTable& symbols,
                                       DiagnosticEngine& diagnostics) {
  if (!field_type.is_owned_pointer()) return;
  if (resource_field_value_matches(field_type, value, symbols)) return;
  const std::string actual = cleanup_for_owned_expression(value, symbols);
  const std::string actual_domain = resource_domain_of_cleanup(actual);
  if (field_type.resource_domain().empty()) {
    diagnostics.error(
        diag::kTypeMismatch, value.location(),
        "field '" + field.name + "' has no resource domain; it cannot own a " +
            (actual_domain.empty() ? std::string("raw") : actual_domain) +
            " resource");
  } else {
    diagnostics.error(
        diag::kTypeMismatch, value.location(),
        "field '" + field.name + "' requires an owned " +
            field_type.resource_domain() + " resource, but the value owns " +
            (actual_domain.empty() ? std::string("memory")
                                   : "a " + actual_domain + " resource"));
  }
}

static bool block_falls_through(const BlockStmt& block) {
  if (block.statements().empty()) return true;
  for (const StmtPtr& statement : block.statements()) {
    if (!statement_can_fall_through(*statement)) {
      return false;
    }
  }
  return true;
}

static bool contains_switch_break(const Stmt& stmt) {
  switch (stmt.kind()) {
    case Stmt::Kind::Break:
      return true;
    case Stmt::Kind::Block: {
      const auto& block = static_cast<const BlockStmt&>(stmt);
      for (const StmtPtr& child : block.statements()) {
        if (contains_switch_break(*child)) return true;
      }
      return false;
    }
    case Stmt::Kind::If: {
      const auto& if_stmt = static_cast<const IfStmt&>(stmt);
      if (contains_switch_break(if_stmt.then_branch())) return true;
      return if_stmt.has_else() && contains_switch_break(*if_stmt.else_branch());
    }
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(stmt);
      return label.body() != nullptr && contains_switch_break(*label.body());
    }
    // Nested loops and switches own their own `break`.
    default:
      return false;
  }
}

static bool statement_can_fall_through(const Stmt& stmt) {
  switch (stmt.kind()) {
    case Stmt::Kind::Return:
      return false;
    // `fallback` branches to the attempt's merge point, so it never falls into the
    // statement after it.
    case Stmt::Kind::Fallback:
    case Stmt::Kind::Resolve:
      return false;
    case Stmt::Kind::Block:
      return block_falls_through(static_cast<const BlockStmt&>(stmt));
    case Stmt::Kind::TaskScope:
      return block_falls_through(static_cast<const TaskScopeStmt&>(stmt).body());
    case Stmt::Kind::Timeout:
      return block_falls_through(static_cast<const TimeoutStmt&>(stmt).body());
    case Stmt::Kind::If: {
      const auto& if_stmt = static_cast<const IfStmt&>(stmt);
      if (!if_stmt.has_else()) return true;
      const bool then_falls = block_falls_through(if_stmt.then_branch());
      const bool else_falls = statement_can_fall_through(*if_stmt.else_branch());
      return then_falls || else_falls;
    }
    case Stmt::Kind::Switch: {
      const auto& sw = static_cast<const SwitchStmt&>(stmt);
      for (const SwitchCase& arm : sw.cases()) {
        if (!arm.body) return true;
        if (block_falls_through(*arm.body) || contains_switch_break(*arm.body))
          return true;
      }
      // An exhaustive switch always enters an arm; every arm above has already
      // been shown to leave the function rather than fall out of the switch.
      return !sw.exhaustive();
    }
    case Stmt::Kind::Expression: {
      const auto& expr = static_cast<const ExprStmt&>(stmt).expr();
      if (expr.kind() == Expr::Kind::Call &&
          (static_cast<const CallExpr&>(expr).callee() == "unreachable" ||
           static_cast<const CallExpr&>(expr).callee() == "panic")) {
        return false;
      }
      return true;
    }
    default:
      return true;
  }
}

}  // namespace

// Phase 10a parses the structural primitives and refuses them here until Phase
// 10b gives them types and lowering. Reporting at the declaration means a program
// that uses one is told it is a gap, instead of the declaration being silently
// ignored and the program typed as if it had never been written.
// A trait or an interface is a promise about dispatch that this release does not
// keep, and its failure would show up at every call through it rather than at the
// declaration. Naming the reservation here is what keeps the construct from being
// half-lowered.
void TypeChecker::report_unimplemented_declarations(const Program& program) {
  // Interfaces and traits are implemented: `register_interfaces` catalogs their
  // signatures and `check_impls` validates the blocks that satisfy them, so there
  // is no reservation left to report. The entry point stays because both module
  // checkers call it, and a later structural primitive can report here again.
  (void)program;
}

namespace {
// Every interface value is this struct: the address of the concrete value and
// the address of the table of the methods that act on it. The name carries the
// prefix so a value of the interface type is distinguishable from the concrete
// struct it was made from.
constexpr const char* kInterfaceObjectPrefix = "__iface_";
// The state struct of an `async` function is built by the compiler, not written
// by the program. It holds the receiver and every binding that has to survive an
// `await`, so it is allowed to hold a pointer or an owned aggregate where a
// source aggregate cannot.
bool is_async_state_struct(const std::string& name) {
  constexpr const char* kPrefix = "AsyncState_";
  return name.rfind(kPrefix, 0) == 0;
}
}  // namespace

namespace {
// Interface signatures and generic declarations use the same substitution
// rules, including readonly references, ownership qualifiers and every
// aggregate shape. Keeping one implementation prevents the two paths drifting.
Type substitute_interface_type(const Type& type,
                               const std::unordered_map<std::string, Type>& substitutions) {
  return substitute_type_variables(type, substitutions);
}
}  // namespace

Type TypeChecker::interface_object_type(const std::string& name) {
  return Type::struct_type(
      std::string(kInterfaceObjectPrefix) + name,
      {{"data", Type::pointer_type(Type::void_type())},
       {"vtable", Type::pointer_type(Type::void_type())}});
}

const TypeChecker::InterfaceInfo* TypeChecker::find_interface(
    const std::string& name) const {
  const std::string resolved = resolve_module_alias(name);
  if (resolved.find('.') != std::string::npos) {
    auto it = interfaces_.find(resolved);
    return it != interfaces_.end() ? &it->second : nullptr;
  }
  if (!current_module_.empty()) {
    auto local = interfaces_.find(current_module_ + "." + resolved);
    if (local != interfaces_.end()) return &local->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = interfaces_.find(resolved);
    if (selective != interfaces_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          interfaces_, resolved, [](const InterfaceInfo&) { return true; },
          "interface")) {
    return imported;
  }
  auto it = interfaces_.find(resolved);
  return it != interfaces_.end() ? &it->second : nullptr;
}

const TypeChecker::InterfaceInfo* TypeChecker::instantiate_interface(
    const Type& type) {
  if (const InterfaceInfo* found = find_interface(type.struct_name()))
    return found;
  if (!type.has_type_arguments()) return nullptr;
  const std::string full = type.struct_name();
  const std::string base = !type.generic_base_name().empty()
                               ? type.generic_base_name()
                               : full.substr(0, full.find('<'));
  const auto templ = interface_templates_.find(base);
  if (templ == interface_templates_.end()) return nullptr;
  if (templ->second.type_parameters.size() != type.type_arguments().size())
    return nullptr;
  std::unordered_map<std::string, Type> substitutions;
  for (std::size_t i = 0; i < templ->second.type_parameters.size(); ++i)
    substitutions[templ->second.type_parameters[i]] = type.type_arguments()[i];
  InterfaceInfo specialized;
  specialized.name = full;
  specialized.location = templ->second.location;
  specialized.operator_trait = templ->second.operator_trait;
  for (const FunctionDecl* signature : templ->second.methods) {
    std::vector<Parameter> parameters;
    for (const Parameter& written : signature->parameters()) {
      Parameter parameter = written;
      parameter.type = substitute_interface_type(written.type, substitutions);
      parameters.push_back(std::move(parameter));
    }
    auto clone = std::make_shared<FunctionDecl>(
        substitute_interface_type(signature->return_type(), substitutions),
        signature->name(), std::move(parameters), nullptr,
        signature->location());
    specialized.method_index[clone->name()] = specialized.methods.size();
    specialized.methods.push_back(clone.get());
    specialized.clones.push_back(std::move(clone));
  }
  return &interfaces_.emplace(full, std::move(specialized)).first->second;
}

const TypeChecker::InterfaceInfo* TypeChecker::interface_of(const Type& type) const {
  if (!type.is_struct()) return nullptr;
  // A generic interface is written with its arguments: `Into<int>` names the
  // instance the impl instantiated, so the annotation's own name is the key.
  if (type.has_type_arguments() &&
      interface_templates_.count(type.generic_base_name()) != 0)
    return find_interface(type.struct_name());
  const std::string& name = type.struct_name();
  const std::string prefix(kInterfaceObjectPrefix);
  if (name.rfind(prefix, 0) != 0) return nullptr;
  return find_interface(name.substr(prefix.size()));
}

bool TypeChecker::interface_accepts(const Type& expected, const Type& actual) const {
  const InterfaceInfo* wanted = interface_of(expected);
  if (wanted == nullptr) return false;
  if (actual == expected) return true;
  const InterfaceInfo* provided = interface_of(actual);
  if (provided != nullptr) return provided->name == wanted->name;
  // A concrete value stands for its interface when an `impl` exists. The value is
  // addressed, not copied: the interface keeps the object it was made from. A
  // pointer to the aggregate is already that address, so it stands for the
  // interface too, and the interface becomes the pointer's owner.
  Type entity = actual;
  if (entity.is_pointer() && !entity.is_c_function_pointer() &&
      (entity.element_type().is_struct() || entity.element_type().is_adt()))
    entity = entity.element_type();
  if (!entity.is_struct() && !entity.is_adt() && !entity.is_enum())
    return false;
  const std::string target = entity.is_struct() ? entity.struct_name()
                                                : entity.to_string();
  return impls_.count(wanted->name + " for " + target) != 0;
}

void TypeChecker::register_interfaces(Program& program) {
  auto add = [&](const std::string& name,
                 const std::vector<std::unique_ptr<FunctionDecl>>& methods,
                 const SourceLocation& location,
                 const std::vector<std::string>& type_parameters) {
    InterfaceInfo info;
    info.name = name;
    info.location = location;
    info.type_parameters = type_parameters;
    for (const auto& method : methods) {
      if (!method) continue;
      if (info.method_index.count(method->name()) != 0) {
        diagnostics_.error(diag::kDuplicateName, method->location(),
                           "'" + name + "' declares method '" + method->name() +
                               "' more than once");
        continue;
      }
      info.method_index[method->name()] = info.methods.size();
      info.methods.push_back(method.get());
    }
    if (!info.type_parameters.empty()) {
      interface_templates_.emplace(name, std::move(info));
      return;
    }
    if (!current_module_.empty())
      interfaces_.emplace(current_module_ + "." + name, info);
    interfaces_.emplace(name, move(info));
  };
  for (const auto& decl : program.interfaces()) {
    if (is_drop_interface(decl->name())) {
      diagnostics_.error(diag::kDuplicateName, decl->location(),
                         "'" + decl->name() +
                             "' is built in: the compiler declares one 'drop' "
                             "method, so a program implements it instead of "
                             "declaring it");
      continue;
    }
    add(decl->name(), decl->methods(), decl->location(),
        decl->type_parameters());
  }
  for (const auto& decl : program.traits()) {
    if (is_drop_interface(decl->name())) {
      diagnostics_.error(diag::kDuplicateName, decl->location(),
                         "'" + decl->name() +
                             "' is built in: the compiler declares one 'drop' "
                             "method, so a program implements it instead of "
                             "declaring it");
      continue;
    }
    add(decl->name(), decl->methods(), decl->location(), {});
  }
  // The operator traits. A program opts a type in with `impl Add for Meters`, and
  // `a + b` then reads `a.add(b)`. Declaring them here means overloading an
  // operator needs no import.
  for (const std::pair<const char*, const char*>& op :
       {std::pair<const char*, const char*>{"Add", "add"},
        std::pair<const char*, const char*>{"Sub", "sub"},
        std::pair<const char*, const char*>{"Eq", "eq"}}) {
    if (interfaces_.find(op.first) != interfaces_.end()) continue;
    InterfaceInfo info;
    info.name = op.first;
    info.operator_trait = true;
    interfaces_.emplace(op.first, std::move(info));
  }
  // The language's own `Drop`: one method that takes only the implicit receiver,
  // which the parser inserts for every impl method. Registering the signature here
  // means `impl Drop for T` resolves without the program declaring the interface.
  if (interfaces_.find("Drop") == interfaces_.end()) {
    builtin_drop_signature_ = std::make_unique<FunctionDecl>(
        Type::void_type(), "drop", std::vector<Parameter>{}, nullptr,
        SourceLocation{});
    InterfaceInfo info;
    info.name = "Drop";
    info.methods.push_back(builtin_drop_signature_.get());
    info.method_index["drop"] = 0;
    interfaces_.emplace("Drop", std::move(info));
  }
}

bool TypeChecker::is_drop_interface(const std::string& name) const {
  if (name == "Drop") return true;
  constexpr std::size_t kSuffixSize = 5;  // ".Drop"
  return name.size() > kSuffixSize &&
         name.compare(name.size() - kSuffixSize, kSuffixSize, ".Drop") == 0;
}

const FunctionDecl* TypeChecker::find_destructor(
    const std::string& type_name) const {
  const auto found = destructors_.find(type_name);
  if (found != destructors_.end()) return found->second;
  if (type_name.find('.') == std::string::npos && !current_module_.empty()) {
    const auto local = destructors_.find(current_module_ + "." + type_name);
    if (local != destructors_.end()) return local->second;
  }
  return nullptr;
}

void TypeChecker::register_generic_impl(const ImplDecl& impl, Program& program) {
  (void)program;
  // `impl<T> Into<T> for Box<T>` names an interface template, not a declared
  // interface. The arguments are written in terms of the block's own parameters
  // and are specialized for each concrete target when the block is cloned.
  const InterfaceInfo* iface = find_interface(impl.interface_name());
  bool interface_is_template = false;
  std::string interface_display;
  if (iface != nullptr) {
    interface_display = iface->name;
  } else if (!impl.interface_arguments().empty()) {
    const std::string base = impl.interface_base_name();
    const auto templ = interface_templates_.find(base);
    if (templ != interface_templates_.end()) {
      if (templ->second.type_parameters.size() !=
          impl.interface_arguments().size()) {
        diagnostics_.error(
            diag::kTypeMismatch, impl.location(),
            "interface '" + base + "' expects " +
                to_string(templ->second.type_parameters.size()) +
                " type argument(s), found " +
                to_string(impl.interface_arguments().size()));
        return;
      }
      interface_is_template = true;
      interface_display = base;
    } else if (const InterfaceInfo* concrete =
                   instantiate_interface(Type::generic_type(
                       base, impl.interface_arguments()))) {
      iface = concrete;
      interface_display = concrete->name;
    }
  }
  if (iface == nullptr && !interface_is_template) {
    diagnostics_.error(diag::kUndefinedName, impl.location(),
                       "unknown interface '" + impl.interface_name() + "'");
    return;
  }
  const GenericStructInfo* target = find_generic_struct(impl.target_name());
  const GenericEnumInfo* enum_target =
      target == nullptr ? find_generic_enum(impl.target_name()) : nullptr;
  if (target == nullptr && enum_target == nullptr) {
    if (find_struct(impl.target_name()) != nullptr) {
      diagnostics_.error(diag::kTypeMismatch, impl.location(),
                         "'" + impl.target_name() + "' is not generic; 'impl<...> " +
                             interface_display + " for " + impl.target_name() +
                             "' names type parameters the target does not use");
      return;
    }
    diagnostics_.error(diag::kUndefinedName, impl.location(),
                       "unknown type '" + impl.target_name() + "' in 'impl " +
                           interface_display + " for " + impl.target_name() + "<...>'");
    return;
  }
  const std::vector<std::string>& target_parameters =
      target != nullptr ? target->type_parameters : enum_target->type_parameters;
  const std::string& declared_target_name =
      target != nullptr ? target->name : enum_target->name;
  if (impl.type_parameters().size() != target_parameters.size()) {
    diagnostics_.error(diag::kTypeMismatch, impl.location(),
                       "'impl<...> " + interface_display + " for " +
                           impl.target_name() +
                           "' has to introduce one type parameter per type parameter "
                           "of '" + declared_target_name + "', which declares " +
                           to_string(target_parameters.size()));
    return;
  }
  if (interface_is_template) {
    // Interface arguments are specialized per target, so each must be built
    // from the block's type parameters rather than naming an unrelated type.
    auto mentions_only_parameters = [&](const Type& argument,
                                        auto& self) -> bool {
      if (argument.is_struct() && !argument.has_type_arguments() &&
          argument.struct_fields().empty()) {
        return std::find(impl.type_parameters().begin(),
                         impl.type_parameters().end(),
                         argument.struct_name()) != impl.type_parameters().end();
      }
      if (argument.has_type_arguments()) {
        for (const Type& nested : argument.type_arguments())
          if (!self(nested, self)) return false;
        return true;
      }
      if (argument.is_pointer() || argument.is_array() ||
          argument.is_dynamic_array() || argument.is_owned_array() ||
          argument.is_owned_pointer() || argument.is_shared_pointer() ||
          argument.is_readonly_reference()) {
        return self(argument.element_type(), self);
      }
      return false;
    };
    bool valid_arguments = true;
    for (const Type& argument : impl.interface_arguments()) {
      if (!mentions_only_parameters(argument, mentions_only_parameters)) {
        diagnostics_.error(
            diag::kTypeMismatch, impl.location(),
            "'impl<...> " + impl.interface_name() + " for " +
                impl.target_name() +
                "' names an interface argument that is not built from the block's "
                "type parameters: '" + argument.to_string() + "'");
        valid_arguments = false;
      }
    }
    if (!valid_arguments) return;
  }
  // The target's arguments have to be the block's own parameters: `impl<T> Drop
  // for Registry<T>` is a template, `impl<T> Drop for Registry<int>` would be a
  // single implementation that merely happens to introduce a parameter.
  for (const Type& argument : impl.target_arguments()) {
    bool is_parameter = false;
    if (argument.is_struct() && !argument.has_type_arguments()) {
      for (const std::string& parameter : impl.type_parameters())
        if (parameter == argument.struct_name()) is_parameter = true;
    }
    if (!is_parameter) {
      diagnostics_.error(diag::kTypeMismatch, impl.location(),
                         "'impl<...> " + interface_display + " for " +
                             impl.target_name() +
                             "' has to be written against its own type "
                             "parameters, not '" + argument.to_string() + "'");
      return;
    }
  }
  const std::string key = impl.interface_name() + " for " + impl.target_name();
  if (generic_impls_.count(key) != 0 || impls_.count(key) != 0) {
    diagnostics_.error(diag::kDuplicateName, impl.location(),
                       "'" + impl.target_name() + "' already implements '" +
                           interface_display + "'");
    return;
  }

  validate_declared_bounds(impl.target_name(), impl.type_parameters(),
                           impl.bounds(), impl.location());

  GenericImplInfo info;
  info.interface_name = interface_display;
  info.interface_is_template = interface_is_template;
  if (interface_is_template)
    info.interface_arguments = impl.interface_arguments();
  info.target_name = impl.target_name();
  info.target_is_enum = enum_target != nullptr;
  info.type_parameters = impl.type_parameters();
  info.bounds = impl.bounds();
  info.location = impl.location();
  info.program = &program;
  info.module_name = current_module_;
  for (const std::unique_ptr<FunctionDecl>& method : impl.methods())
    if (method) info.methods.push_back(method.get());

  if (is_drop_interface(info.interface_name)) {
    // The template's destructor is checked for shape once here so the diagnostic
    // names the block, not a machine-generated clone.
    const FunctionDecl* body = nullptr;
    for (const FunctionDecl* method : info.methods)
      if (method->name() == "drop") body = method;
    if (body == nullptr) {
      diagnostics_.error(diag::kTypeMismatch, impl.location(),
                         "'impl<...> Drop for " + impl.target_name() +
                             "<...>' must define 'function drop()'");
      return;
    }
    if (!body->return_type().is_void()) {
      diagnostics_.error(diag::kTypeMismatch, body->location(),
                         "the destructor 'drop' returns '" +
                             body->return_type().to_string() +
                             "'; a destructor returns nothing");
    }
    if (body->parameters().size() != 1) {
      diagnostics_.error(diag::kPrintArity, body->location(),
                         "'drop' takes no parameters: the value being destroyed "
                         "arrives as its implicit receiver");
    }
    const_cast<FunctionDecl*>(body)->mark_destructor();
  }
  generic_impls_.emplace(key, std::move(info));
}

void TypeChecker::check_impls(Program& program) {
  for (const auto& impl : program.impls()) {
    // A generic block is a template: it has no receiver to emit a function for, so
    // it is cataloged and cloned per concrete target later.
    if (impl->is_generic()) {
      register_generic_impl(*impl, program);
      continue;
    }
    const InterfaceInfo* iface = find_interface(impl->interface_name());
    if (iface == nullptr && !impl->interface_arguments().empty()) {
      // `impl Into<int> for Meters` instantiates the template through the same
      // path an annotation uses, so both name and method shapes agree.
      const Type written = Type::generic_type(impl->interface_base_name(),
                                              impl->interface_arguments());
      iface = instantiate_interface(written);
    }
    if (iface == nullptr) {
      if (find_struct(impl->interface_name()) != nullptr) {
        diagnostics_.error(diag::kTypeMismatch, impl->location(),
                           "'" + impl->interface_name() +
                               "' is a struct, not an interface; 'impl' names the "
                               "interface first: 'impl <interface> for <type>'");
      } else {
        diagnostics_.error(diag::kUndefinedName, impl->location(),
                           "unknown interface '" + impl->interface_name() + "'");
      }
      continue;
    }
    const StructInfo* target_info = find_struct(impl->target_name());
    const AdtInfo* adt_target =
        target_info == nullptr ? find_adt(impl->target_name()) : nullptr;
    if (target_info == nullptr && adt_target == nullptr) {
      diagnostics_.error(diag::kUndefinedName, impl->location(),
                         "unknown type '" + impl->target_name() +
                             "' in 'impl " + iface->name + " for " +
                             impl->target_name() + "'");
      continue;
    }
    const std::string target_canonical =
        target_info != nullptr ? canonical_struct_name(*target_info)
                               : adt_target->name;
    const std::string target_module = target_info != nullptr
                                          ? target_info->module_name
                                          : adt_target->module_name;
    const std::string key = iface->name + " for " + target_canonical;
    if (impls_.count(key) != 0) {
      diagnostics_.error(diag::kDuplicateName, impl->location(),
                         "'" + impl->target_name() + "' already implements '" +
                             iface->name + "'");
      continue;
    }

    ImplInfo info;
    info.interface_name = iface->name;
    info.target_name = target_canonical;
    for (const Program::ImplMethodLink& link : program.impl_methods()) {
      if (link.interface_name != impl->interface_name() ||
          link.target_name != impl->target_name() || link.declaration == nullptr)
        continue;
      if (!info.methods.emplace(link.method_name, link.declaration).second) {
        diagnostics_.error(diag::kDuplicateName, link.declaration->location(),
                           "'" + link.method_name + "' is implemented more than once "
                           "for '" + impl->target_name() + "'");
      }
      if (link.declaration->is_generic()) {
        GenericMethodInfo method;
        method.declaration = link.declaration;
        method.name = link.method_name;
        method.owner_canonical = target_canonical;
        method.owner_module = target_module;
        method.symbol_base =
            canonical_type_name(link.declaration->name(), current_module_);
        method.module_name = current_module_;
        method.visibility = link.declaration->visibility();
        method.location = link.declaration->location();
        method.type_parameters = link.declaration->type_parameters();
        method.bounds = link.declaration->bounds();
        method.template_has_self = true;
        method.is_static = link.declaration->is_static();
        method.owner_is_enum = adt_target != nullptr;
        method.program = &program;
        register_generic_method_template(method);
      }
    }

    if (is_drop_interface(iface->name)) {
      // `Drop` has one method with a fixed shape. Checking it here instead of
      // through the ordinary signature comparison lets the diagnostic say what a
      // destructor is, rather than reporting an arity mismatch against `self`.
      const auto implemented = info.methods.find("drop");
      if (implemented == info.methods.end()) {
        diagnostics_.error(diag::kTypeMismatch, impl->location(),
                           "'impl Drop for " + impl->target_name() +
                               "' must define 'function drop()'");
      } else {
        const FunctionDecl& body = *implemented->second;
        if (!body.return_type().is_void()) {
          diagnostics_.error(diag::kTypeMismatch, body.location(),
                             "the destructor 'drop' returns '" +
                                 body.return_type().to_string() +
                                 "'; a destructor returns nothing");
        }
        if (body.parameters().size() != 1) {
          diagnostics_.error(diag::kPrintArity, body.location(),
                             "'drop' takes no parameters: the value being destroyed "
                             "arrives as its implicit receiver");
        }
        const_cast<FunctionDecl&>(body).mark_destructor();
        destructors_[target_canonical] = &body;
        if (target_canonical != impl->target_name() &&
            (target_module.empty() || target_module == entry_module_)) {
          destructors_[impl->target_name()] = &body;
        }
      }
      // The implementation is recorded so a bound on `Drop` answers true, but its
      // method is deliberately not added to the type's ordinary methods: a
      // destructor is run by the CDMM walks, not by a call the program writes.
      impls_[key] = info;
      continue;
    }

    if (iface->operator_trait) {
      const char* required = iface->name == "Add"   ? "add"
                             : iface->name == "Sub" ? "sub"
                                                     : "eq";
      if (info.methods.find(required) == info.methods.end()) {
        diagnostics_.error(diag::kTypeMismatch, impl->location(),
                           "'impl " + iface->name + " for " +
                               impl->target_name() +
                               "' must define 'function " + required +
                               "(rhs)'");
      }
      impls_[key] = info;
      ClassInfo& owner = classes_[target_canonical];
      owner.name = impl->target_name();
      if (owner.module_name.empty()) owner.module_name = target_module;
      for (const auto& entry : impls_[key].methods)
        owner.methods[entry.first] = entry.second;
      if (!target_module.empty() && target_canonical.rfind(target_module + ".", 0) != 0) {
        const std::string qualified_target = target_module + "." + target_canonical;
        ClassInfo& qualified_owner = classes_[qualified_target];
        qualified_owner.name = impl->target_name();
        if (qualified_owner.module_name.empty())
          qualified_owner.module_name = target_module;
        for (const auto& entry : impls_[key].methods)
          qualified_owner.methods[entry.first] = entry.second;
      }
      continue;
    }

    for (const FunctionDecl* signature : iface->methods) {
      const auto implemented = info.methods.find(signature->name());
      if (implemented == info.methods.end()) {
        std::string expected_list;
        for (const FunctionDecl* method : iface->methods) {
          if (!expected_list.empty()) expected_list += ", ";
          expected_list += method->name();
        }
        diagnostics_.error(diag::kTypeMismatch, impl->location(),
                           "'impl " + iface->name + " for " + impl->target_name() +
                               "' is incomplete: it does not implement '" +
                               signature->name() + "'. The interface declares: " +
                               expected_list);
        continue;
      }
      const FunctionDecl& body = *implemented->second;
      const Type want_return = resolve_aggregate_type(signature->return_type());
      const Type got_return = resolve_aggregate_type(body.return_type());
      if (want_return != got_return) {
        diagnostics_.error(diag::kTypeMismatch, body.location(),
                           "'" + body.name() + "' implements '" + signature->name() +
                               "' as returning '" + got_return.to_string() +
                               "', but the interface declares '" +
                               want_return.to_string() + "'");
      }
      const std::vector<Parameter>& want = signature->parameters();
      const std::vector<Parameter>& got = body.parameters();
      if (got.empty() || want.size() + 1 != got.size()) {
        diagnostics_.error(diag::kPrintArity, body.location(),
                           "'" + body.name() + "' takes " +
                               std::to_string(got.empty() ? 0 : got.size() - 1) +
                               " argument" +
                               ((got.size() - 1) == 1 ? "" : "s") +
                               ", but '" + signature->name() + "' declares " +
                               std::to_string(want.size()));
        continue;
      }
      for (std::size_t i = 0; i < want.size(); ++i) {
        const Type want_type = resolve_aggregate_type(want[i].type);
        const Type got_type = resolve_aggregate_type(got[i + 1].type);
        if (want_type != got_type) {
          diagnostics_.error(diag::kTypeMismatch, got[i + 1].location,
                             "parameter " + std::to_string(i + 1) + " of '" +
                                 body.name() + "' is '" + got_type.to_string() +
                                 "', but the interface declares '" +
                                 want_type.to_string() + "'");
        }
      }
    }
    for (const auto& entry : info.methods) {
      if (iface->method_index.count(entry.first) == 0) {
        diagnostics_.error(diag::kUndefinedName, entry.second->location(),
                           "'" + entry.first + "' is not a method of interface '" +
                               iface->name + "'");
      }
    }

    impls_[key] = info;
    // The methods are also the type's own: `circle.area()` resolves statically to
    // the same body the vtable entry points at. For an enum target this table is
    // what `check_adt_method_call` consults after the built-in variant helpers.
    ClassInfo& owner = classes_[target_canonical];
    owner.name = impl->target_name();
    if (owner.module_name.empty()) owner.module_name = target_module;
    for (const auto& entry : impls_[key].methods)
      owner.methods[entry.first] = entry.second;
    if (!target_module.empty() && target_canonical.rfind(target_module + ".", 0) != 0) {
      const std::string qualified_target = target_module + "." + target_canonical;
      ClassInfo& qualified_owner = classes_[qualified_target];
      qualified_owner.name = impl->target_name();
      if (qualified_owner.module_name.empty())
        qualified_owner.module_name = target_module;
      for (const auto& entry : impls_[key].methods)
        qualified_owner.methods[entry.first] = entry.second;
    }
  }
}

// A C-style enum numbers its variants from zero; an explicit `= value` sets the
// number at that variant and the next one continues from it. Generic enums and
// payload-bearing enums register into `generic_enums_` / `adts_` instead.
void TypeChecker::register_enums(Program& program, bool register_bare) {
  for (const auto& decl : program.enums()) {
    if (!decl->type_parameters().empty()) {
      unordered_set<string> seen_params;
      for (const string& param : decl->type_parameters()) {
        if (!seen_params.insert(param).second) {
          diagnostics_.error(diag::kDuplicateName, decl->location(),
                             "generic enum '" + decl->name() +
                                 "' declares duplicate type parameter '" + param + "'");
        }
      }
      GenericEnumInfo ginfo;
      ginfo.name = decl->name();
      ginfo.type_parameters = decl->type_parameters();
      ginfo.bounds = decl->bounds();
      ginfo.location = decl->location();
      ginfo.module_name = current_module_;
      ginfo.visibility = decl->visibility();
      unordered_set<string> seen_variants;
      for (const Enumerator& enumerator : decl->enumerators()) {
        if (!seen_variants.insert(enumerator.name).second) {
          diagnostics_.error(diag::kDuplicateName, enumerator.location,
                             "enum '" + decl->name() + "' has duplicate variant '" +
                                 enumerator.name + "'");
        }
        if (enumerator.value) {
          diagnostics_.error(diag::kTypeMismatch, enumerator.location,
                             "generic enum '" + decl->name() +
                                 "' cannot assign explicit integer discriminants");
        }
        ginfo.variants.push_back(GenericEnumVariant{
            enumerator.name, enumerator.payload_types, enumerator.has_payload,
            enumerator.value != nullptr, enumerator.location});
      }
      if (!current_module_.empty()) {
        const string qualified = current_module_ + "." + decl->name();
        if (!generic_enums_.emplace(qualified, ginfo).second) {
          diagnostics_.error(diag::kDuplicateName, decl->location(),
                             "enum '" + decl->name() +
                                 "' is already defined in module '" +
                                 current_module_ + "'");
        }
      }
      if (register_bare && !generic_enums_.emplace(decl->name(), ginfo).second) {
        diagnostics_.error(diag::kDuplicateName, decl->location(),
                           "enum '" + decl->name() + "' is already defined");
      }
      continue;
    }

    if (decl->has_payload_variants()) {
      AdtInfo info;
      info.name = decl->name();
      info.location = decl->location();
      info.module_name = current_module_;
      info.visibility = decl->visibility();
      unordered_set<string> seen;
      int next_tag = 0;
      for (const Enumerator& enumerator : decl->enumerators()) {
        if (!seen.insert(enumerator.name).second) {
          diagnostics_.error(diag::kDuplicateName, enumerator.location,
                             "enum '" + decl->name() + "' has duplicate variant '" +
                                 enumerator.name + "'");
        }
        if (enumerator.value) {
          diagnostics_.error(diag::kTypeMismatch, enumerator.location,
                             "payload-bearing enum '" + decl->name() +
                                 "' cannot mix explicit '= value' discriminants "
                                 "with payload variants");
        }
        info.variants.push_back(
            AdtVariant{enumerator.name, next_tag++, enumerator.payload_types});
      }
      if (!current_module_.empty()) {
        const string qualified = current_module_ + "." + decl->name();
        if (!adts_.emplace(qualified, info).second) {
          diagnostics_.error(diag::kDuplicateName, decl->location(),
                             "enum '" + decl->name() +
                                 "' is already defined in module '" +
                                 current_module_ + "'");
        }
      }
      if (register_bare && !adts_.emplace(decl->name(), info).second) {
        diagnostics_.error(diag::kDuplicateName, decl->location(),
                           "enum '" + decl->name() + "' is already defined");
      }
      continue;
    }

    EnumInfo info;
    info.name = decl->name();
    info.location = decl->location();
    info.module_name = current_module_;
    info.visibility = decl->visibility();
    unordered_set<string> seen;
    long long next = 0;
    for (const Enumerator& enumerator : decl->enumerators()) {
      if (!seen.insert(enumerator.name).second) {
        diagnostics_.error(diag::kDuplicateName, enumerator.location,
                           "enum '" + decl->name() + "' has duplicate enumerator '" +
                               enumerator.name + "'");
      }
      if (enumerator.value) {
        const Expr& value = *enumerator.value;
        if (value.kind() == Expr::Kind::IntegerLiteral) {
          next = static_cast<const IntegerLiteralExpr&>(value).value();
        } else if (value.kind() == Expr::Kind::Unary &&
                   static_cast<const UnaryExpr&>(value).op() == UnaryOp::Negate &&
                   static_cast<const UnaryExpr&>(value).operand().kind() ==
                       Expr::Kind::IntegerLiteral) {
          next = -static_cast<const IntegerLiteralExpr&>(
                     static_cast<const UnaryExpr&>(value).operand()).value();
        } else {
          diagnostics_.error(
              diag::kTypeMismatch, value.location(),
              "an enumerator value must be an integer literal; expressions and "
              "references to other enumerators are not implemented yet");
        }
      }
      info.variants.emplace_back(enumerator.name, next);
      ++next;
    }
    if (!current_module_.empty()) {
      const std::string qualified = current_module_ + "." + decl->name();
      if (!enums_.emplace(qualified, info).second) {
        diagnostics_.error(diag::kDuplicateName, decl->location(),
                           "enum '" + decl->name() + "' is already defined in module '" +
                               current_module_ + "'");
      }
    }
    if (register_bare && !enums_.emplace(decl->name(), info).second) {
      diagnostics_.error(diag::kDuplicateName, decl->location(),
                         "enum '" + decl->name() + "' is already defined");
    }
  }
}

void TypeChecker::resolve_non_generic_adts(const Program& program,
                                           const std::string& module_name,
                                           bool register_bare) {
  for (const auto& decl : program.enums()) {
    if (!decl->type_parameters().empty() || !decl->has_payload_variants())
      continue;
    const string bare = decl->name();
    const string qualified =
        module_name.empty() ? bare : module_name + "." + bare;
    auto it = adts_.find(qualified);
    if (it == adts_.end()) it = adts_.find(bare);
    if (it == adts_.end()) continue;
    const string key_name = it->second.name;
    if (!instantiating_adts_.insert(key_name).second) continue;
    vector<AdtVariant> resolved_variants = it->second.variants;
    unordered_set<string> active;
    active.insert(key_name);
    for (AdtVariant& variant : resolved_variants) {
      for (Type& payload : variant.payload_types) {
        payload = resolve_aggregate_type(payload, active, /*behind_pointer=*/false);
        if (contains_array_view(payload)) {
          diagnostics_.error(diag::kTypeMismatch, decl->location(),
                             "borrowed array views cannot be stored in enum variants");
        }
        if (contains_borrowed_field(payload)) {
          diagnostics_.error(diag::kTypeMismatch, decl->location(),
                             "aggregates holding borrowed references cannot be stored in enum variants");
        }
      }
    }
    instantiating_adts_.erase(key_name);
    if (!module_name.empty() && adts_.count(qualified) != 0)
      adts_[qualified].variants = resolved_variants;
    if (register_bare && adts_.count(bare) != 0)
      adts_[bare].variants = resolved_variants;
  }
}

// A class's fields are the shape of its instances, so they register as a struct
// type; its methods were flattened into program functions when the body was
// parsed, and this links each one back to the class it belongs to.
void TypeChecker::register_classes(Program& program, bool register_bare) {
  for (const auto& decl : program.classes()) {
    // `class Box<T>` is a template: it has no layout of its own, only its
    // instances do, so it registers as one generic struct.
    if (decl->is_generic()) {
      register_generic_class(*decl, program, register_bare);
      continue;
    }
    unordered_set<string> seen_fields;
    for (const Parameter& field : decl->fields()) {
      if (!seen_fields.insert(field.name).second) {
        diagnostics_.error(diag::kDuplicateName, field.location,
                           "class '" + decl->name() + "' has duplicate field '" +
                               field.name + "'");
      }
    }
    StructInfo info;
    info.name = decl->name();
    info.fields = decl->fields();
    info.location = decl->location();
    info.module_name = current_module_;
    info.visibility = decl->visibility();
    const std::string qualified =
        current_module_.empty() ? decl->name() : current_module_ + "." + decl->name();
    if (!structs_.emplace(qualified, info).second) {
      diagnostics_.error(diag::kDuplicateName, decl->location(),
                         "class '" + decl->name() + "' is already defined in module '" +
                             current_module_ + "'");
    }
    if (register_bare && qualified != decl->name()) {
      structs_.emplace(decl->name(), info);
    }
    ClassInfo& cinfo = classes_[qualified];
    cinfo.name = decl->name();
    cinfo.module_name = current_module_;
    if (register_bare && qualified != decl->name()) {
      ClassInfo& bare_info = classes_[decl->name()];
      bare_info.name = decl->name();
      bare_info.module_name = current_module_;
    }
  }
  for (const Program::MethodLink& link : program.methods()) {
    if (link.declaration == nullptr) continue;
    const std::string qualified =
        current_module_.empty() ? link.class_name : current_module_ + "." + link.class_name;
    ClassInfo& info = classes_[qualified];
    info.name = link.class_name;
    if (info.module_name.empty()) info.module_name = current_module_;
    info.methods[link.method_name] = link.declaration;
    if (register_bare && qualified != link.class_name) {
      ClassInfo& bare_info = classes_[link.class_name];
      bare_info.name = link.class_name;
      if (bare_info.module_name.empty()) bare_info.module_name = current_module_;
      bare_info.methods[link.method_name] = link.declaration;
    }
    if (link.declaration->is_generic()) {
      GenericMethodInfo method;
      method.declaration = link.declaration;
      method.name = link.method_name;
      method.owner_canonical =
          canonical_type_name(link.class_name, current_module_);
      method.owner_module = current_module_;
      method.symbol_base =
          canonical_type_name(link.declaration->name(), current_module_);
      method.module_name = current_module_;
      method.visibility = link.declaration->visibility();
      method.location = link.declaration->location();
      method.type_parameters = link.declaration->type_parameters();
      method.bounds = link.declaration->bounds();
      method.template_has_self = !link.declaration->is_static();
      method.is_static = link.declaration->is_static();
      method.program = &program;
      register_generic_method_template(method);
    }
  }
}

void TypeChecker::register_generic_class(const ClassDecl& decl,
                                         Program& program,
                                         bool register_bare) {
  GenericStructInfo info;
  info.name = decl.name();
  info.type_parameters = decl.type_parameters();
  info.bounds = decl.bounds();
  info.fields = decl.fields();
  info.location = decl.location();
  info.module_name = current_module_;
  info.visibility = decl.visibility();
  info.program = &program;
  info.is_class = true;
  for (const std::unique_ptr<FunctionDecl>& method : decl.methods()) {
    if (!method) continue;
    // Methods of a generic class are cloned per instance, but an `async` body
    // would need its coroutine frame laid out from a concrete receiver first.
    if (method->is_async()) {
      diagnostics_.error(
          diag::kTypeMismatch, method->location(),
          "an 'async' method of a generic class cannot be lowered yet: the "
          "class's type arguments are not known when the coroutine frame is "
          "built");
    }
    info.methods.push_back(method.get());
  }
  const std::string qualified =
      current_module_.empty() ? decl.name() : current_module_ + "." + decl.name();
  if (!generic_structs_.emplace(qualified, info).second) {
    diagnostics_.error(diag::kDuplicateName, decl.location(),
                       "'" + decl.name() + "' is declared more than once");
    return;
  }
  if (register_bare && qualified != decl.name())
    generic_structs_.emplace(decl.name(), info);
}

const EnumInfo* TypeChecker::find_enum(const std::string& name) const {
  const std::string resolved = resolve_module_alias(name);
  if (resolved.find('.') != std::string::npos) {
    auto it = enums_.find(resolved);
    return it != enums_.end() ? &it->second : nullptr;
  }
  if (!current_module_.empty()) {
    auto local = enums_.find(current_module_ + "." + resolved);
    if (local != enums_.end()) return &local->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = enums_.find(resolved);
    if (selective != enums_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          enums_, resolved, [](const EnumInfo& e) {
            return e.visibility == Visibility::Public;
          }, "enum")) {
    return imported;
  }
  auto it = enums_.find(resolved);
  return it != enums_.end() ? &it->second : nullptr;
}

const AdtInfo* TypeChecker::find_adt(const std::string& name) const {
  const std::string resolved = resolve_module_alias(name);
  if (resolved.find('.') != std::string::npos) {
    auto it = adts_.find(resolved);
    return it != adts_.end() ? &it->second : nullptr;
  }
  if (!current_module_.empty()) {
    auto local = adts_.find(current_module_ + "." + resolved);
    if (local != adts_.end()) return &local->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = adts_.find(resolved);
    if (selective != adts_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          adts_, resolved, [](const AdtInfo& a) {
            return a.visibility == Visibility::Public;
          }, "enum")) {
    return imported;
  }
  auto it = adts_.find(resolved);
  return it != adts_.end() ? &it->second : nullptr;
}

const GenericStructInfo* TypeChecker::find_generic_struct(
    const std::string& name) const {
  const std::string resolved = resolve_module_alias(name);
  if (resolved.find('.') != std::string::npos) {
    auto it = generic_structs_.find(resolved);
    return it != generic_structs_.end() ? &it->second : nullptr;
  }
  if (!current_module_.empty()) {
    auto local = generic_structs_.find(current_module_ + "." + resolved);
    if (local != generic_structs_.end()) return &local->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = generic_structs_.find(resolved);
    if (selective != generic_structs_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          generic_structs_, resolved, [](const GenericStructInfo& g) {
            return g.visibility == Visibility::Public;
          }, "generic type")) {
    return imported;
  }
  auto it = generic_structs_.find(resolved);
  if (it != generic_structs_.end()) return &it->second;
  // Generic arguments substituted across module boundaries may arrive with the
  // defining module stripped (for example `List<T>` while instantiating a
  // function in another module). Keep the historical unique-suffix fallback
  // after the explicit import lookup above handles ambiguity in normal code.
  const std::string suffix = "." + resolved;
  for (const auto& entry : generic_structs_) {
    const std::string& key = entry.first;
    if (key.size() > suffix.size() &&
        key.compare(key.size() - suffix.size(), suffix.size(), suffix) == 0)
      return &entry.second;
  }
  return nullptr;
}

const GenericEnumInfo* TypeChecker::find_generic_enum(
    const std::string& name) const {
  const std::string resolved = resolve_module_alias(name);
  if (resolved.find('.') != std::string::npos) {
    auto it = generic_enums_.find(resolved);
    return it != generic_enums_.end() ? &it->second : nullptr;
  }
  if (!current_module_.empty()) {
    auto local = generic_enums_.find(current_module_ + "." + resolved);
    if (local != generic_enums_.end()) return &local->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = generic_enums_.find(resolved);
    if (selective != generic_enums_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          generic_enums_, resolved, [](const GenericEnumInfo& g) {
            return g.visibility == Visibility::Public;
          }, "generic enum")) {
    return imported;
  }
  auto it = generic_enums_.find(resolved);
  if (it != generic_enums_.end()) return &it->second;
  const std::string suffix = "." + resolved;
  for (const auto& entry : generic_enums_) {
    const std::string& key = entry.first;
    if (key.size() > suffix.size() &&
        key.compare(key.size() - suffix.size(), suffix.size(), suffix) == 0)
      return &entry.second;
  }
  return nullptr;
}

const ConstInfo* TypeChecker::find_const(const std::string& name) const {
  const std::string resolved = resolve_module_alias(name);
  if (resolved.find('.') != std::string::npos) {
    auto it = consts_.find(resolved);
    return it != consts_.end() ? &it->second : nullptr;
  }
  if (!current_module_.empty()) {
    auto local = consts_.find(current_module_ + "." + resolved);
    if (local != consts_.end()) return &local->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = consts_.find(resolved);
    if (selective != consts_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          consts_, resolved, [](const ConstInfo& c) {
            return c.visibility == Visibility::Public;
          }, "constant")) {
    return imported;
  }
  auto it = consts_.find(resolved);
  return it != consts_.end() ? &it->second : nullptr;
}

std::string TypeChecker::canonical_struct_name(const StructInfo& info) const {
  if (info.module_name.empty() || info.module_name == entry_module_) {
    return info.name;
  }
  const std::string prefix = info.module_name + ".";
  if (info.name.rfind(prefix, 0) == 0) return info.name;
  return prefix + info.name;
}

const ClassInfo* TypeChecker::find_class(const std::string& name) const {
  const std::string resolved = resolve_module_alias(name);
  if (resolved.find('.') != std::string::npos) {
    auto it = classes_.find(resolved);
    return it == classes_.end() ? nullptr : &it->second;
  }
  if (!current_module_.empty()) {
    auto local = classes_.find(current_module_ + "." + resolved);
    if (local != classes_.end()) return &local->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = classes_.find(resolved);
    if (selective != classes_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          classes_, resolved,
          [this](const ClassInfo& info) {
            const std::string key = info.module_name.empty()
                                        ? info.name
                                        : info.module_name + "." + info.name;
            const auto shape = structs_.find(key);
            return shape == structs_.end() ||
                   shape->second.visibility == Visibility::Public;
          },
          "class")) {
    return imported;
  }
  auto it = classes_.find(resolved);
  return it == classes_.end() ? nullptr : &it->second;
}

void TypeChecker::register_async_links(Program& program, bool register_bare) {
  for (const Program::AsyncLink& link : program.async_links()) {
    AsyncInfo info;
    info.function_name = link.function_name;
    info.machine_name = link.machine_name;
    info.step_function_name =
        (!register_bare && !current_module_.empty())
            ? current_module_ + "." + link.step_function_name
            : link.step_function_name;
    info.drop_function_name = link.drop_function_name;
    info.result_type = link.result_type;
    info.module_name = current_module_;

    const std::string key = current_module_.empty()
                                ? link.function_name
                                : current_module_ + "." + link.function_name;
    async_functions_[key] = info;
    if (register_bare && key != link.function_name) {
      async_functions_[link.function_name] = std::move(info);
    }
  }
}

const AsyncInfo* TypeChecker::find_async_function(const std::string& name) const {
  const std::string resolved = resolve_module_alias(name);
  if (resolved.find('.') != std::string::npos) {
    auto it = async_functions_.find(resolved);
    return it == async_functions_.end() ? nullptr : &it->second;
  }
  if (!current_module_.empty()) {
    auto qualified = async_functions_.find(current_module_ + "." + resolved);
    if (qualified != async_functions_.end()) return &qualified->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = async_functions_.find(resolved);
    if (selective != async_functions_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          async_functions_, resolved, [](const AsyncInfo&) { return true; },
          "async function")) {
    return imported;
  }
  auto it = async_functions_.find(resolved);
  return it == async_functions_.end() ? nullptr : &it->second;
}

// The receiver becomes the implicit `self` argument, so the written arguments are
// checked against the parameters after it and the call keeps the symbol the
// flattened method is emitted under.
// A member is reachable from another module only when the declaration made it
// public: everything else defaults to private.
static bool member_visible_to(const std::string& module_name,
                              Visibility visibility,
                              const std::string& current_module);

Type TypeChecker::check_method_call(CallExpr& call, const Type& receiver_type,
                                    const FunctionDecl& method,
                                    const std::vector<Type>* prechecked_arguments) {
  // A method is reachable from another module only when the class declared it
  // public: Sema enforces the visibility where the call is resolved.
  const Type owner = receiver_type.is_pointer() ? receiver_type.element_type()
                                                : receiver_type;
  const std::string owner_name =
      owner.is_struct() ? owner.struct_name()
      : owner.is_adt()  ? owner.adt_name()
                        : owner.to_string();
  const ClassInfo* declaring =
      owner.is_struct() ? find_class(owner.struct_name())
      : owner.is_adt()  ? find_class(owner.adt_name())
                        : nullptr;
  if (declaring != nullptr &&
      !member_visible_to(declaring->module_name, method.visibility(),
                          checked_module_)) {
    diagnostics_.error(diag::kPrivateAccessViolation, call.location(),
                       "method '" + call.callee() + "' of '" +
                           owner_name + "' is private");
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    return Type::error();
  }
  const Expr* receiver = call.receiver();
  // A pointer receiver is already the address the method needs.
  const bool receiver_is_addressable =
      receiver != nullptr &&
      (receiver->type().is_pointer() ||
       receiver->kind() == Expr::Kind::Name ||
       receiver->kind() == Expr::Kind::MemberAccess ||
       receiver->kind() == Expr::Kind::Index ||
       (receiver->kind() == Expr::Kind::Unary &&
        static_cast<const UnaryExpr&>(*receiver).op() == UnaryOp::Dereference));
  if (!receiver_is_addressable) {
    diagnostics_.error(diag::kTypeMismatch, call.location(),
                       "'" + call.callee() +
                           "' is called on the instance it acts on, so the value "
                           "before the dot must be a variable, a field or an "
                           "element rather than a temporary");
  }
  const vector<Parameter>& parameters = method.parameters();
  const size_t expected = parameters.empty() ? 0 : parameters.size() - 1;
  const size_t actual = call.arguments().size();
  if (actual != expected) {
    diagnostics_.error(diag::kPrintArity, call.location(),
                       "method '" + call.callee() + "' of '" +
                           owner_name + "' takes " +
                           std::to_string(expected) + " argument" +
                           (expected == 1 ? "" : "s") + ", found " +
                           std::to_string(actual));
  }
  vector<Type> resolved_parameter_types;
  vector<Type> argument_types;
  resolved_parameter_types.reserve(actual);
  argument_types.reserve(actual);
  for (size_t index = 0; index < actual; ++index) {
    Expr& argument = const_cast<Expr&>(*call.arguments()[index]);
    const Type argument_type =
        prechecked_arguments != nullptr && index < prechecked_arguments->size()
            ? (*prechecked_arguments)[index]
            : check_expression(argument);
    if (index + 1 >= parameters.size()) continue;
    Type parameter_type = parameters[index + 1].type;
    if (declaring != nullptr && !declaring->module_name.empty()) {
      const std::string saved_module = current_module_;
      current_module_ = declaring->module_name;
      parameter_type = resolve_aggregate_type(parameter_type);
      current_module_ = saved_module;
    } else {
      parameter_type = resolve_aggregate_type(parameter_type);
    }
    resolved_parameter_types.push_back(parameter_type);
    argument_types.push_back(argument_type);
    if (!argument_type.is_valid() || !parameter_type.is_valid()) continue;
    if (is_null_pointer_literal(argument) && parameter_type.is_pointer()) {
      argument.set_type(parameter_type);
      continue;
    }

    // In C ABI, any raw pointer (`ptr T`) converts implicitly to `void*` (`ptr void`).
    if (parameter_type.is_pointer() && parameter_type.element_type().is_void() &&
        argument_type.is_pointer() && !argument_type.is_owned_pointer() &&
        !argument_type.is_shared_pointer()) {
      continue;
    }

    const bool borrowed_owned_text =
        parameter_type.is_string() && !parameter_type.is_owned_string() &&
        argument_type.is_owned_string();
    if (borrowed_owned_text) {
      continue;
    }

    if (argument_type != parameter_type) {
      diagnostics_.error(diag::kTypeMismatch, argument.location(),
                         "argument " + std::to_string(index + 1) + " of method '" +
                             call.callee() + "' is a '" +
                             argument_type.to_string() + "', but the method "
                             "expects '" + parameter_type.to_string() + "'");
    }
  }
  transfer_method_arguments(call, parameters, resolved_parameter_types,
                            argument_types, /*parameter_offset=*/1);
  const std::string written = declaring == nullptr || declaring->module_name.empty()
                                  ? method.name()
                                  : declaring->module_name + "." + method.name();
  const auto emitted_it = functions_.find(written);
  const FunctionSignature* emitted =
      emitted_it != functions_.end() ? &emitted_it->second : find_function(written);
  call.set_resolved_symbol(
      emitted != nullptr && !emitted->symbol.empty() ? emitted->symbol
                                                    : method.name());
  call.set_method_call();
  if (!method.return_borrow_parameter().empty()) {
    call.set_ownership(method.returns_mutable_borrow()
                           ? ValueOwnership::MutableBorrowed
                           : ValueOwnership::Borrowed);
  }
  if (declaring != nullptr && !declaring->module_name.empty()) {
    const std::string saved_module = current_module_;
    current_module_ = declaring->module_name;
    const Type resolved_return = resolve_aggregate_type(method.return_type());
    current_module_ = saved_module;
    return resolved_return;
  }
  return resolve_aggregate_type(method.return_type());
}

bool TypeChecker::try_check_impl_method_call(CallExpr& call,
                                             const Type& receiver_type,
                                             const std::string& target,
                                             const std::string& method_name,
                                             Type& result) {
  if (!expected_value_type_.is_valid()) return false;
  // The impls that provide this method with the destination's return type are
  // gathered in a stable order. Exactly one selects the method; two or more mean
  // the destination type does not say which impl the call means, and the
  // diagnostic names them instead of picking whichever happened to be visited
  // first from the unordered impl table.
  vector<std::pair<string, const FunctionDecl*>> matching_impl_methods;
  for (const auto& entry : impls_) {
    if (entry.second.target_name != target) continue;
    const InterfaceInfo* iface = find_interface(entry.second.interface_name);
    if (iface == nullptr) continue;
    const auto method_it = iface->method_index.find(method_name);
    if (method_it == iface->method_index.end()) continue;
    const FunctionDecl& signature = *iface->methods[method_it->second];
    if (resolve_aggregate_type(signature.return_type()) != expected_value_type_)
      continue;
    const auto concrete = entry.second.methods.find(method_name);
    if (concrete == entry.second.methods.end()) continue;
    matching_impl_methods.emplace_back(entry.second.interface_name,
                                       concrete->second);
  }
  sort(matching_impl_methods.begin(), matching_impl_methods.end(),
       [](const auto& left, const auto& right) {
         return left.first < right.first;
       });
  if (matching_impl_methods.empty()) return false;
  if (matching_impl_methods.size() == 1) {
    result = check_method_call(call, receiver_type,
                               *matching_impl_methods.front().second);
    return true;
  }
  string names;
  for (const auto& entry : matching_impl_methods) {
    if (!names.empty()) names += ", ";
    names += "'" + entry.first + "'";
  }
  diagnostics_.error(
      diag::kTypeMismatch, call.location(),
      "call to '" + method_name + "' on '" + target + "' is ambiguous: " +
          to_string(matching_impl_methods.size()) + " impls (" + names +
          ") provide it with return type '" + expected_value_type_.to_string() +
          "'; no rule chooses between them");
  for (const ExprPtr& argument : call.arguments())
    check_expression(const_cast<Expr&>(*argument));
  result = Type::error();
  return true;
}

bool TypeChecker::check(Program& program) {
  functions_.clear();
  structs_.clear();
  type_aliases_.clear();
  generic_structs_.clear();
  current_module_ = program.module_name();
  checked_module_ = current_module_;
  entry_module_ = current_module_;
  enums_.clear();
  generic_enums_.clear();
  adts_.clear();
  instantiating_structs_.clear();
  module_import_bindings_.clear();
  module_suppressed_names_.clear();
  module_unqualified_imports_.clear();
  module_selective_names_.clear();
  reported_import_ambiguities_.clear();
  instantiating_adts_.clear();
  expected_result_type_ = Type{};
  expected_value_type_ = Type{};
  consts_.clear();
  classes_.clear();
  async_functions_.clear();
  interfaces_.clear();
  impls_.clear();
  module_import_bindings_.clear();
  module_suppressed_names_.clear();
  destructors_.clear();
  generic_functions_.clear();
  generic_function_overloads_.clear();
  generic_instances_.clear();
  pending_generic_functions_.clear();
  instantiation_depth_ = 0;
  template_instantiation_counts_.clear();
  reported_unbounded_templates_.clear();
  generic_impls_.clear();
  reported_duplicate_generic_impls_.clear();
  instantiated_generic_impl_targets_.clear();
  instantiated_generic_structs_.clear();
  pending_generic_impl_methods_.clear();
  generic_methods_.clear();
  generic_method_declarations_.clear();
  generic_method_instances_.clear();
  generic_method_instance_declarations_.clear();
  validated_generic_methods_.clear();
  generic_method_bounds_ready_ = false;
  const FunctionDecl* main_function = nullptr;
  int main_count = 0;

  // Enums first: a field or a parameter may name one, and the type it resolves to
  // has to be the enum rather than a struct that no declaration introduced.
  register_enums(program, /*register_bare=*/true);
  register_classes(program, /*register_bare=*/true);
  register_interfaces(program);
  // Bounds name interfaces, so they are validated after the interface catalog
  // exists rather than while the enum/class/struct catalogs are being built.
  for (const auto& decl : program.structs()) {
    if (!decl->type_parameters().empty())
      validate_declared_bounds(decl->name(), decl->type_parameters(),
                               decl->bounds(), decl->location());
  }
  for (const auto& decl : program.enums()) {
    if (!decl->type_parameters().empty())
      validate_declared_bounds(decl->name(), decl->type_parameters(),
                               decl->bounds(), decl->location());
  }
  for (const auto& decl : program.classes()) {
    if (!decl->type_parameters().empty())
      validate_declared_bounds(decl->name(), decl->type_parameters(),
                               decl->bounds(), decl->location());
  }
  register_async_links(program, /*register_bare=*/true);

  // Register single-file type aliases so resolve_aggregate_type can see them.
  for (const Program::TypeAliasDecl& alias : program.type_aliases()) {
    unordered_set<string> seen_params;
    for (const string& param : alias.type_parameters) {
      if (!seen_params.insert(param).second) {
        diagnostics_.error(diag::kDuplicateName, alias.location,
                           "generic type alias '" + alias.name +
                               "' declares duplicate type parameter '" + param + "'");
      }
    }
    type_aliases_.emplace(alias.name,
                          TypeAliasInfo{alias.name, alias.target, alias.location,
                                        current_module_, alias.visibility,
                                        alias.type_parameters});
  }

  // Pass 0: Register struct declarations (non-generic in `structs_`, generic
  // templates in `generic_structs_`).
  for (const auto& decl : program.structs()) {
    unordered_set<string> seen_fields;
    for (const Parameter& field : decl->fields()) {
      if (!seen_fields.insert(field.name).second) {
        diagnostics_.error(diag::kDuplicateName, field.location,
                           "struct '" + decl->name() + "' has duplicate field '" +
                               field.name + "'");
      }
    }
    if (!decl->type_parameters().empty()) {
      unordered_set<string> seen_params;
      for (const string& param : decl->type_parameters()) {
        if (!seen_params.insert(param).second) {
          diagnostics_.error(diag::kDuplicateName, decl->location(),
                             "generic struct '" + decl->name() +
                                 "' declares duplicate type parameter '" + param + "'");
        }
      }
      GenericStructInfo ginfo;
      ginfo.name = decl->name();
      ginfo.type_parameters = decl->type_parameters();
      ginfo.bounds = decl->bounds();
      ginfo.fields = decl->fields();
      ginfo.location = decl->location();
      ginfo.module_name = current_module_;
      ginfo.visibility = decl->visibility();
      ginfo.repr_c = decl->is_repr_c();
      if (!generic_structs_.emplace(decl->name(), move(ginfo)).second) {
        diagnostics_.error(diag::kDuplicateName, decl->location(),
                           "struct '" + decl->name() + "' is already defined");
      }
      continue;
    }
    StructInfo info;
    info.name = decl->name();
    info.fields = decl->fields();
    info.location = decl->location();
    info.module_name = current_module_;
    info.visibility = decl->visibility();
    info.repr_c = decl->is_repr_c();
    if (!structs_.emplace(decl->name(), move(info)).second) {
      diagnostics_.error(diag::kDuplicateName, decl->location(),
                         "struct '" + decl->name() + "' is already defined");
    }
  }

  resolve_non_generic_adts(program, current_module_, /*register_bare=*/true);

  // Module constants are declared after structs and ADTs exist, then evaluated
  // after function signatures so initializers can call comptime functions.
  declare_consts_in_module(program, /*register_bare=*/true);

  for (const auto& decl : program.structs()) {
    if (!decl->type_parameters().empty()) continue;
    validate_struct_field_contracts(decl->fields(), diagnostics_, decl->is_repr_c());
    for (const Parameter& field : decl->fields()) {
      const Type field_type = resolve_aggregate_type(field.type);
      if (contains_array_view(field_type))
        diagnostics_.error(diag::kTypeMismatch, field.location,
                           "borrowed array views cannot be stored in aggregates");
    }
  }

  check_impls(program);
  report_unimplemented_declarations(program);
  for (const Program::MethodLink& link : program.methods())
    if (link.declaration != nullptr && link.declaration->is_generic())
      generic_method_declarations_.insert(link.declaration);
  for (const Program::ImplMethodLink& link : program.impl_methods())
    if (link.declaration != nullptr && link.declaration->is_generic())
      generic_method_declarations_.insert(link.declaration);
  validate_generic_method_bounds();

  // Pass 1: Collect function signatures for forward references & mutual recursion.
  // A generic declaration is a template: its parameters are type variables, so it
  // has no signature of its own. Only the instances its call sites ask for are
  // callable, and each of those registers its own signature.
  for (const auto& function : program.functions()) {
    if (function->is_generic()) {
      if (generic_method_declarations_.count(function.get()) == 0)
        register_generic_function(*function, current_module_, /*register_bare=*/true);
      continue;
    }
    resolve_declaration_types(*function);
    if (contains_array_view(function->return_type()) &&
        !(function->return_type().is_array_view() &&
          !function->return_borrow_parameter().empty()))
      diagnostics_.error(diag::kTypeMismatch, function->location(),
                         "borrowed array views can only escape through a source-bound borrow return");
    vector<Type> param_types;
    param_types.reserve(function->parameters().size());
    for (const Parameter& param : function->parameters()) {
      if (contains_array_view(param.type) && !param.type.is_array_view())
        diagnostics_.error(diag::kTypeMismatch, param.location,
                           "borrowed array views cannot be nested in aggregate parameters");
      param_types.push_back(param.type);
    }

    FunctionSignature sig{
        function->name(),
        function->return_type(),
        move(param_types),
        function->location(),
        current_module_,
        function->visibility(),
        function->name()  // single-module compilation links symbols by name
    };
    sig.returns_shared = function->returns_shared();
    sig.returns_borrowed = !function->return_borrow_parameter().empty();
    sig.return_resource_domain = function->return_resource_domain();
    sig.return_borrow_parameter = function->return_borrow_parameter();
    sig.returns_mutable_borrow = function->returns_mutable_borrow();
    sig.is_external = function->is_external();
    sig.is_variadic = function->is_external() && function->is_variadic();
    sig.is_comptime = function->is_comptime();
    sig.declaration = function.get();
    sig.calling_convention = function->calling_convention();
    for (const Parameter& param : function->parameters()) {
      sig.parameter_borrowed.push_back(param.borrowed);
      sig.parameter_mutable_borrow.push_back(param.mutable_borrow);
      sig.parameter_shared.push_back(param.shared);
      sig.parameter_out.push_back(param.out);
      sig.parameter_resource_domains.push_back(param.resource_domain);
      sig.parameter_names.push_back(param.name);
    }
    const auto return_source = std::find(sig.parameter_names.begin(),
                                          sig.parameter_names.end(),
                                          sig.return_borrow_parameter);
    if (return_source != sig.parameter_names.end())
      sig.return_borrow_parameter_index = static_cast<int>(
          return_source - sig.parameter_names.begin());
    sig.parameter_effects.assign(sig.parameter_names.size(), 0);
    for (size_t i = 0; i < sig.parameter_names.size(); ++i) {
      if (i < sig.parameter_borrowed.size() && sig.parameter_borrowed[i]) {
        sig.parameter_effects[i] |= BorrowEffectRead;
        if (sig.parameter_mutable_borrow[i]) sig.parameter_effects[i] |= BorrowEffectWrite;
      }
      if (static_cast<int>(i) == sig.return_borrow_parameter_index)
        sig.parameter_effects[i] |= BorrowEffectEscape;
    }

    if (generic_functions_.count(function->name()) != 0) {
      diagnostics_.error(
          diag::kDuplicateFunction, function->location(),
          "function '" + function->name() +
              "' conflicts with an existing generic function of the same name");
    } else if (!functions_.emplace(function->name(), move(sig)).second) {
      diagnostics_.error(diag::kDuplicateFunction, function->location(),
                         "function '" + function->name() + "' is already defined");
    }

    if (function->name() == "main") {
      ++main_count;
      main_function = function.get();
    }
  }

  // Every constant initializer and module-scope assertion sees the complete
  // struct and function-signature catalogs at this point.
  evaluate_pending_consts();
  evaluate_static_asserts(program);

  // Entry point validation.
  if (main_count == 0) {
    SourceLocation location;
    if (!program.functions().empty()) location = program.functions().front()->location();
    diagnostics_.error(diag::kMissingMain, location,
                       "program has no entry point: exactly one 'main' function is required");
  } else if (main_count > 1) {
    diagnostics_.error(diag::kDuplicateMain, main_function->location(),
                       "program defines 'main' more than once; exactly one entry point is allowed");
  } else if (main_function != nullptr) {
    if (!main_function->parameters().empty()) {
      bool valid_args = false;
      if (main_function->parameters().size() == 1) {
        const Type& ptype = main_function->parameters()[0].type;
        if (ptype.is_dynamic_array() && ptype.element_type().is_string()) {
          valid_args = true;
        }
      }
      if (!valid_args) {
        diagnostics_.error(diag::kMainParameters, main_function->location(),
                           "'main' may only declare 'string[] args' or no parameters");
      }
    }
    if (!main_function->return_type().is_integer() && !main_function->return_type().is_void()) {
      diagnostics_.error(diag::kInvalidMainReturn, main_function->location(),
                         "'main' must return an integer or 'void', not '" +
                             main_function->return_type().to_string() + "'");
    }
  }

  // The struct catalog is complete once the declarations are read, and both the
  // allocation gate below and the strategy selector behind lowering ask it
  // whether a payload can close a cycle.
  analyze_struct_types();

  // Pass 2: Type-check each function body.
  current_program_ = &program;
  pending_closure_functions_.clear();
  pending_generic_functions_.clear();
  generated_fn_thunks_.clear();
  for (const auto& function : program.functions()) {
    // A template's body names types that do not exist until a call site supplies
    // them; only its concrete instances are checked.
    if (function->is_generic()) continue;
    check_function(*function);
  }
  // Closures, generic function instances and generic impl clones can each
  // discover more of the others - a generic impl method may build a closure and
  // call another generic function - so the whole set is drained to a fixed point.
  flush_generic_worklist(&program);
  current_program_ = nullptr;

  return !diagnostics_.has_errors();
}

void TypeChecker::register_generated_struct(const Type& boxed) {
  // An enum is registered by the declaration that introduces it. There is no
  // compiler-created aggregate to add here.
  if (boxed.is_adt()) return;
  const bool is_closure_env =
      boxed.is_struct() && boxed.struct_name().rfind("ClosureEnv_", 0) == 0;
  if (!boxed.is_nullable_scalar() && !boxed.is_result() && !is_closure_env) return;
  const std::string name = boxed.struct_name();
  if (structs_.count(name) != 0) return;
  StructInfo info;
  info.name = name;
  info.module_name = current_module_;
  for (const auto& field : boxed.struct_fields()) {
    Parameter parameter;
    parameter.name = field.first;
    parameter.type = field.second;
    info.fields.push_back(std::move(parameter));
  }
  structs_.emplace(name, std::move(info));
  // The field table was built from the struct declarations, which this struct has
  // none of, so the catalog has to learn it too: lowering reads the table, not the
  // registry.
  struct_field_table_[name] = boxed.struct_fields();
}

void TypeChecker::analyze_struct_types() {
  struct_field_table_.clear();
  cyclic_structs_.clear();
  // The catalog is keyed by the name a field would use to name the struct, which
  // is the name the checker registered. An imported struct may appear under both
  // its qualified and its bare name; both entries describe the same fields.
  for (auto& entry : structs_) {
    std::vector<std::pair<std::string, Type>> fields;
    fields.reserve(entry.second.fields.size());
    const std::string saved_module = current_module_;
    current_module_ = entry.second.module_name;
    for (Parameter& field : entry.second.fields) {
      std::unordered_set<std::string> active;
      active.insert(canonical_struct_name(entry.second));
      // Store the resolved field type in the catalog too. Later checks walk
      // these fields from whichever module currently uses the type, so a bare
      // type name written in this declaration must already name its own
      // module's declaration rather than being looked up in the caller's
      // imports a second time.
      field.type = resolve_aggregate_type(field.type, active,
                                          /*behind_pointer=*/true);
      fields.emplace_back(field.name, field.type);
    }
    current_module_ = saved_module;
    struct_field_table_.emplace(entry.first, std::move(fields));
  }
  // A struct is cyclic when its own fields lead back to it. The walk is the one
  // the type model owns, so the answer here and the answer any other stage gets
  // for the same type cannot disagree.
  for (const auto& entry : struct_field_table_)
    if (is_structurally_cyclic(Type::struct_type(entry.first),
                               struct_field_table_))
      cyclic_structs_.insert(entry.first);
}

bool TypeChecker::check_modules(const vector<unique_ptr<ModuleUnit>>& modules) {
  functions_.clear();
  structs_.clear();
  type_aliases_.clear();
  generic_structs_.clear();
  enums_.clear();
  generic_enums_.clear();
  adts_.clear();
  instantiating_structs_.clear();
  module_import_bindings_.clear();
  module_suppressed_names_.clear();
  module_unqualified_imports_.clear();
  module_selective_names_.clear();
  reported_import_ambiguities_.clear();
  instantiating_adts_.clear();
  expected_result_type_ = Type{};
  expected_value_type_ = Type{};
  consts_.clear();
  classes_.clear();
  async_functions_.clear();
  generic_functions_.clear();
  generic_function_overloads_.clear();
  generic_instances_.clear();
  pending_generic_functions_.clear();
  instantiation_depth_ = 0;
  template_instantiation_counts_.clear();
  reported_unbounded_templates_.clear();
  generic_impls_.clear();
  reported_duplicate_generic_impls_.clear();
  instantiated_generic_impl_targets_.clear();
  instantiated_generic_structs_.clear();
  pending_generic_impl_methods_.clear();
  generic_methods_.clear();
  generic_method_declarations_.clear();
  generic_method_instances_.clear();
  generic_method_instance_declarations_.clear();
  validated_generic_methods_.clear();
  generic_method_bounds_ready_ = false;
  current_module_.clear();
  const FunctionDecl* main_function = nullptr;
  int main_count = 0;

  // The module that defines `main` is the entry module. Only it claims the
  // bare symbol names (so the entry point links as `main`), which also means a
  // second file named on the command line cannot silently shadow its functions.
  const ModuleUnit* entry_unit = nullptr;
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    for (const auto& function : unit->ast->functions()) {
      if (function->name() == "main") {
        if (entry_unit == nullptr) entry_unit = unit.get();
        ++main_count;
      }
    }
  }
  entry_module_ = entry_unit != nullptr ? entry_unit->name : "";

  // The driver checks through this entry point, not through check(Program&), so
  // the declaration gaps are reported per module here.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    report_unimplemented_declarations(*unit->ast);
  }

  // Interfaces are per module too: a name resolves in its own module and, when
  // that module is the entry one, under its bare name everywhere.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    register_interfaces(*unit->ast);
  }

  // Pass 0a: register type aliases so cross-module references like `types.HWND`
  // resolve transparently in structs, functions, and extern declarations.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    for (const Program::TypeAliasDecl& alias : unit->ast->type_aliases()) {
      unordered_set<string> seen_params;
      for (const string& param : alias.type_parameters) {
        if (!seen_params.insert(param).second) {
          diagnostics_.error(
              diag::kDuplicateName, alias.location,
              "generic type alias '" + alias.name +
                  "' declares duplicate type parameter '" + param + "'");
        }
      }
      TypeAliasInfo info{alias.name, alias.target, alias.location, unit->name,
                         alias.visibility, alias.type_parameters};
      type_aliases_.emplace(unit->name + "." + alias.name, info);
      if (unit.get() == entry_unit) {
        type_aliases_.emplace(alias.name, info);
      }
    }
  }

  // Pass 0: register every struct under its module-qualified name. The entry
  // module also owns the bare names, which keeps a single-file program
  // resolving exactly as it did before modules existed.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    for (const auto& decl : unit->ast->structs()) {
      if (!decl->type_parameters().empty()) {
        GenericStructInfo ginfo;
        ginfo.name = decl->name();
        ginfo.type_parameters = decl->type_parameters();
        ginfo.bounds = decl->bounds();
        ginfo.fields = decl->fields();
        ginfo.location = decl->location();
        ginfo.module_name = unit->name;
        ginfo.visibility = decl->visibility();
        if (!generic_structs_.emplace(unit->name + "." + decl->name(), ginfo).second) {
          diagnostics_.error(diag::kDuplicateName, decl->location(),
                             "struct '" + decl->name() +
                                 "' is already defined in module '" +
                                 unit->name + "'");
        }
        if (unit.get() == entry_unit) {
          generic_structs_.emplace(decl->name(), std::move(ginfo));
        }
        continue;
      }
      StructInfo info;
      info.name = decl->name();
      info.fields = decl->fields();
      info.location = decl->location();
      info.module_name = unit->name;
      info.visibility = decl->visibility();
      info.repr_c = decl->is_repr_c();

      if (!structs_.emplace(unit->name + "." + decl->name(), info).second) {
        diagnostics_.error(diag::kDuplicateName, decl->location(),
                           "struct '" + decl->name() + "' is already defined in module '" +
                               unit->name + "'");
      }
      if (unit.get() == entry_unit) {
        structs_.emplace(decl->name(), info);
      }
    }
  }

  // Enums and classes are per module like structs: the entry module owns the
  // bare names and every module is reachable by its qualified name.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    register_enums(*unit->ast, unit.get() == entry_unit);
    register_classes(*unit->ast, unit.get() == entry_unit);
    register_interfaces(*unit->ast);
    register_async_links(*unit->ast, unit.get() == entry_unit);
  }

  // Every module's interfaces now exist, so each generic aggregate's `where`
  // clause can be checked against them in its declaring module's scope.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    for (const auto& decl : unit->ast->structs()) {
      if (!decl->type_parameters().empty())
        validate_declared_bounds(decl->name(), decl->type_parameters(),
                                 decl->bounds(), decl->location());
    }
    for (const auto& decl : unit->ast->enums()) {
      if (!decl->type_parameters().empty())
        validate_declared_bounds(decl->name(), decl->type_parameters(),
                                 decl->bounds(), decl->location());
    }
    for (const auto& decl : unit->ast->classes()) {
      if (!decl->type_parameters().empty())
        validate_declared_bounds(decl->name(), decl->type_parameters(),
                                 decl->bounds(), decl->location());
    }
  }

  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    resolve_non_generic_adts(*unit->ast, unit->name, unit.get() == entry_unit);
    for (const auto& decl : unit->ast->structs()) {
      if (!decl->type_parameters().empty()) continue;
      validate_struct_field_contracts(decl->fields(), diagnostics_, decl->is_repr_c());
      for (const Parameter& field : decl->fields()) {
        const Type field_type = resolve_aggregate_type(field.type);
        if (contains_array_view(field_type))
          diagnostics_.error(diag::kTypeMismatch, field.location,
                             "borrowed array views cannot be stored in aggregates");
      }
    }
  }

  // Module constants are declared once every module's structs and ADTs exist;
  // their initializers run after all function signatures are registered.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    declare_consts_in_module(*unit->ast, unit.get() == entry_unit);
  }

  // Register per-module import bindings before `check_impls` and declaration
  // signature resolution so aliased module types (`import "sub/file1" as gfxlib;`)
  // resolve uniformly in `impl` blocks, function signatures, struct fields, and
  // function bodies while enforcing duplicate-alias diagnostics and replacing
  // the default filename-stem binding in the importing file's local scope.
  auto import_default_stem = [](const string& raw_path) -> string {
    string s = raw_path;
    const string ext = ".nrqba";
    if (s.size() > ext.size() &&
        s.compare(s.size() - ext.size(), ext.size(), ext) == 0) {
      s.resize(s.size() - ext.size());
    }
    const size_t slash = s.find_last_of("/\\");
    return slash == string::npos ? s : s.substr(slash + 1);
  };
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    unordered_map<string, string> local_bindings;
    unordered_set<string> unaliased_names;
    unordered_set<string> aliased_stems;
    for (const auto& imp : unit->ast->imports()) {
      if (imp->is_selective()) continue;
      const string canonical = imp->has_resolved_module()
                                   ? imp->resolved_module()
                                   : imp->module_name();
      const string stem = import_default_stem(imp->module_name());
      auto& unqualified = module_unqualified_imports_[unit->name];
      if (std::find(unqualified.begin(), unqualified.end(), canonical) ==
          unqualified.end()) {
        unqualified.push_back(canonical);
      }
      const string local_name = imp->is_aliased() ? imp->alias() : stem;
      if (local_bindings.find(local_name) != local_bindings.end()) {
        diagnostics_.error(
            diag::kImportConflict, imp->location(),
            "duplicate import binding '" + local_name + "' in module '" +
                unit->name + "'");
        continue;
      }
      local_bindings.emplace(local_name, canonical);
      if (imp->is_aliased()) {
        aliased_stems.insert(stem);
        aliased_stems.insert(canonical);
      } else {
        unaliased_names.insert(stem);
        unaliased_names.insert(canonical);
      }
    }
    unordered_set<string> suppressed;
    for (const string& stem : aliased_stems) {
      if (stem != unit->name && unaliased_names.count(stem) == 0 &&
          local_bindings.count(stem) == 0) {
        suppressed.insert(stem);
      }
    }
    module_import_bindings_[unit->name] = move(local_bindings);
    if (!suppressed.empty()) {
      module_suppressed_names_[unit->name] = move(suppressed);
    }
  }

  // Each `impl` is validated against the interface signatures and the struct
  // catalog, now that both exist.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    checked_module_ = unit->name;
    check_impls(*unit->ast);
  }
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    for (const Program::MethodLink& link : unit->ast->methods())
      if (link.declaration != nullptr && link.declaration->is_generic())
        generic_method_declarations_.insert(link.declaration);
    for (const Program::ImplMethodLink& link : unit->ast->impl_methods())
      if (link.declaration != nullptr && link.declaration->is_generic())
        generic_method_declarations_.insert(link.declaration);
  }
  validate_generic_method_bounds();

  // Pass 1: register function signatures. Symbols are `module.name` except in
  // the root module, whose functions keep bare names so the entry point is
  // emitted as `main`.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    checked_module_ = unit->name;
    for (const auto& function : unit->ast->functions()) {
      const bool is_entry = (unit.get() == entry_unit);
      if (function->is_generic()) {
        if (generic_method_declarations_.count(function.get()) == 0)
          register_generic_function(*function, unit->name, is_entry);
        continue;
      }
      resolve_declaration_types(*function);
      if (contains_array_view(function->return_type()) &&
          !(function->return_type().is_array_view() &&
            !function->return_borrow_parameter().empty()))
        diagnostics_.error(diag::kTypeMismatch, function->location(),
                           "borrowed array views can only escape through a source-bound borrow return");
      vector<Type> param_types;
      param_types.reserve(function->parameters().size());
      for (const Parameter& param : function->parameters()) {
        if (contains_array_view(param.type) && !param.type.is_array_view())
          diagnostics_.error(diag::kTypeMismatch, param.location,
                             "borrowed array views cannot be nested in aggregate parameters");
        param_types.push_back(param.type);
      }

      const string qualified = unit->name + "." + function->name();

      FunctionSignature sig{
          function->name(),
          function->return_type(),
          move(param_types),
          function->location(),
          unit->name,
          function->visibility(),
          (is_entry || function->is_external()) ? function->name() : qualified
      };
      sig.returns_shared = function->returns_shared();
      sig.returns_borrowed = !function->return_borrow_parameter().empty();
      sig.return_resource_domain = function->return_resource_domain();
      sig.return_borrow_parameter = function->return_borrow_parameter();
              sig.returns_mutable_borrow = function->returns_mutable_borrow();
        sig.is_external = function->is_external();
        sig.is_variadic = function->is_external() && function->is_variadic();
        sig.is_comptime = function->is_comptime();
        sig.declaration = function.get();
        sig.calling_convention = function->calling_convention();
        for (const Parameter& param : function->parameters()) {
        sig.parameter_borrowed.push_back(param.borrowed);
        sig.parameter_mutable_borrow.push_back(param.mutable_borrow);
        sig.parameter_shared.push_back(param.shared);
        sig.parameter_out.push_back(param.out);
        sig.parameter_resource_domains.push_back(param.resource_domain);
        sig.parameter_names.push_back(param.name);
      }
      const auto return_source = std::find(sig.parameter_names.begin(),
                                            sig.parameter_names.end(),
                                            sig.return_borrow_parameter);
      if (return_source != sig.parameter_names.end())
        sig.return_borrow_parameter_index = static_cast<int>(
            return_source - sig.parameter_names.begin());
      sig.parameter_effects.assign(sig.parameter_names.size(), 0);
      for (size_t i = 0; i < sig.parameter_names.size(); ++i) {
        if (i < sig.parameter_borrowed.size() && sig.parameter_borrowed[i]) {
          sig.parameter_effects[i] |= BorrowEffectRead;
          if (sig.parameter_mutable_borrow[i])
            sig.parameter_effects[i] |= BorrowEffectWrite;
        }
        if (static_cast<int>(i) == sig.return_borrow_parameter_index)
          sig.parameter_effects[i] |= BorrowEffectEscape;
      }

      // Every module is reachable by its qualified name, including the entry
      // module, so `import app; app.helper()` keeps working.
      if (generic_functions_.count(qualified) != 0 ||
          (is_entry && generic_functions_.count(function->name()) != 0)) {
        diagnostics_.error(
            diag::kDuplicateFunction, function->location(),
            "function '" + function->name() +
                "' conflicts with an existing generic function of the same name");
      } else if (!functions_.emplace(qualified, sig).second) {
        diagnostics_.error(diag::kDuplicateFunction, function->location(),
                           "function '" + function->name() +
                               "' is already defined in module '" + unit->name + "'");
      }
      if (is_entry) {
        functions_.emplace(function->name(), sig);
      }

      if (function->name() == "main" && is_entry && main_function == nullptr) {
        main_function = function.get();
      }
    }
  }

  // All signatures exist, so constant initializers can now be evaluated across
  // modules; selective imports below copy their finished values.
  evaluate_pending_consts();

  // Pass 2: apply selective imports. Aliased module imports are already bound
  // per-importing-module in `module_import_bindings_`.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    for (const auto& imp : unit->ast->imports()) {
      const string module = imp->has_resolved_module()
                                ? imp->resolved_module()
                                : imp->module_name();

      if (imp->is_selective()) {
        module_selective_names_[unit->name].insert(imp->item_name());
        const string qualified = module + "." + imp->item_name();
        auto fn = functions_.find(qualified);
        if (fn != functions_.end()) {
          if (fn->second.visibility == Visibility::Private) {
            diagnostics_.error(diag::kPrivateAccessViolation, imp->location(),
                               "cannot import private function '" + qualified + "'");
            continue;
          }
          auto inserted = functions_.emplace(imp->item_name(), fn->second);
          if (!inserted.second && inserted.first->second.symbol != fn->second.symbol) {
            diagnostics_.error(diag::kImportConflict, imp->location(),
                               "import of '" + qualified + "' conflicts with an existing '" +
                                   imp->item_name() + "'");
          }
          continue;
        }
        auto gf = generic_functions_.find(qualified);
        if (gf != generic_functions_.end()) {
          // A selective import brings every public overload of the template
          // under its bare name. Private overloads are left behind; importing
          // only private entries is rejected the same way a function import is.
          vector<GenericFunctionInfo> exported;
          if (gf->second.visibility == Visibility::Public)
            exported.push_back(gf->second);
          auto overloads = generic_function_overloads_.find(qualified);
          if (overloads != generic_function_overloads_.end())
            for (const GenericFunctionInfo& info : overloads->second)
              if (info.visibility == Visibility::Public)
                exported.push_back(info);
          if (exported.empty()) {
            diagnostics_.error(diag::kPrivateAccessViolation, imp->location(),
                               "cannot import private generic function '" +
                                   qualified + "'");
            continue;
          }
          auto inserted =
              generic_functions_.emplace(imp->item_name(), exported.front());
          if (!inserted.second &&
              inserted.first->second.symbol != exported.front().symbol) {
            diagnostics_.error(diag::kImportConflict, imp->location(),
                               "import of '" + qualified +
                                   "' conflicts with an existing '" +
                                   imp->item_name() + "'");
            continue;
          }
          if (inserted.second && exported.size() > 1) {
            auto& destination =
                generic_function_overloads_[imp->item_name()];
            for (size_t i = 1; i < exported.size(); ++i)
              destination.push_back(exported[i]);
          }
          continue;
        }
        auto st = structs_.find(qualified);
        if (st != structs_.end()) {
          if (st->second.visibility == Visibility::Private) {
            diagnostics_.error(diag::kPrivateAccessViolation, imp->location(),
                               "cannot import private struct '" + qualified + "'");
            continue;
          }
          auto inserted = structs_.emplace(imp->item_name(), st->second);
          if (!inserted.second &&
              inserted.first->second.module_name != st->second.module_name) {
            diagnostics_.error(diag::kImportConflict, imp->location(),
                               "import of '" + qualified + "' conflicts with an existing '" +
                                   imp->item_name() + "'");
          }
          if (auto cl = classes_.find(qualified); cl != classes_.end()) {
            classes_.emplace(imp->item_name(), cl->second);
          }
          continue;
        }
        auto ta = type_aliases_.find(qualified);
        if (ta != type_aliases_.end()) {
          if (ta->second.visibility == Visibility::Private) {
            diagnostics_.error(diag::kPrivateAccessViolation, imp->location(),
                               "cannot import private type alias '" + qualified + "'");
            continue;
          }
          type_aliases_.emplace(imp->item_name(), ta->second);
          continue;
        }
        auto gs = generic_structs_.find(qualified);
        if (gs != generic_structs_.end()) {
          if (gs->second.visibility == Visibility::Private) {
            diagnostics_.error(diag::kPrivateAccessViolation, imp->location(),
                               "cannot import private generic struct '" + qualified + "'");
            continue;
          }
          generic_structs_.emplace(imp->item_name(), gs->second);
          continue;
        }
        auto en = enums_.find(qualified);
        if (en != enums_.end()) {
          if (en->second.visibility == Visibility::Private) {
            diagnostics_.error(diag::kPrivateAccessViolation, imp->location(),
                               "cannot import private enum '" + qualified + "'");
            continue;
          }
          enums_.emplace(imp->item_name(), en->second);
          continue;
        }
        auto adt = adts_.find(qualified);
        if (adt != adts_.end()) {
          if (adt->second.visibility == Visibility::Private) {
            diagnostics_.error(diag::kPrivateAccessViolation, imp->location(),
                               "cannot import private enum '" + qualified + "'");
            continue;
          }
          adts_.emplace(imp->item_name(), adt->second);
          continue;
        }
        auto ge = generic_enums_.find(qualified);
        if (ge != generic_enums_.end()) {
          if (ge->second.visibility == Visibility::Private) {
            diagnostics_.error(diag::kPrivateAccessViolation, imp->location(),
                               "cannot import private generic enum '" + qualified + "'");
            continue;
          }
          generic_enums_.emplace(imp->item_name(), ge->second);
          continue;
        }
        auto cn = consts_.find(qualified);
        if (cn != consts_.end()) {
          if (cn->second.visibility == Visibility::Private) {
            diagnostics_.error(diag::kPrivateAccessViolation, imp->location(),
                               "cannot import private constant '" + qualified + "'");
            continue;
          }
          auto inserted = consts_.emplace(imp->item_name(), cn->second);
          if (!inserted.second &&
              inserted.first->second.module_name != cn->second.module_name) {
            diagnostics_.error(diag::kImportConflict, imp->location(),
                               "import of '" + qualified + "' conflicts with an existing '" +
                                   imp->item_name() + "'");
          }
          continue;
        }
        diagnostics_.error(diag::kUndefinedName, imp->location(),
                           "module '" + module + "' has no public item '" + imp->item_name() + "'");
        continue;
      }
    }
  }

  // Module-scope compile-time assertions see finalized imports and constants.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    checked_module_ = unit->name;
    evaluate_static_asserts(*unit->ast);
  }

  // Entry point validation.
  if (main_count == 0) {
    diagnostics_.error(diag::kMissingMain, SourceLocation{},
                       "program has no entry point: exactly one 'main' function is required");
  } else if (main_count > 1) {
    diagnostics_.error(diag::kDuplicateMain, main_function->location(),
                       "program defines 'main' more than once");
  } else if (main_function != nullptr) {
    if (!main_function->parameters().empty()) {
      bool valid_args = false;
      if (main_function->parameters().size() == 1) {
        const Type& ptype = main_function->parameters()[0].type;
        if (ptype.is_dynamic_array() && ptype.element_type().is_string()) {
          valid_args = true;
        }
      }
      if (!valid_args) {
        diagnostics_.error(diag::kMainParameters, main_function->location(),
                           "'main' may only declare 'string[] args' or no parameters");
      }
    }
    if (!main_function->return_type().is_integer() && !main_function->return_type().is_void()) {
      diagnostics_.error(diag::kInvalidMainReturn, main_function->location(),
                         "'main' must return an integer or 'void', not '" +
                             main_function->return_type().to_string() + "'");
    }
  }

  // The struct catalog is complete once the declarations are read, and both the
  // allocation gate below and the strategy selector behind lowering ask it
  // whether a payload can close a cycle.
  analyze_struct_types();

  // Pass 2: Type-check each function body in each module.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    checked_module_ = current_module_;
    current_program_ = unit->ast.get();
    pending_closure_functions_.clear();
    generated_fn_thunks_.clear();
    for (const auto& function : unit->ast->functions()) {
      // A generic template is checked per instance, never on its own.
      if (function->is_generic()) continue;
      check_function(*function);
    }
    flush_pending_closures(unit->ast.get());
    flush_pending_generics(unit->ast.get());
    current_program_ = nullptr;
  }

  // Generic impl blocks last: the struct catalog is complete, so a clone's
  // receiver `ptr Container<S>` resolves while the clone is checked instead of
  // re-entering struct instantiation. A cloned body may ask for further generic
  // structs, so the instance list is walked as a work queue. The queue is
  // drained to a fixed point because a clone's body can also build a closure or
  // call another generic function, which queue work of their own.
  flush_generic_worklist(nullptr);

  return !diagnostics_.has_errors();
}

void TypeChecker::check_function(FunctionDecl& function) {
  // Checking this body may check another one first: a generic call monomorphizes
  // its instance and checks it before the call itself is typed. The caller's
  // function-level state is saved here and restored on the way out.
  FunctionStateGuard guard(*this);
  // The body is written in its own module, even when a call site in another
  // module monomorphizes it: the members of that module stay visible here, and
  // the caller's module does not.
  const FunctionSignature* written_in = find_function(function.name());
  const std::string written_module =
      written_in != nullptr && !written_in->module_name.empty()
          ? written_in->module_name
          : current_module_;
  // The instance starts from an empty environment: the caller's scopes, frames
  // and closures are not its own, and a name written in its body must not find
  // them. The guard puts the caller's environment back on the way out.
  symbols_ = SymbolTable{};
  enclosing_frames_.clear();
  active_closures_.clear();
  checked_module_ = written_module;
  current_module_ = written_module;
  labels_inside_groups_.clear();
  attempt_group_depth_ = 0;
  // A foreign declaration has no body. Its parameters are a C ABI, not a
  // Nirqoba scope, so there is no scope to open and no cleanup to prove.
  if (function.is_external()) return;
  checking_comptime_function_ = function.is_comptime();
  if (function.return_type().is_readonly_reference()) {
    diagnostics_.error(
        diag::kTypeMismatch, function.location(),
        "readonly reference return type '" + function.return_type().to_string() +
            "' is not supported; a readonly reference is a non-owning local or "
            "parameter borrow and cannot escape through a return");
    return;
  }
  current_function_body_ = &function.body();
  // Labels are function-scoped, so they are collected before the body is checked
  // rather than when their statement is reached.
  function_labels_.clear();
  collect_function_labels(function.body());
  symbols_.push_scope();
  current_return_type_ = function.return_type();
  current_return_shared_ = function.returns_shared();
  current_return_resource_domain_ = function.return_resource_domain();
  current_return_borrow_parameter_ = function.return_borrow_parameter();
  current_return_mutable_borrow_ = function.returns_mutable_borrow();
  current_return_borrow_allocation_id_ = 0;
  tracking_function_effects_ = true;
  current_parameter_effects_.assign(function.parameters().size(), 0);
  current_parameter_indices_.clear();
  for (size_t i = 0; i < function.parameters().size(); ++i) {
    const Parameter& parameter = function.parameters()[i];
    current_parameter_indices_[parameter.name] = i;
    if (!parameter.borrowed) continue;
    current_parameter_effects_[i] |= BorrowEffectRead;
    if (parameter.mutable_borrow)
      current_parameter_effects_[i] |= BorrowEffectWrite;
    if (parameter.name == current_return_borrow_parameter_)
      current_parameter_effects_[i] |= BorrowEffectEscape;
  }
  if (current_return_shared_ && !current_return_type_.is_pointer()) {
    diagnostics_.error(diag::kTypeMismatch, function.location(),
                       "shared return types must be pointers");
  }
  if (!current_return_resource_domain_.empty() &&
      (!current_return_type_.is_pointer() || current_return_shared_)) {
    diagnostics_.error(diag::kTypeMismatch, function.location(),
                       "owned resource return types must be non-shared pointers");
  }
  if (!current_return_borrow_parameter_.empty() &&
      ((!current_return_type_.is_pointer() && !current_return_type_.is_array_view()) ||
       current_return_shared_ || !current_return_resource_domain_.empty())) {
    diagnostics_.error(diag::kTypeMismatch, function.location(),
                       "borrow returns require an unqualified pointer or array view");
  }
  loop_depth_ = 0;
  loop_break_states_.clear();
  loop_continue_states_.clear();
  loop_deferred_scope_depths_.clear();

  for (Parameter& parameter : function.parameters()) {
    // Parameters are assignable inside the body. Nothing in the specification
    // makes them `let`, and there is no syntax to opt into mutability; treating
    // them as immutable would make it impossible to modify an array or struct
    // passed to a helper function at all.
    if (parameter.borrowed && !parameter.type.is_pointer() &&
        !parameter.type.is_array_view()) {
      diagnostics_.error(diag::kTypeMismatch, parameter.location,
                         "borrow parameters must have pointer or array view type");
    }
    if (parameter.mutable_borrow && !parameter.borrowed) {
      diagnostics_.error(diag::kTypeMismatch, parameter.location,
                         "'mut' requires a borrowed parameter");
    }
    if (!parameter.resource_domain.empty() && parameter.shared) {
      diagnostics_.error(diag::kTypeMismatch, parameter.location,
                         "resource-qualified parameters cannot be shared");
    }
    if (!parameter.resource_domain.empty() && !parameter.type.is_pointer()) {
      diagnostics_.error(diag::kTypeMismatch, parameter.location,
                         "resource-qualified parameters must have pointer type");
    }
    if (parameter.shared && (parameter.borrowed || !parameter.type.is_pointer())) {
      diagnostics_.error(diag::kTypeMismatch, parameter.location,
                         "shared parameters must have pointer type and cannot be borrowed");
    }
    Symbol symbol{parameter.name, parameter.type,
                  (parameter.borrowed && !parameter.mutable_borrow) ||
                          parameter.type.is_readonly_reference()
                      ? BindingKind::Let : BindingKind::Var,
                  parameter.location};
    symbol.param_node = &parameter;
    if (parameter.type.is_readonly_reference()) {
      symbol.borrowed = true;
      symbol.explicit_borrow = true;
      symbol.mutable_borrow = false;
      symbol.pointee_immutable = true;
      symbol.owns_allocation = false;
      symbol.borrow_owner = parameter.name;
      symbol.cleanup_callee.clear();
      if (!readonly_trackable_type(parameter.type.element_type())) {
        diagnostics_.error(
            diag::kTypeMismatch, parameter.location,
            "readonly reference parameter '" + parameter.name + "' has type '" +
                parameter.type.to_string() +
                "'; plain value types are supported");
      }
    } else if ((parameter.type.is_pointer() && !parameter.type.is_unowned_ffi_pointer()) ||
        parameter.type.is_owned_array() ||
        contains_owned_array(parameter.type) || parameter.type.is_array_view() ||
        parameter.type.is_dynamic_array() ||
        is_owned_element_type(parameter.type)) {
      symbol.allocation_id = next_allocation_id_++;
      symbol.borrowed = parameter.borrowed || parameter.type.is_array_view();
      symbol.mutable_borrow = parameter.mutable_borrow;
      symbol.explicit_borrow = parameter.borrowed;
      if (parameter.borrowed) symbol.borrow_owner = parameter.name;
      symbol.cleanup_callee =
          parameter.type.is_owned_string()
              ? std::string("file.free_text")
              : !parameter.resource_domain.empty()
                    ? cleanup_for_borrow_domain(parameter.resource_domain)
                    : is_owned_element_type(parameter.type)
                          ? std::string("aggregate.owned_drop")
                          : std::string();
      symbol.owns_allocation = !symbol.borrowed;
      symbol.shared_allocation = parameter.shared;
    }
    if (!symbols_.declare(move(symbol))) {
      diagnostics_.error(diag::kDuplicateName, parameter.location,
                         "parameter '" + parameter.name + "' is already declared");
    } else if (parameter.name == current_return_borrow_parameter_) {
      const Symbol* source = symbols_.lookup(parameter.name);
      if (source && source->borrowed)
        current_return_borrow_allocation_id_ = source->allocation_id;
    }
  }

  check_block(const_cast<BlockStmt&>(function.body()));
  publish_function_effects(function);

  if (!current_return_type_.is_void() && block_can_fall_through(function.body())) {
    diagnostics_.error(diag::kMissingReturn, function.location(),
                       "function '" + function.name() + "' returns '" +
                           current_return_type_.to_string() +
                           "' but control can reach the end of its body without returning a value");
  }

  symbols_.pop_scope();
  // `guard` restores the caller's state here, including on an early return.
}

void TypeChecker::check_block(BlockStmt& block) {
  check_jump_initializations(block);
  symbols_.push_scope();
  deferred_calls_.emplace_back();
  for (StmtPtr& statement : block.statements()) {
    check_statement(*statement);
  }
  for (auto cleanup = deferred_calls_.back().rbegin();
       cleanup != deferred_calls_.back().rend(); ++cleanup) {
    const CallExpr* call = cleanup->call;
    const string& callee = call->callee();
    if ((callee == "memory.deallocate" || callee == "memory.shared_release" || callee == "array.owned_release" || callee == "file.close" || callee == "mutex.destroy" || callee == "memory.secure_release" ||
         callee == "memory.unmap_file" || callee == "socket.close") &&
        cleanup->allocation_id != 0) {
      if (symbols_.allocation_is_moved(cleanup->allocation_id)) {
          diagnostics_.error(diag::kUseAfterFree, call->location(),
                             "deferred cleanup releases an allocation that was already released");
      } else if (callee == "array.owned_release" &&
                 symbols_.has_live_borrow(cleanup->allocation_id)) {
        diagnostics_.error(diag::kTypeMismatch, call->location(),
                           "deferred array release would invalidate a live array view");
      } else {
        symbols_.mark_allocation_moved(cleanup->allocation_id);
      }
    }
  }
  deferred_calls_.pop_back();
  symbols_.pop_scope();
}

void TypeChecker::check_statement(Stmt& statement) {
  switch (statement.kind()) {
    case Stmt::Kind::Resolve: {
      auto& resolve = static_cast<ResolveStmt&>(statement);
      if (attempt_group_stack_.empty()) {
        diagnostics_.error(diag::kTypeMismatch, resolve.location(),
                           "'resolve' is only valid inside a grouped attempt "
                           "block; it yields that block's value");
        return;
      }
      const Type actual = check_expression(*resolve.value_ref());
      AttemptGroup& group = attempt_group_stack_.back();
      if (!actual.is_valid()) return;
      if (group.value_type.is_valid()) {
        if (actual != group.value_type) {
          diagnostics_.error(diag::kTypeMismatch, resolve.location(),
                             "'resolve' yields '" + actual.to_string() +
                                 "', but this attempt already yields '" +
                                 group.value_type.to_string() + "'");
        }
        return;
      }
      group.value_type = actual;
      return;
    }
    case Stmt::Kind::Fallback: {
      auto& fallback = static_cast<FallbackStmt&>(statement);
      if (attempt_result_types_.empty()) {
        diagnostics_.error(diag::kTypeMismatch, fallback.location(),
                           "'fallback' is only valid inside a 'fetch_error' arm; "
                           "it resolves the value the 'attempt' produces");
        return;
      }
      const Type expected = attempt_result_types_.back();
      if (!expected.is_valid()) {
        // A statement block produces nothing: its handler either leaves control
        // itself or falls through to the statement after the block.
        diagnostics_.error(diag::kTypeMismatch, fallback.location(),
                           "'fallback' needs an 'attempt' that produces a value; a "
                           "statement 'attempt' block falls through to the code after "
                           "it");
        check_expression(const_cast<Expr&>(fallback.value()));
        return;
      }
      const Type actual = check_expression(const_cast<Expr&>(fallback.value()));
      if (actual.is_valid() && expected.is_valid() && actual != expected) {
        diagnostics_.error(diag::kTypeMismatch, fallback.location(),
                           "'fallback' yields '" + actual.to_string() +
                               "', but the 'attempt' produces '" +
                               expected.to_string() + "'");
      }
      return;
    }
    case Stmt::Kind::Block:
      check_block(static_cast<BlockStmt&>(statement));
      return;
    case Stmt::Kind::VariableDeclaration:
      check_variable_declaration(static_cast<VariableDeclarationStmt&>(statement));
      return;
    case Stmt::Kind::Destructuring:
      check_destructuring(static_cast<DestructuringStmt&>(statement));
      return;
    case Stmt::Kind::Assignment:
      check_assignment(static_cast<AssignmentStmt&>(statement));
      return;
    case Stmt::Kind::CompoundAssignment:
      check_compound_assignment(static_cast<CompoundAssignmentStmt&>(statement));
      return;
    case Stmt::Kind::If:
      check_if(static_cast<IfStmt&>(statement));
      return;
    case Stmt::Kind::While:
      check_while(static_cast<WhileStmt&>(statement));
      return;
    case Stmt::Kind::For:
      check_for(static_cast<ForStmt&>(statement));
      return;
    case Stmt::Kind::ForIn:
      check_for_in(static_cast<ForInStmt&>(statement));
      return;
    case Stmt::Kind::Switch:
      check_switch(static_cast<SwitchStmt&>(statement));
      return;
    case Stmt::Kind::Break:
      check_break(static_cast<BreakStmt&>(statement));
      return;
    case Stmt::Kind::Continue:
      check_continue(static_cast<ContinueStmt&>(statement));
      return;
    case Stmt::Kind::Return:
      check_return(static_cast<ReturnStmt&>(statement));
      return;
    case Stmt::Kind::DeferredCleanup:
      check_deferred_cleanup(static_cast<DeferredCleanupStmt&>(statement));
      return;
    case Stmt::Kind::TaskScope:
      check_task_scope(static_cast<TaskScopeStmt&>(statement));
      return;
    case Stmt::Kind::StreamFor:
      check_stream_for(static_cast<StreamForStmt&>(statement));
      return;
    case Stmt::Kind::Timeout:
      check_timeout(static_cast<TimeoutStmt&>(statement));
      return;
    case Stmt::Kind::DoWhile:
      check_do_while(static_cast<DoWhileStmt&>(statement));
      return;
    case Stmt::Kind::Goto:
      check_goto(static_cast<GotoStmt&>(statement));
      return;
    case Stmt::Kind::Label:
      check_label(static_cast<LabelStmt&>(statement));
      return;
    case Stmt::Kind::Expression: {
      Expr& expr = const_cast<Expr&>(static_cast<ExprStmt&>(statement).expr());
      const Type statement_type = check_expression(expr);
      if (attempt_group_depth_ > 0 && type_is_fallible_result(statement_type) &&
          expr.kind() == Expr::Kind::Call) {
        ++missing_attempt_prefix_count_;
        const auto& call = static_cast<const CallExpr&>(expr);
        diagnostics_.error(
            diag::kTypeMismatch, expr.location(),
            "'" + call.callee() + "' returns '" + statement_type.to_string() +
                "'; inside an attempt block write 'attempt " + call.callee() +
                "(...);' so its failure reaches the 'fetch_error' block");
      }
      return;
    }
  }
}

void TypeChecker::check_deferred_cleanup(DeferredCleanupStmt& statement) {
  Expr& expression = const_cast<Expr&>(statement.expression());
  if (expression.kind() != Expr::Kind::Call) {
    diagnostics_.error(diag::kTypeMismatch, expression.location(),
                       "defer requires a function call expression");
    check_expression(expression);
    return;
  }
  checking_deferred_cleanup_ = true;
  check_expression(expression);
  checking_deferred_cleanup_ = false;
  const auto* call = static_cast<const CallExpr*>(&expression);
  uint64_t allocation_id = 0;
  if ((call->callee() == "memory.deallocate" || call->callee() == "memory.shared_release" || call->callee() == "array.owned_release" || call->callee() == "file.close" || call->callee() == "mutex.destroy" ||
       call->callee() == "memory.secure_release" ||
       call->callee() == "memory.unmap_file" ||
       call->callee() == "socket.close") && !call->arguments().empty()) {
    const Symbol* pointer = find_root_symbol(*call->arguments()[0], symbols_);
    if (pointer && (pointer->type.is_pointer() || pointer->type.is_owned_array()))
      allocation_id = pointer->allocation_id;
  }
  deferred_calls_.back().push_back(DeferredCleanup{call, allocation_id, false});
  for (const ExprPtr& argument : call->arguments()) {
    if (!argument->transfers_ownership()) continue;
    const Symbol* owner = find_root_symbol(*argument, symbols_);
    if (owner && owner->allocation_id != 0 &&
        owner->allocation_id != allocation_id) {
      deferred_calls_.back().push_back(
          DeferredCleanup{call, owner->allocation_id, /*transfers_owner=*/true});
    }
  }
}

bool TypeChecker::has_pending_deferred_release(uint64_t allocation_id) const {
  if (allocation_id == 0) return false;
  for (const auto& scope : deferred_calls_)
    for (const DeferredCleanup& cleanup : scope) {
      if (cleanup.allocation_id != allocation_id || !cleanup.call) continue;
      if (cleanup.transfers_owner) return true;
      const std::string& callee = cleanup.call->callee();
      if (callee == "memory.deallocate" || callee == "memory.shared_release" ||
          callee == "array.owned_release" || callee == "file.close" ||
          callee == "mutex.destroy" || callee == "memory.secure_release" ||
          callee == "memory.unmap_file" || callee == "socket.close")
        return true;
    }
  return false;
}

bool TypeChecker::reject_move_after_defer(const Symbol& source,
                                          const SourceLocation& location,
                                          const char* action) {
  if (!has_pending_deferred_release(source.allocation_id)) return false;
  diagnostics_.error(
      diag::kUseAfterFree, location,
      std::string("cannot ") + action + " owner '" + source.name +
          "' after a defer scheduled its cleanup");
  return true;
}

namespace {
// Types whose bytes can be shared and lazily copied by the readonly runtime.
// Owned resources, dynamically allocated containers, pointers, ADTs, tasks and
// functions are deliberately excluded: copying their descriptors would alias
// ownership or break deterministic cleanup.
bool readonly_trackable_type_impl(const Type& type, int depth) {
  if (!type.is_valid() || depth > 32) return false;
  if (type.is_integer() || type.is_float() || type.is_bool() ||
      type.is_char() || type.is_enum())
    return true;
  if (type.is_string() && !type.is_owned_string()) return true;
  if (type.is_array())
    return readonly_trackable_type_impl(type.element_type(), depth + 1);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (!readonly_trackable_type_impl(element, depth + 1)) return false;
    return true;
  }
  if (type.is_struct()) {
    for (const auto& field : type.struct_fields())
      if (!readonly_trackable_type_impl(field.second, depth + 1)) return false;
    return true;
  }
  return false;
}
}  // namespace

bool readonly_trackable_type(const Type& type) {
  return readonly_trackable_type_impl(type, 0);
}

Type TypeChecker::check_readonly_expression(ReadonlyExpr& expression) {
  if (!checking_readonly_initializer_) {
    diagnostics_.error(
        diag::kTypeMismatch, expression.location(),
        "'readonly source' is only valid as the initializer of a readonly "
        "reference or tracked working declaration");
    expression.set_type(Type::error());
    return Type::error();
  }
  const Type operand_type =
      check_expression(const_cast<Expr&>(expression.operand()));
  if (!operand_type.is_valid()) {
    expression.set_type(Type::error());
    return Type::error();
  }
  if (expression.operand().kind() != Expr::Kind::Name) {
    diagnostics_.error(diag::kTypeMismatch, expression.location(),
                       "'readonly' must name a local variable");
    expression.set_type(Type::error());
    return Type::error();
  }
  const std::string& source_name =
      static_cast<const NameExpr&>(expression.operand()).name();
  const Symbol* source = symbols_.lookup(source_name);
  if (source == nullptr) {
    diagnostics_.error(diag::kTypeMismatch, expression.location(),
                       "readonly source '" + source_name +
                           "' is not a local variable");
    expression.set_type(Type::error());
    return Type::error();
  }
  if (source->moved || source->readonly_detached) {
    diagnostics_.error(diag::kTypeMismatch, expression.location(),
                       "source '" + source_name +
                           "' has already been moved or detached");
    expression.set_type(Type::error());
    return Type::error();
  }
  if (source->tracked_working) {
    diagnostics_.error(
        diag::kTypeMismatch, expression.location(),
        "source '" + source_name +
            "' is itself a tracked working value; detach it before using it "
            "as a readonly source");
    expression.set_type(Type::error());
    return Type::error();
  }
  if (!readonly_trackable_type(operand_type)) {
    diagnostics_.error(
        diag::kTypeMismatch, expression.location(),
        "type '" + operand_type.to_string() +
            "' cannot be tracked as a readonly working value; plain value "
            "types (scalars, enums, fixed arrays, tuples, structs and string) "
            "are supported");
    expression.set_type(Type::error());
    return Type::error();
  }
  expression.set_type(operand_type);
  expression.set_ownership(ValueOwnership::Borrowed);
  return operand_type;
}

Type TypeChecker::check_readonly_working_call(CallExpr& call, Symbol* receiver) {
  std::string member = call.callee();
  if (const std::size_t dot = member.rfind('.'); dot != std::string::npos)
    member = member.substr(dot + 1);
  if (receiver->readonly_detached) {
    diagnostics_.error(diag::kUseAfterFree, call.location(),
                       "working value '" + receiver->name +
                           "' was already detached; it cannot be used again");
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    return Type::error();
  }
  const bool known = member == "hasChanges" || member == "updated" ||
                     member == "update" || member == "refresh" ||
                     member == "commit" || member == "detach";
  if (!known) {
    diagnostics_.error(diag::kUndefinedName, call.location(),
                       "tracked working value '" + receiver->name +
                           "' has no method '" + member + "'");
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    return Type::error();
  }
  std::vector<Type> argument_types;
  for (const ExprPtr& argument : call.arguments())
    argument_types.push_back(check_expression(const_cast<Expr&>(*argument)));
  if (!argument_types.empty()) {
    diagnostics_.error(diag::kPrintArity, call.location(),
                       "tracked working method '" + member +
                           "' takes no arguments");
    return Type::error();
  }
  if (member == "detach" &&
      receiver->working_decl_loop_depth < loop_depth_) {
    diagnostics_.error(
        diag::kTypeMismatch, call.location(),
        "cannot detach tracked working value '" + receiver->name +
            "' inside a loop; the loop could detach it more than once");
    return Type::error();
  }
  call.set_readonly_method(member);
  if (member == "detach") {
    receiver->readonly_detached = true;
    return receiver->working_element_type;
  }
  return Type::bool_type();
}

void TypeChecker::check_variable_declaration(VariableDeclarationStmt& declaration) {
  // A `Result<T, E>` constructor learns T and E from the destination, and generic
  // structs / ADTs inherit expected type parameters from the binding annotation.
  Type declared_annotation = declaration.has_annotation()
                                 ? resolve_aggregate_type(declaration.annotation())
                                 : Type{};
  if (declared_annotation.is_valid()) {
    vector<string> unresolved_lengths;
    collect_symbolic_array_lengths(declared_annotation, unresolved_lengths);
    for (const string& symbol : unresolved_lengths) {
      diagnostics_.error(
          diag::kTypeMismatch, declaration.location(),
          "array length '" + symbol +
              "' in a local binding's type does not resolve to a compile-time value");
    }
    if (!unresolved_lengths.empty()) declared_annotation = Type::error();
  }
  const Type outer_expected_result = expected_result_type_;
  const Type outer_expected_value = expected_value_type_;
  if (declared_annotation.is_valid()) expected_value_type_ = declared_annotation;
  if (declared_annotation.is_result()) {
    register_generated_struct(declared_annotation);
    expected_result_type_ = declared_annotation;
  }
  const bool initializer_is_readonly_expr =
      declaration.initializer().kind() == Expr::Kind::Readonly;
  const bool previous_checking_readonly_initializer =
      checking_readonly_initializer_;
  checking_readonly_initializer_ = initializer_is_readonly_expr;
  const Type initializer_type =
      check_expression(const_cast<Expr&>(declaration.initializer()));
  checking_readonly_initializer_ = previous_checking_readonly_initializer;
  // Inside a grouped attempt, a call that can fail must say where its failure goes.
  // Leaving it unbundled would either unwrap silently or lose the error entirely.
  const bool missing_attempt_prefix =
      attempt_group_depth_ > 0 && type_is_fallible_result(initializer_type) &&
      declaration.initializer().kind() == Expr::Kind::Call;
  if (missing_attempt_prefix) {
    ++missing_attempt_prefix_count_;
    const auto& call = static_cast<const CallExpr&>(declaration.initializer());
    diagnostics_.error(
        diag::kTypeMismatch, declaration.initializer().location(),
        "'" + call.callee() + "' returns '" + initializer_type.to_string() +
            "'; inside an attempt block write 'attempt " + call.callee() +
            "(...)' so its failure reaches the 'fetch_error' block");
  }
  expected_result_type_ = outer_expected_result;
  expected_value_type_ = outer_expected_value;
  // A binding of C text borrows a buffer the foreign function owns; it registers
  // no release, so the symbol must not be treated as the buffer's owner.
  bool foreign_c_string_binding = false;
  if (declaration.initializer().kind() == Expr::Kind::Name)
    record_parameter_use(declaration.initializer(),
                         BorrowEffectRead | BorrowEffectAlias);
  Type binding_type = initializer_type;

  // Set when `@Nullable T` on a scalar is boxed; the annotation has already been
  // replaced by the box, so the plain `binding_type = annotation` below must not
  // undo it.
  bool nullable_scalar_binding = false;
  if (declaration.has_annotation()) {
    const Type annotation = declared_annotation;
    declaration.set_annotation(annotation);
    const bool scalar = annotation.is_integer() || annotation.is_float() ||
                        annotation.is_char() || annotation.is_bool();
    if (annotation.is_valid() && annotation.is_readonly_reference()) {
      // `readonly T&`: Sema binds the view to a named local and validates the
      // source below instead of comparing the annotation with the initializer.
      binding_type = annotation;
    } else if (declaration.is_nullable() && annotation.is_valid() && scalar) {
      // A scalar has no spare bit pattern for "no value", so the binding becomes
      // the box `{present, value}`: `= 5` fills it, `= nullptr` empties it, and
      // `== nullptr` asks the flag. The box lives where the scalar would have.
      const Type boxed = Type::nullable_scalar_type(annotation);
      register_generated_struct(boxed);
      if (is_null_pointer_literal(declaration.initializer())) {
        const_cast<Expr&>(declaration.initializer()).set_type(annotation);
      } else if (initializer_type.is_valid() && initializer_type != annotation) {
        diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                           "cannot initialize '" + declaration.name() + "' of type '" +
                               annotation.to_string() + "' with a value of type '" +
                               initializer_type.to_string() + "'");
      }
      declaration.set_annotation(boxed);
      binding_type = boxed;
      nullable_scalar_binding = true;
    } else if (is_null_pointer_literal(declaration.initializer()) &&
               (annotation.is_pointer() || annotation.is_task() ||
                annotation.is_owned_string())) {
      // Pointers are non-nullable by default, so holding nullptr requires '@Nullable'.
      if (annotation.is_pointer() && !declaration.is_nullable()) {
        diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                           "a non-nullable pointer cannot be initialized with nullptr; "
                           "declare it '@Nullable'");
      }
      const_cast<Expr&>(declaration.initializer()).set_type(annotation);
    } else if (annotation.is_valid() && initializer_type.is_valid() &&
        annotation != initializer_type && !missing_attempt_prefix &&
        !interface_accepts(annotation, initializer_type)) {
      // A C function returning `char*` hands back a NUL-terminated buffer this
      // language did not allocate. Reading it as a `string` borrows the text: the
      // bytes are already the representation a string uses, so nothing is copied,
      // nothing is freed, and the binding lives as long as C keeps the pointer
      // valid. The alternative - owning it - would free memory it never allocated.
      const bool foreign_c_string = [&] {
        if (!annotation.is_string() || annotation.is_owned_string()) return false;
        if (!initializer_type.is_pointer()) return false;
        const Type element = initializer_type.element_type();
        if (!((element.is_integer() && element.bit_width() == 8) ||
              element.is_char())) return false;
        if (declaration.initializer().kind() != Expr::Kind::Call) return false;
        const auto& call =
            static_cast<const CallExpr&>(declaration.initializer());
        const FunctionSignature* signature = find_function(call.callee());
        return signature != nullptr && signature->is_external;
      }();
      if (foreign_c_string) {
        const_cast<Expr&>(declaration.initializer()).set_type(annotation);
        // The value is a view of someone else's buffer, and the ownership travels
        // with it so no stage downstream registers a release.
        const_cast<Expr&>(declaration.initializer())
            .set_ownership(ValueOwnership::Borrowed);
        foreign_c_string_binding = true;
      } else if (annotation.is_c_function_pointer() &&
                 (initializer_type.is_function() ||
                  initializer_type.is_c_function_pointer())) {
        try_degrade_to_c_fn_ptr(const_cast<Expr&>(declaration.initializer()),
                                annotation, declaration.initializer().location());
      } else {
        diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                           "cannot initialize '" + declaration.name() + "' of type '" +
                               annotation.to_string() + "' with a value of type '" +
                               initializer_type.to_string() + "'");
      }
    }
    if (!nullable_scalar_binding) binding_type = annotation;
  }

  // Source-aware readonly declarations. A readonly reference is a zero-copy
  // borrow of a named local, while `T working = readonly source` creates an
  // independently mutable tracked working value over the same storage.
  bool readonly_reference_binding = false;
  bool tracked_working_binding = false;
  std::string readonly_source_name;
  if (declared_annotation.is_readonly_reference() || initializer_is_readonly_expr) {
    const bool is_reference = declared_annotation.is_readonly_reference();
    const Expr* material = &declaration.initializer();
    if (material->kind() == Expr::Kind::Readonly) {
      material = &static_cast<const ReadonlyExpr&>(*material).operand();
    } else if (material->kind() == Expr::Kind::Unary &&
               static_cast<const UnaryExpr&>(*material).op() ==
                   UnaryOp::AddressOf) {
      material = &static_cast<const UnaryExpr&>(*material).operand();
    }
    if (material->kind() == Expr::Kind::Name)
      readonly_source_name = static_cast<const NameExpr&>(*material).name();
    const Symbol* source = readonly_source_name.empty()
                               ? nullptr
                               : symbols_.lookup(readonly_source_name);
    auto source_problem = [&]() -> std::string {
      if (readonly_source_name.empty())
        return "a readonly declaration must name a local source variable";
      if (source == nullptr)
        return "source '" + readonly_source_name + "' is not a local variable";
      if (source->moved || source->readonly_detached)
        return "source '" + readonly_source_name + "' has already been moved or detached";
      if (source->tracked_working)
        return "source '" + readonly_source_name +
               "' is itself a tracked working value; detach it first";
      return {};
    };
    if (is_reference) {
      if (initializer_is_readonly_expr && !initializer_type.is_valid()) {
        // `check_readonly_expression` already reported why the source cannot be
        // tracked, so do not repeat the same diagnostic on the declaration.
      } else if (readonly_source_name.empty() || source == nullptr) {
        diagnostics_.error(diag::kTypeMismatch, declaration.location(),
                           source_problem());
      } else if (const std::string problem = source_problem(); !problem.empty()) {
        diagnostics_.error(diag::kTypeMismatch, declaration.location(), problem);
      } else if (!readonly_trackable_type(declared_annotation.element_type()) ||
                 source->type != declared_annotation.element_type()) {
        diagnostics_.error(
            diag::kTypeMismatch, declaration.location(),
            "cannot bind 'readonly " + declared_annotation.element_type().to_string() +
                "&' to '" + readonly_source_name + "' of type '" +
                source->type.to_string() + "'");
      } else {
        declaration.set_readonly_binding(ReadonlyDeclarationKind::ReadonlyReference,
                                         readonly_source_name);
        readonly_reference_binding = true;
      }
    } else {
      if (!initializer_is_readonly_expr) {
        diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                           "expected 'readonly source' after the annotation");
      } else if (!initializer_type.is_valid()) {
        // The readonly expression diagnostic is already on record; the binding
        // type and the declaration's own rules need no second error.
      } else if (declaration.binding() != BindingKind::Var) {
        diagnostics_.error(
            diag::kTypeMismatch, declaration.location(),
            "a tracked working value needs a mutable 'var' binding; use '" +
                binding_type.to_string() + " " + declaration.name() +
                " = readonly source'");
      } else if (readonly_source_name.empty() || source == nullptr) {
        diagnostics_.error(diag::kTypeMismatch, declaration.location(),
                           source_problem());
      } else if (const std::string problem = source_problem(); !problem.empty()) {
        diagnostics_.error(diag::kTypeMismatch, declaration.location(), problem);
      } else if (source->binding != BindingKind::Var) {
        diagnostics_.error(
            diag::kTypeMismatch, declaration.location(),
            "readonly source '" + readonly_source_name +
                "' must be a mutable 'var' binding");
      } else if (source->readonly_address_taken) {
        diagnostics_.error(
            diag::kTypeMismatch, declaration.location(),
            "cannot track '" + readonly_source_name +
                "' as a readonly working value because its address was taken "
                "earlier; create the working value before borrowing the source");
      } else if (!readonly_trackable_type(binding_type) ||
                 source->type != binding_type) {
        diagnostics_.error(
            diag::kTypeMismatch, declaration.location(),
            "type '" + binding_type.to_string() +
                "' cannot be tracked as a readonly working value; plain value "
                "types (scalars, enums, fixed arrays, tuples, structs and string) "
                "are supported");
      } else if (declaration.name() == readonly_source_name) {
        diagnostics_.error(diag::kTypeMismatch, declaration.location(),
                           "a tracked working value must not shadow its source");
      } else {
        declaration.set_readonly_binding(ReadonlyDeclarationKind::TrackedWorking,
                                         readonly_source_name);
        tracked_working_binding = true;
      }
    }
  }

  bool extracted_mutable_borrow = false;
  if (binding_type.is_pointer() &&
      borrowed_field_pointer(declaration.initializer(),
                             extracted_mutable_borrow)) {
    diagnostics_.error(
        diag::kTypeMismatch, declaration.initializer().location(),
        "a borrowed field cannot be extracted as an independent pointer; "
        "use the aggregate's borrow contract");
  }

  consume_field_move(const_cast<Expr&>(declaration.initializer()), binding_type);

  Symbol symbol{declaration.name(), binding_type, declaration.binding(),
                declaration.location()};
  symbol.decl_node = &declaration;
  if (readonly_reference_binding) {
    symbol.borrowed = true;
    symbol.explicit_borrow = true;
    symbol.mutable_borrow = false;
    symbol.pointee_immutable = true;
    symbol.owns_allocation = false;
    symbol.borrow_owner = readonly_source_name;
    symbol.cleanup_callee.clear();
  } else if (tracked_working_binding) {
    symbol.tracked_working = true;
    symbol.working_element_type = binding_type;
    symbol.readonly_source_name = readonly_source_name;
    symbol.working_decl_loop_depth = loop_depth_;
    symbol.owns_allocation = false;
    symbol.cleanup_callee.clear();
  }
  if (declaration.initializer().kind() == Expr::Kind::Closure) {
    const auto& cl = static_cast<const ClosureExpr&>(declaration.initializer());
    if (cl.captures().empty()) symbol.capture_free_c_symbol = cl.c_function_symbol();
  } else if (declaration.initializer().kind() == Expr::Kind::Name) {
    const auto& init_name = static_cast<const NameExpr&>(declaration.initializer());
    if (init_name.is_function_ref()) {
      symbol.capture_free_c_symbol = init_name.c_fn_symbol();
    } else if (const Symbol* src = symbols_.lookup(init_name.name())) {
      symbol.capture_free_c_symbol = src->capture_free_c_symbol;
    }
  }
  if (foreign_c_string_binding) {
    symbol.borrowed = true;
    symbol.owns_allocation = false;
    symbol.cleanup_callee.clear();
    symbol.explicit_borrow = true;
  }
  // A struct a C function returns is filled with storage this language now
  // owns. Its fields are released by the type's own walk, which is the same
  // walk a struct built here would use - the C allocator is never the owner of
  // a field the language releases itself.
  if (!symbol.owns_allocation &&
      declaration.initializer().kind() == Expr::Kind::Call &&
      binding_type.is_struct() && type_owns_release(binding_type)) {
    const auto& call = static_cast<const CallExpr&>(declaration.initializer());
    const FunctionSignature* signature = find_function(call.callee());
    if (signature != nullptr && signature->is_external) {
      symbol.owns_allocation = true;
      symbol.cleanup_callee = "aggregate.owned_drop";
    }
  }
  symbol.nullable = declaration.is_nullable();
  symbol.definitely_null = is_null_pointer_literal(declaration.initializer());
  if ((binding_type.is_owned_array() || contains_owned_array(binding_type)) &&
      declaration.initializer().kind() == Expr::Kind::Index) {
    diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                       "owned array elements cannot be moved out individually");
  }
  const Symbol* transferred_owner = nullptr;
  if (contains_borrowed_field(binding_type)) {
    std::vector<BorrowTarget> borrows = aggregate_borrows_for(declaration.initializer());
    if (borrows.empty() && declaration.initializer().kind() != Expr::Kind::StructInit &&
        declaration.initializer().kind() != Expr::Kind::Name) {
      diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                         "an aggregate holding borrowed references must be constructed from a tracked borrow");
    }
    validate_aggregate_borrow_lifetime(borrows, symbols_.scope_depth(),
                                       declaration.initializer().location());
    if (has_mutable_borrow_target(borrows) &&
        declaration.initializer().kind() == Expr::Kind::Name) {
      diagnostics_.error(
          diag::kTypeMismatch, declaration.initializer().location(),
          "an aggregate with a mutable borrowed field cannot be copied; "
          "construct a fresh borrow instead");
    }
    symbol.field_borrows = std::move(borrows);
  }
  // An owned string is not pointer-shaped in the type system, but it owns a
  // buffer exactly like one, so it has to reach the cleanup bookkeeping below.
  // A dynamic array reaches it the same way: the binding releases the buffer it
  // owns once, at this scope's exit.
  if ((binding_type.is_pointer() && !binding_type.is_unowned_ffi_pointer() &&
       !binding_type.is_readonly_reference()) ||
      binding_type.is_owned_array() ||
      contains_owned_array(binding_type) || binding_type.is_owned_string() ||
      binding_type.is_dynamic_array() ||
      (binding_type.is_tuple() && is_owned_element_type(binding_type))) {
    symbol.owns_allocation = expression_creates_owned_pointer(declaration.initializer());
    if (declaration.initializer().kind() == Expr::Kind::Unary &&
        static_cast<const UnaryExpr&>(declaration.initializer()).op() ==
            UnaryOp::AddressOf) {
      if (const Symbol* origin = find_borrow_origin(declaration.initializer())) {
        if (!origin->moved) {
          const uint64_t origin_id = origin->allocation_id != 0
              ? origin->allocation_id
              : symbols_.ensure_allocation_id(origin->name,
                                              next_allocation_id_++);
          if (origin_id != 0) {
            symbol.allocation_id = origin_id;
            symbol.borrowed = true;
            symbol.borrow_owner = borrow_owner_name(*origin);
            symbol.borrow_paths =
                find_borrow_paths(declaration.initializer());
            symbol.cleanup_callee = origin->cleanup_callee;
          }
          // Writing through the new pointer mutates the object the address was
          // taken from. `&*p` re-addresses that object, so it inherits the
          // pointer's pointee mutability instead of p's own binding kind.
          const auto& address_expr =
              static_cast<const UnaryExpr&>(declaration.initializer());
          const bool re_address =
              address_expr.operand().kind() == Expr::Kind::Unary &&
              static_cast<const UnaryExpr&>(address_expr.operand()).op() ==
                  UnaryOp::Dereference;
          // `&value[0]` addresses an element of the storage the pointer owns, so
          // it inherits the pointee's mutability exactly as `&*p` does. The
          // binding kind of `value` says nothing about that storage.
          const bool element_address =
              address_expr.operand().kind() == Expr::Kind::Index;
          symbol.pointee_immutable = (re_address || element_address)
              ? origin->pointee_immutable : !origin->is_mutable();
        }
      }
    }
    if (contains_owned_array(binding_type) &&
        declaration.initializer().ownership() == ValueOwnership::Owned) {
      symbol.owns_allocation = true;
      symbol.cleanup_callee = cleanup_for_type(binding_type);
    }
    // A dynamic array value is created empty or moved in; either way the binding
    // is the container's owner, so it installs the array destructor.
    if (binding_type.is_dynamic_array() &&
        declaration.initializer().ownership() == ValueOwnership::Owned) {
      symbol.owns_allocation = true;
      symbol.cleanup_callee = cleanup_for_type(binding_type);
    }
    // A tuple owns its implementing elements, so the binding is the owner even
    // when the value arrived from a call rather than a literal.
    if (binding_type.is_tuple() && is_owned_element_type(binding_type) &&
        declaration.initializer().ownership() == ValueOwnership::Owned) {
      symbol.owns_allocation = true;
      symbol.cleanup_callee = cleanup_for_type(binding_type);
    }
    // An owned string binding releases the buffer it was given, whether that
    // buffer came from a call or from concatenating two strings: the expression
    // marked itself owned, so this scope's exit is the release point.
    if (binding_type.is_owned_string() &&
        declaration.initializer().ownership() == ValueOwnership::Owned) {
      symbol.owns_allocation = true;
      symbol.cleanup_callee = cleanup_for_type(binding_type);
    }
    if (declaration.initializer().kind() == Expr::Kind::Call) {
      const auto& call = static_cast<const CallExpr&>(declaration.initializer());
      symbol.shared_allocation = call.callee() == "memory.shared_allocate" ||
                                 call.callee() == "memory.shared_retain";
      symbol.manual_allocation = call.callee() == "memory.manual_allocate";
      if (const FunctionSignature* signature = find_function(call.callee())) {
        symbol.shared_allocation = symbol.shared_allocation || signature->returns_shared;
        // A C function hands back a buffer this language did not allocate, so the
        // matching destructor is the FFI deallocator. The runtime's own releases
        // hand pointers back to the allocator that issued them and reject
        // anything else, so routing this value to one of them would abort.
        if (signature->is_external && signature->return_type.is_owned_string()) {
          symbol.owns_allocation = true;
          symbol.cleanup_callee = "nrq_ffi_free";
        } else if (signature->is_external &&
                   signature->return_type.is_struct() &&
                   type_owns_release(signature->return_type)) {
          // The C side filled the struct with storage it allocated. The value
          // owns that storage from here, and its own drop walk releases the
          // fields exactly as it would for a struct built in this language.
          symbol.owns_allocation = true;
          symbol.cleanup_callee = "aggregate.owned_drop";
        } else if (!signature->is_external && !signature->returns_borrowed &&
            (signature->return_type.is_pointer() || signature->return_type.is_owned_array() ||
             contains_owned_array(signature->return_type))) {
          symbol.cleanup_callee = !signature->return_resource_domain.empty()
              ? cleanup_for_return_domain(signature->return_resource_domain)
              : cleanup_for_owner_producer(call.callee(), signature->returns_shared);
          if (symbol.cleanup_callee.empty())
            symbol.cleanup_callee = cleanup_for_type(signature->return_type);
        }
      }
      if (symbol.cleanup_callee.empty())
        symbol.cleanup_callee = cleanup_for_owner_producer(call.callee());
    }
    if (!symbol.owns_allocation && declaration.initializer().kind() == Expr::Kind::Call) {
      const auto& call = static_cast<const CallExpr&>(declaration.initializer());
      const FunctionSignature* signature = find_function(call.callee());
      // Pointers returned by `extern "C"` functions (such as Win32 HANDLEs or
      // C API pointers) are unowned raw pointers by default so CDMM never emits
      // `memory.deallocate` on foreign storage at scope exit.
      symbol.owns_allocation = signature && !signature->is_external &&
          !signature->returns_borrowed &&
          (signature->return_type.is_pointer() || signature->return_type.is_owned_array() ||
           contains_owned_array(signature->return_type));
      if (symbol.owns_allocation && symbol.cleanup_callee.empty() &&
          !signature->returns_shared) {
        symbol.cleanup_callee = cleanup_for_type(signature->return_type);
        if (symbol.cleanup_callee.empty()) symbol.cleanup_callee = "memory.deallocate";
      }
      if (signature && signature->returns_borrowed) {
        const int source_index = signature->return_borrow_parameter_index;
        if (source_index < 0) {
          diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                             "borrow return refers to an unknown source parameter");
        } else {
          const Symbol* source = static_cast<size_t>(source_index) <
                                         call.arguments().size()
              ? find_borrow_origin(*call.arguments()[static_cast<size_t>(source_index)])
              : nullptr;
          if (!source || source->moved || !source->allocation_id ||
              (source->borrowed && !borrow_owner_is_live(*source))) {
            diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                               "borrow return requires a named live source argument");
          } else if (source->borrow_conditional) {
            // The call argument check already reports the conditional source;
            // do not also create a definite returned borrow from it.
          } else {
            symbol.borrowed = true;
            symbol.mutable_borrow = signature->returns_mutable_borrow;
            symbol.explicit_borrow = true;
            symbol.owns_allocation = false;
            symbol.allocation_id = source->allocation_id;
            symbol.borrow_owner = borrow_owner_name(*source);
            symbol.borrow_paths = find_borrow_paths(
                *call.arguments()[source_index]);
            symbol.cleanup_callee = source->cleanup_callee;
            // The call's borrow argument already rejects conflicts with other
            // live symbols. It deliberately skips the source alias itself, so a
            // returned borrow that would create a second mutable alias of that
            // same live source is rejected here instead.
            if (source->borrowed &&
                (signature->returns_mutable_borrow || source->mutable_borrow) &&
                source->borrow_paths.overlaps(symbol.borrow_paths)) {
              diagnostics_.error(
                  diag::kTypeMismatch, declaration.initializer().location(),
                  "returned borrow of '" + borrow_display(symbol) +
                      "' conflicts with live borrow '" +
                      borrow_display(*source) + "'");
            }
            if (signature->returns_mutable_borrow &&
                declaration.binding() != BindingKind::Var)
              diagnostics_.error(diag::kImmutableAssignment, declaration.location(),
                                 "a mutable returned borrow must be bound with 'var'");
          }
        }
      }
    }
    if (declaration.initializer().kind() == Expr::Kind::Name) {
      const auto& source_name = static_cast<const NameExpr&>(declaration.initializer());
      const Symbol* source = symbols_.lookup(source_name.name());
      // An owned string and a dynamic array own a buffer exactly as an owned
      // pointer does, so a name initializer has to move them here too. Without
      // them the source stayed an owner that was never marked moved, so both
      // bindings released the same buffer.
      if (source && (source->type.is_pointer() || source->type.is_owned_array() ||
                     contains_owned_array(source->type) ||
                     source->type.is_owned_string() ||
                     source->type.is_dynamic_array())) {
        symbol.allocation_id = source->allocation_id;
        // Copying a pointer copies the mutability of the storage it addresses.
        symbol.pointee_immutable = source->pointee_immutable;
        if (source->borrowed) {
          if (!source->borrow_targets.empty()) {
            diagnostics_.error(diag::kTypeMismatch,
                               declaration.initializer().location(),
                               "borrow of '" + source->name +
                                   "' selects between multiple owners");
          }
          if (source->borrow_conditional) {
            diagnostics_.error(diag::kTypeMismatch,
                               declaration.initializer().location(),
                               "borrow of '" + source->name +
                                   "' may not be live on every branch");
          }
          symbol.borrowed = true;
          symbol.explicit_borrow = source->explicit_borrow;
          symbol.borrow_conditional = source->borrow_conditional;
          symbol.borrow_conditional_absent_null =
              source->borrow_conditional_absent_null;
          symbol.mutable_borrow = source->mutable_borrow;
          symbol.borrow_owner = borrow_owner_name(*source);
          symbol.borrow_paths = source->borrow_paths;
          symbol.borrow_targets = source->borrow_targets;
        }
        symbol.shared_allocation = source->shared_allocation;
        symbol.manual_allocation = source->manual_allocation;
        symbol.cleanup_callee = source->cleanup_callee;
        if (source->owns_allocation && !source->moved) {
          if (reject_move_after_defer(*source, declaration.initializer().location(),
                                      "move")) {
          } else if (symbols_.has_live_borrow(source->allocation_id)) {
            diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                               "cannot move an owner while an array view is live");
          } else {
            symbol.owns_allocation = true;
            transferred_owner = source;
            const_cast<Expr&>(declaration.initializer()).set_transfers_ownership();
          }
        }
      }
    }
    if (symbol.allocation_id == 0) symbol.allocation_id = next_allocation_id_++;
  } else if (binding_type.is_array_view()) {
    symbol.borrowed = true;
    symbol.mutable_borrow =
        declaration.initializer().ownership() == ValueOwnership::MutableBorrowed;
    if (symbol.mutable_borrow && declaration.binding() != BindingKind::Var)
      diagnostics_.error(diag::kImmutableAssignment, declaration.location(),
                         "a mutable array view must be bound with 'var'");
    if (declaration.initializer().kind() == Expr::Kind::Call) {
      const auto& call = static_cast<const CallExpr&>(declaration.initializer());
      if (call.callee() == "env.argument_table" ||
          (call.callee() == "env.args" && find_function("env.args") == nullptr)) {
        // The argument table is process storage, so the view outlives every scope
        // in the program: it borrows something that has no owner inside the
        // program to track.
        symbol.allocation_id = next_allocation_id_++;
        symbol.borrowed = true;
      } else if ((call.callee() == "memory.array_view" ||
                  call.callee() == "memory.array_view_mut") &&
                 !call.arguments().empty()) {
        if (const Symbol* source = find_root_symbol(*call.arguments()[0], symbols_)) {
          symbol.allocation_id = source->allocation_id;
          symbol.borrow_owner = borrow_owner_name(*source);
        }
      } else if (const FunctionSignature* signature = find_function(call.callee());
                 signature && signature->returns_borrowed) {
        const Symbol* source = find_borrow_origin(declaration.initializer());
        if (source && source->allocation_id != 0 && !source->moved) {
          symbol.allocation_id = source->allocation_id;
          symbol.borrow_owner = borrow_owner_name(*source);
          if (symbols_.find_conflicting_borrow(source->allocation_id,
                                               signature->returns_mutable_borrow,
                                               {}, source->name) ||
              active_borrow_conflicts(source->allocation_id, {},
                                      signature->returns_mutable_borrow))
            diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                               "returned array view conflicts with a live mutable borrow");
        }
      }
    } else {
      const Symbol* source = find_root_symbol(declaration.initializer(), symbols_);
      if (source && source->type.is_array_view() && source->borrowed && !source->moved) {
        symbol.allocation_id = source->allocation_id;
        symbol.borrow_owner = borrow_owner_name(*source);
      }
    }
    if (symbol.allocation_id == 0) {
      diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                         "array views require a tracked owner or borrowed source");
    }
  }
  // Arena/pool metadata is derived from the checked initializer. Handles keep
  // their own identity; arena-bound storage carries the same id but never an
  // individual release obligation.
  const CallExpr* arena_creator = declaration.initializer().kind() == Expr::Kind::Call
      ? static_cast<const CallExpr*>(&declaration.initializer()) : nullptr;
  const bool creates_handle =
      arena_creator && (arena_creator->callee() == "memory.arena" ||
                        arena_creator->callee() == "memory.pool");
  if (creates_handle) {
    symbol.arena_id = declaration.initializer().arena_id();
    symbol.arena_kind = declaration.initializer().arena_kind();
  } else if (declaration.initializer().kind() == Expr::Kind::Name &&
             declaration.initializer().arena_kind() != 0) {
    diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                       "arena and pool handles cannot be aliased; use the original binding");
  } else if (declaration.initializer().arena_id() != 0 ||
             declaration.initializer().ownership() == ValueOwnership::ArenaBound) {
    symbol.arena_id = declaration.initializer().arena_id();
    symbol.arena_kind = declaration.initializer().arena_kind();
    symbol.arena_bound = true;
    symbol.owns_allocation = false;
    symbol.cleanup_callee.clear();
    if (symbol.arena_id == 0)
      diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                         "arena-bound value has no arena lifetime");
  }
  if (declaration.initializer().kind() == Expr::Kind::Name) {
    const Symbol* source = find_root_symbol(declaration.initializer(), symbols_);
    if (source && source->arena_bound) {
      symbol.arena_id = source->arena_id;
      symbol.arena_kind = source->arena_kind;
      symbol.arena_bound = true;
      symbol.owns_allocation = false;
      symbol.cleanup_callee.clear();
    }
  }
  if (contains_shared_pointer(binding_type)) {
    symbol.shared_allocation = true;
    if (symbol.cleanup_callee.empty()) symbol.cleanup_callee = "aggregate.owned_drop";
  }
  const bool uninitialized_declaration =
      declaration.initializer().kind() == Expr::Kind::StructInit &&
      static_cast<const StructInitExpr&>(declaration.initializer()).is_uninitialized();
  if (uninitialized_declaration) {
    if (declaration.binding() != BindingKind::Var)
      diagnostics_.error(diag::kImmutableAssignment, declaration.location(),
                         "'uninit' requires a mutable 'var' binding");
    if (binding_type.is_struct() &&
        (contains_owned_array(binding_type) || contains_shared_pointer(binding_type))) {
      symbol.cleanup_callee = "aggregate.owned_drop";
      symbol.owns_allocation = true;
    }
  }
  // A `register` binding lives in a register, so it holds a scalar: an address
  // would be stack storage, and the rest of this phase's rules depend on the
  // value never being addressed.
  if (declaration.is_register()) {
    symbol.register_binding = true;
    if (!(binding_type.is_numeric() || binding_type.is_bool() ||
          binding_type.is_pointer() || binding_type.is_char())) {
      diagnostics_.error(diag::kTypeMismatch, declaration.location(),
                         "'register' binds a scalar, not a '" +
                             binding_type.to_string() + "'");
    }
  }
  const uint64_t allocation_id = symbol.allocation_id;
  const string new_name = declaration.name();
  if (!symbols_.declare(move(symbol))) {
    diagnostics_.error(diag::kDuplicateName, declaration.location(),
                       "'" + declaration.name() + "' is already declared in this scope");
  } else if (transferred_owner) {
    symbols_.mark_allocation_moved(allocation_id);
    symbols_.rebind_pointer(new_name, allocation_id);
  }
  // Every field starts uninitialized: it reads as a moved field until assigned,
  // and the zeroed slot makes destruction of the untouched fields a no-op.
  if (uninitialized_declaration && binding_type.is_struct()) {
    if (const StructInfo* info = find_struct(binding_type.struct_name())) {
      for (const Parameter& field : info->fields)
        symbols_.mark_field_uninitialized(declaration.name(), "." + field.name);
    } else {
      for (const auto& field : binding_type.struct_fields())
        symbols_.mark_field_uninitialized(declaration.name(), "." + field.first);
    }
  }
  // Raw allocation hands an aggregate back with nothing written into it. The
  // fields that carry tracked ownership are recorded as uninitialized, so the
  // first store into one of them is an initialization: treating it as an
  // overwrite would release a value the memory never held.
  if (!uninitialized_declaration && binding_type.is_pointer() &&
      declaration.initializer().kind() == Expr::Kind::Call) {
    const auto& allocation_call =
        static_cast<const CallExpr&>(declaration.initializer());
    const Type payload_type = binding_type.element_type();
    if ((allocation_call.callee() == "memory.allocate" ||
         allocation_call.callee() == "memory.shared_allocate" ||
         allocation_call.callee() == "memory.manual_allocate") &&
        payload_type.is_struct()) {
      auto mark_owning = [&](const string& field_name, const Type& field_type) {
        if (contains_owned_array(field_type) ||
            contains_shared_pointer(field_type))
          symbols_.mark_field_uninitialized(declaration.name(),
                                            "." + field_name);
      };
      if (const StructInfo* info = find_struct(payload_type.struct_name())) {
        for (const Parameter& field : info->fields)
          mark_owning(field.name, field.type);
      } else {
        for (const auto& field : payload_type.struct_fields())
          mark_owning(field.first, field.second);
      }
    }
  }
  if (const Symbol* declared = symbols_.lookup(new_name))
    declaration.set_cleanup_callee(declared->borrowed ? string{}
                                                      : declared->cleanup_callee);
}

void TypeChecker::check_destructuring(DestructuringStmt& statement) {
  const Type value_type = check_expression(const_cast<Expr&>(statement.value()));
  PatternPtr& pattern_ptr = statement.pattern_ref();
  if (!pattern_ptr) {
    // A hand-built statement with only legacy names behaves like a tuple
    // destructuring of those names; the parser always provides a pattern.
    auto tuple =
        std::make_unique<Pattern>(PatternKind::Tuple, statement.location());
    for (const string& name : statement.names()) {
      auto binding =
          std::make_unique<Pattern>(PatternKind::Binding, statement.location());
      binding->binding.name = name;
      binding->binding.location = statement.location();
      tuple->elements.push_back(std::move(binding));
    }
    pattern_ptr = std::move(tuple);
  }
  Pattern& pattern = *pattern_ptr;

  std::vector<Symbol> collected;
  PatternCheckContext context;
  context.construct = "destructuring";
  context.consuming = false;
  context.irrefutable_only = true;
  context.binding_kind = statement.binding();
  context.bindings = &collected;

  auto declare_error_bindings = [&]() {
    PatternCheckContext error_context = context;
    error_context.bindings = &collected;
    error_context.had_error = false;
    declare_pattern_bindings_as_error(pattern, error_context);
  };
  auto declare_collected = [&](bool report_duplicates) {
    for (const Symbol& symbol : collected) {
      if (!symbols_.declare(symbol) && report_duplicates) {
        diagnostics_.error(diag::kDuplicateName, statement.location(),
                           "'" + symbol.name +
                               "' is already declared in this scope");
      }
    }
  };

  if (!value_type.is_valid()) {
    // Still declare all names as Error to avoid cascading diagnostics.
    declare_error_bindings();
    declare_collected(false);
    return;
  }

  if (contains_owned_array(value_type) || is_owned_element_type(value_type)) {
    diagnostics_.error(diag::kTypeMismatch, statement.value().location(),
                       "resource-bearing aggregates cannot be destructured; move the whole value");
    declare_error_bindings();
    declare_collected(false);
    return;
  }
  if (contains_array_view(value_type)) {
    diagnostics_.error(diag::kTypeMismatch, statement.value().location(),
                       "borrowed array views cannot escape their tracked binding through destructuring");
    declare_error_bindings();
    declare_collected(false);
    return;
  }

  check_pattern(pattern, value_type, context);
  declare_collected(true);
}

static const Symbol* find_root_symbol(const Expr& expr, const SymbolTable& symbols) {
  if (expr.kind() == Expr::Kind::Name) {
    return symbols.lookup(static_cast<const NameExpr&>(expr).name());
  }
  if (expr.kind() == Expr::Kind::Index) {
    return find_root_symbol(static_cast<const IndexExpr&>(expr).base(), symbols);
  }
  if (expr.kind() == Expr::Kind::MemberAccess) {
    return find_root_symbol(static_cast<const MemberAccessExpr&>(expr).base(), symbols);
  }
  return nullptr;
}

// ".inner.data" -> ".inner": the aggregate whose whole-field assignment would
// overwrite the initialized descendant.
static string enclosing_aggregate_path(const string& path) {
  if (path.empty() || path[0] != '.') return {};
  const size_t next = path.find('.', 1);
  return next == string::npos ? string{} : path.substr(0, next);
}

bool TypeChecker::field_path(const Expr& expression, string& root,
                             string& path) const {
  if (expression.kind() == Expr::Kind::Name) {
    root = static_cast<const NameExpr&>(expression).name();
    return true;
  }
  if (expression.kind() != Expr::Kind::MemberAccess) return false;
  const auto& member = static_cast<const MemberAccessExpr&>(expression);
  // `(*a).next` names a field of the object `a` points at, so the dereference is
  // a projection like any other rather than a different storage location. Without
  // this, every field write through a pointer looked like an assignment to an
  // unknown destination and could not take the aggregate field paths at all.
  const Expr* base = &member.base();
  while (base->kind() == Expr::Kind::Unary &&
         static_cast<const UnaryExpr&>(*base).op() == UnaryOp::Dereference)
    base = &static_cast<const UnaryExpr&>(*base).operand();
  if (!field_path(*base, root, path)) return false;
  path += ".";
  path += member.is_tuple_access() ? to_string(member.tuple_index())
                                   : member.member();
  return true;
}

bool TypeChecker::write_through_immutable_borrow(const Expr& target,
                                                 string& subject,
                                                 bool& is_field) const {
  const Expr* pointer = nullptr;
  if (target.kind() == Expr::Kind::Unary) {
    const auto& unary = static_cast<const UnaryExpr&>(target);
    if (unary.op() == UnaryOp::Dereference) pointer = &unary.operand();
  } else if (target.kind() == Expr::Kind::Index) {
    pointer = &static_cast<const IndexExpr&>(target).base();
  } else if (target.kind() == Expr::Kind::MemberAccess) {
    const Expr* current = &target;
    while (current->kind() == Expr::Kind::MemberAccess) {
      const auto& member = static_cast<const MemberAccessExpr&>(*current);
      if (member.is_deref_access()) {
        pointer = &member.base();
        break;
      }
      current = &member.base();
      if (current->kind() == Expr::Kind::Unary &&
          static_cast<const UnaryExpr&>(*current).op() == UnaryOp::Dereference) {
        pointer = &static_cast<const UnaryExpr&>(*current).operand();
        break;
      }
    }
  }
  if (pointer == nullptr) return false;

  std::function<bool(const Expr&)> inspect = [&](const Expr& expr) -> bool {
    if (expr.kind() == Expr::Kind::Name) {
      const Symbol* symbol =
          symbols_.lookup(static_cast<const NameExpr&>(expr).name());
      if (symbol && symbol->explicit_borrow && !symbol->mutable_borrow) {
        subject = symbol->name;
        is_field = false;
        return true;
      }
      return false;
    }
    if (expr.kind() == Expr::Kind::Unary) {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      if (unary.op() == UnaryOp::Dereference) return inspect(unary.operand());
      return false;
    }
    if (expr.kind() != Expr::Kind::MemberAccess) return false;
    const auto& member = static_cast<const MemberAccessExpr&>(expr);
    const Type base_type = member.base().type();
    if (!base_type.is_struct()) return false;
    const StructInfo* info = find_struct(base_type.struct_name());
    if (info == nullptr) return false;
    for (const Parameter& field : info->fields) {
      if (field.name != member.member()) continue;
      if (field.borrowed && !field.mutable_borrow) {
        subject = field.name;
        is_field = true;
        return true;
      }
      return false;
    }
    return false;
  };
  return inspect(*pointer);
}

bool TypeChecker::write_through_immutable_pointer(const Expr& target,
                                                  string& subject) const {
  // The pointer being written through is the operand of the outermost
  // dereference, the base of an index, or the dereferenced base of a field
  // projection: `*p`, `p[i]`, `(*p).field` and `p[0].field`.
  const Expr* pointer = nullptr;
  if (target.kind() == Expr::Kind::Unary) {
    const auto& unary = static_cast<const UnaryExpr&>(target);
    if (unary.op() == UnaryOp::Dereference) pointer = &unary.operand();
  } else if (target.kind() == Expr::Kind::Index) {
    pointer = &static_cast<const IndexExpr&>(target).base();
  } else if (target.kind() == Expr::Kind::MemberAccess) {
    const Expr* current = &target;
    while (current->kind() == Expr::Kind::MemberAccess) {
      const auto& member = static_cast<const MemberAccessExpr&>(*current);
      if (member.is_deref_access()) {
        pointer = &member.base();
        break;
      }
      current = &member.base();
      if (current->kind() == Expr::Kind::Unary &&
          static_cast<const UnaryExpr&>(*current).op() == UnaryOp::Dereference) {
        pointer = &static_cast<const UnaryExpr&>(*current).operand();
        break;
      }
    }
  }
  if (pointer == nullptr) return false;
  // A projection through a pointer still names storage in the pointee; unwrap
  // nested dereferences so `**pp` is judged by the pointer it finally uses.
  while (pointer->kind() == Expr::Kind::Unary &&
         static_cast<const UnaryExpr&>(*pointer).op() == UnaryOp::Dereference)
    pointer = &static_cast<const UnaryExpr&>(*pointer).operand();
  if (pointer->kind() != Expr::Kind::Name) return false;
  const Symbol* symbol =
      symbols_.lookup(static_cast<const NameExpr&>(*pointer).name());
  if (symbol == nullptr || !symbol->pointee_immutable) return false;
  subject = symbol->borrow_owner.empty() ? symbol->name : symbol->borrow_owner;
  return true;
}

bool TypeChecker::borrowed_field_pointer(const Expr& expression,
                                         bool& mutable_borrow) const {
  if (expression.kind() != Expr::Kind::MemberAccess) return false;
  const auto& member = static_cast<const MemberAccessExpr&>(expression);
  const Type base_type = member.base().type();
  if (!base_type.is_struct()) return false;
  const StructInfo* info = find_struct(base_type.struct_name());
  if (info == nullptr) return false;
  for (const Parameter& field : info->fields) {
    if (field.name != member.member()) continue;
    mutable_borrow = field.mutable_borrow;
    return field.borrowed;
  }
  return false;
}

Type TypeChecker::type_at_field_path(const Type& type, const string& path) {
  Type current = resolve_aggregate_type(type);
  size_t pos = 0;
  while (pos < path.size()) {
    while (pos < path.size() && path[pos] == '.') ++pos;
    if (pos >= path.size()) break;
    const size_t dot = path.find('.', pos);
    const string segment =
        path.substr(pos, dot == string::npos ? string::npos : dot - pos);
    pos = dot == string::npos ? path.size() : dot;
    if (!current.is_struct()) return Type::error();
    const Type* field_type = nullptr;
    if (const StructInfo* info = find_struct(current.struct_name())) {
      for (const Parameter& field : info->fields)
        if (field.name == segment) field_type = &field.type;
    } else {
      for (const auto& field : current.struct_fields())
        if (field.first == segment) field_type = &field.second;
    }
    if (field_type == nullptr) return Type::error();
    current = resolve_aggregate_type(*field_type);
  }
  return current;
}

void TypeChecker::mark_field_initialized(const string& root, const string& path) {
  symbols_.clear_field_uninitialized(root, path);
  const string enclosing = enclosing_aggregate_path(path);
  if (!enclosing.empty()) symbols_.mark_partially_initialized(root, enclosing);
  else symbols_.clear_partially_initialized(root, path);

  // A nested aggregate is complete once every one of its fields is initialized;
  // completion then propagates outward to its own enclosing aggregate.
  string current = path;
  while (true) {
    const string parent = enclosing_aggregate_path(current);
    if (parent.empty()) break;
    const Symbol* symbol = symbols_.lookup(root);
    if (symbol == nullptr) break;
    const Type parent_type = type_at_field_path(symbol->type, parent);
    if (!parent_type.is_struct()) break;
    vector<string> child_names;
    if (const StructInfo* info = find_struct(parent_type.struct_name())) {
      for (const Parameter& field : info->fields) child_names.push_back(field.name);
    } else {
      for (const auto& field : parent_type.struct_fields())
        child_names.push_back(field.first);
    }
    if (child_names.empty()) break;
    bool complete = true;
    for (const string& child : child_names) {
      if (symbols_.field_is_uninitialized(root, parent + "." + child)) {
        complete = false;
        break;
      }
    }
    if (!complete) break;
    symbols_.clear_field_uninitialized(root, parent);
    symbols_.clear_partially_initialized(root, parent);
    const string grandparent = enclosing_aggregate_path(parent);
    if (!grandparent.empty())
      symbols_.mark_partially_initialized(root, grandparent);
    current = parent;
  }
}

bool TypeChecker::borrow_owner_is_live(const Symbol& borrow) const {
  if (!borrow.borrowed || borrow.borrow_owner.empty()) return true;
  if (borrow.borrow_owner == borrow.name) return !borrow.moved;
  const Symbol* owner = symbols_.lookup(borrow.borrow_owner);
  // A captured borrow outlives the symbol table it was declared in: the
  // closure body sees the mirror, while the owner lives in an enclosing
  // frame. Resolve the owner through those frames so a non-escaping capture
  // is not mistaken for a dangling borrow.
  for (size_t idx = enclosing_frames_.size(); owner == nullptr && idx-- > 0;)
    owner = enclosing_frames_[idx].symbols.lookup(borrow.borrow_owner);
  if (!owner || owner->moved || owner->allocation_id != borrow.allocation_id)
    return false;
  if (!borrow.borrow_paths.path.empty() &&
      symbols_.field_is_moved(owner->name, borrow.borrow_paths.path))
    return false;
  for (const string& alternative : borrow.borrow_paths.alternatives)
    if (!alternative.empty() &&
        symbols_.field_is_moved(owner->name, alternative))
      return false;
  return true;
}

std::string TypeChecker::borrow_owner_name(const Symbol& origin) const {
  if (origin.borrowed && !origin.borrow_owner.empty()) return origin.borrow_owner;
  return origin.name;
}

bool TypeChecker::active_borrow_conflicts(uint64_t allocation_id,
                                          const BorrowPathSet& paths,
                                          bool requested_mutable) const {
  if (allocation_id == 0) return false;
  for (const ActiveBorrow& borrow : active_call_borrows_) {
    if (borrow.allocation_id != allocation_id ||
        !borrow.paths.overlaps(paths))
      continue;
    if (requested_mutable || borrow.mutable_borrow) return true;
  }
  return false;
}

bool TypeChecker::has_live_mutable_access(uint64_t allocation_id,
                                          const BorrowPathSet& paths) const {
  if (allocation_id == 0) return false;
  if (symbols_.find_conflicting_borrow(allocation_id, false, paths))
    return true;
  return active_borrow_conflicts(allocation_id, paths, false);
}

void TypeChecker::record_parameter_use(const Expr& expression, uint8_t effect) {
  if (!tracking_function_effects_ || current_parameter_effects_.empty()) return;
  const Symbol* root = find_root_symbol(expression, symbols_);
  if (!root) return;
  const auto found = current_parameter_indices_.find(root->name);
  if (found != current_parameter_indices_.end())
    current_parameter_effects_[found->second] |= effect;
}

void TypeChecker::merge_callee_effects(const FunctionSignature& signature,
                                       size_t index, const Expr& argument) {
  if (!tracking_function_effects_ || current_parameter_effects_.empty()) return;
  const Symbol* root = find_root_symbol(argument, symbols_);
  if (!root) return;
  const auto found = current_parameter_indices_.find(root->name);
  if (found == current_parameter_indices_.end()) return;
  uint8_t effect = index < signature.parameter_effects.size()
                       ? signature.parameter_effects[index]
                       : 0;
  // A declaration without a checked body cannot promise anything beyond its
  // declared mutability and return source. Preserve soundness by assuming the
  // remaining effects for external or not-yet-checked callees.
  if (!signature.effects_known)
    effect |= BorrowEffectRead | BorrowEffectWrite |
              BorrowEffectEscape | BorrowEffectAlias;
  current_parameter_effects_[found->second] |= effect;
}

void TypeChecker::publish_function_effects(const FunctionDecl& function) {
  for (auto& entry : functions_) {
    FunctionSignature& signature = entry.second;
    if (signature.name != function.name() ||
        signature.module_name != current_module_)
      continue;
    signature.parameter_effects = current_parameter_effects_;
    signature.effects_known = true;
  }
}

bool TypeChecker::contains_borrowed_field(const Type& type) const {
  std::unordered_set<std::string> active;
  return contains_borrowed_field(type, active);
}

bool TypeChecker::contains_borrowed_field(
    const Type& type, std::unordered_set<std::string>& active) const {
  if (!type.is_valid()) return false;
  if (type.is_struct()) {
    const std::string& name = type.struct_name();
    if (!active.insert(name).second) return false;
    const StructInfo* info = find_struct(name);
    if (!info) return false;
    for (const Parameter& field : info->fields) {
      if (field.borrowed) return true;
      if (contains_borrowed_field(field.type, active)) return true;
    }
    return false;
  }
  if (type.is_adt()) {
    const std::string& name = type.adt_name();
    if (!active.insert(name).second) return false;
    for (const AdtVariant& variant : type.adt_variants()) {
      for (const Type& payload : variant.payload_types) {
        if (contains_borrowed_field(payload, active)) {
          active.erase(name);
          return true;
        }
      }
    }
    active.erase(name);
    return false;
  }
  if (type.is_array() || type.is_dynamic_array() || type.is_owned_array() ||
      type.is_array_view() || type.is_soa())
    return contains_borrowed_field(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_borrowed_field(element, active)) return true;
  }
  return false;
}

bool TypeChecker::requires_deterministic_cleanup(const Type& type) const {
  std::unordered_set<std::string> active;
  return requires_deterministic_cleanup(type, active);
}

bool TypeChecker::requires_deterministic_cleanup(
    const Type& type, std::unordered_set<std::string>& active) const {
  if (!type.is_valid()) return false;
  // Owned pointers, owned arrays, SoA containers, shared tokens and borrowed
  // views all need their explicit release or lifetime to travel with the value.
  // Plain raw pointers carry no release contract, and managed pointers are
  // traced by the collector, so neither is included here.
  if (type.is_owned_pointer() || type.is_owned_array() || type.is_soa() ||
      type.is_shared_pointer() || type.is_array_view())
    return true;
  if (type.is_array() || type.is_dynamic_array())
    return requires_deterministic_cleanup(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (requires_deterministic_cleanup(element, active)) return true;
  }
  if (type.is_struct()) {
    const std::string& name = type.struct_name();
    if (!active.insert(name).second) return false;
    const StructInfo* info = find_struct(name);
    if (info) {
      bool found = false;
      for (const Parameter& field : info->fields) {
        if (field.borrowed || field.shared ||
            requires_deterministic_cleanup(field.type, active)) {
          found = true;
          break;
        }
      }
      active.erase(name);
      return found;
    }
    for (const auto& field : type.struct_fields())
      if (requires_deterministic_cleanup(field.second, active)) {
        active.erase(name);
        return true;
      }
    active.erase(name);
  }
  if (type.is_adt()) {
    const std::string& name = type.adt_name();
    if (!active.insert(name).second) return false;
    for (const AdtVariant& variant : type.adt_variants()) {
      for (const Type& payload : variant.payload_types) {
        if (requires_deterministic_cleanup(payload, active)) {
          active.erase(name);
          return true;
        }
      }
    }
    active.erase(name);
  }
  return false;
}

bool TypeChecker::contains_qualified_field(const Type& type) const {
  if (!type.is_valid()) return false;
  if (type.is_array()) return contains_qualified_field(type.element_type());
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_qualified_field(element)) return true;
    return false;
  }
  if (!type.is_struct()) return false;
  const std::string& name = type.struct_name();
  const StructInfo* info = find_struct(name);
  if (info == nullptr) return false;
  for (const Parameter& field : info->fields) {
    if (field.shared || field.borrowed) return true;
    if (contains_qualified_field(field.type)) return true;
  }
  return false;
}

bool TypeChecker::contains_managed_reference(const Type& type) const {
  std::unordered_set<std::string> active;
  return contains_managed_reference(type, active);
}

bool TypeChecker::contains_managed_reference(
    const Type& type, std::unordered_set<std::string>& active) const {
  if (!type.is_valid()) return false;
  if (type.is_managed_pointer() || type.is_soa()) return true;
  if (type.is_array() || type.is_dynamic_array() || type.is_owned_array() ||
      type.is_array_view())
    return contains_managed_reference(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_managed_reference(element, active)) return true;
  }
  if (type.is_struct()) {
    const std::string& name = type.struct_name();
    if (!active.insert(name).second) return false;
    const StructInfo* info = find_struct(name);
    if (info) {
      for (const Parameter& field : info->fields)
        if (contains_managed_reference(field.type, active)) {
          active.erase(name);
          return true;
        }
    } else {
      for (const auto& field : type.struct_fields())
        if (contains_managed_reference(field.second, active)) {
          active.erase(name);
          return true;
        }
    }
    active.erase(name);
  }
  if (type.is_adt()) {
    const std::string& name = type.adt_name();
    if (!active.insert(name).second) return false;
    for (const AdtVariant& variant : type.adt_variants()) {
      for (const Type& payload : variant.payload_types) {
        if (contains_managed_reference(payload, active)) {
          active.erase(name);
          return true;
        }
      }
    }
    active.erase(name);
  }
  return false;
}

bool TypeChecker::type_owns_release(const Type& type) const {
  std::unordered_set<std::string> active;
  return type_owns_release(type, active);
}

bool TypeChecker::type_owns_release(
    const Type& type, std::unordered_set<std::string>& active) const {
  if (!type.is_valid()) return false;
  // Text and buffers are the storage a value releases, and a counted or managed
  // reference is the one that keeps a payload alive. Each of them crosses the
  // FFI boundary as an owner, not as a copy.
  if (type.is_owned_string() || type.is_owned_pointer() ||
      type.is_owned_array() || type.is_dynamic_array() || type.is_soa() ||
      type.is_shared_pointer() || type.is_managed_pointer())
    return true;
  if (type.is_array())
    return type_owns_release(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (type_owns_release(element, active)) return true;
  }
  if (type.is_adt()) {
    const std::string& name = type.adt_name();
    if (!active.insert(name).second) return false;
    for (const AdtVariant& variant : type.adt_variants())
      for (const Type& payload : variant.payload_types)
        if (type_owns_release(payload, active)) {
          active.erase(name);
          return true;
        }
    active.erase(name);
  }
  if (type.is_struct()) {
    // A struct's fields travel on the type itself once it has been resolved.
    // A named struct without them is read from the catalog, which is the only
    // other place its fields are recorded.
    const std::string& name = type.struct_name();
    if (!active.insert(name).second) return false;
    if (!type.struct_fields().empty()) {
      for (const auto& field : type.struct_fields())
        if (type_owns_release(field.second, active)) {
          active.erase(name);
          return true;
        }
    } else if (const StructInfo* info = find_struct(name)) {
      for (const Parameter& field : info->fields)
        if (type_owns_release(field.type, active)) {
          active.erase(name);
          return true;
        }
    }
    active.erase(name);
  }
  return false;
}

const std::vector<BorrowTarget>& TypeChecker::aggregate_borrows_for(
    const Expr& expr) const {
  static const std::vector<BorrowTarget> empty;
  const auto found = aggregate_borrows_.find(&expr);
  if (found != aggregate_borrows_.end()) return found->second;
  if (expr.kind() == Expr::Kind::Name) {
    const Symbol* symbol = find_root_symbol(expr, symbols_);
    if (symbol) return symbol->field_borrows;
  }
  return empty;
}

void TypeChecker::validate_aggregate_borrow_lifetime(
    const std::vector<BorrowTarget>& borrows, size_t target_depth,
    const SourceLocation& location) {
  for (const BorrowTarget& borrow : borrows) {
    const Symbol* owner = symbols_.lookup(borrow.owner);
    if (!owner || owner->moved || owner->allocation_id != borrow.allocation_id) {
      diagnostics_.error(diag::kTypeMismatch, location,
                         "borrowed field of '" + borrow.owner +
                             "' requires a live tracked owner");
      continue;
    }
    if (owner->scope_depth > target_depth) {
      diagnostics_.error(diag::kTypeMismatch, location,
                         "an aggregate holding a borrow of '" + borrow.owner +
                             "' cannot outlive that owner");
    }
  }
}

const Symbol* TypeChecker::find_borrow_origin(const Expr& expression) const {
  if (expression.kind() == Expr::Kind::Unary) {
    const auto& unary = static_cast<const UnaryExpr&>(expression);
    if (unary.op() == UnaryOp::AddressOf || unary.op() == UnaryOp::Dereference)
      return find_borrow_origin(unary.operand());
  }
  if (expression.kind() != Expr::Kind::Call)
    return find_root_symbol(expression, symbols_);
  const auto& call = static_cast<const CallExpr&>(expression);
  // A view constructor does not create a new lifetime. Preserve the origin of
  // the source through nested slices so a function can safely return a view
  // derived from its declared borrowed parameter.
  if ((call.callee() == "memory.array_view" ||
       call.callee() == "memory.array_view_mut") && !call.arguments().empty())
    return find_borrow_origin(*call.arguments().front());
  const FunctionSignature* signature = find_function(call.callee());
  if (!signature || !signature->returns_borrowed) return nullptr;
  const int source_index = signature->return_borrow_parameter_index;
  if (source_index < 0 || static_cast<size_t>(source_index) >= call.arguments().size())
    return nullptr;
  return find_borrow_origin(*call.arguments()[static_cast<size_t>(source_index)]);
}

BorrowPathSet TypeChecker::find_borrow_paths(const Expr& expression) const {
  if (expression.kind() == Expr::Kind::Unary) {
    const auto& unary = static_cast<const UnaryExpr&>(expression);
    if (unary.op() == UnaryOp::AddressOf || unary.op() == UnaryOp::Dereference)
      return find_borrow_paths(unary.operand());
    return {};
  }
  if (expression.kind() == Expr::Kind::MemberAccess) {
    string root;
    string path;
    if (field_path(expression, root, path)) return BorrowPathSet{path};
    return {};
  }
  if (expression.kind() == Expr::Kind::Name) {
    const Symbol* symbol = symbols_.lookup(
        static_cast<const NameExpr&>(expression).name());
    return symbol && symbol->borrowed ? symbol->borrow_paths : BorrowPathSet{};
  }
  if (expression.kind() != Expr::Kind::Call) return {};
  const auto& call = static_cast<const CallExpr&>(expression);
  if ((call.callee() == "memory.array_view" ||
       call.callee() == "memory.array_view_mut") && !call.arguments().empty())
    return find_borrow_paths(*call.arguments().front());
  const FunctionSignature* signature = find_function(call.callee());
  if (!signature || !signature->returns_borrowed) return {};
  const int source_index = signature->return_borrow_parameter_index;
  if (source_index < 0 || static_cast<size_t>(source_index) >= call.arguments().size())
    return {};
  return find_borrow_paths(*call.arguments()[static_cast<size_t>(source_index)]);
}

void TypeChecker::consume_field_move(Expr& expression, const Type& value_type) {
  if (!contains_owned_array(value_type) ||
      expression.kind() != Expr::Kind::MemberAccess) return;
  if (static_cast<const MemberAccessExpr&>(expression).is_adt_unit_variant()) return;
  string root;
  string path;
  if (!field_path(expression, root, path)) return;
  const Symbol* owner = symbols_.lookup(root);
  if (!owner || !owner->owns_allocation || owner->moved) {
    diagnostics_.error(diag::kTypeMismatch, expression.location(),
                       "owned field moves require a live aggregate owner");
    return;
  }
  if (symbols_.field_is_moved(root, path)) {
    diagnostics_.error(diag::kUseAfterFree, expression.location(),
                       "use of an aggregate field after it was moved");
    return;
  }
  if (symbols_.field_has_moved_descendant(root, path)) {
    diagnostics_.error(diag::kTypeMismatch, expression.location(),
                       "cannot move an aggregate field containing a moved field");
    return;
  }
  if (symbols_.has_live_borrow(owner->allocation_id)) {
    diagnostics_.error(diag::kTypeMismatch, expression.location(),
                       "cannot move an owned field while an array view is live");
    return;
  }
  expression.set_ownership(ValueOwnership::Owned);
  expression.set_transfers_ownership();
  symbols_.mark_field_moved(root, path);
}

void TypeChecker::transfer_method_arguments(
    CallExpr& call, const vector<Parameter>& parameters,
    const vector<Type>& parameter_types, const vector<Type>& argument_types,
    size_t parameter_offset) {
  vector<uint64_t> ownership_transfers;
  const size_t count = min(call.arguments().size(), parameter_types.size());
  for (size_t index = 0; index < count; ++index) {
    if (index + parameter_offset >= parameters.size()) break;
    Expr& argument = const_cast<Expr&>(*call.arguments()[index]);
    const Type& parameter_type = parameter_types[index];
    const Type& argument_type = argument_types[index];
    const Parameter& parameter = parameters[index + parameter_offset];
    if (!parameter_type.is_valid() || !argument_type.is_valid()) continue;
    if (argument_type != parameter_type) {
      // A readonly reference still borrows an addressable value with the same
      // element type even though the types are spelled differently.
      if (parameter_type.is_readonly_reference() &&
          argument_type.is_pointer() &&
          argument_type.element_type() == parameter_type.element_type())
        argument.set_ownership(ValueOwnership::Borrowed);
      continue;
    }
    if (parameter_type.is_readonly_reference()) {
      argument.set_ownership(ValueOwnership::Borrowed);
      continue;
    }
    if (parameter_type.is_array_view()) continue;
    if (is_owned_element_type(parameter_type)) {
      const Symbol* source = argument.kind() == Expr::Kind::Name
                                 ? find_root_symbol(argument, symbols_)
                                 : nullptr;
      if (source && source->type != parameter_type) source = nullptr;
      if (source && source->borrowed) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "borrowed text cannot be transferred as an owned buffer");
      } else if (source &&
                 std::find(ownership_transfers.begin(),
                           ownership_transfers.end(),
                           source->allocation_id) != ownership_transfers.end()) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "the same buffer cannot be transferred twice in one call");
      } else if (source && source->moved) {
        diagnostics_.error(diag::kUseAfterFree, argument.location(),
                           "value was already moved");
      } else if (!source && argument.ownership() != ValueOwnership::Owned) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "owning parameter requires an owned value");
      } else {
        argument.set_ownership(ValueOwnership::Owned);
        argument.set_transfers_ownership();
        if (source) ownership_transfers.push_back(source->allocation_id);
      }
      continue;
    }
    if (parameter_type.is_owned_array() ||
        contains_owned_array(parameter_type)) {
      consume_field_move(argument, parameter_type);
      const Symbol* source = argument.kind() == Expr::Kind::Name
                                 ? find_root_symbol(argument, symbols_)
                                 : nullptr;
      if (source && source->type != parameter_type) source = nullptr;
      if (source && source->borrowed) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "borrowed values cannot be transferred as owned resources");
      } else if (source &&
                 std::find(ownership_transfers.begin(),
                           ownership_transfers.end(),
                           source->allocation_id) != ownership_transfers.end()) {
        diagnostics_.error(
            diag::kTypeMismatch, argument.location(),
            "the same owner cannot be transferred to multiple parameters in one call");
      } else if (!(source && source->owns_allocation && !source->moved) &&
                 argument.ownership() != ValueOwnership::Owned) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "owning parameter requires an owned resource value");
      } else if (source && source->owns_allocation && !source->moved) {
        if (reject_move_after_defer(*source, argument.location(), "transfer")) {
        } else if (symbols_.has_live_borrow(source->allocation_id)) {
          diagnostics_.error(
              diag::kTypeMismatch, argument.location(),
              "cannot transfer an owner while an array view is live");
        } else {
          argument.set_transfers_ownership();
          ownership_transfers.push_back(source->allocation_id);
        }
      }
      continue;
    }
    if (!parameter_type.is_pointer() ||
        parameter_type.is_unowned_ffi_pointer())
      continue;
    if (parameter.borrowed || parameter.shared ||
        parameter_type.is_shared_pointer() ||
        !parameter.resource_domain.empty())
      continue;
    const Symbol* source = find_borrow_origin(argument);
    if (source && source->type != parameter_type) source = nullptr;
    const bool already_transferred =
        source &&
        std::find(ownership_transfers.begin(), ownership_transfers.end(),
                  source->allocation_id) != ownership_transfers.end();
    if (source && source->borrowed) {
      diagnostics_.error(
          diag::kTypeMismatch, argument.location(),
          "a borrowed pointer cannot be transferred to an owning parameter");
    } else if (source && already_transferred) {
      diagnostics_.error(
          diag::kTypeMismatch, argument.location(),
          "the same owner cannot be transferred to multiple parameters in one call");
    } else if (source && source->owns_allocation && !source->moved) {
      if (reject_move_after_defer(*source, argument.location(), "transfer")) {
      } else if (symbols_.has_live_borrow(source->allocation_id)) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "cannot transfer an owner while a borrow is live");
      } else {
        argument.set_transfers_ownership();
        ownership_transfers.push_back(source->allocation_id);
      }
    } else if (!(source && source->owns_allocation && !source->moved) &&
               argument.ownership() != ValueOwnership::Owned) {
      diagnostics_.error(
          diag::kTypeMismatch, argument.location(),
          "owning parameter requires an owned pointer; use a borrow parameter "
          "for non-owning access");
    }
  }
  if (!checking_deferred_cleanup_) {
    for (uint64_t allocation_id : ownership_transfers)
      symbols_.mark_allocation_moved(allocation_id);
  }
}

static bool has_cleanup_domain(const Expr& expr, const SymbolTable& symbols,
                              const std::string& expected,
                              bool allow_borrow = false) {
  if (expr.kind() == Expr::Kind::Call) {
    const auto& call = static_cast<const CallExpr&>(expr);
    if (cleanup_for_owner_producer(call.callee()) == expected) return true;
  }
  const Symbol* source = find_root_symbol(expr, symbols);
  if (!source) return false;
  if (source->borrowed)
    return allow_borrow && source->cleanup_callee == expected;
  if (source->shared_allocation) return false;
  const std::string actual = source->cleanup_callee.empty() &&
                                     source->owns_allocation
                                 ? "memory.deallocate"
                                 : source->cleanup_callee;
  return actual == expected;
}

// A container's length and capacity are properties, not fields: they describe
// the value's own words and cannot be assigned. Naming the rule once keeps the
// write and compound-write paths from disagreeing about what is read-only.
static const MemberAccessExpr* read_only_array_property(const Expr& target) {
  if (target.kind() != Expr::Kind::MemberAccess) return nullptr;
  const auto& member = static_cast<const MemberAccessExpr&>(target);
  if (member.member() != "length" && member.member() != "capacity")
    return nullptr;
  return member.base().type().is_dynamic_array() ? &member : nullptr;
}

void TypeChecker::check_assignment(AssignmentStmt& assignment) {
  if (assignment.is_simple_name()) {
    const Symbol* target = lookup_symbol_or_capture(assignment.name());
    if (target) {
      record_parameter_use(assignment.target(), BorrowEffectWrite);
    }
  }
  const bool was_checking_lvalue = checking_lvalue_;
  checking_lvalue_ = true;
  const Type target_type = assignment.is_simple_name()
      ? (lookup_symbol_or_capture(assignment.name())
             ? lookup_symbol_or_capture(assignment.name())->type : Type::error())
      : check_expression(const_cast<Expr&>(assignment.target()));
  checking_lvalue_ = was_checking_lvalue;
  if (assignment.is_simple_name()) {
    if (const Symbol* binding = lookup_symbol_or_capture(assignment.name());
        binding != nullptr && binding->type.is_readonly_reference()) {
      diagnostics_.error(
          diag::kImmutableAssignment, assignment.target().location(),
          "cannot reassign readonly reference '" + binding->name +
              "'; it is bound to its source for its whole scope");
      return;
    }
  }
  const Type outer_expected_value = expected_value_type_;
  if (target_type.is_valid()) expected_value_type_ = target_type;
  const Type value_type = check_expression(const_cast<Expr&>(assignment.value()));
  expected_value_type_ = outer_expected_value;

  // Writing a `@Nullable` scalar writes the box: a value fills it, nullptr empties
  // it. Neither moves nor borrows anything, so the general rules below - which
  // exist for owners and references - do not apply.
  if (target_type.is_nullable_scalar()) {
    if (is_null_pointer_literal(assignment.value())) {
      const_cast<Expr&>(assignment.value()).set_type(target_type.nullable_value_type());
      return;
    }
    if (value_type.is_valid() && value_type == target_type.nullable_value_type())
      return;
    diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                       "cannot store a value of type '" + value_type.to_string() +
                           "' in '" +
                           (assignment.is_simple_name() ? assignment.name()
                                                        : std::string("that binding")) +
                           "', which holds either a '" +
                           target_type.nullable_value_type().to_string() +
                           "' or nullptr");
    return;
  }

  // The read-only property rule fires before the general assignment checks, so a
  // write to `.length` or `.capacity` is reported as the mutation it is instead
  // of a missing lvalue or a value/type mismatch.
  if (const MemberAccessExpr* property =
          read_only_array_property(assignment.target())) {
    diagnostics_.error(diag::kImmutableAssignment, assignment.target().location(),
                       "cannot mutate read-only array property '." +
                           property->member() + "'");
    return;
  }

  // 17.1: a write through an explicitly immutable borrowed pointer or field
  // is a mutation of the borrowed owner, so only `borrow mut` contracts allow
  // it. Check both indexing and dereference targets (`d.value[0]`, `*d.value`,
  // `*view`, and nested dereferences).
  string immutable_subject;
  bool immutable_is_field = false;
  if (write_through_immutable_borrow(assignment.target(), immutable_subject,
                                     immutable_is_field)) {
    diagnostics_.error(
        diag::kTypeMismatch, assignment.target().location(),
        immutable_is_field
            ? "cannot write through borrowed field '" + immutable_subject +
                  "'; declare it 'borrow mut'"
            : "cannot write through immutable borrowed pointer '" +
                  immutable_subject + "'");
    return;
  }
  string immutable_pointee;
  if (write_through_immutable_pointer(assignment.target(),
                                      immutable_pointee)) {
    diagnostics_.error(
        diag::kImmutableAssignment, assignment.target().location(),
        "cannot write through a pointer to '" + immutable_pointee +
            "', which was declared immutable; declare it with 'var' to mutate "
            "it");
    return;
  }

  if (assignment.value().ownership() == ValueOwnership::ArenaBound) {
    if (assignment.target().kind() != Expr::Kind::Name) {
      diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                         "arena-bound values cannot be stored in aggregate fields or allocated memory");
      return;
    }
    const Symbol* target_symbol = symbols_.lookup(assignment.name());
    if (!target_symbol || !target_symbol->arena_bound) {
      diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                         "arena-bound value cannot be assigned to a non-arena owner");
      return;
    }
    if (target_symbol->arena_id != assignment.value().arena_id()) {
      diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                         "arena-bound values cannot move between arena lifetimes");
      return;
    }
  }
  if (assignment.value().arena_kind() != 0 &&
      assignment.target().kind() == Expr::Kind::Name) {
    diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                       "arena and pool handles cannot be reassigned; use the original binding");
    return;
  }
  if (assignment.target().kind() == Expr::Kind::MemberAccess) {
    string live_root;
    string live_path;
    // The destination owns a release only when it already held a value. A field
    // the symbol table still lists as uninitialized has never been written, so
    // the first store into it is an initialization, not an overwrite.
    if (field_path(assignment.target(), live_root, live_path) &&
        !symbols_.field_is_uninitialized(live_root, live_path))
      const_cast<AssignmentStmt&>(assignment).set_destination_holds_live_value(
          true);
    string target_root;
    string target_path;
    if (field_path(assignment.target(), target_root, target_path) &&
        symbols_.is_partially_initialized(target_root, target_path)) {
      diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                         "cannot overwrite partially initialized aggregate field '" +
                             target_path.substr(1) +
                             "'; initialize its remaining fields instead");
      return;
    }
  }
  // `*h = ...` and `(*h).field = ...` both name storage in the object `h` holds,
  // so the root binding answers whether the destination is shared. The answer
  // decides whether the fields are destroyed here or by the final release, so it
  // is recorded for every destination shape.
  // A dereference is a shape the ownership helpers do not follow, so the target
  // is unwrapped once for the root: `*h = ...` names storage in `h`.
  const Expr* destination_expr = &assignment.target();
  while (destination_expr->kind() == Expr::Kind::Unary &&
         static_cast<const UnaryExpr&>(*destination_expr).op() ==
             UnaryOp::Dereference)
    destination_expr = &static_cast<const UnaryExpr&>(*destination_expr).operand();
  if (const Symbol* destination_owner =
          find_root_symbol(*destination_expr, symbols_))
    const_cast<AssignmentStmt&>(assignment)
        .set_destination_is_shared_storage(destination_owner->shared_allocation);
  string field_owner;
  string field_name;
  const bool assigning_owned_field =
      assignment.target().kind() == Expr::Kind::MemberAccess &&
      contains_owned_array(target_type) &&
      field_path(assignment.target(), field_owner, field_name);
  const bool indexed_slot_assignment =
      assignment.target().kind() == Expr::Kind::Index ||
      (assignment.target().kind() == Expr::Kind::MemberAccess &&
       static_cast<const MemberAccessExpr&>(assignment.target()).base().kind() ==
           Expr::Kind::Index);
  if ((assignment.target().kind() == Expr::Kind::MemberAccess ||
       assignment.target().kind() == Expr::Kind::Index) &&
      (target_type.is_owned_array() || contains_owned_array(target_type)) &&
      !assigning_owned_field && !indexed_slot_assignment) {
    diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                       "owned fields can only be reinitialized by assigning to a moved field path");
    return;
  }
  // `nullptr` transfers no ownership, so it initializes a field of any pointer
  // kind without a release or a retained reference to account for.
  if ((assignment.target().kind() == Expr::Kind::MemberAccess ||
       assignment.target().kind() == Expr::Kind::Index) &&
      has_untracked_pointer_ownership(target_type,
                                      assignment.value().ownership()) &&
      !is_null_pointer_literal(assignment.value()) &&
      !(assignment.target().kind() == Expr::Kind::MemberAccess &&
        static_cast<const MemberAccessExpr&>(assignment.target())
            .base()
            .type()
            .is_struct() &&
        is_async_state_struct(
            static_cast<const MemberAccessExpr&>(assignment.target())
                .base()
                .type()
                .struct_name()))) {
    diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                       "owned, shared, and borrowed pointers cannot be stored in aggregate fields");
    return;
  }
  if ((assignment.target().kind() == Expr::Kind::MemberAccess ||
       assignment.target().kind() == Expr::Kind::Index) &&
      contains_array_view(target_type)) {
    diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                       "borrowed array views cannot be stored in aggregate or allocated memory");
    return;
  }
  if ((assignment.target().kind() == Expr::Kind::MemberAccess ||
       assignment.target().kind() == Expr::Kind::Index) &&
      contains_borrowed_field(target_type)) {
    diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                       "an aggregate holding borrowed references cannot be stored in aggregate or allocated memory");
    return;
  }

  // Assigning a non-owned field initializes it, clearing that field's subtree so
  // later reads are allowed. Owned fields clear this on their reinit path, after
  // the moved/not-yet-initialized precondition has been checked.
  if (assignment.target().kind() == Expr::Kind::MemberAccess &&
      !contains_owned_array(target_type)) {
    string field_root;
    string field_target;
    if (field_path(assignment.target(), field_root, field_target))
      mark_field_initialized(field_root, field_target);
  }
  // A whole-aggregate store - `h = Holder { ... }` or `*h = Holder { ... }` -
  // writes every field at once, so nothing in the destination is uninitialized
  // afterwards. Without this a heap aggregate whose fields were recorded as
  // uninitialized stayed that way even though its construction filled them.
  if (value_type.is_struct() && target_type == value_type) {
    const Expr* aggregate_root = &assignment.target();
    while (aggregate_root->kind() == Expr::Kind::Unary &&
           static_cast<const UnaryExpr&>(*aggregate_root).op() ==
               UnaryOp::Dereference)
      aggregate_root = &static_cast<const UnaryExpr&>(*aggregate_root).operand();
    if (aggregate_root->kind() == Expr::Kind::Name) {
      const string& root_name =
          static_cast<const NameExpr&>(*aggregate_root).name();
      if (const StructInfo* info = find_struct(value_type.struct_name())) {
        for (const Parameter& field : info->fields)
          mark_field_initialized(root_name, "." + field.name);
      } else {
        for (const auto& field : value_type.struct_fields())
          mark_field_initialized(root_name, "." + field.first);
      }
    }
  }
  const Symbol* symbol = find_root_symbol(assignment.target(), symbols_);
  bool extracted_mutable_borrow = false;
  if (symbol && assignment.is_simple_name() && target_type.is_pointer() &&
      borrowed_field_pointer(assignment.value(), extracted_mutable_borrow)) {
    diagnostics_.error(
        diag::kTypeMismatch, assignment.value().location(),
        "a borrowed field cannot be extracted as an independent pointer; "
        "use the aggregate's borrow contract");
    return;
  }
  if (assignment.target().kind() == Expr::Kind::Index &&
      static_cast<const IndexExpr&>(assignment.target()).base().type().is_array_view()) {
    const Expr& view_expr =
        static_cast<const IndexExpr&>(assignment.target()).base();
    const Symbol* view = find_root_symbol(view_expr, symbols_);
    if (!view || !view->mutable_borrow) {
      diagnostics_.error(diag::kImmutableAssignment, assignment.target().location(),
                         "array views are read-only; use a mutable array view for indexed writes");
      return;
    }
  }
  if (assignment.is_simple_name() && symbol && symbol->type.is_array_view()) {
    diagnostics_.error(diag::kImmutableAssignment, assignment.target().location(),
                       "borrowed array view bindings cannot be reassigned");
    return;
  }
  if (symbol && symbol->is_mutable() &&
      assignment.target().kind() == Expr::Kind::MemberAccess) {
    string borrow_root;
    string borrow_path;
    if (field_path(assignment.target(), borrow_root, borrow_path)) {
      const Symbol* borrow_owner = symbols_.lookup(borrow_root);
      if (borrow_owner && symbols_.has_live_field_borrow(
                              borrow_owner->allocation_id, borrow_path)) {
        diagnostics_.error(
            diag::kTypeMismatch, assignment.target().location(),
            "cannot replace aggregate field '" + borrow_path.substr(1) +
                "' while a borrow of it is live");
        return;
      }
    }
  }
  if (symbol && assignment.is_simple_name()) {
    // A direct write to a binding is an overlapping access for every borrow of
    // that storage. Exclude the binding being rebound: `view = other_borrow`
    // releases the old restriction instead of writing through it.
    if (const Symbol* conflict = symbols_.find_conflicting_borrow(
            symbol->allocation_id, /*requested_mutable=*/true, {}, symbol->name)) {
      diagnostics_.error(
          diag::kTypeMismatch, assignment.target().location(),
          "cannot write to '" + symbol->name +
              "' while borrow '" + borrow_display(*conflict) + "' is live");
      diagnostics_.note(diag::kTypeMismatch, conflict->location,
                        "conflicting borrow is active here");
      return;
    }
  }
  if (symbol && symbol->owns_allocation &&
      symbols_.has_live_borrow(symbol->allocation_id)) {
    diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                       "cannot mutate an owner while an array view is live");
    return;
  }
  if (symbol == nullptr && assignment.is_simple_name()) {
    if (find_const(assignment.name()) != nullptr) {
      diagnostics_.error(diag::kImmutableAssignment, assignment.name_location(),
                         "cannot assign to module constant '" + assignment.name() + "'");
      return;
    }
    diagnostics_.error(diag::kUndefinedName, assignment.name_location(),
                       "assignment to undeclared variable '" + assignment.name() + "'");
    return;
  }
  if (symbol != nullptr && !symbol->is_mutable()) {
    diagnostics_.error(diag::kImmutableAssignment, assignment.target().location(),
                       "'" + symbol->name + "' was declared as " +
                           string(binding_kind_spelling(symbol->binding)) +
                           " and cannot be mutated; declare it with 'var' to mutate it");
    return;
  }
  if (assignment.is_simple_name() && symbol &&
      contains_borrowed_field(target_type)) {
    std::vector<BorrowTarget> borrows =
        aggregate_borrows_for(assignment.value());
    validate_aggregate_borrow_lifetime(borrows, symbol->scope_depth,
                                       assignment.value().location());
    if (has_mutable_borrow_target(borrows) &&
        assignment.value().kind() == Expr::Kind::Name) {
      diagnostics_.error(
          diag::kTypeMismatch, assignment.value().location(),
          "an aggregate with a mutable borrowed field cannot be copied; "
          "construct a fresh borrow instead");
    }
    symbols_.set_field_borrows(assignment.name(), std::move(borrows));
  }
  if (assignment.is_simple_name() && symbol && target_type.is_struct() &&
      symbols_.has_live_field_borrow(symbol->allocation_id, {})) {
    diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                       "cannot replace an aggregate while a borrow of one of its fields is live");
    return;
  }
  const bool indexed_member_target =
      assignment.target().kind() == Expr::Kind::MemberAccess &&
      static_cast<const MemberAccessExpr&>(assignment.target()).base().kind() ==
          Expr::Kind::Index;
  if (assignment.target().kind() == Expr::Kind::MemberAccess &&
      !indexed_member_target && contains_owned_array(target_type)) {
    const Symbol* owner = symbols_.lookup(field_owner);
    // A `borrow mut ptr` receiver names an aggregate the caller owns and has
    // already initialized. Its block is live, and replacing it is what the callee
    // exists to do: the store releases the old block and points the field at the
    // new one. The move rule below stays for a value binding, where re-pointing a
    // field would strand the value the binding names.
    const bool borrowed_owner =
        owner != nullptr && owner->borrowed && owner->mutable_borrow &&
        owner->type.is_pointer() && !owner->moved;
    const bool fresh_block =
        assignment.value().kind() == Expr::Kind::Call ||
        assignment.value().kind() == Expr::Kind::Name;
    const bool block_matches =
        value_type == target_type ||
        (target_type.is_owned_pointer() && value_type.is_pointer() &&
         value_type.element_type() == target_type.element_type());
    if (borrowed_owner && fresh_block && !block_matches) {
      diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                         "an owned field of type '" + target_type.to_string() +
                             "' takes a block of that type, found '" +
                             value_type.to_string() + "'");
      return;
    }
    if (borrowed_owner && fresh_block && block_matches) {
      // The new block's ownership joins the field. A borrowed or unowned value
      // cannot be handed over as the field's sole allocation, and a live borrow
      // on the replacement block blocks the move.
      if (assignment.value().kind() == Expr::Kind::Name) {
        const auto& name = static_cast<const NameExpr&>(assignment.value());
        const Symbol* source = symbols_.lookup(name.name());
        if (!source || source->borrowed || !source->owns_allocation) {
          diagnostics_.error(
              diag::kTypeMismatch, assignment.value().location(),
              "replacing an owned field requires an owned allocation");
          return;
        }
        if (symbols_.has_live_borrow(source->allocation_id)) {
          diagnostics_.error(
              diag::kTypeMismatch, assignment.value().location(),
              "cannot move an owner while a borrow is live");
          return;
        }
        symbols_.mark_allocation_moved(source->allocation_id);
        symbols_.mark_name_moved(name.name());
        // The handoff is a move, not a copy: lowering turns the read into a Move
        // and clears the slot, which is what stops the local's own teardown from
        // freeing the block the field now owns.
        const_cast<Expr&>(assignment.value()).set_transfers_ownership(true);
      } else if (assignment.value().kind() == Expr::Kind::Call) {
        const auto& call = static_cast<const CallExpr&>(assignment.value());
        const FunctionSignature* sig = find_function(call.callee());
        if (sig && sig->returns_borrowed) {
          diagnostics_.error(
              diag::kTypeMismatch, assignment.value().location(),
              "replacing an owned field requires an owned allocation");
          return;
        }
      }
      // The destination holds a live block and lowering releases it before the
      // store. The elements were copied into the new block rather than dropped, so
      // the handoff runs no destructor.
      const_cast<AssignmentStmt&>(assignment).set_destination_holds_live_value(
          true);
      symbols_.clear_field_moved(field_owner, field_name);
      mark_field_initialized(field_owner, field_name);
      return;
    }
    if (!owner || !owner->owns_allocation || owner->moved ||
        !owner->is_mutable()) {
      diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                         "owned field reinitialization requires a live mutable aggregate owner");
      return;
    }
    if (!symbols_.field_is_definitely_moved(field_owner, field_name) &&
        !symbols_.field_is_uninitialized(field_owner, field_name)) {
      diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                         "owned field reinitialization requires the field to be moved on every control-flow path");
      return;
    }
    if (symbols_.field_has_moved_descendant(field_owner, field_name)) {
      diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                         "cannot reinitialize an aggregate field containing a moved field");
      return;
    }
    if (symbols_.has_live_borrow(owner->allocation_id)) {
      diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                         "cannot reinitialize an owned field while an array view is live");
      return;
    }
    // A null field is the one owned value that needs no release: the slot owns
    // nothing, so storing it initializes the field and ends the move obligation.
    if (is_null_pointer_literal(assignment.value()) &&
        target_type.is_pointer()) {
      const_cast<Expr&>(assignment.value()).set_type(target_type);
      symbols_.clear_field_moved(field_owner, field_name);
      mark_field_initialized(field_owner, field_name);
      return;
    }
    // Reinitializing an owned pointer field accepts a fresh owner, the same coercion
    // struct construction performs, not only an already-owned pointer value.
    const bool owned_pointer_coercion =
        target_type.is_owned_pointer() && value_type.is_pointer() &&
        !value_type.is_owned_pointer() &&
        value_type.element_type() == target_type.element_type();
    if ((value_type != target_type && !owned_pointer_coercion) ||
        (assignment.value().ownership() != ValueOwnership::Owned &&
         assignment.value().kind() != Expr::Kind::MemberAccess &&
         assignment.value().kind() != Expr::Kind::Name)) {
      diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                         "owned field reinitialization requires an owned value of the same type");
      return;
    }
    const Symbol* source = find_root_symbol(assignment.value(), symbols_);
    if (assignment.value().kind() == Expr::Kind::Name &&
        (!source || !source->owns_allocation || source->moved ||
         source->borrowed || source->shared_allocation)) {
      diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                         "owned field reinitialization requires a live owned source value");
      return;
    }
    if (source && source->owns_allocation && !source->moved &&
        reject_move_after_defer(*source, assignment.value().location(), "move")) {
      return;
    }
    if (source && source->owns_allocation &&
        symbols_.has_live_borrow(source->allocation_id)) {
      diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                         "cannot move an owner while an array view is live");
      return;
    }
    if (!resource_field_value_matches(target_type, assignment.value(), symbols_)) {
      const std::string actual =
          cleanup_for_owned_expression(assignment.value(), symbols_);
      const std::string actual_domain = resource_domain_of_cleanup(actual);
      if (target_type.resource_domain().empty()) {
        diagnostics_.error(
            diag::kTypeMismatch, assignment.value().location(),
            "cannot reinitialize a field with no resource domain from " +
                std::string(actual_domain.empty()
                                ? "an unowned value"
                                : "a " + actual_domain + " resource"));
      } else {
        diagnostics_.error(
            diag::kTypeMismatch, assignment.value().location(),
            "owned " + target_type.resource_domain() +
                " resource field requires a value that owns a " +
                target_type.resource_domain() + " resource" +
                (actual_domain.empty()
                     ? std::string()
                     : "; the value owns a " + actual_domain + " resource"));
      }
      return;
    }
    consume_field_move(const_cast<Expr&>(assignment.value()), target_type);
    if (assignment.value().kind() == Expr::Kind::Name && source &&
        source->owns_allocation && !source->moved) {
      const_cast<Expr&>(assignment.value()).set_transfers_ownership();
      symbols_.mark_allocation_moved(source->allocation_id);
    }
    symbols_.clear_field_moved(field_owner, field_name);
    mark_field_initialized(field_owner, field_name);
    return;
  }
  bool replacement_is_borrow = false;
  if (symbol != nullptr && assignment.is_simple_name() &&
      symbol->type.is_pointer()) {
    const bool address_of_value =
        assignment.value().kind() == Expr::Kind::Unary &&
        static_cast<const UnaryExpr&>(assignment.value()).op() ==
            UnaryOp::AddressOf;
    bool borrowed_call_value = false;
    if (assignment.value().kind() == Expr::Kind::Call) {
      const FunctionSignature* signature = find_function(
          static_cast<const CallExpr&>(assignment.value()).callee());
      borrowed_call_value = signature && signature->returns_borrowed;
    }
    const Symbol* origin = find_borrow_origin(assignment.value());
    const bool value_is_borrow =
        origin && (address_of_value || borrowed_call_value ||
                   (assignment.value().kind() == Expr::Kind::Name &&
                    origin->borrowed));
    if (value_is_borrow) {
      replacement_is_borrow = true;
      if (!origin->borrow_targets.empty()) {
        diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                           "borrow of '" + origin->name +
                               "' selects between multiple owners");
        return;
      }
      if (origin->borrow_conditional) {
        diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                           "borrow of '" + origin->name +
                               "' may not be live on every branch");
        return;
      }
      if (!borrow_owner_is_live(*origin)) {
        diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                           "borrow of '" + borrow_owner_name(*origin) +
                               "' is used after its owner's lifetime");
        return;
      }
      const Symbol* owner = origin->borrowed &&
                                    !origin->borrow_owner.empty()
                                ? symbols_.lookup(origin->borrow_owner)
                                : origin;
      if (owner && symbol->scope_depth < owner->scope_depth) {
        diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                           "borrow of '" + owner->name +
                               "' cannot outlive its owner");
        return;
      }
    }
  }
  // Clearing a borrow with nullptr releases it. Replacing it with another
  // borrow is also safe once the replacement origin and owner lifetime have
  // been validated; the old owner/path is released by the rebind below. Plain
  // pointer aliases still require an explicit borrow so exclusivity cannot be
  // bypassed.
  if (symbol != nullptr && symbol->borrowed && assignment.is_simple_name() &&
      !is_null_pointer_literal(assignment.value()) && !replacement_is_borrow) {
    diagnostics_.error(diag::kImmutableAssignment, assignment.target().location(),
                       "a borrowed binding can only be rebound to another borrow or nullptr");
    return;
  }
  // Any assignment can change what a name refers to, so no earlier non-null proof
  // survives it.
  nonnull_proven_.clear();
  if (is_null_pointer_literal(assignment.value()) &&
      (target_type.is_pointer() || target_type.is_task())) {
    // `p = nullptr;` retypes the literal to the destination pointer or task type.
    const_cast<Expr&>(assignment.value()).set_type(target_type);
  } else if (target_type.is_c_function_pointer() &&
             (value_type.is_function() || value_type.is_c_function_pointer())) {
    try_degrade_to_c_fn_ptr(const_cast<Expr&>(assignment.value()), target_type,
                            assignment.value().location());
  } else if (target_type.is_valid() && value_type.is_valid() &&
             target_type != value_type &&
             !(target_type.is_shared_pointer() && value_type.is_pointer() &&
               !value_type.is_shared_pointer() &&
               value_type.element_type() == target_type.element_type())) {
    diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                       "cannot assign a value of type '" + value_type.to_string() +
                           "' to target of type '" + target_type.to_string() + "'");
  }
  if (assignment.is_simple_name() && target_type.is_function()) {
    std::string c_sym;
    if (assignment.value().kind() == Expr::Kind::Closure) {
      const auto& cl = static_cast<const ClosureExpr&>(assignment.value());
      if (cl.captures().empty()) c_sym = cl.c_function_symbol();
    } else if (assignment.value().kind() == Expr::Kind::Name) {
      const auto& val_name = static_cast<const NameExpr&>(assignment.value());
      if (val_name.is_function_ref()) {
        c_sym = val_name.c_fn_symbol();
      } else if (const Symbol* src = symbols_.lookup(val_name.name())) {
        c_sym = src->capture_free_c_symbol;
      }
    }
    symbols_.set_capture_free_c_symbol(assignment.name(), std::move(c_sym));
  }
  consume_field_move(const_cast<Expr&>(assignment.value()), target_type);
  // Storing an owning or Drop-implementing local/parameter into an indexed
  // container slot (`items[i] = value` or `entries[slot].key = key`) transfers
  // ownership into the buffer so the source's scope/parameter cleanup does not
  // destroy the moved element.
  if ((assignment.target().kind() == Expr::Kind::Index || indexed_member_target) &&
      assignment.value().kind() == Expr::Kind::Name) {
    const bool slot_owns_element =
        is_owned_element_type(target_type) || target_type.is_owned_pointer() ||
        target_type.is_owned_array() || contains_owned_array(target_type) ||
        (target_type.is_struct() &&
         find_destructor(target_type.struct_name()) != nullptr);
    if (slot_owns_element) {
      const auto& source_name = static_cast<const NameExpr&>(assignment.value());
      const Symbol* source = symbols_.lookup(source_name.name());
      if (source && !source->moved && !source->borrowed &&
          !source->shared_allocation) {
        const_cast<Expr&>(assignment.value()).set_transfers_ownership(true);
        symbols_.mark_name_moved(source_name.name());
        if (source->allocation_id != 0)
          symbols_.mark_allocation_moved(source->allocation_id);
      }
    }
  }
  if (assignment.is_simple_name() && symbol && symbol->is_mutable() &&
      ((target_type.is_pointer() && !target_type.is_unowned_ffi_pointer()) ||
       target_type.is_owned_array() ||
       contains_owned_array(target_type) || target_type.is_dynamic_array())) {
    uint64_t allocation_id = 0;
    const Symbol* source = nullptr;
    const Symbol* borrow_origin = nullptr;
    const bool address_of_value =
        assignment.value().kind() == Expr::Kind::Unary &&
        static_cast<const UnaryExpr&>(assignment.value()).op() ==
            UnaryOp::AddressOf;
    if (address_of_value) {
      borrow_origin = find_borrow_origin(assignment.value());
    } else if (assignment.value().kind() == Expr::Kind::Call) {
      const FunctionSignature* signature = find_function(
          static_cast<const CallExpr&>(assignment.value()).callee());
      if (signature && signature->returns_borrowed)
        borrow_origin = find_borrow_origin(assignment.value());
    }
    if (assignment.value().kind() == Expr::Kind::Name) {
      const auto& source_name = static_cast<const NameExpr&>(assignment.value());
      source = symbols_.lookup(source_name.name());
      if (source && !source->moved &&
          (source->type.is_pointer() || source->type.is_owned_array() ||
           contains_owned_array(source->type) ||
           source->type.is_dynamic_array()))
        allocation_id = source->allocation_id;
    }
    if (symbol->owns_allocation && !symbol->moved &&
        allocation_id != 0 && allocation_id != symbol->allocation_id) {
      diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                         "cannot overwrite a live owned pointer; release it first");
      return;
    }
    if (borrow_origin == nullptr && source && source->borrowed)
      borrow_origin = source;
    if (allocation_id == 0) allocation_id = next_allocation_id_++;
    bool borrowed = source && source->borrowed;
    bool mutable_borrow = source && source->mutable_borrow;
    bool requested_mutable = mutable_borrow;
    if (address_of_value) {
      requested_mutable = false;
    } else if (assignment.value().kind() == Expr::Kind::Call) {
      const auto& value_call = static_cast<const CallExpr&>(assignment.value());
      const FunctionSignature* value_signature = find_function(value_call.callee());
      requested_mutable = value_signature && value_signature->returns_mutable_borrow;
    }
    bool shared_allocation = source && source->shared_allocation;
    bool manual_allocation = source && source->manual_allocation;
    std::string cleanup_callee = source ? source->cleanup_callee : std::string{};
    std::string borrow_owner;
    BorrowPathSet borrow_paths;
    bool owns_allocation = source && source->owns_allocation && !source->moved;
    if (assignment.value().kind() == Expr::Kind::Call) {
      const auto& call = static_cast<const CallExpr&>(assignment.value());
      const FunctionSignature* signature = find_function(call.callee());
      owns_allocation = expression_creates_owned_pointer(assignment.value()) ||
                        (signature && !signature->is_external && !signature->returns_borrowed &&
                         (signature->return_type.is_pointer() ||
                          signature->return_type.is_owned_array() ||
                          contains_owned_array(signature->return_type)));
      // A fresh dynamic array is an owned value in its own right, whichever
      // producer built it, so rebinding the variable installs its destructor.
      if (target_type.is_dynamic_array() &&
          assignment.value().ownership() == ValueOwnership::Owned)
        owns_allocation = true;
      shared_allocation = call.callee() == "memory.shared_allocate" ||
                          call.callee() == "memory.shared_retain" ||
                          (signature && signature->returns_shared);
      manual_allocation = call.callee() == "memory.manual_allocate";
      // Rebinding to a fresh FFI value installs the FFI destructor, exactly as
      // the declaration path does: the buffer came from C, not from this runtime.
      const bool ffi_owned_text = signature != nullptr && signature->is_external &&
                                  signature->return_type.is_owned_string();
      if (ffi_owned_text) {
        owns_allocation = true;
        cleanup_callee = "nrq_ffi_free";
      } else if (owns_allocation) {
        cleanup_callee = signature && !signature->return_resource_domain.empty()
            ? cleanup_for_return_domain(signature->return_resource_domain)
            : cleanup_for_owner_producer(
                  call.callee(), signature && signature->returns_shared);
      }
      if (owns_allocation && cleanup_callee.empty())
        cleanup_callee = signature
                             ? cleanup_for_type(signature->return_type)
                             : std::string{};
      if (owns_allocation && cleanup_callee.empty())
        cleanup_callee = target_type.is_dynamic_array()
                             ? cleanup_for_type(target_type)
                             : contains_owned_array(target_type)
                                   ? "aggregate.owned_drop"
                                   : target_type.is_owned_array()
                                         ? "array.owned_release"
                                         : "memory.deallocate";
    } else if (target_type.is_dynamic_array() &&
               assignment.value().ownership() == ValueOwnership::Owned &&
               // A live owner on the right is a move, not a second owner: let the
               // transfer branch below mark it moved so it cannot free twice.
               !(source && source->owns_allocation && !source->moved)) {
      owns_allocation = true;
      cleanup_callee = cleanup_for_type(target_type);
    } else if (contains_owned_array(target_type) &&
               assignment.value().ownership() == ValueOwnership::Owned) {
      owns_allocation = true;
      cleanup_callee = cleanup_for_type(target_type);
    } else if (source && source->owns_allocation && !source->moved) {
      if (reject_move_after_defer(*source, assignment.value().location(), "move")) {
      } else if (symbols_.has_live_borrow(source->allocation_id)) {
        diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                           "cannot move an owner while an array view is live");
      } else {
        const_cast<Expr&>(assignment.value()).set_transfers_ownership();
      }
    }
    if (borrow_origin != nullptr) {
      if (borrow_origin->allocation_id == 0)
        symbols_.ensure_allocation_id(borrow_origin->name, next_allocation_id_++);
      allocation_id = borrow_origin->allocation_id;
      borrowed = true;
      mutable_borrow = requested_mutable;
      borrow_owner = borrow_owner_name(*borrow_origin);
      borrow_paths = find_borrow_paths(assignment.value());
      const string requested_display =
          borrow_display(borrow_owner, borrow_paths);
      const Symbol* conflict = !assignment.value().type().is_valid()
          ? nullptr
          : symbols_.find_conflicting_borrow(
                allocation_id, requested_mutable, borrow_paths, assignment.name());
      if (conflict) {
        diagnostics_.error(
            diag::kTypeMismatch, assignment.value().location(),
            requested_mutable
                ? "mutable borrow of '" + requested_display +
                      "' conflicts with live borrow '" + borrow_display(*conflict) + "'"
                : "borrow of '" + requested_display +
                      "' conflicts with live mutable borrow '" +
                      borrow_display(*conflict) + "'");
        return;
      }
      if (assignment.value().type().is_valid() &&
          active_borrow_conflicts(allocation_id, borrow_paths,
                                  requested_mutable)) {
        diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                           "conflicting borrows of '" + requested_display +
                               "' in one call");
        return;
      }
      cleanup_callee = borrow_origin->cleanup_callee;
      owns_allocation = false;
    }
    if (!symbol->cleanup_callee.empty() &&
        (cleanup_callee.empty() || cleanup_callee != symbol->cleanup_callee)) {
      diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                         "an owned binding cannot be rebound to a pointer with a different ownership domain");
      return;
    }
    if (owns_allocation) symbols_.mark_allocation_moved(allocation_id);
    symbols_.rebind_pointer(assignment.name(), allocation_id);
    bool explicit_borrow = symbol->explicit_borrow;
    if (assignment.value().kind() == Expr::Kind::Call) {
      const FunctionSignature* signature = find_function(
          static_cast<const CallExpr&>(assignment.value()).callee());
      explicit_borrow = signature && signature->returns_borrowed;
    }
    symbols_.set_pointer_ownership(assignment.name(), owns_allocation, borrowed,
                                   mutable_borrow, shared_allocation, cleanup_callee,
                                   borrow_owner, borrow_paths, explicit_borrow,
                                   manual_allocation);
    bool pointee_immutable = false;
    if (address_of_value && borrow_origin != nullptr) {
      const auto& address_expr =
          static_cast<const UnaryExpr&>(assignment.value());
      const bool re_address =
          address_expr.operand().kind() == Expr::Kind::Unary &&
          static_cast<const UnaryExpr&>(address_expr.operand()).op() ==
              UnaryOp::Dereference;
      pointee_immutable = re_address ? borrow_origin->pointee_immutable
                                     : !borrow_origin->is_mutable();
    } else if (assignment.value().kind() == Expr::Kind::Name &&
               source != nullptr) {
      pointee_immutable = source->pointee_immutable;
    }
    symbols_.set_pointee_immutable(assignment.name(), pointee_immutable);
    symbols_.set_definitely_null(
        assignment.name(), is_null_pointer_literal(assignment.value()));
    assignment.set_cleanup_callee(cleanup_callee);
  }
}

void TypeChecker::check_compound_assignment(CompoundAssignmentStmt& assignment) {
  const Type value_type = check_expression(const_cast<Expr&>(assignment.value()));
  const Type target_type = check_expression(const_cast<Expr&>(assignment.target()));
  if (assignment.target().kind() == Expr::Kind::Name) {
    if (const Symbol* binding = lookup_symbol_or_capture(assignment.name());
        binding != nullptr && binding->type.is_readonly_reference()) {
      diagnostics_.error(
          diag::kImmutableAssignment, assignment.target().location(),
          "cannot modify readonly reference '" + binding->name +
              "'; it is bound read-only to its source");
      return;
    }
  }

  // `arr.length += 1` is the same mutation as `arr.length = ...`, so it gets the
  // same rule rather than falling through to a missing-lvalue failure in code
  // generation.
  if (const MemberAccessExpr* property =
          read_only_array_property(assignment.target())) {
    diagnostics_.error(diag::kImmutableAssignment, assignment.target().location(),
                       "cannot mutate read-only array property '." +
                           property->member() + "'");
    return;
  }

  string immutable_subject;
  bool immutable_is_field = false;
  if (write_through_immutable_borrow(assignment.target(), immutable_subject,
                                     immutable_is_field)) {
    diagnostics_.error(
        diag::kTypeMismatch, assignment.target().location(),
        immutable_is_field
            ? "cannot write through borrowed field '" + immutable_subject +
                  "'; declare it 'borrow mut'"
            : "cannot write through immutable borrowed pointer '" +
                  immutable_subject + "'");
    return;
  }
  string immutable_pointee;
  if (write_through_immutable_pointer(assignment.target(),
                                      immutable_pointee)) {
    diagnostics_.error(
        diag::kImmutableAssignment, assignment.target().location(),
        "cannot write through a pointer to '" + immutable_pointee +
            "', which was declared immutable; declare it with 'var' to mutate "
            "it");
    return;
  }

  const Symbol* symbol = find_root_symbol(assignment.target(), symbols_);
  if (symbol == nullptr && assignment.is_simple_name()) {
    if (find_const(assignment.name()) != nullptr) {
      diagnostics_.error(diag::kImmutableAssignment, assignment.name_location(),
                         "cannot assign to module constant '" + assignment.name() + "'");
      return;
    }
    diagnostics_.error(diag::kUndefinedName, assignment.name_location(),
                       "compound assignment to undeclared variable '" + assignment.name() + "'");
    return;
  }
  if (symbol != nullptr && !symbol->is_mutable()) {
    diagnostics_.error(diag::kImmutableAssignment, assignment.target().location(),
                       "'" + symbol->name + "' was declared as " +
                           string(binding_kind_spelling(symbol->binding)) +
                           " and cannot be mutated; declare it with 'var' to mutate it");
    return;
  }
  if (symbol && symbol->is_mutable() &&
      assignment.target().kind() == Expr::Kind::MemberAccess) {
    string borrow_root;
    string borrow_path;
    if (field_path(assignment.target(), borrow_root, borrow_path)) {
      const Symbol* borrow_owner = symbols_.lookup(borrow_root);
      if (borrow_owner && symbols_.has_live_field_borrow(
                              borrow_owner->allocation_id, borrow_path)) {
        diagnostics_.error(
            diag::kTypeMismatch, assignment.target().location(),
            "cannot replace aggregate field '" + borrow_path.substr(1) +
                "' while a borrow of it is live");
        return;
      }
    }
  }
  if (!target_type.is_valid() || !value_type.is_valid()) return;

  // A target such as `*p` has no single named owner, so find_root_symbol can
  // legitimately return null; the operator rules then apply to the target's own
  // type. Reading symbol->type unconditionally here crashed the compiler on
  // compound assignment through a dereference.
  const Type operator_type = symbol ? symbol->type : target_type;

  if (target_type != value_type) {
    diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                       "cannot apply compound operator to target of type '" +
                           target_type.to_string() + "' and operand of type '" +
                           value_type.to_string() + "'");
    return;
  }

  switch (assignment.op()) {
    case BinaryOp::Remainder:
    case BinaryOp::BitwiseAnd:
    case BinaryOp::BitwiseOr:
    case BinaryOp::BitwiseXor:
    case BinaryOp::ShiftLeft:
    case BinaryOp::ShiftRight:
      if (!operator_type.is_integer()) {
        diagnostics_.error(diag::kTypeMismatch, assignment.location(),
                           "operator '" + string(binary_op_spelling(assignment.op())) +
                               "=' requires integer operands, found '" + operator_type.to_string() + "'");
      }
      break;
    case BinaryOp::Add:
    case BinaryOp::Subtract:
    case BinaryOp::Multiply:
    case BinaryOp::Divide:
    case BinaryOp::Exponentiate:
      if (!operator_type.is_numeric()) {
        diagnostics_.error(diag::kTypeMismatch, assignment.location(),
                           "operator '" + string(binary_op_spelling(assignment.op())) +
                               "=' requires numeric operands, found '" + operator_type.to_string() + "'");
      }
      break;
    default:
      break;
  }
}

TypeChecker::NullFacts TypeChecker::null_facts_for(const Expr& expr,
                                                    bool truth) const {
  NullFacts facts;
  if (expr.kind() == Expr::Kind::Unary) {
    const auto& unary = static_cast<const UnaryExpr&>(expr);
    if (unary.op() == UnaryOp::LogicalNot)
      return null_facts_for(unary.operand(), !truth);
    return facts;
  }
  if (expr.kind() != Expr::Kind::Binary) return facts;

  const auto& binary = static_cast<const BinaryExpr&>(expr);
  const auto unite = [](NullFacts result, const NullFacts& other) {
    result.nonnull.insert(other.nonnull.begin(), other.nonnull.end());
    result.null.insert(other.null.begin(), other.null.end());
    return result;
  };
  const auto intersect = [](const NullFacts& lhs, const NullFacts& rhs) {
    NullFacts result;
    for (const auto& name : lhs.nonnull)
      if (rhs.nonnull.count(name)) result.nonnull.insert(name);
    for (const auto& name : lhs.null)
      if (rhs.null.count(name)) result.null.insert(name);
    return result;
  };

  if (binary.op() == BinaryOp::LogicalAnd) {
    if (truth)
      return unite(null_facts_for(binary.lhs(), true),
                   null_facts_for(binary.rhs(), true));
    // False means the lhs was false, or the lhs was true and the rhs was
    // false. Only facts common to both execution paths are guaranteed.
    const NullFacts lhs_false = null_facts_for(binary.lhs(), false);
    const NullFacts rhs_path = unite(null_facts_for(binary.lhs(), true),
                                     null_facts_for(binary.rhs(), false));
    return intersect(lhs_false, rhs_path);
  }
  if (binary.op() == BinaryOp::LogicalOr) {
    if (!truth)
      return unite(null_facts_for(binary.lhs(), false),
                   null_facts_for(binary.rhs(), false));
    // True means the lhs was true, or the lhs was false and the rhs was true.
    const NullFacts lhs_true = null_facts_for(binary.lhs(), true);
    const NullFacts rhs_path = unite(null_facts_for(binary.lhs(), false),
                                     null_facts_for(binary.rhs(), true));
    return intersect(lhs_true, rhs_path);
  }
  if (binary.op() != BinaryOp::Equal && binary.op() != BinaryOp::NotEqual)
    return facts;

  const Expr* on_left = &binary.lhs();
  const Expr* on_right = &binary.rhs();
  if (is_null_pointer_literal(*on_left)) std::swap(on_left, on_right);
  if (!is_null_pointer_literal(*on_right) ||
      on_left->kind() != Expr::Kind::Name)
    return facts;

  const std::string& name = static_cast<const NameExpr&>(*on_left).name();
  const bool nonnull =
      binary.op() == BinaryOp::NotEqual ? truth : !truth;
  if (nonnull) facts.nonnull.insert(name);
  else facts.null.insert(name);
  return facts;
}

void TypeChecker::apply_null_facts(const NullFacts& facts) {
  for (const auto& name : facts.null) {
    nonnull_proven_.erase(name);
    symbols_.set_definitely_null(name, true);
  }
  for (const auto& name : facts.nonnull) {
    nonnull_proven_.insert(name);
    symbols_.set_definitely_null(name, false);
    symbols_.refine_conditional_borrow(name);
  }
}

void TypeChecker::check_if(IfStmt& statement) {
  const Type cond_type = check_expression(const_cast<Expr&>(statement.condition()));
  if (cond_type.is_valid() && !cond_type.is_bool()) {
    diagnostics_.error(diag::kTypeMismatch, statement.condition().location(),
                       "'if' condition must be 'bool', not '" + cond_type.to_string() + "'");
  }
  // Flow-sensitive narrowing follows the true/false and short-circuit paths of
  // the whole condition. A fact is retained only if it holds on every execution
  // path that reaches the selected branch.
  const NullFacts then_facts = null_facts_for(statement.condition(), true);
  const NullFacts else_facts = null_facts_for(statement.condition(), false);
  const std::unordered_set<std::string> incoming_proven = nonnull_proven_;
  const SymbolTable incoming = symbols_;
  // `if (value is Option.Some(Config conf))` proves the payload exists on the true
  // edge only. The binding lives in a scope of its own, so it can shadow an outer
  // name, and the restore below removes it before the else branch is checked.
  if (statement.condition().kind() == Expr::Kind::Is) {
    const auto& test = static_cast<const IsExpr&>(statement.condition());
    if (!test.bindings().empty()) symbols_.push_scope();
    for (const SwitchPatternBinding& binding : test.bindings()) {
      if (binding.name == "_" || !binding.type.is_valid()) continue;
      Symbol symbol{binding.name, binding.type, BindingKind::Let, binding.location};
      symbols_.declare(std::move(symbol));
    }
  }
  apply_null_facts(then_facts);
  check_block(const_cast<BlockStmt&>(statement.then_branch()));
  const std::unordered_set<std::string> then_proven = nonnull_proven_;
  const SymbolTable then_state = symbols_;
  symbols_ = incoming;
  nonnull_proven_ = incoming_proven;
  apply_null_facts(else_facts);
  if (statement.has_else()) {
    check_statement(const_cast<Stmt&>(*statement.else_branch()));
  }
  const std::unordered_set<std::string> else_proven = nonnull_proven_;
  const SymbolTable else_state = symbols_;
  const bool then_falls_through = block_falls_through(statement.then_branch());
  const bool else_falls_through = statement.has_else()
      ? statement_can_fall_through(*statement.else_branch()) : true;
  if (then_falls_through && else_falls_through) {
    symbols_ = incoming;
    symbols_.merge_conditional_ownership(then_state, else_state);
  } else if (then_falls_through) {
    symbols_ = then_state;
  } else if (else_falls_through) {
    symbols_ = else_state;
  } else {
    symbols_ = incoming;
  }
  nonnull_proven_ = incoming_proven;
  if (!(then_falls_through && else_falls_through)) {
    if (then_falls_through) nonnull_proven_ = then_proven;
    else if (else_falls_through) nonnull_proven_ = else_proven;
  }
}

void TypeChecker::check_while(WhileStmt& statement) {
  const SymbolTable before_condition = symbols_;
  const Type cond_type = check_expression(const_cast<Expr&>(statement.condition()));
  if (cond_type.is_valid() && !cond_type.is_bool()) {
    diagnostics_.error(diag::kTypeMismatch, statement.condition().location(),
                       "'while' condition must be 'bool', not '" + cond_type.to_string() + "'");
  }
  const SymbolTable condition_state = symbols_;
  loop_break_states_.emplace_back();
  loop_continue_states_.emplace_back();
  loop_deferred_scope_depths_.push_back(deferred_calls_.size());
  ++loop_depth_;
  check_block(const_cast<BlockStmt&>(statement.body()));
  --loop_depth_;
  std::vector<SymbolTable> break_states = std::move(loop_break_states_.back());
  loop_break_states_.pop_back();
  std::vector<SymbolTable> continue_states = std::move(loop_continue_states_.back());
  loop_continue_states_.pop_back();
  loop_deferred_scope_depths_.pop_back();
  const SymbolTable body_state = symbols_;
  const bool body_falls_through = block_falls_through(statement.body());
  if (body_falls_through) {
    for (const string& name : condition_state.owners_moved_since(before_condition))
      diagnostics_.error(diag::kTypeMismatch, statement.condition().location(),
                         "owner '" + name +
                             "' cannot be consumed by a loop condition that can repeat");
    for (const string& name : body_state.owners_moved_since(condition_state))
      diagnostics_.error(diag::kTypeMismatch, statement.body().location(),
                       "owner '" + name +
                           "' cannot remain moved at a loop back-edge; reinitialize it before the next iteration");
  }
  for (const SymbolTable& continue_state : continue_states) {
    for (const string& name : continue_state.owners_moved_since(condition_state))
      diagnostics_.error(diag::kTypeMismatch, statement.location(),
                         "owner '" + name +
                             "' cannot remain moved at a loop back-edge; reinitialize it before the next iteration");
  }
  symbols_ = condition_state;
  if (body_falls_through)
    symbols_.merge_conditional_ownership(body_state, condition_state);
  for (const SymbolTable& continue_state : continue_states) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, continue_state);
  }
  for (const SymbolTable& break_state : break_states) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, break_state);
  }
}

// `do { ... } while (cond);` runs its body before the condition is read, so the
// body is checked first and the condition is checked on the state the body and
// every `continue` leave behind.
void TypeChecker::check_do_while(DoWhileStmt& statement) {
  const SymbolTable before_body = symbols_;
  loop_break_states_.emplace_back();
  loop_continue_states_.emplace_back();
  loop_deferred_scope_depths_.push_back(deferred_calls_.size());
  ++loop_depth_;
  check_block(const_cast<BlockStmt&>(statement.body()));
  --loop_depth_;
  std::vector<SymbolTable> break_states = std::move(loop_break_states_.back());
  loop_break_states_.pop_back();
  std::vector<SymbolTable> continue_states = std::move(loop_continue_states_.back());
  loop_continue_states_.pop_back();
  loop_deferred_scope_depths_.pop_back();

  for (const SymbolTable& continue_state : continue_states) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, continue_state);
  }
  const SymbolTable before_condition = symbols_;
  const Type cond_type = check_expression(const_cast<Expr&>(statement.condition()));
  if (cond_type.is_valid() && !cond_type.is_bool()) {
    diagnostics_.error(diag::kTypeMismatch, statement.condition().location(),
                       "'do ... while' condition must be 'bool', not '" +
                           cond_type.to_string() + "'");
  }
  const SymbolTable condition_state = symbols_;

  // The condition decides whether the body runs again, so an owner the body moved
  // and did not reinitialize cannot cross the back edge.
  for (const string& name : condition_state.owners_moved_since(before_body))
    diagnostics_.error(diag::kTypeMismatch, statement.body().location(),
                       "owner '" + name +
                           "' cannot remain moved at a loop back-edge; reinitialize it "
                           "before the next iteration");

  // On the way out the body has run at least once, so the state after the
  // condition is the state after the loop; a `break` leaves earlier and then
  // merges like any other exit.
  symbols_ = condition_state;
  for (const SymbolTable& break_state : break_states) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, break_state);
  }
}

void TypeChecker::check_label(LabelStmt& statement) {
  if (statement.body()) check_statement(const_cast<Stmt&>(*statement.body()));
}

void TypeChecker::check_goto(GotoStmt& statement) {
  // A jump may not enter or leave an attempt: the block's routing state and its
  // initialized locals are only valid along the paths the block itself builds.
  if (!attempt_group_labels_.empty()) {
    if (attempt_group_labels_.back().count(statement.label()) == 0) {
      diagnostics_.error(diag::kInvalidGoto, statement.location(),
                         "'goto " + statement.label() +
                             "' cannot leave an attempt block");
    } else {
      // A jump within the block would still skip the routing the block builds, so
      // the only accepted form is a jump that never crosses the boundary, and there
      // is none inside a group today.
      diagnostics_.error(diag::kInvalidGoto, statement.location(),
                         "'goto' inside an attempt block is not supported; use "
                         "'resolve', 'fallback' or a nested block");
    }
    return;
  }
  if (attempt_group_labels_.empty() &&
      labels_inside_groups_.count(statement.label()) != 0) {
    diagnostics_.error(diag::kInvalidGoto, statement.location(),
                       "'goto " + statement.label() +
                           "' cannot enter an attempt block");
    return;
  }
  for (const std::string& label : function_labels_) {
    if (label == statement.label()) return;
  }
  diagnostics_.error(diag::kInvalidGoto, statement.location(),
                     "goto target '" + statement.label() +
                         "' is not a label in this function");
}

void TypeChecker::collect_function_labels(const Stmt& statement) {
  switch (statement.kind()) {
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      for (const std::string& seen : function_labels_) {
        if (seen != label.name()) continue;
        diagnostics_.error(diag::kDuplicateName, label.location(),
                           "label '" + label.name() +
                               "' is already declared in this function");
        break;
      }
      function_labels_.push_back(label.name());
      if (label.body()) collect_function_labels(*label.body());
      return;
    }
    case Stmt::Kind::Block: {
      const auto& block = static_cast<const BlockStmt&>(statement);
      for (const StmtPtr& child : block.statements()) collect_function_labels(*child);
      return;
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(statement);
      collect_function_labels(branch.then_branch());
      if (branch.else_branch()) collect_function_labels(*branch.else_branch());
      return;
    }
    case Stmt::Kind::While:
      collect_function_labels(static_cast<const WhileStmt&>(statement).body());
      return;
    case Stmt::Kind::DoWhile:
      collect_function_labels(static_cast<const DoWhileStmt&>(statement).body());
      return;
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(statement);
      if (loop.has_initializer()) collect_function_labels(*loop.initializer());
      if (loop.has_step()) collect_function_labels(*loop.step());
      collect_function_labels(loop.body());
      return;
    }
    case Stmt::Kind::ForIn:
      collect_function_labels(static_cast<const ForInStmt&>(statement).body());
      return;
    case Stmt::Kind::TaskScope:
      collect_function_labels(static_cast<const TaskScopeStmt&>(statement).body());
      return;
    case Stmt::Kind::StreamFor:
      collect_function_labels(static_cast<const StreamForStmt&>(statement).body());
      return;
    case Stmt::Kind::Timeout:
      collect_function_labels(static_cast<const TimeoutStmt&>(statement).body());
      return;
    case Stmt::Kind::Switch: {
      const auto& selector = static_cast<const SwitchStmt&>(statement);
      for (const SwitchCase& arm : selector.cases()) {
        if (arm.body) collect_function_labels(*arm.body);
      }
      return;
    }
    default:
      return;
  }
}

// A `goto` that jumps forward over a declaration would reach the label with a
// binding that was never initialized. The label is in the same block, so the
// statements between the jump and the label are exactly the ones it skips.
void TypeChecker::check_jump_initializations(const BlockStmt& block) {
  const std::vector<StmtPtr>& statements = block.statements();
  const auto unwrap = [](const Stmt* statement) {
    while (statement && statement->kind() == Stmt::Kind::Label)
      statement = static_cast<const LabelStmt&>(*statement).body();
    return statement;
  };
  const auto labels_at = [&](const Stmt& statement) {
    std::vector<std::string> names;
    const Stmt* current = &statement;
    while (current && current->kind() == Stmt::Kind::Label) {
      const auto& label = static_cast<const LabelStmt&>(*current);
      names.push_back(label.name());
      current = label.body();
    }
    return names;
  };

  for (std::size_t index = 0; index < statements.size(); ++index) {
    if (statements[index]->kind() != Stmt::Kind::Goto) continue;
    const auto& jump = static_cast<const GotoStmt&>(*statements[index]);
    for (std::size_t target = index + 1; target < statements.size(); ++target) {
      const std::vector<std::string> names = labels_at(*statements[target]);
      bool matches = false;
      for (const std::string& name : names) {
        if (name == jump.label()) matches = true;
      }
      if (!matches) continue;
      for (std::size_t skipped = index + 1; skipped < target; ++skipped) {
        const Stmt* inner = unwrap(statements[skipped].get());
        if (!inner) continue;
        std::string declared;
        if (inner->kind() == Stmt::Kind::VariableDeclaration) {
          declared = static_cast<const VariableDeclarationStmt&>(*inner).name();
        } else if (inner->kind() == Stmt::Kind::Destructuring) {
          declared = "a destructured binding";
        }
        if (declared.empty()) continue;
        diagnostics_.error(
            diag::kInvalidGoto, jump.location(),
            "goto '" + jump.label() + "' jumps over the initialization of '" +
                declared + "'");
      }
      break;
    }
  }
}

void TypeChecker::check_for(ForStmt& statement) {
  symbols_.push_scope();
  if (statement.has_initializer()) {
    check_statement(const_cast<Stmt&>(*statement.initializer()));
  }
  const SymbolTable before_condition = symbols_;
  if (statement.has_condition()) {
    const Type cond_type = check_expression(const_cast<Expr&>(*statement.condition()));
    if (cond_type.is_valid() && !cond_type.is_bool()) {
      diagnostics_.error(diag::kTypeMismatch, statement.condition()->location(),
                         "'for' condition must be 'bool', not '" + cond_type.to_string() + "'");
    }
  }
  const SymbolTable condition_state = symbols_;
  loop_break_states_.emplace_back();
  loop_continue_states_.emplace_back();
  loop_deferred_scope_depths_.push_back(deferred_calls_.size());
  ++loop_depth_;
  check_block(const_cast<BlockStmt&>(statement.body()));
  --loop_depth_;
  std::vector<SymbolTable> continue_states = std::move(loop_continue_states_.back());
  loop_continue_states_.back().clear();
  const SymbolTable body_state = symbols_;
  const bool body_falls_through = block_falls_through(statement.body());
  const bool has_iteration_path = body_falls_through || !continue_states.empty();
  symbols_ = body_falls_through ? body_state :
      continue_states.empty() ? condition_state : continue_states.front();
  for (size_t index = body_falls_through ? 0 : 1;
       index < continue_states.size(); ++index) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, continue_states[index]);
  }
  if (statement.has_step()) {
    check_statement(const_cast<Stmt&>(*statement.step()));
  }
  const SymbolTable loop_back_state = symbols_;
  const bool step_falls_through = !statement.has_step() ||
      statement_can_fall_through(*statement.step());
  if (has_iteration_path && step_falls_through) {
    for (const string& name : condition_state.owners_moved_since(before_condition))
      diagnostics_.error(diag::kTypeMismatch, statement.condition()->location(),
                         "owner '" + name +
                             "' cannot be consumed by a loop condition that can repeat");
    for (const string& name : loop_back_state.owners_moved_since(condition_state))
      diagnostics_.error(diag::kTypeMismatch, statement.location(),
                         "owner '" + name +
                             "' cannot remain moved at a loop back-edge; reinitialize it before the next iteration");
    symbols_ = condition_state;
    symbols_.merge_conditional_ownership(loop_back_state, condition_state);
  } else {
    symbols_ = condition_state;
  }
  std::vector<SymbolTable> break_states = std::move(loop_break_states_.back());
  loop_break_states_.pop_back();
  std::vector<SymbolTable> step_continue_states =
      std::move(loop_continue_states_.back());
  loop_continue_states_.pop_back();
  loop_deferred_scope_depths_.pop_back();
  for (const SymbolTable& continue_state : step_continue_states) {
    for (const string& name : continue_state.owners_moved_since(condition_state))
      diagnostics_.error(diag::kTypeMismatch, statement.location(),
                         "owner '" + name +
                             "' cannot remain moved at a loop back-edge; reinitialize it before the next iteration");
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, continue_state);
  }
  for (const SymbolTable& break_state : break_states) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, break_state);
  }
  symbols_.pop_scope();
}

void TypeChecker::check_task_scope(TaskScopeStmt& statement) {
  check_block(*statement.body_ref());
}

void TypeChecker::check_stream_for(StreamForStmt& statement) {
  // The asynchronous desugaring replaces every `await for` of an async
  // function, so a surviving node is outside one.
  diagnostics_.error(diag::kInvalidAwait, statement.location(),
                     "'await for' is only available inside an async function");
  check_block(*statement.body_ref());
}

void TypeChecker::check_timeout(TimeoutStmt& statement) {
  const Type duration = check_expression(*statement.duration_ref());
  if (duration.is_valid() && !duration.is_integer()) {
    diagnostics_.error(
        diag::kTypeMismatch, statement.duration().location(),
        "'with_timeout' expects an integer number of milliseconds, found '" +
            duration.to_string() + "'");
  }
  check_block(*statement.body_ref());
}

void TypeChecker::check_for_in(ForInStmt& statement) {
  const Type container_type = check_expression(const_cast<Expr&>(statement.container()));
  Type element_type = Type::error();
  if (container_type.is_valid()) {
    if (!container_type.is_array() && !container_type.is_dynamic_array() &&
        !container_type.is_owned_array() && !container_type.is_array_view()) {
      diagnostics_.error(
          diag::kTypeMismatch, statement.container().location(),
          "'for ... in' requires an array, dynamic_array, or array_view, not '" +
              container_type.to_string() + "'");
    } else {
      if (container_type.is_owned_array()) {
        const Symbol* owner = find_root_symbol(statement.container(), symbols_);
        if (owner && has_live_mutable_access(owner->allocation_id, {})) {
          diagnostics_.error(
              diag::kTypeMismatch, statement.container().location(),
              "cannot read an owned array while a mutable view is live");
        }
      }
      element_type = resolve_aggregate_type(container_type.element_type());
      if (element_type.is_owned_array() || contains_owned_array(element_type) ||
          element_type.is_owned_pointer() || element_type.is_owned_string()) {
        diagnostics_.error(
            diag::kTypeMismatch, statement.container().location(),
            "cannot iterate by value over owned elements of type '" +
                element_type.to_string() + "'");
        element_type = Type::error();
      }
    }
  }
  statement.set_element_type(element_type);

  symbols_.push_scope();
  Symbol item_symbol{statement.item_name(), element_type, BindingKind::Let,
                     statement.item_location()};
  symbols_.declare(std::move(item_symbol));

  const SymbolTable condition_state = symbols_;
  loop_break_states_.emplace_back();
  loop_continue_states_.emplace_back();
  loop_deferred_scope_depths_.push_back(deferred_calls_.size());
  ++loop_depth_;
  check_block(const_cast<BlockStmt&>(statement.body()));
  --loop_depth_;
  std::vector<SymbolTable> break_states = std::move(loop_break_states_.back());
  loop_break_states_.pop_back();
  std::vector<SymbolTable> continue_states = std::move(loop_continue_states_.back());
  loop_continue_states_.pop_back();
  loop_deferred_scope_depths_.pop_back();

  const SymbolTable body_state = symbols_;
  const bool body_falls_through = block_falls_through(statement.body());
  if (body_falls_through) {
    for (const string& name : body_state.owners_moved_since(condition_state))
      diagnostics_.error(
          diag::kTypeMismatch, statement.body().location(),
          "owner '" + name +
              "' cannot remain moved at a loop back-edge; reinitialize it before the next iteration");
  }
  for (const SymbolTable& continue_state : continue_states) {
    for (const string& name : continue_state.owners_moved_since(condition_state))
      diagnostics_.error(
          diag::kTypeMismatch, statement.location(),
          "owner '" + name +
              "' cannot remain moved at a loop back-edge; reinitialize it before the next iteration");
  }
  symbols_ = condition_state;
  if (body_falls_through)
    symbols_.merge_conditional_ownership(body_state, condition_state);
  for (const SymbolTable& continue_state : continue_states) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, continue_state);
  }
  for (const SymbolTable& break_state : break_states) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, break_state);
  }
  symbols_.pop_scope();
}

namespace {

const Pattern kWildcardCoveragePattern(PatternKind::Wildcard, SourceLocation{});

// A binding with a subpattern tests exactly what its subpattern tests; a
// binding with no subpattern (or `_`) is a wildcard for coverage purposes.
const Pattern* coverage_unwrap(const Pattern* pattern) {
  while (pattern != nullptr && pattern->kind == PatternKind::Binding &&
         pattern->subpattern) {
    pattern = pattern->subpattern.get();
  }
  if (pattern != nullptr && pattern->kind == PatternKind::Rest)
    return &kWildcardCoveragePattern;
  return pattern;
}

bool coverage_is_wildcard(const Pattern* pattern) {
  const Pattern* view = coverage_unwrap(pattern);
  return view == nullptr || view->kind == PatternKind::Wildcard ||
         view->kind == PatternKind::Binding;
}

void coverage_alternatives(const Pattern* pattern,
                           std::vector<const Pattern*>& out) {
  const Pattern* view = coverage_unwrap(pattern);
  if (view == nullptr) {
    out.push_back(&kWildcardCoveragePattern);
    return;
  }
  if (view->kind == PatternKind::Or) {
    const std::size_t before = out.size();
    for (const auto& element : view->elements) {
      if (element) coverage_alternatives(element.get(), out);
    }
    if (out.size() == before) out.push_back(&kWildcardCoveragePattern);
    return;
  }
  out.push_back(view);
}

std::string coverage_key_of(const Pattern& pattern) {
  switch (pattern.kind) {
    case PatternKind::Literal:
    case PatternKind::Range:
    case PatternKind::Variant:
      if (!pattern.label_key.empty()) return pattern.label_key;
      if (pattern.kind == PatternKind::Variant && pattern.resolved_adt_tag >= 0)
        return "t" + std::to_string(pattern.resolved_adt_tag);
      return {};
    case PatternKind::Struct:
    case PatternKind::Tuple:
    case PatternKind::Array:
      // Single-constructor aggregates: every pattern of this shape selects the
      // one constructor its column type has.
      return {};
    default:
      return {};
  }
}

std::vector<const Pattern*> coverage_children(const Pattern& pattern,
                                              const Type& column_type) {
  std::vector<const Pattern*> children;
  switch (pattern.kind) {
    case PatternKind::Variant:
    case PatternKind::Tuple:
      for (const auto& element : pattern.elements)
        children.push_back(element ? element.get() : &kWildcardCoveragePattern);
      return children;
    case PatternKind::Struct: {
      const auto& fields = column_type.struct_fields();
      children.assign(fields.size(), &kWildcardCoveragePattern);
      for (const PatternField& field : pattern.fields) {
        if (field.field_index < 0 ||
            static_cast<std::size_t>(field.field_index) >= fields.size())
          continue;
        if (field.pattern) children[field.field_index] = field.pattern.get();
      }
      return children;
    }
    case PatternKind::Array: {
      const std::size_t length = column_type.array_length();
      children.assign(length, &kWildcardCoveragePattern);
      const std::size_t total = pattern.elements.size();
      if (!pattern.has_rest) {
        for (std::size_t i = 0; i < total && i < length; ++i) {
          if (pattern.elements[i])
            children[i] = pattern.elements[i].get();
        }
        return children;
      }
      const std::size_t rest_index = pattern.rest_index;
      const std::size_t after =
          total > rest_index + 1 ? total - (rest_index + 1) : 0;
      for (std::size_t i = 0; i < total; ++i) {
        const auto& element = pattern.elements[i];
        if (!element || element->kind == PatternKind::Rest) continue;
        std::size_t target = 0;
        if (i < rest_index) {
          target = i;
        } else {
          const std::size_t offset = i - rest_index - 1;
          if (after == 0 || length < after) continue;
          target = length - after + offset;
        }
        if (target < length) children[target] = element.get();
      }
      return children;
    }
    default:
      return children;
  }
}

bool coverage_signature(
    const Type& column_type,
    const std::function<const EnumInfo*(const std::string&)>& lookup_enum,
    const std::function<const AdtInfo*(const std::string&)>& lookup_adt,
    std::vector<std::pair<std::string, std::vector<Type>>>& ctors) {
  ctors.clear();
  if (column_type.is_bool()) {
    ctors.push_back({"b1", {}});
    ctors.push_back({"b0", {}});
    return true;
  }
  if (column_type.is_enum()) {
    const EnumInfo* info = lookup_enum(column_type.enum_name());
    if (info == nullptr) return false;
    for (const auto& variant : info->variants)
      ctors.push_back({"e" + info->name + "." + variant.first, {}});
    return true;
  }
  if (column_type.is_adt()) {
    const AdtInfo* info = lookup_adt(column_type.adt_name());
    if (info != nullptr) {
      for (const AdtVariant& variant : info->variants)
        ctors.push_back(
            {"e" + info->name + "." + variant.name, variant.payload_types});
    } else {
      for (const AdtVariant& variant : column_type.adt_variants())
        ctors.push_back({"e" + column_type.adt_name() + "." + variant.name,
                         variant.payload_types});
    }
    return true;
  }
  if (column_type.is_struct()) {
    std::vector<Type> fields;
    for (const auto& field : column_type.struct_fields())
      fields.push_back(field.second);
    ctors.push_back({"", std::move(fields)});
    return true;
  }
  if (column_type.is_tuple()) {
    ctors.push_back({"", column_type.tuple_elements()});
    return true;
  }
  if (column_type.is_array()) {
    std::vector<Type> elements(column_type.array_length(),
                               column_type.element_type());
    ctors.push_back({"", std::move(elements)});
    return true;
  }
  return false;
}

std::vector<Type> coverage_head_child_types(
    const Pattern& head, const Type& column_type,
    const std::function<const AdtInfo*(const std::string&)>& lookup_adt) {
  std::vector<Type> types;
  if (head.kind == PatternKind::Variant) {
    if (!column_type.is_adt()) return types;
    const AdtInfo* info = lookup_adt(column_type.adt_name());
    if (info != nullptr) {
      for (const AdtVariant& variant : info->variants) {
        if (variant.tag == head.resolved_adt_tag ||
            variant.name == head.pattern_variant_name) {
          return variant.payload_types;
        }
      }
    }
    for (const AdtVariant& variant : column_type.adt_variants()) {
      if (variant.tag == head.resolved_adt_tag ||
          variant.name == head.pattern_variant_name) {
        return variant.payload_types;
      }
    }
    return types;
  }
  if (head.kind == PatternKind::Struct) {
    for (const auto& field : column_type.struct_fields())
      types.push_back(field.second);
    return types;
  }
  if (head.kind == PatternKind::Tuple) return column_type.tuple_elements();
  if (head.kind == PatternKind::Array) {
    types.assign(column_type.array_length(), column_type.element_type());
    return types;
  }
  return types;
}

using CoverageMatrix = std::vector<std::vector<const Pattern*>>;

CoverageMatrix coverage_specialize(const CoverageMatrix& matrix,
                                   const Type& column_type,
                                   const std::string& target_key,
                                   std::size_t arity) {
  CoverageMatrix out;
  for (const auto& row : matrix) {
    if (row.empty()) continue;
    std::vector<const Pattern*> alternatives;
    coverage_alternatives(row[0], alternatives);
    for (const Pattern* alternative : alternatives) {
      if (coverage_is_wildcard(alternative)) {
        std::vector<const Pattern*> new_row(arity,
                                            &kWildcardCoveragePattern);
        new_row.insert(new_row.end(), row.begin() + 1, row.end());
        out.push_back(std::move(new_row));
        continue;
      }
      if (coverage_key_of(*alternative) != target_key) continue;
      std::vector<const Pattern*> children =
          coverage_children(*alternative, column_type);
      if (children.size() != arity) continue;
      std::vector<const Pattern*> new_row = std::move(children);
      new_row.insert(new_row.end(), row.begin() + 1, row.end());
      out.push_back(std::move(new_row));
    }
  }
  return out;
}

bool coverage_useful_impl(
    const CoverageMatrix& matrix,
    const std::vector<const Pattern*>& query,
    const std::vector<Type>& columns,
    const std::function<const EnumInfo*(const std::string&)>& lookup_enum,
    const std::function<const AdtInfo*(const std::string&)>& lookup_adt,
    int& budget) {
  if (budget <= 0) return true;
  --budget;
  if (query.empty()) return matrix.empty();
  if (columns.empty()) return true;

  std::vector<const Pattern*> query_alternatives;
  coverage_alternatives(query[0], query_alternatives);
  if (query_alternatives.size() > 1) {
    for (const Pattern* alternative : query_alternatives) {
      std::vector<const Pattern*> branch = query;
      branch[0] = alternative;
      if (coverage_useful_impl(matrix, branch, columns, lookup_enum,
                               lookup_adt, budget))
        return true;
    }
    return false;
  }
  const Pattern* head = query_alternatives[0];
  const Type& column_type = columns[0];
  std::vector<const Pattern*> rest_query(query.begin() + 1, query.end());
  std::vector<Type> rest_columns(columns.begin() + 1, columns.end());

  if (coverage_is_wildcard(head)) {
    std::vector<std::pair<std::string, std::vector<Type>>> ctors;
    if (coverage_signature(column_type, lookup_enum, lookup_adt, ctors)) {
      for (const auto& ctor : ctors) {
        std::vector<const Pattern*> sub_query(ctor.second.size(),
                                              &kWildcardCoveragePattern);
        sub_query.insert(sub_query.end(), rest_query.begin(),
                         rest_query.end());
        std::vector<Type> sub_columns = ctor.second;
        sub_columns.insert(sub_columns.end(), rest_columns.begin(),
                           rest_columns.end());
        CoverageMatrix sub_matrix =
            coverage_specialize(matrix, column_type, ctor.first,
                                ctor.second.size());
        if (coverage_useful_impl(sub_matrix, sub_query, sub_columns,
                                 lookup_enum, lookup_adt, budget))
          return true;
      }
      return false;
    }
    // An open value set has no finite constructor list: only a wildcard row
    // covers every value of this column.
    CoverageMatrix wildcard_rows;
    for (const auto& row : matrix) {
      if (row.empty()) continue;
      std::vector<const Pattern*> alternatives;
      coverage_alternatives(row[0], alternatives);
      bool has_wildcard = false;
      for (const Pattern* alternative : alternatives) {
        if (coverage_is_wildcard(alternative)) {
          has_wildcard = true;
          break;
        }
      }
      if (!has_wildcard) continue;
      wildcard_rows.emplace_back(row.begin() + 1, row.end());
    }
    return coverage_useful_impl(wildcard_rows, rest_query, rest_columns,
                                lookup_enum, lookup_adt, budget);
  }

  const std::string key = coverage_key_of(*head);
  std::vector<Type> child_types =
      coverage_head_child_types(*head, column_type, lookup_adt);
  const std::size_t arity = child_types.size();
  std::vector<const Pattern*> children = coverage_children(*head, column_type);
  if (children.size() > arity) children.resize(arity);
  while (children.size() < arity)
    children.push_back(&kWildcardCoveragePattern);
  std::vector<const Pattern*> sub_query = std::move(children);
  sub_query.insert(sub_query.end(), rest_query.begin(), rest_query.end());
  std::vector<Type> sub_columns = std::move(child_types);
  sub_columns.insert(sub_columns.end(), rest_columns.begin(),
                     rest_columns.end());
  CoverageMatrix sub_matrix =
      coverage_specialize(matrix, column_type, key, arity);
  return coverage_useful_impl(sub_matrix, sub_query, sub_columns, lookup_enum,
                              lookup_adt, budget);
}

std::string pattern_bare_name(const std::string& name) {
  const std::size_t open = name.find('<');
  const std::string base = open == std::string::npos ? name : name.substr(0, open);
  const std::size_t dot = base.rfind('.');
  return dot == std::string::npos ? base : base.substr(dot + 1);
}

void collect_pattern_binding_info(const Pattern& pattern,
                                  std::vector<const PatternBinding*>& out) {
  switch (pattern.kind) {
    case PatternKind::Binding:
      out.push_back(&pattern.binding);
      if (pattern.subpattern)
        collect_pattern_binding_info(*pattern.subpattern, out);
      break;
    case PatternKind::Variant:
    case PatternKind::Tuple:
    case PatternKind::Array:
    case PatternKind::Or:
      for (const auto& element : pattern.elements)
        if (element) collect_pattern_binding_info(*element, out);
      break;
    case PatternKind::Struct:
      for (const PatternField& field : pattern.fields)
        if (field.pattern) collect_pattern_binding_info(*field.pattern, out);
      break;
    default:
      break;
  }
}

bool pattern_contains_binding(const Pattern& pattern) {
  std::vector<const PatternBinding*> bindings;
  collect_pattern_binding_info(pattern, bindings);
  return !bindings.empty();
}

bool pattern_is_plain_wildcard(const Pattern& pattern) {
  return pattern.kind == PatternKind::Wildcard;
}

std::string pattern_float_key(double value) {
  // Normalize both zeroes to one key so `0.0` and `-0.0` are the same label,
  // and print with enough digits that every distinct double stays distinct.
  if (value == 0.0) value = 0.0;
  std::ostringstream out;
  out << std::setprecision(17) << value;
  return out.str();
}

bool pattern_is_refutable(const Pattern& pattern) {
  switch (pattern.kind) {
    case PatternKind::Literal:
    case PatternKind::Range:
    case PatternKind::Variant:
    case PatternKind::Or:
      return true;
    case PatternKind::Binding:
      return pattern.subpattern && pattern_is_refutable(*pattern.subpattern);
    case PatternKind::Struct:
      for (const PatternField& field : pattern.fields) {
        if (field.pattern && pattern_is_refutable(*field.pattern)) return true;
      }
      return false;
    case PatternKind::Tuple:
    case PatternKind::Array:
      for (const auto& element : pattern.elements) {
        if (!element || element->kind == PatternKind::Rest) continue;
        if (pattern_is_refutable(*element)) return true;
      }
      return false;
    case PatternKind::Wildcard:
    case PatternKind::Rest:
      return false;
  }
  return false;
}

// Every payload position of a variant pattern is irrefutable, so the pattern
// selects the variant alone and nothing about its payload.
bool pattern_variant_payload_irrefutable(const Pattern& pattern) {
  for (const auto& element : pattern.elements) {
    if (!element || element->kind == PatternKind::Rest) continue;
    const Pattern* view = element.get();
    while (view->kind == PatternKind::Binding && view->subpattern)
      view = view->subpattern.get();
    if (view->kind == PatternKind::Wildcard || view->kind == PatternKind::Binding)
      continue;
    if (view->kind == PatternKind::Struct || view->kind == PatternKind::Tuple ||
        view->kind == PatternKind::Array) {
      if (pattern_is_refutable(*view)) return false;
      continue;
    }
    return false;
  }
  return true;
}

std::string pattern_top_level_key(const Pattern& pattern) {
  const Pattern* view = coverage_unwrap(&pattern);
  if (view == nullptr) return {};
  if (view->kind == PatternKind::Literal || view->kind == PatternKind::Range ||
      view->kind == PatternKind::Variant)
    return coverage_key_of(*view);
  return {};
}

void pattern_top_level_keys(const Pattern& pattern,
                            std::vector<std::string>& out) {
  std::vector<const Pattern*> alternatives;
  coverage_alternatives(&pattern, alternatives);
  for (const Pattern* alternative : alternatives) {
    if (alternative == nullptr) continue;
    if (alternative->kind == PatternKind::Literal ||
        alternative->kind == PatternKind::Range ||
        alternative->kind == PatternKind::Variant) {
      std::string key = coverage_key_of(*alternative);
      if (!key.empty()) out.push_back(std::move(key));
    }
  }
}

}  // namespace

bool TypeChecker::coverage_useful(
    const std::vector<std::vector<const Pattern*>>& matrix,
    const std::vector<const Pattern*>& query,
    const std::vector<Type>& columns) {
  int budget = 200000;
  return coverage_useful_impl(
      matrix, query, columns,
      [this](const std::string& name) { return find_enum(name); },
      [this](const std::string& name) { return find_adt(name); }, budget);
}

bool TypeChecker::pattern_is_useful(const Pattern& pattern,
                                    const std::vector<const Pattern*>& previous,
                                    const Type& subject_type) {
  std::vector<std::vector<const Pattern*>> matrix;
  matrix.reserve(previous.size());
  for (const Pattern* p : previous)
    if (p != nullptr) matrix.push_back({p});
  std::vector<const Pattern*> query{&pattern};
  std::vector<Type> columns{subject_type};
  return coverage_useful(matrix, query, columns);
}

bool TypeChecker::patterns_are_exhaustive(
    const std::vector<const Pattern*>& patterns, const Type& subject_type) {
  std::vector<std::vector<const Pattern*>> matrix;
  matrix.reserve(patterns.size());
  for (const Pattern* p : patterns)
    if (p != nullptr) matrix.push_back({p});
  std::vector<const Pattern*> query{&kWildcardCoveragePattern};
  std::vector<Type> columns{subject_type};
  return !coverage_useful(matrix, query, columns);
}

void TypeChecker::declare_pattern_bindings_as_error(
    Pattern& pattern, PatternCheckContext& context) {
  switch (pattern.kind) {
    case PatternKind::Binding:
      if (!pattern.binding.name.empty()) {
        pattern.binding.type = Type::error();
        pattern.binding.cleanup_callee.clear();
        context.names.insert(pattern.binding.name);
        if (context.bindings != nullptr) {
          context.bindings->push_back(Symbol{pattern.binding.name, Type::error(),
                                             context.binding_kind,
                                             pattern.binding.location});
        }
      }
      if (pattern.subpattern)
        declare_pattern_bindings_as_error(*pattern.subpattern, context);
      break;
    case PatternKind::Variant:
    case PatternKind::Tuple:
    case PatternKind::Array:
    case PatternKind::Or:
      for (auto& element : pattern.elements) {
        if (element) declare_pattern_bindings_as_error(*element, context);
      }
      break;
    case PatternKind::Struct:
      for (PatternField& field : pattern.fields) {
        if (field.pattern)
          declare_pattern_bindings_as_error(*field.pattern, context);
      }
      break;
    default:
      break;
  }
}

void TypeChecker::add_pattern_binding(Pattern& pattern, const Type& type,
                                      PatternCheckContext& context,
                                      bool take_ownership) {
  PatternBinding& binding = pattern.binding;
  Type binding_type = type;
  if (binding.has_explicit_type) {
    const Type declared = resolve_aggregate_type(binding.type);
    if (declared.is_valid() && type.is_valid() && declared != type) {
      std::string message;
      if (context.construct == "is") {
        message = "payload binding '" + binding.name + "' is declared as '" +
                  declared.to_string() + "', not '" + type.to_string() + "'";
      } else {
        message = "pattern binding '" + binding.name + "' declared as '" +
                  declared.to_string() + "' does not match payload type '" +
                  type.to_string() + "'";
      }
      diagnostics_.error(diag::kTypeMismatch, binding.location, message);
      context.had_error = true;
    }
    binding.type = declared;
    binding_type = declared;
  } else {
    binding.type = type;
    binding_type = type;
  }
  if (!binding.name.empty()) context.names.insert(binding.name);
  Symbol symbol{binding.name, binding_type, context.binding_kind,
                binding.location};
  if (take_ownership && context.consuming &&
      type_needs_deterministic_drop(binding_type)) {
    symbol.owns_allocation = true;
    symbol.allocation_id = next_allocation_id_++;
    if (binding_type.is_shared_pointer()) {
      symbol.shared_allocation = true;
      symbol.cleanup_callee = "memory.shared_release";
    } else {
      symbol.cleanup_callee = cleanup_for_type(binding_type);
      if (symbol.cleanup_callee.empty() &&
          (binding_type.is_struct() || binding_type.is_tuple() ||
           binding_type.is_array()))
        symbol.cleanup_callee = "aggregate.owned_drop";
    }
    binding.cleanup_callee = symbol.cleanup_callee;
  } else {
    binding.cleanup_callee.clear();
  }
  if (context.bindings != nullptr)
    context.bindings->push_back(std::move(symbol));
}

void TypeChecker::check_pattern(Pattern& pattern, const Type& expected_in,
                                PatternCheckContext& context) {
  Type expected = expected_in;
  if (expected.is_valid() &&
      (expected.is_struct() || expected.is_tuple() || expected.is_array()))
    expected = resolve_aggregate_type(expected);

  if (!expected.is_valid()) {
    context.had_error = true;
    declare_pattern_bindings_as_error(pattern, context);
    return;
  }

  if (context.irrefutable_only && pattern_is_refutable(pattern)) {
    diagnostics_.error(
        diag::kTypeMismatch, pattern.location,
        "destructuring patterns are irrefutable; this pattern can fail to match "
        "its value, so use 'match' or 'if ... is' instead");
    context.had_error = true;
    declare_pattern_bindings_as_error(pattern, context);
    return;
  }

  switch (pattern.kind) {
    case PatternKind::Wildcard:
      pattern.resolved_type = expected;
      return;
    case PatternKind::Rest:
      diagnostics_.error(
          diag::kTypeMismatch, pattern.location,
          "the rest pattern '..' is only allowed inside an array or struct "
          "pattern");
      context.had_error = true;
      return;
    case PatternKind::Literal:
      check_pattern_literal(pattern, expected, context);
      return;
    case PatternKind::Range:
      check_pattern_range(pattern, expected, context);
      return;
    case PatternKind::Variant:
      check_pattern_variant(pattern, expected, context);
      return;
    case PatternKind::Struct:
      check_pattern_struct(pattern, expected, context);
      return;
    case PatternKind::Tuple: {
      if (!expected.is_tuple()) {
        if (context.irrefutable_only) {
          diagnostics_.error(
              diag::kTypeMismatch, pattern.location,
              "cannot destructure a value of type '" + expected.to_string() +
                  "'; only tuples, fixed arrays and structs support "
                  "destructuring");
        } else {
          diagnostics_.error(
              diag::kTypeMismatch, pattern.location,
              "tuple pattern cannot match subject of type '" +
                  expected.to_string() + "'");
        }
        context.had_error = true;
        declare_pattern_bindings_as_error(pattern, context);
        return;
      }
      const auto& elements = expected.tuple_elements();
      if (pattern.elements.size() != elements.size()) {
        if (context.irrefutable_only) {
          diagnostics_.error(
              diag::kDestructuringMismatch, pattern.location,
              "tuple destructuring expects " + to_string(elements.size()) +
                  " variable(s), but " + to_string(pattern.elements.size()) +
                  " were given");
        } else {
          diagnostics_.error(
              diag::kTypeMismatch, pattern.location,
              "tuple pattern has " + to_string(pattern.elements.size()) +
                  " element(s), but subject type '" + expected.to_string() +
                  "' has " + to_string(elements.size()));
        }
        context.had_error = true;
      }
      const size_t count = std::min(pattern.elements.size(), elements.size());
      for (size_t i = 0; i < count; ++i) {
        if (!pattern.elements[i]) continue;
        pattern.elements[i]->resolved_field_index = static_cast<int>(i);
        check_pattern(*pattern.elements[i], elements[i], context);
      }
      for (size_t i = count; i < pattern.elements.size(); ++i) {
        if (pattern.elements[i])
          check_pattern(*pattern.elements[i], Type::error(), context);
      }
      pattern.resolved_type = expected;
      return;
    }
    case PatternKind::Array: {
      if (!expected.is_array()) {
        if (context.irrefutable_only) {
          diagnostics_.error(
              diag::kTypeMismatch, pattern.location,
              "cannot destructure a value of type '" + expected.to_string() +
                  "'; only tuples, fixed arrays and structs support "
                  "destructuring");
        } else {
          diagnostics_.error(
              diag::kTypeMismatch, pattern.location,
              "array pattern cannot match subject of type '" +
                  expected.to_string() + "'");
        }
        context.had_error = true;
        declare_pattern_bindings_as_error(pattern, context);
        return;
      }
      size_t rest_count = 0;
      for (const auto& element : pattern.elements) {
        if (element && element->kind == PatternKind::Rest) ++rest_count;
      }
      if (rest_count > 1) {
        diagnostics_.error(
            diag::kTypeMismatch, pattern.location,
            "an array pattern may contain at most one '..' rest pattern");
        context.had_error = true;
        declare_pattern_bindings_as_error(pattern, context);
        return;
      }
      const size_t length = expected.array_length();
      const Type element_type = expected.element_type();
      const size_t total = pattern.elements.size();
      if (rest_count == 0) {
        if (total != length) {
          if (context.irrefutable_only) {
            diagnostics_.error(
                diag::kDestructuringMismatch, pattern.location,
                "array destructuring expects " + to_string(length) +
                    " variable(s), but " + to_string(total) + " were given");
          } else {
            diagnostics_.error(
                diag::kTypeMismatch, pattern.location,
                "array pattern has " + to_string(total) +
                    " element(s), but the array has length " +
                    to_string(length));
          }
          context.had_error = true;
        }
        const size_t count = std::min(total, length);
        for (size_t i = 0; i < count; ++i) {
          if (!pattern.elements[i]) continue;
          pattern.elements[i]->resolved_field_index = static_cast<int>(i);
          check_pattern(*pattern.elements[i], element_type, context);
        }
        for (size_t i = count; i < total; ++i) {
          if (pattern.elements[i])
            check_pattern(*pattern.elements[i], Type::error(), context);
        }
      } else {
        const size_t rest_index = pattern.rest_index;
        const size_t after =
            total > rest_index + 1 ? total - (rest_index + 1) : 0;
        const size_t fixed = total - 1;
        if (length < fixed) {
          diagnostics_.error(
              diag::kTypeMismatch, pattern.location,
              "array pattern needs " + to_string(fixed) +
                  " fixed element(s), but the array has length " +
                  to_string(length));
          context.had_error = true;
        }
        std::vector<const Pattern*> mapped(length, nullptr);
        for (size_t i = 0; i < total; ++i) {
          const auto& element = pattern.elements[i];
          if (!element || element->kind == PatternKind::Rest) continue;
          size_t target = 0;
          if (i < rest_index) {
            target = i;
          } else {
            const size_t offset = i - rest_index - 1;
            if (after == 0 || length < after) continue;
            target = length - after + offset;
          }
          if (target < length) {
            mapped[target] = element.get();
            element->resolved_field_index = static_cast<int>(target);
          }
        }
        for (size_t i = 0; i < length; ++i) {
          if (mapped[i] != nullptr)
            check_pattern(*const_cast<Pattern*>(mapped[i]), element_type,
                          context);
        }
        // Bindings in elements that could not be placed still have to exist as
        // errors so the arm body does not cascade.
        for (size_t i = 0; i < total; ++i) {
          const auto& element = pattern.elements[i];
          if (!element || element->kind == PatternKind::Rest) continue;
          bool placed = false;
          for (size_t j = 0; j < length; ++j)
            if (mapped[j] == element.get()) placed = true;
          if (!placed) check_pattern(*element, Type::error(), context);
        }
      }
      pattern.resolved_type = expected;
      return;
    }
    case PatternKind::Or: {
      if (pattern.elements.empty()) {
        context.had_error = true;
        return;
      }
      std::vector<std::vector<Symbol>> alternative_symbols;
      std::vector<bool> alternative_ok;
      const bool parent_had_error = context.had_error;
      for (auto& element : pattern.elements) {
        std::vector<Symbol> symbols;
        PatternCheckContext alternative;
        alternative.construct = context.construct;
        alternative.consuming = context.consuming;
        alternative.irrefutable_only = context.irrefutable_only;
        alternative.binding_kind = context.binding_kind;
        alternative.bindings = &symbols;
        alternative.had_error = parent_had_error;
        if (element) check_pattern(*element, expected, alternative);
        alternative_ok.push_back(!alternative.had_error);
        alternative_symbols.push_back(std::move(symbols));
      }
      auto type_map = [](const std::vector<Symbol>& symbols) {
        std::unordered_map<std::string, Type> result;
        for (const Symbol& symbol : symbols) result[symbol.name] = symbol.type;
        return result;
      };
      const auto first_map = type_map(alternative_symbols.front());
      bool reported = false;
      for (size_t i = 1; i < alternative_symbols.size(); ++i) {
        if (!alternative_ok[0] || !alternative_ok[i]) {
          context.had_error = true;
          continue;
        }
        const auto current_map = type_map(alternative_symbols[i]);
        bool mismatch = current_map.size() != first_map.size();
        if (!mismatch) {
          for (const auto& entry : first_map) {
            const auto found = current_map.find(entry.first);
            if (found == current_map.end() || !(found->second == entry.second)) {
              mismatch = true;
              break;
            }
          }
        }
        if (!mismatch) continue;
        context.had_error = true;
        if (!reported) {
          const SourceLocation where =
              pattern.elements[i] ? pattern.elements[i]->location
                                  : pattern.location;
          diagnostics_.error(
              diag::kTypeMismatch, where,
              "every alternative of '|' must bind the same names with the same "
              "types");
          reported = true;
        }
      }
      if (!alternative_ok[0]) context.had_error = true;
      for (const Symbol& symbol : alternative_symbols.front()) {
        context.names.insert(symbol.name);
        if (context.bindings != nullptr)
          context.bindings->push_back(symbol);
      }
      pattern.resolved_type = expected;
      return;
    }
    case PatternKind::Binding: {
      const std::string name = pattern.binding.name;
      if (pattern.subpattern) {
        if (type_needs_deterministic_drop(expected)) {
          diagnostics_.error(
              diag::kTypeMismatch, pattern.location,
              "cannot bind the whole resource-owning value '" + name +
                  "' with '@'; bind its fields instead");
          context.had_error = true;
        }
        add_pattern_binding(pattern, expected, context, false);
        check_pattern(*pattern.subpattern, expected, context);
        pattern.resolved_type = expected;
        return;
      }
      if (!pattern.binding.shorthand && !pattern.binding.has_explicit_type &&
          !name.empty() && !context.irrefutable_only) {
        if (expected.is_adt()) {
          if (const AdtInfo* info = find_adt(expected.adt_name())) {
            for (const AdtVariant& variant : info->variants) {
              if (variant.name != name) continue;
              pattern.kind = PatternKind::Variant;
              pattern.pattern_enum_name.clear();
              pattern.pattern_variant_name = name;
              pattern.pattern_type_args.clear();
              pattern.has_parens = false;
              pattern.resolved_adt_tag = variant.tag;
              pattern.label_key = "e" + info->name + "." + variant.name;
              pattern.resolved_type = expected;
              pattern.binding = PatternBinding{};
              pattern.elements.clear();
              check_pattern_variant(pattern, expected, context);
              return;
            }
          }
        } else if (expected.is_enum()) {
          if (const EnumInfo* info = find_enum(expected.enum_name())) {
            for (const auto& variant : info->variants) {
              if (variant.first != name) continue;
              pattern.kind = PatternKind::Literal;
              pattern.literal_kind = PatternLiteralKind::EnumVariant;
              pattern.enum_type_name = info->name;
              pattern.enum_variant_name = name;
              pattern.resolved_enum_value = variant.second;
              pattern.label_key = "e" + info->name + "." + variant.first;
              pattern.resolved_type = expected;
              pattern.binding = PatternBinding{};
              pattern.literal_expr.reset();
              return;
            }
          }
        } else if (find_const(name) != nullptr) {
          pattern.kind = PatternKind::Literal;
          pattern.binding = PatternBinding{};
          pattern.literal_expr =
              std::make_unique<NameExpr>(pattern.location, name);
          check_pattern_literal(pattern, expected, context);
          return;
        }
      }
      add_pattern_binding(pattern, expected, context);
      pattern.resolved_type = expected;
      return;
    }
  }
}

void TypeChecker::check_pattern_literal(Pattern& pattern, const Type& expected,
                                        PatternCheckContext& context) {
  Expr* expr = pattern.literal_expr.get();
  if (expr == nullptr) {
    context.had_error = true;
    return;
  }
  const Type outer_expected_value = expected_value_type_;
  if (expected.is_adt()) expected_value_type_ = expected;
  const Type expr_type = check_expression(*expr);
  expected_value_type_ = outer_expected_value;
  if (!expr_type.is_valid()) {
    context.had_error = true;
    return;
  }

  if (expr->kind() == Expr::Kind::MemberAccess) {
    auto& member = static_cast<MemberAccessExpr&>(*expr);
    if (member.is_adt_unit_variant()) {
      if (expected.is_adt() && member.adt_type() == expected) {
        const AdtInfo* info = find_adt(expected.adt_name());
        pattern.kind = PatternKind::Variant;
        pattern.pattern_enum_name.clear();
        pattern.pattern_variant_name = member.member();
        pattern.pattern_type_args.clear();
        pattern.has_parens = false;
        pattern.resolved_adt_tag = member.adt_variant_tag();
        pattern.label_key =
            "e" + (info != nullptr ? info->name : expected.adt_name()) + "." +
            member.member();
        pattern.resolved_type = expected;
        pattern.literal_kind = PatternLiteralKind::None;
        pattern.elements.clear();
        pattern.literal_expr.reset();
        return;
      }
      diagnostics_.error(
          diag::kTypeMismatch, pattern.location,
          (context.construct == "switch"
               ? "a 'case' label of type '"
               : "a 'match' pattern of type '") +
              expr_type.to_string() +
              (context.construct == "switch"
                   ? "' cannot select on a 'switch' subject of type '"
                   : "' cannot select on a subject of type '") +
              expected.to_string() + "'");
      context.had_error = true;
      return;
    }
    if (member.is_enum_variant()) {
      if (expected.is_enum() &&
          expected.enum_name() == member.enum_type_name()) {
        pattern.kind = PatternKind::Literal;
        pattern.literal_kind = PatternLiteralKind::EnumVariant;
        pattern.enum_type_name = member.enum_type_name();
        pattern.enum_variant_name = member.enum_variant_name();
        pattern.resolved_enum_value = member.enum_value();
        pattern.label_key =
            "e" + member.enum_type_name() + "." + member.enum_variant_name();
        pattern.resolved_type = expected;
        pattern.elements.clear();
        pattern.literal_expr.reset();
        return;
      }
      diagnostics_.error(
          diag::kTypeMismatch, pattern.location,
          (context.construct == "switch"
               ? "a 'case' label of type '"
               : "a 'match' pattern of type '") +
              expr_type.to_string() +
              (context.construct == "switch"
                   ? "' cannot select on a 'switch' subject of type '"
                   : "' cannot select on a subject of type '") +
              expected.to_string() + "'");
      context.had_error = true;
      return;
    }
  }

  PatternLiteralKind kind = PatternLiteralKind::None;
  long long integer_value = 0;
  double float_value = 0.0;
  bool bool_value = false;
  std::string string_value;
  std::function<bool(const Expr&, bool, bool)> read_constant =
      [&](const Expr& value, bool negate, bool plus) -> bool {
    const FoldedConstant* folded = nullptr;
    if (value.kind() == Expr::Kind::Name)
      folded = &static_cast<const NameExpr&>(value).folded_constant();
    else if (value.kind() == Expr::Kind::MemberAccess)
      folded =
          &static_cast<const MemberAccessExpr&>(value).folded_constant();
    if (folded != nullptr && folded->is_valid()) {
      switch (folded->kind) {
        case FoldedConstant::Kind::Int:
          kind = PatternLiteralKind::Integer;
          integer_value = negate ? -folded->int_value : folded->int_value;
          return true;
        case FoldedConstant::Kind::Float:
          kind = PatternLiteralKind::Float;
          float_value = negate ? -folded->float_value : folded->float_value;
          return true;
        case FoldedConstant::Kind::Char:
          if (negate || plus) return false;
          kind = PatternLiteralKind::Char;
          integer_value = static_cast<long long>(folded->char_value);
          return true;
        case FoldedConstant::Kind::Bool:
          if (negate || plus) return false;
          kind = PatternLiteralKind::Bool;
          bool_value = folded->bool_value;
          return true;
        case FoldedConstant::Kind::String:
          if (negate || plus) return false;
          kind = PatternLiteralKind::String;
          string_value = folded->string_value;
          return true;
        default:
          return false;
      }
    }
    switch (value.kind()) {
      case Expr::Kind::IntegerLiteral:
        kind = PatternLiteralKind::Integer;
        integer_value = static_cast<const IntegerLiteralExpr&>(value).value();
        if (negate) integer_value = -integer_value;
        return true;
      case Expr::Kind::FloatLiteral:
        kind = PatternLiteralKind::Float;
        float_value = static_cast<const FloatLiteralExpr&>(value).value();
        if (negate) float_value = -float_value;
        return true;
      case Expr::Kind::CharLiteral:
        if (negate || plus) return false;
        kind = PatternLiteralKind::Char;
        integer_value = static_cast<long long>(
            static_cast<const CharLiteralExpr&>(value).value());
        return true;
      case Expr::Kind::BoolLiteral:
        if (negate || plus) return false;
        kind = PatternLiteralKind::Bool;
        bool_value = static_cast<const BoolLiteralExpr&>(value).value();
        return true;
      case Expr::Kind::StringLiteral:
        if (negate || plus) return false;
        kind = PatternLiteralKind::String;
        string_value = static_cast<const StringLiteralExpr&>(value).value();
        return true;
      case Expr::Kind::Unary: {
        if (negate || plus) return false;
        const auto& unary = static_cast<const UnaryExpr&>(value);
        if (unary.op() != UnaryOp::Negate && unary.op() != UnaryOp::Plus)
          return false;
        return read_constant(unary.operand(), unary.op() == UnaryOp::Negate,
                             unary.op() == UnaryOp::Plus);
      }
      default:
        return false;
    }
  };

  if (!read_constant(*expr, false, false)) {
    diagnostics_.error(
        diag::kTypeMismatch, pattern.location,
        context.construct == "switch"
            ? "a 'case' label is a constant: write an integer, char, bool, "
              "string literal, or enum variant"
            : "a 'match' pattern is a constant: write an integer, char, bool, "
              "string literal, an enum variant, or '_'");
    context.had_error = true;
    return;
  }

  const bool string_expected =
      expected.is_string() && !expected.is_owned_string();
  bool matches = false;
  switch (kind) {
    case PatternLiteralKind::Integer:
      matches = expected.is_integer() && !expected.is_enum();
      break;
    case PatternLiteralKind::Float:
      matches = expected.is_float();
      break;
    case PatternLiteralKind::Char:
      matches = expected.is_char();
      break;
    case PatternLiteralKind::Bool:
      matches = expected.is_bool();
      break;
    case PatternLiteralKind::String:
      matches = string_expected;
      break;
    default:
      break;
  }
  if (!matches) {
    std::string message;
    if (context.construct == "switch") {
      message = "a 'case' label of type '" + expr_type.to_string() +
                "' cannot select on a 'switch' subject of type '" +
                expected.to_string() + "'";
    } else {
      message = "a 'match' pattern of type '" + expr_type.to_string() +
                "' cannot select on a subject of type '" + expected.to_string() +
                "'";
    }
    diagnostics_.error(diag::kTypeMismatch, pattern.location, message);
    context.had_error = true;
    return;
  }

  pattern.literal_kind = kind;
  pattern.int_value = integer_value;
  pattern.float_value = float_value;
  pattern.bool_value = bool_value;
  pattern.string_value = string_value;
  pattern.label_key.clear();
  switch (kind) {
    case PatternLiteralKind::Integer:
      pattern.label_key = "i" + std::to_string(integer_value);
      break;
    case PatternLiteralKind::Float:
      pattern.label_key = "f" + pattern_float_key(float_value);
      break;
    case PatternLiteralKind::Char:
      pattern.label_key = "c" + std::to_string(integer_value);
      break;
    case PatternLiteralKind::Bool:
      pattern.label_key = bool_value ? "b1" : "b0";
      break;
    case PatternLiteralKind::String:
      pattern.label_key = "s" + string_value;
      break;
    default:
      break;
  }
  pattern.resolved_type = expected;
}

void TypeChecker::check_pattern_variant(Pattern& pattern,
                                        const Type& expected,
                                        PatternCheckContext& context) {
  const std::string& variant_name = pattern.pattern_variant_name;
  auto fail = [&](const char* code, const SourceLocation& where,
                  const std::string& message) {
    diagnostics_.error(code, where, message);
    context.had_error = true;
    declare_pattern_bindings_as_error(pattern, context);
  };

  if (expected.is_enum()) {
    const EnumInfo* info = find_enum(expected.enum_name());
    if (info == nullptr) {
      fail(diag::kTypeMismatch, pattern.location,
           "pattern for enum '" + pattern.pattern_enum_name +
               "' cannot match subject of type '" + expected.to_string() + "'");
      return;
    }
    const bool enum_matches =
        pattern.pattern_enum_name.empty() ||
        pattern.pattern_enum_name == info->name ||
        pattern_bare_name(pattern.pattern_enum_name) == info->name;
    if (!enum_matches) {
      fail(diag::kTypeMismatch, pattern.location,
           "pattern for enum '" + pattern.pattern_enum_name +
               "' cannot match subject of type '" + expected.to_string() + "'");
      return;
    }
    bool found = false;
    long long value = 0;
    for (const auto& variant : info->variants) {
      if (variant.first == variant_name) {
        found = true;
        value = variant.second;
        break;
      }
    }
    if (!found) {
      diagnostics_.error(diag::kUnknownField, pattern.location,
                         "enum '" + info->name + "' has no variant '" +
                             variant_name + "'");
      context.had_error = true;
    } else {
      pattern.literal_kind = PatternLiteralKind::EnumVariant;
      pattern.enum_type_name = info->name;
      pattern.enum_variant_name = variant_name;
      pattern.resolved_enum_value = value;
      pattern.label_key = "e" + info->name + "." + variant_name;
      pattern.resolved_type = expected;
    }
    if (!pattern.elements.empty()) {
      diagnostics_.error(diag::kDestructuringMismatch, pattern.location,
                         "variant '" + variant_name +
                             "' carries no payload; it cannot bind a value");
      context.had_error = true;
      for (auto& element : pattern.elements) {
        if (element) check_pattern(*element, Type::error(), context);
      }
    }
    return;
  }

  if (expected.is_adt()) {
    const AdtInfo* info = find_adt(expected.adt_name());
    const std::string expected_base = expected.generic_base_name().empty()
                                          ? expected.adt_name()
                                          : expected.generic_base_name();
    bool enum_matches =
        pattern.pattern_enum_name.empty() ||
        pattern.pattern_enum_name == expected.adt_name() ||
        pattern_bare_name(pattern.pattern_enum_name) ==
            pattern_bare_name(expected.adt_name()) ||
        pattern_bare_name(pattern.pattern_enum_name) ==
            pattern_bare_name(expected_base);
    if (!pattern.pattern_type_args.empty() &&
        !pattern.pattern_enum_name.empty()) {
      const Type pattern_adt = resolve_aggregate_type(Type::generic_type(
          pattern.pattern_enum_name, pattern.pattern_type_args));
      enum_matches = pattern_adt.is_valid() && pattern_adt == expected;
    }
    const std::string declared = expected.has_type_arguments()
                                     ? expected.generic_base_name()
                                     : expected.adt_name();
    if (!enum_matches || info == nullptr) {
      fail(diag::kTypeMismatch, pattern.location,
           context.construct == "is"
               ? "'is' names '" + pattern.pattern_enum_name + "." +
                     variant_name + "', but the tested value is '" + declared +
                     "'"
               : "pattern for enum '" + pattern.pattern_enum_name +
                     "' cannot match subject of type '" + expected.to_string() +
                     "'");
      return;
    }
    const AdtVariant* matched = nullptr;
    for (const AdtVariant& variant : info->variants) {
      if (variant.name == variant_name) {
        matched = &variant;
        break;
      }
    }
    if (matched == nullptr) {
      fail(diag::kUnknownField, pattern.location,
           context.construct == "is"
               ? "'" + variant_name + "' is not a variant of '" + declared + "'"
               : "enum '" + info->name + "' has no variant '" + variant_name +
                     "'");
      return;
    }
    pattern.resolved_adt_tag = matched->tag;
    pattern.label_key = "e" + info->name + "." + matched->name;
    pattern.resolved_type = expected;
    if (pattern.elements.size() != matched->payload_types.size()) {
      diagnostics_.error(
          diag::kDestructuringMismatch, pattern.location,
          "variant '" + matched->name + "' carries " +
              to_string(matched->payload_types.size()) +
              " payload field(s), but " + to_string(pattern.elements.size()) +
              " binding(s) were given");
      context.had_error = true;
    }
    const size_t count =
        std::min(pattern.elements.size(), matched->payload_types.size());
    for (size_t i = 0; i < count; ++i) {
      if (!pattern.elements[i]) continue;
      pattern.elements[i]->resolved_field_index = static_cast<int>(i);
      check_pattern(*pattern.elements[i], matched->payload_types[i], context);
    }
    for (size_t i = count; i < pattern.elements.size(); ++i) {
      if (pattern.elements[i])
        check_pattern(*pattern.elements[i], Type::error(), context);
    }
    return;
  }

  const std::string display =
      pattern.pattern_enum_name.empty()
          ? pattern.pattern_variant_name
          : pattern.pattern_enum_name + "." + pattern.pattern_variant_name;
  fail(diag::kTypeMismatch, pattern.location,
       "enum variant pattern '" + display +
           "' cannot select on subject of type '" + expected.to_string() +
           "'");
}

void TypeChecker::check_pattern_struct(Pattern& pattern, const Type& expected,
                                       PatternCheckContext& context) {
  const std::string& name = pattern.struct_name;
  bool matches = false;
  if (expected.is_struct()) {
    const std::string& expected_name = expected.struct_name();
    const std::string expected_base = expected.generic_base_name().empty()
                                          ? expected_name
                                          : expected.generic_base_name();
    matches = name == expected_name ||
              pattern_bare_name(name) == pattern_bare_name(expected_name) ||
              pattern_bare_name(name) == pattern_bare_name(expected_base);
    if (!pattern.pattern_type_args.empty()) {
      const Type pattern_struct = resolve_aggregate_type(
          Type::generic_type(name, pattern.pattern_type_args));
      matches = pattern_struct.is_valid() && pattern_struct == expected;
    }
  }
  if (!matches) {
    diagnostics_.error(diag::kTypeMismatch, pattern.location,
                       "pattern for struct '" + name +
                           "' cannot match subject of type '" +
                           expected.to_string() + "'");
    context.had_error = true;
    declare_pattern_bindings_as_error(pattern, context);
    return;
  }

  std::vector<std::pair<std::string, Type>> fields = expected.struct_fields();
  if (fields.empty()) {
    if (const StructInfo* info = find_struct(expected.struct_name())) {
      for (const Parameter& field : info->fields)
        fields.emplace_back(field.name, resolve_aggregate_type(field.type));
    }
  }

  std::unordered_set<std::string> seen_fields;
  for (PatternField& field : pattern.fields) {
    if (!seen_fields.insert(field.name).second) {
      diagnostics_.error(
          diag::kDuplicateName, field.location,
          "duplicate field '" + field.name + "' in struct pattern");
      context.had_error = true;
      if (field.pattern)
        check_pattern(*field.pattern, Type::error(), context);
      continue;
    }
    int index = -1;
    for (size_t i = 0; i < fields.size(); ++i) {
      if (fields[i].first == field.name) {
        index = static_cast<int>(i);
        break;
      }
    }
    if (index < 0) {
      diagnostics_.error(diag::kUnknownField, field.location,
                         "struct '" + expected.to_string() +
                             "' has no field '" + field.name + "'");
      context.had_error = true;
      if (field.pattern)
        check_pattern(*field.pattern, Type::error(), context);
      continue;
    }
    field.field_index = index;
    if (field.pattern) {
      field.pattern->resolved_field_index = index;
      check_pattern(*field.pattern, fields[static_cast<size_t>(index)].second,
                    context);
    }
  }

  if (context.irrefutable_only && !pattern.has_rest) {
    std::string missing;
    for (size_t i = 0; i < fields.size(); ++i) {
      const auto& entry = fields[i];
      bool present = false;
      for (const PatternField& field : pattern.fields) {
        if (field.field_index == static_cast<int>(i)) {
          present = true;
          break;
        }
      }
      if (present) continue;
      if (!missing.empty()) missing += ", ";
      missing += entry.first;
    }
    if (!missing.empty()) {
      diagnostics_.error(
          diag::kDestructuringMismatch, pattern.location,
          "struct destructuring pattern for '" + expected.to_string() +
              "' is missing field(s) " + missing +
              "; add them or '..' to ignore the rest");
      context.had_error = true;
    }
  }
  pattern.resolved_type = expected;
}

void TypeChecker::check_pattern_range(Pattern& pattern, const Type& expected,
                                      PatternCheckContext& context) {
  struct EndpointInfo {
    bool valid = false;
    bool is_char = false;
    long long value = 0;
  };
  auto read_endpoint = [&](const Pattern& endpoint) -> EndpointInfo {
    EndpointInfo info;
    if (endpoint.kind == PatternKind::Literal) {
      if (endpoint.literal_kind == PatternLiteralKind::Integer ||
          endpoint.literal_kind == PatternLiteralKind::Char) {
        info.valid = true;
        info.is_char = endpoint.literal_kind == PatternLiteralKind::Char;
        info.value = endpoint.int_value;
      }
      return info;
    }
    if (endpoint.kind == PatternKind::Binding && !endpoint.binding.name.empty()) {
      if (const ConstInfo* constant = find_const(endpoint.binding.name)) {
        if (constant->value.kind == FoldedConstant::Kind::Int) {
          info.valid = true;
          info.value = constant->value.int_value;
        } else if (constant->value.kind == FoldedConstant::Kind::Char) {
          info.valid = true;
          info.is_char = true;
          info.value = static_cast<long long>(constant->value.char_value);
        }
      }
    }
    return info;
  };
  const Pattern& lower_pattern =
      pattern.range_lower ? *pattern.range_lower : pattern;
  const Pattern& upper_pattern =
      pattern.range_upper ? *pattern.range_upper : pattern;
  const EndpointInfo lower = read_endpoint(lower_pattern);
  const EndpointInfo upper = read_endpoint(upper_pattern);
  if (!lower.valid || !upper.valid) {
    const Pattern& bad = !lower.valid ? lower_pattern : upper_pattern;
    diagnostics_.error(diag::kTypeMismatch, bad.location,
                       "a range bound must be an integer or char constant");
    context.had_error = true;
    return;
  }
  if (lower.is_char != upper.is_char) {
    diagnostics_.error(diag::kTypeMismatch, pattern.location,
                       "both bounds of a range pattern must have the same type");
    context.had_error = true;
    return;
  }
  const bool matches =
      lower.is_char ? expected.is_char()
                    : (expected.is_integer() && !expected.is_enum());
  if (!matches) {
    const std::string label_type = lower.is_char ? "char" : "int";
    std::string message;
    if (context.construct == "switch") {
      message = "a 'case' label of type '" + label_type +
                "' cannot select on a 'switch' subject of type '" +
                expected.to_string() + "'";
    } else {
      message = "a 'match' pattern of type '" + label_type +
                "' cannot select on a subject of type '" + expected.to_string() +
                "'";
    }
    diagnostics_.error(diag::kTypeMismatch, pattern.location, message);
    context.had_error = true;
    return;
  }
  if (pattern.range_inclusive ? (lower.value > upper.value)
                              : (lower.value >= upper.value)) {
    diagnostics_.error(
        diag::kTypeMismatch, pattern.location,
        pattern.range_inclusive
            ? "range pattern is empty: its lower bound is greater than its "
              "upper bound"
            : "range pattern is empty: its lower bound is not less than its "
              "upper bound");
    context.had_error = true;
    return;
  }
  pattern.range_low = lower.value;
  pattern.range_high = upper.value;
  pattern.resolved_type = expected;
  pattern.label_key = "r" + std::to_string(lower.value) + ":" +
                      std::to_string(upper.value) + ":" +
                      (pattern.range_inclusive ? "1" : "0");
}

void TypeChecker::check_switch(SwitchStmt& statement) {
  Type subject_type = check_expression(statement.subject());
  if (subject_type.is_valid() &&
      (subject_type.is_struct() || subject_type.is_tuple() ||
       subject_type.is_array()))
    subject_type = resolve_aggregate_type(subject_type);
  const bool string_subject =
      subject_type.is_string() && !subject_type.is_owned_string();
  const bool adt_subject = subject_type.is_adt();
  if (subject_type.is_valid() && !subject_type.is_integer() &&
      !subject_type.is_char() && !subject_type.is_bool() && !string_subject &&
      !adt_subject && !subject_type.is_float() && !subject_type.is_struct() &&
      !subject_type.is_tuple() && !subject_type.is_array()) {
    diagnostics_.error(
        diag::kTypeMismatch, statement.subject().location(),
        "'switch' selects on an integer, char, bool, string, float, enum, "
        "struct, tuple or fixed array value, not '" +
            subject_type.to_string() + "'");
  }

  // Every arm ends where its block ends, so each arm is checked from the state
  // the switch was entered with, and what runs afterwards may be the state of
  // any arm that completed.
  const bool subject_selectable =
      subject_type.is_valid() &&
      (subject_type.is_integer() || subject_type.is_char() ||
       subject_type.is_bool() || string_subject || adt_subject ||
       subject_type.is_float() || subject_type.is_struct() ||
       subject_type.is_tuple() || subject_type.is_array());

  // `switch` consumes a resource-owning subject when it needs to take the
  // payload apart: the subject is a temporary, or an arm binds part of it.
  bool consumes_subject = false;
  if (type_needs_deterministic_drop(subject_type)) {
    bool binds_owning = false;
    for (const SwitchCase& arm : statement.cases()) {
      if (arm.pattern && pattern_contains_binding(*arm.pattern)) {
        binds_owning = true;
        break;
      }
    }
    if (statement.subject().kind() != Expr::Kind::Name || binds_owning) {
      consumes_subject = true;
      statement.set_consumes_adt_subject(true);
      if (statement.subject().kind() == Expr::Kind::Name) {
        const Symbol* subj_sym =
            find_root_symbol(statement.subject(), symbols_);
        if (subj_sym && subj_sym->borrowed) {
          diagnostics_.error(diag::kTypeMismatch, statement.subject().location(),
                             "cannot move borrowed value into switch pattern");
        } else if (subj_sym && subj_sym->moved) {
          diagnostics_.error(diag::kUseAfterFree, statement.subject().location(),
                             "use of '" + subj_sym->name + "' after it was moved");
        } else if (subj_sym && subj_sym->owns_allocation) {
          if (reject_move_after_defer(*subj_sym, statement.subject().location(),
                                      "switch")) {
          } else if (symbols_.has_live_borrow(subj_sym->allocation_id)) {
            diagnostics_.error(diag::kTypeMismatch,
                               statement.subject().location(),
                               "cannot move an owner while a borrow is live");
          } else {
            statement.subject().set_transfers_ownership();
            symbols_.mark_allocation_moved(subj_sym->allocation_id);
          }
        }
      }
    }
  }

  const SymbolTable incoming = symbols_;
  std::vector<SymbolTable> completed;
  std::vector<const Pattern*> unguarded_patterns;
  bool has_default = false;
  bool pattern_had_error = false;

  for (SwitchCase& arm : statement.cases()) {
    const bool is_default = arm.is_default || !arm.pattern;
    const SourceLocation fallback_location =
        arm.body ? arm.body->location() : statement.location();
    const SourceLocation pattern_location =
        is_default ? fallback_location : arm.pattern_location;

    std::vector<Symbol> arm_pattern_symbols;
    PatternCheckContext pattern_ctx;
    pattern_ctx.construct = "switch";
    pattern_ctx.consuming = consumes_subject;
    pattern_ctx.binding_kind = BindingKind::Let;
    pattern_ctx.bindings = &arm_pattern_symbols;

    bool pattern_ok = false;
    if (is_default) {
      if (has_default) {
        diagnostics_.error(diag::kTypeMismatch, pattern_location,
                           "this 'switch' already has a 'default' arm");
      }
      has_default = true;
    } else {
      check_pattern(*arm.pattern, subject_type, pattern_ctx);
      pattern_ok = !pattern_ctx.had_error;
    }
    if (pattern_ctx.had_error) pattern_had_error = true;

    const bool guarded = arm.guard != nullptr;
    if (!is_default && pattern_ok && !guarded && subject_selectable) {
      const bool useful =
          pattern_is_useful(*arm.pattern, unguarded_patterns, subject_type);
      if (!useful) {
        const Pattern* top = coverage_unwrap(arm.pattern.get());
        std::string message;
        if (top != nullptr && top->kind == PatternKind::Variant &&
            top->resolved_type.is_adt() &&
            pattern_variant_payload_irrefutable(*top)) {
          message = "this 'switch' already matches variant '" +
                    top->pattern_variant_name + "'";
        } else if (top != nullptr && (top->kind == PatternKind::Literal ||
                                      top->kind == PatternKind::Range ||
                                      (top->kind == PatternKind::Variant &&
                                       top->resolved_type.is_enum()))) {
          message =
              "this 'switch' already matches that value; each 'case' label may "
              "appear once";
        } else {
          message =
              "this 'switch' arm is unreachable: earlier arms already cover its "
              "pattern";
        }
        diagnostics_.error(diag::kTypeMismatch, arm.pattern_location, message);
      } else {
        unguarded_patterns.push_back(arm.pattern.get());
      }
    }

    symbols_ = incoming;
    symbols_.push_scope();
    for (Symbol& bsym : arm_pattern_symbols) {
      if (!symbols_.declare(bsym)) {
        diagnostics_.error(diag::kDuplicateName, arm.pattern_location,
                           "duplicate binding name in 'switch' pattern");
      }
    }
    if (arm.guard) {
      const Type guard_type = check_expression(*arm.guard);
      if (guard_type.is_valid() && !guard_type.is_bool()) {
        diagnostics_.error(diag::kTypeMismatch, arm.guard->location(),
                           "a 'switch' arm guard must be 'bool', not '" +
                               guard_type.to_string() + "'");
      }
    }
    loop_break_states_.emplace_back();
    loop_deferred_scope_depths_.push_back(deferred_calls_.size());
    ++switch_depth_;
    if (arm.body) check_block(*arm.body);
    --switch_depth_;
    loop_deferred_scope_depths_.pop_back();
    symbols_.pop_scope();
    completed.push_back(symbols_);
    for (const SymbolTable& break_state : loop_break_states_.back())
      completed.push_back(break_state);
    loop_break_states_.pop_back();
  }

  // A `switch` that can fall through to the code after it only has to cover
  // every value when the subject has a finite value set: `bool`, an enum, an
  // ADT, or a struct/tuple/fixed array built from finite parts. Integers,
  // chars, floats and strings stay open, so no set of labels is complete.
  if (has_default) statement.set_exhaustive(true);
  if (!has_default && !pattern_had_error && subject_selectable) {
    const bool subject_finite =
        subject_type.is_bool() || subject_type.is_enum() ||
        subject_type.is_adt() || subject_type.is_struct() ||
        subject_type.is_tuple() || subject_type.is_array();
    const bool exhaustive =
        subject_finite &&
        patterns_are_exhaustive(unguarded_patterns, subject_type);
    if (exhaustive) statement.set_exhaustive(true);
    if (subject_finite && !exhaustive) {
      if (subject_type.is_bool()) {
        diagnostics_.error(
            diag::kTypeMismatch, statement.location(),
            "'switch' on a 'bool' must cover both 'true' and 'false', or have a "
            "'default' arm");
      } else if (subject_type.is_enum()) {
        std::string missing;
        if (const EnumInfo* info = find_enum(subject_type.enum_name())) {
          for (const auto& variant : info->variants) {
            Pattern probe(PatternKind::Literal, statement.location());
            probe.literal_kind = PatternLiteralKind::EnumVariant;
            probe.enum_type_name = info->name;
            probe.enum_variant_name = variant.first;
            probe.resolved_enum_value = variant.second;
            probe.label_key = "e" + info->name + "." + variant.first;
            probe.resolved_type = subject_type;
            if (!pattern_is_useful(probe, unguarded_patterns, subject_type))
              continue;
            if (!missing.empty()) missing += ", ";
            missing += variant.first;
          }
          if (!missing.empty()) {
            diagnostics_.error(
                diag::kNonExhaustiveSwitch, statement.location(),
                "'switch' on enum '" + info->name + "' does not cover " +
                    missing +
                    "; name every enumerator or add a 'default' arm");
          }
        }
      } else if (subject_type.is_adt()) {
        std::string missing;
        if (const AdtInfo* info = find_adt(subject_type.adt_name())) {
          for (const AdtVariant& variant : info->variants) {
            Pattern probe(PatternKind::Variant, statement.location());
            probe.pattern_variant_name = variant.name;
            probe.resolved_adt_tag = variant.tag;
            probe.label_key = "e" + info->name + "." + variant.name;
            probe.resolved_type = subject_type;
            if (!pattern_is_useful(probe, unguarded_patterns, subject_type))
              continue;
            if (!missing.empty()) missing += ", ";
            missing += variant.name;
          }
          if (!missing.empty()) {
            diagnostics_.error(
                diag::kNonExhaustiveSwitch, statement.location(),
                "'switch' on enum '" + info->name + "' does not cover " +
                    missing + "; name every variant or add a 'default' arm");
          }
        }
      } else if (!subject_type.is_enum()) {
        diagnostics_.error(
            diag::kNonExhaustiveSwitch, statement.location(),
            "'switch' on '" + subject_type.to_string() +
                "' does not cover every possible value; add a 'default' arm or "
                "cover every field and element");
      }
    }
  }

  symbols_ = incoming;
  for (const SymbolTable& state : completed) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, state);
  }
}

Type TypeChecker::check_match(MatchExpr& match) {
  Type subject_type = check_expression(match.subject());
  if (subject_type.is_valid() &&
      (subject_type.is_struct() || subject_type.is_tuple() ||
       subject_type.is_array()))
    subject_type = resolve_aggregate_type(subject_type);
  const bool adt_subject = subject_type.is_adt();
  const bool string_subject =
      subject_type.is_string() && !subject_type.is_owned_string();
  const bool subject_selectable =
      subject_type.is_valid() &&
      (subject_type.is_integer() || subject_type.is_char() ||
       subject_type.is_bool() || string_subject || adt_subject ||
       subject_type.is_float() || subject_type.is_struct() ||
       subject_type.is_tuple() || subject_type.is_array());
  if (subject_type.is_valid() && !subject_selectable) {
    diagnostics_.error(
        diag::kTypeMismatch, match.subject().location(),
        "'match' selects on an integer, char, bool, string, float, enum, "
        "struct, tuple or fixed array value, not '" +
            subject_type.to_string() + "'");
  }

  if (!match.has_arms()) {
    diagnostics_.error(diag::kTypeMismatch, match.location(),
                       "'match' needs at least one arm");
    match.set_type(Type::error());
    return Type::error();
  }

  // The statement form's ownership rule, applied to the expression: an owning
  // aggregate whose payload an arm binds is moved into the match so the arm
  // that binds it owns it, and an owning aggregate that no binding reads through
  // is destroyed by whichever arm selects it. A plain name with no bindings is
  // only read.
  bool consumes_subject = false;
  if (type_needs_deterministic_drop(subject_type)) {
    bool binds_owning = false;
    for (const MatchArm& arm : match.arms()) {
      if (arm.pattern && pattern_contains_binding(*arm.pattern)) {
        binds_owning = true;
        break;
      }
    }
    if (match.subject().kind() != Expr::Kind::Name || binds_owning) {
      consumes_subject = true;
      match.set_consumes_adt_subject(true);
      if (match.subject().kind() == Expr::Kind::Name) {
        Expr& subject_expr = match.subject();
        const Symbol* subj_sym = find_root_symbol(subject_expr, symbols_);
        if (subj_sym && subj_sym->borrowed) {
          diagnostics_.error(diag::kTypeMismatch, subject_expr.location(),
                             "cannot move borrowed value into match pattern");
        } else if (subj_sym && subj_sym->moved) {
          diagnostics_.error(diag::kUseAfterFree, subject_expr.location(),
                             "use of '" + subj_sym->name +
                                 "' after it was moved");
        } else if (subj_sym && subj_sym->owns_allocation) {
          if (reject_move_after_defer(*subj_sym, subject_expr.location(),
                                      "match")) {
          } else if (symbols_.has_live_borrow(subj_sym->allocation_id)) {
            diagnostics_.error(diag::kTypeMismatch, subject_expr.location(),
                               "cannot move an owner while a borrow is live");
          } else {
            subject_expr.set_transfers_ownership();
            symbols_.mark_allocation_moved(subj_sym->allocation_id);
          }
        }
      }
    }
  }

  const SymbolTable incoming = symbols_;
  std::vector<SymbolTable> completed;
  std::vector<const Pattern*> unguarded_patterns;
  std::vector<std::string> seen_keys;
  bool has_unguarded_wildcard = false;
  bool pattern_had_error = false;
  Type result_type;
  bool result_known = false;
  const Type outer_expected_value = expected_value_type_;

  for (MatchArm& arm : match.arms()) {
    const bool after_wildcard = has_unguarded_wildcard;
    if (after_wildcard) {
      diagnostics_.error(diag::kTypeMismatch, arm.pattern_location,
                         "this 'match' already has a '_' arm; every arm after "
                         "it is unreachable");
    }

    std::vector<Symbol> arm_pattern_symbols;
    PatternCheckContext pattern_ctx;
    pattern_ctx.construct = "match";
    pattern_ctx.consuming = consumes_subject;
    pattern_ctx.binding_kind = BindingKind::Let;
    pattern_ctx.bindings = &arm_pattern_symbols;

    bool pattern_ok = false;
    if (!arm.pattern) {
      diagnostics_.error(diag::kTypeMismatch, arm.pattern_location,
                         "a 'match' arm needs a pattern or '_'");
      pattern_ctx.had_error = true;
    } else {
      check_pattern(*arm.pattern, subject_type, pattern_ctx);
      pattern_ok = !pattern_ctx.had_error;
    }
    if (pattern_ctx.had_error) pattern_had_error = true;

    const bool guarded = arm.guard != nullptr;
    if (arm.pattern && pattern_is_plain_wildcard(*arm.pattern) && !guarded)
      has_unguarded_wildcard = true;

    if (arm.pattern && pattern_ok && !guarded && !after_wildcard &&
        subject_selectable) {
      const bool useful =
          pattern_is_useful(*arm.pattern, unguarded_patterns, subject_type);
      if (!useful) {
        bool duplicate_key = false;
        std::vector<std::string> keys;
        pattern_top_level_keys(*arm.pattern, keys);
        for (const std::string& key : keys) {
          if (std::find(seen_keys.begin(), seen_keys.end(), key) !=
              seen_keys.end()) {
            duplicate_key = true;
            break;
          }
        }
        diagnostics_.error(
            diag::kTypeMismatch, arm.pattern_location,
            duplicate_key
                ? "this 'match' already covers that pattern; each pattern may "
                  "appear once"
                : "this 'match' arm is unreachable: earlier arms already cover "
                  "its pattern");
      } else {
        unguarded_patterns.push_back(arm.pattern.get());
      }
      std::vector<std::string> keys;
      pattern_top_level_keys(*arm.pattern, keys);
      for (std::string& key : keys) seen_keys.push_back(std::move(key));
    }

    // The guard and the body are the arm's whole scope: a payload bound here is
    // visible exactly until the arm's value is produced.
    symbols_ = incoming;
    symbols_.push_scope();
    for (const Symbol& bsym : arm_pattern_symbols) {
      if (!symbols_.declare(bsym)) {
        diagnostics_.error(diag::kDuplicateName, arm.pattern_location,
                           "duplicate binding name in 'match' pattern");
      }
    }
    if (arm.guard) {
      const Type guard_type = check_expression(*arm.guard);
      if (guard_type.is_valid() && !guard_type.is_bool()) {
        diagnostics_.error(diag::kTypeMismatch, arm.guard->location(),
                           "a 'match' arm guard must be 'bool', not '" +
                               guard_type.to_string() + "'");
      }
    }
    if (result_known) expected_value_type_ = result_type;
    const Type arm_type = check_expression(*arm.body);
    expected_value_type_ = outer_expected_value;
    if (!result_known) {
      if (arm_type.is_valid()) {
        result_type = arm_type;
        result_known = true;
      }
    } else if (arm_type.is_valid() && arm_type != result_type) {
      diagnostics_.error(
          diag::kTypeMismatch, arm.body->location(),
          "every arm of 'match' must produce the same type; this arm produces '" +
              arm_type.to_string() + "' but the first arm produces '" +
              result_type.to_string() + "'");
    }
    symbols_.pop_scope();
    completed.push_back(symbols_);
  }

  expected_value_type_ = outer_expected_value;

  // Every arm must produce a value, so the set of patterns has to be complete:
  // a 'match' has no fall-through path that could skip the value.
  if (!pattern_had_error && subject_selectable &&
      !patterns_are_exhaustive(unguarded_patterns, subject_type)) {
    if (subject_type.is_bool()) {
      diagnostics_.error(
          diag::kNonExhaustiveSwitch, match.location(),
          "'match' on a 'bool' must cover both 'true' and 'false', or have a "
          "'_' arm");
    } else if (subject_type.is_enum()) {
      std::string missing;
      if (const EnumInfo* info = find_enum(subject_type.enum_name())) {
        for (const auto& variant : info->variants) {
          Pattern probe(PatternKind::Literal, match.location());
          probe.literal_kind = PatternLiteralKind::EnumVariant;
          probe.enum_type_name = info->name;
          probe.enum_variant_name = variant.first;
          probe.resolved_enum_value = variant.second;
          probe.label_key = "e" + info->name + "." + variant.first;
          probe.resolved_type = subject_type;
          if (!pattern_is_useful(probe, unguarded_patterns, subject_type))
            continue;
          if (!missing.empty()) missing += ", ";
          missing += variant.first;
        }
        if (!missing.empty()) {
          diagnostics_.error(
              diag::kNonExhaustiveSwitch, match.location(),
              "'match' on enum '" + info->name + "' does not cover " + missing +
                  "; name every enumerator or add a '_' arm");
        }
      }
    } else if (subject_type.is_adt()) {
      std::string missing;
      if (const AdtInfo* info = find_adt(subject_type.adt_name())) {
        for (const AdtVariant& variant : info->variants) {
          Pattern probe(PatternKind::Variant, match.location());
          probe.pattern_variant_name = variant.name;
          probe.resolved_adt_tag = variant.tag;
          probe.label_key = "e" + info->name + "." + variant.name;
          probe.resolved_type = subject_type;
          if (!pattern_is_useful(probe, unguarded_patterns, subject_type))
            continue;
          if (!missing.empty()) missing += ", ";
          missing += variant.name;
        }
        if (!missing.empty()) {
          diagnostics_.error(
              diag::kNonExhaustiveSwitch, match.location(),
              "'match' on enum '" + info->name + "' does not cover " + missing +
                  "; name every variant or add a '_' arm");
        }
      }
    } else if (subject_type.is_struct() || subject_type.is_tuple() ||
               subject_type.is_array()) {
      diagnostics_.error(
          diag::kNonExhaustiveSwitch, match.location(),
          "'match' on '" + subject_type.to_string() +
              "' does not cover every possible value; add a '_' arm or cover "
              "every field and element");
    } else {
      diagnostics_.error(
          diag::kNonExhaustiveSwitch, match.location(),
          "'match' on '" + subject_type.to_string() +
              "' needs a '_' arm: the set of values is open, so the arms cannot "
              "be proven to cover it");
    }
  }

  symbols_ = incoming;
  for (const SymbolTable& state : completed) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, state);
  }

  if (!result_known) {
    match.set_type(Type::error());
    return Type::error();
  }
  match.set_type(result_type);
  // The value came out of an arm, so its ownership is the arm's: an owned string
  // or buffer is owned here too, which is what lets the binding that receives it
  // install the matching release. The first arm decides, because every arm
  // produces the same type and the same kind of value.
  ValueOwnership result_ownership = ValueOwnership::Trivial;
  if (!match.arms().empty() && match.arms().front().body)
    result_ownership = match.arms().front().body->ownership();
  if (result_ownership == ValueOwnership::Trivial &&
      (result_type.is_owned_string() || result_type.is_owned_array() ||
       result_type.is_dynamic_array() || result_type.is_pointer() ||
       contains_owned_array(result_type))) {
    result_ownership = ValueOwnership::Owned;
  }
  match.set_ownership(result_ownership);
  return result_type;
}

void TypeChecker::check_break(BreakStmt& statement) {
  if (loop_depth_ + switch_depth_ <= 0) {
    diagnostics_.error(diag::kBreakOutsideLoop, statement.location(),
                       "'break' is only allowed inside an enclosing loop or 'switch'");
  } else if (!loop_break_states_.empty()) {
    loop_break_states_.back().push_back(loop_exit_state_after_defer());
  }
}

void TypeChecker::check_continue(ContinueStmt& statement) {
  if (loop_depth_ <= 0) {
    diagnostics_.error(diag::kContinueOutsideLoop, statement.location(),
                       "'continue' is only allowed inside an enclosing loop");
  } else if (!loop_continue_states_.empty()) {
    loop_continue_states_.back().push_back(loop_exit_state_after_defer());
  }
}

SymbolTable TypeChecker::loop_exit_state_after_defer() const {
  SymbolTable state = symbols_;
  if (loop_deferred_scope_depths_.empty()) return state;
  const size_t first_scope = loop_deferred_scope_depths_.back();
  for (size_t scope_index = deferred_calls_.size();
       scope_index > first_scope; --scope_index) {
    const auto& cleanups = deferred_calls_[scope_index - 1];
    for (auto cleanup = cleanups.rbegin(); cleanup != cleanups.rend(); ++cleanup) {
      if (cleanup->allocation_id == 0 || !cleanup->call) continue;
      const string& callee = cleanup->call->callee();
      const bool releases_owner = callee == "memory.deallocate" ||
          callee == "memory.shared_release" || callee == "array.owned_release" ||
          callee == "file.close" || callee == "mutex.destroy" ||
          callee == "memory.secure_release" || callee == "memory.unmap_file" ||
          callee == "socket.close";
      if (!releases_owner || state.allocation_is_moved(cleanup->allocation_id))
        continue;
      if (callee == "array.owned_release" &&
          state.has_live_borrow(cleanup->allocation_id))
        continue;
      state.mark_allocation_moved(cleanup->allocation_id);
    }
  }
  return state;
}

bool TypeChecker::promote_returned_local(ReturnStmt& statement) {
  if (!current_return_type_.is_pointer()) return false;
  if (!statement.has_value()) return false;
  const Expr& value = *statement.value();
  if (value.kind() != Expr::Kind::Name) return false;
  const auto& name = static_cast<const NameExpr&>(value);
  const Symbol* source = symbols_.lookup(name.name());
  if (source == nullptr) return false;
  // Only a plain local value is promoted. Everything already pointer-shaped or
  // already managed has its own return rule, and running this one would claim a
  // storage decision another rule already made.
  if (source->borrowed || source->owns_allocation || source->shared_allocation ||
      source->manual_allocation)
    return false;
  const Type payload = current_return_type_.element_type();
  if (!payload.is_valid() || payload.is_pointer()) return false;
  if (!(source->type == payload)) return false;
  // The payload rule is the explicit allocation's: either a bulk release reclaims
  // the block whole, or the shape is one the collector owns. Anything else would
  // hand the allocator a field walk it cannot run.
  const bool bulk_reclaimable =
      !requires_deterministic_cleanup(payload) ||
      (arena_eligible_payload(payload) && !contains_qualified_field(payload)) ||
      is_structurally_cyclic(payload, struct_field_table_);
  if (!bulk_reclaimable) return false;
  const bool shared = current_return_shared_;
  statement.set_implicit_promotion(name.name(), shared);
  Expr& mutable_value = const_cast<Expr&>(value);
  mutable_value.set_type(current_return_type_);
  mutable_value.set_ownership(shared ? ValueOwnership::Shared
                                     : ValueOwnership::Owned);
  mutable_value.set_transfers_ownership();
  symbols_.mark_field_moved(name.name(), "");
  return true;
}

void TypeChecker::check_return(ReturnStmt& statement) {
  // An inferred closure return still has to pass every escape and ownership
  // rule a spelled return type does. Inference only decides the type; it must
  // not short-circuit the checks that reject an arena-bound, manual, moving or
  // borrowed value leaving the frame.
  Type value_type;
  bool value_prechecked = false;
  if (!current_return_type_.is_valid()) {
    if (!inferring_closure_return_) return;
    if (!statement.has_value()) {
      current_return_type_ = Type::void_type();
      return;
    }
    value_type = check_expression(const_cast<Expr&>(*statement.value()));
    if (value_type.is_valid()) current_return_type_ = value_type;
    value_prechecked = true;
  }

  if (!statement.has_value()) {
    if (!current_return_type_.is_void()) {
      diagnostics_.error(diag::kReturnValueRequired, statement.location(),
                         "'return' without a value in a function returning '" +
                             current_return_type_.to_string() + "'");
    }
    return;
  }

  // A promoted return is decided before the expression is checked. Everything the
  // ordinary check would say about it - its type, and that an owned field cannot
  // escape an aggregate - is true of a stack binding and false of one whose
  // storage is an allocation the caller receives, so the decision cannot come
  // after those answers are computed.
  const bool promoted = !value_prechecked && promote_returned_local(statement);
  // A returned `result.err(...)` or generic ADT/struct takes T and E from the
  // function's own return type while the return expression is checked.
  if (!value_prechecked) {
    const Type outer_expected_result = expected_result_type_;
    const Type outer_expected_value = expected_value_type_;
    if (current_return_type_.is_valid()) expected_value_type_ = current_return_type_;
    if (current_return_type_.is_result()) {
      register_generated_struct(current_return_type_);
      expected_result_type_ = current_return_type_;
    }
    value_type = promoted
        ? current_return_type_
        : check_expression(const_cast<Expr&>(*statement.value()));
    expected_result_type_ = outer_expected_result;
    expected_value_type_ = outer_expected_value;
  }
  if (statement.value()->ownership() == ValueOwnership::ArenaBound) {
    diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                       "arena-bound storage cannot escape through a return value");
  }
  if (statement.value()->ownership() == ValueOwnership::Manual) {
    diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                       "manual allocations cannot cross a function return; "
                       "release the allocation before returning");
  }
  if (!promoted)
    consume_field_move(const_cast<Expr&>(*statement.value()),
                       current_return_type_);
  if (current_return_type_.is_void()) {
    // Inference from a void expression is already the complete answer: the
    // closure returns nothing, so there is no value to compare or escape.
    if (value_prechecked && value_type.is_void()) return;
    diagnostics_.error(diag::kVoidReturnsValue, statement.location(),
                       "function returns 'void' but 'return' has a value of type '" +
                           value_type.to_string() + "'");
    return;
  }
  // An interface is `{ data_ptr, vtable_ptr }`: handing one back that refers to a
  // local of this frame would leave the caller holding a pointer into storage the
  // return destroys, so only a value already shaped as the interface may leave.
  if (value_type.is_valid() && interface_of(current_return_type_) != nullptr &&
      interface_of(value_type) == nullptr) {
    diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                       "cannot return '" + value_type.to_string() + "' as '" +
                           interface_of(current_return_type_)->name +
                           "': the interface would refer to an object that dies "
                           "with this function");
  } else if (value_type.is_valid() && current_return_type_ != value_type &&
      !interface_accepts(current_return_type_, value_type)) {
    if (is_null_pointer_literal(*statement.value()) &&
        current_return_type_.is_pointer()) {
      const_cast<Expr&>(*statement.value()).set_type(current_return_type_);
    } else if (current_return_type_.is_c_function_pointer() &&
        (value_type.is_function() || value_type.is_c_function_pointer())) {
      try_degrade_to_c_fn_ptr(const_cast<Expr&>(*statement.value()),
                              current_return_type_,
                              statement.value()->location());
    } else {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "function returns '" + current_return_type_.to_string() +
                             "' but this 'return' yields '" + value_type.to_string() + "'");
    }
  }
  const bool returns_borrowed = !current_return_borrow_parameter_.empty();
  if (contains_borrowed_field(value_type) && !returns_borrowed &&
      !(value_type.is_struct() &&
        is_async_state_struct(value_type.struct_name()))) {
    diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                       "an aggregate holding borrowed references cannot escape through a return value");
  }
  if (returns_borrowed) {
    const Symbol* source = find_borrow_origin(*statement.value());
    const bool self_field_reborrow =
        current_return_borrow_parameter_ == "self" &&
        ((statement.value()->kind() == Expr::Kind::MemberAccess &&
          statement.value()->ownership() == ValueOwnership::Trivial) ||
         (statement.value()->kind() == Expr::Kind::Unary &&
          static_cast<const UnaryExpr&>(*statement.value()).op() ==
              UnaryOp::AddressOf));
    if (source && !source->borrow_targets.empty()) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "borrow of '" + source->name +
                             "' selects between multiple owners");
    } else if (source && source->borrow_conditional) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "borrow of '" + source->name +
                             "' may not be live on every branch");
    } else if (!current_return_borrow_allocation_id_ || !source ||
               !source->borrowed ||
               source->allocation_id != current_return_borrow_allocation_id_) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "returned borrow must come from the declared source parameter '" +
                             current_return_borrow_parameter_ + "'");
    } else if (!current_return_mutable_borrow_ && source->mutable_borrow &&
               !self_field_reborrow) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "an immutable returned borrow cannot alias a mutable borrowed source");
    } else if (current_return_mutable_borrow_ &&
               ((statement.value()->ownership() != ValueOwnership::MutableBorrowed &&
                 !self_field_reborrow) ||
                !source->mutable_borrow)) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "mutable borrow return requires the declared mutable source");
    } else {
      const_cast<Expr&>(*statement.value()).set_ownership(
          current_return_mutable_borrow_ ? ValueOwnership::MutableBorrowed
                                         : ValueOwnership::Borrowed);
    }
  }
  if (contains_array_view(value_type) && !returns_borrowed) {
    diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                       "borrowed array views can only escape through a source-bound borrow return");
  }
  if (current_return_type_.is_pointer() && !current_return_shared_ &&
      !returns_borrowed) {
    std::string cleanup_callee;
    if (statement.value()->kind() == Expr::Kind::Name) {
      const Symbol* source = find_root_symbol(*statement.value(), symbols_);
      if (source) cleanup_callee = source->cleanup_callee;
    } else if (statement.value()->kind() == Expr::Kind::Call) {
      const auto& call = static_cast<const CallExpr&>(*statement.value());
      const FunctionSignature* signature = find_function(call.callee());
      cleanup_callee = signature && !signature->return_resource_domain.empty()
          ? cleanup_for_return_domain(signature->return_resource_domain)
          : cleanup_for_owner_producer(call.callee());
    }
    const std::string expected_cleanup =
        cleanup_for_return_domain(current_return_resource_domain_);
    if (!cleanup_callee.empty() && !is_plain_memory_cleanup(cleanup_callee) &&
        cleanup_callee != expected_cleanup) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "returned resource does not match the function's owned resource domain");
    } else if (!cleanup_callee.empty() &&
               !is_plain_memory_cleanup(cleanup_callee) &&
               current_return_resource_domain_.empty()) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "specialized owned resources require an 'owned <resource>' return type");
    } else if (!current_return_resource_domain_.empty() &&
               cleanup_callee != expected_cleanup) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "owned resource return requires a value from the declared resource domain");
    }
  }
  bool value_is_shared = statement.value()->ownership() == ValueOwnership::Shared;
  if (statement.value()->kind() == Expr::Kind::Name) {
    const Symbol* source = find_root_symbol(*statement.value(), symbols_);
    value_is_shared = value_is_shared || (source && source->shared_allocation);
  }
  if (current_return_shared_ && !value_is_shared) {
    diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                       "shared return requires a shared reference");
  } else if (!current_return_shared_ && value_is_shared) {
    diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                       "shared references require a shared return type");
  } else if (((current_return_type_.is_pointer() &&
               !current_return_type_.is_unowned_ffi_pointer()) ||
              current_return_type_.is_owned_array() ||
              contains_owned_array(current_return_type_)) &&
             !current_return_shared_ &&
             !returns_borrowed &&
             statement.value()->ownership() != ValueOwnership::Owned) {
    diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                       "owned pointer return requires an owned pointer; borrowed or raw pointers cannot escape");
  }
  // A promoted binding has no pointer type to match: the allocation supplies one,
  // which is why this rule (and only this rule) stands aside for it.
  if (!promoted &&
      (current_return_type_.is_pointer() || current_return_type_.is_owned_array() ||
       current_return_type_.is_owned_string() ||
       current_return_type_.is_dynamic_array() ||
       contains_owned_array(current_return_type_) ||
       is_owned_element_type(current_return_type_)) &&
      statement.value()->kind() == Expr::Kind::Name && !returns_borrowed) {
    const Symbol* source = find_root_symbol(*statement.value(), symbols_);
    if (source && source->manual_allocation) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "manual allocations cannot escape through a return value");
    } else if (source && source->type != current_return_type_) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "an owned field cannot escape an aggregate individually");
    } else if (source && source->borrowed) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "a borrowed pointer cannot escape through a return value");
    } else if (source && source->owns_allocation && !source->moved &&
               reject_move_after_defer(*source, statement.value()->location(),
                                       "return")) {
    } else if (source && source->owns_allocation && !source->moved &&
               symbols_.has_live_borrow(source->allocation_id)) {
      diagnostics_.error(diag::kTypeMismatch, statement.value()->location(),
                         "cannot return an owner while an array view is live");
    } else if (source && source->owns_allocation && !source->moved) {
      const_cast<Expr&>(*statement.value()).set_transfers_ownership();
      symbols_.mark_allocation_moved(source->allocation_id);
    }
  }
}

// Labels declared inside a group body. A nested attempt's own body is reached only
// through an expression, so it is not walked: its labels belong to that group.
static void collect_group_labels(const Stmt& statement,
                                 std::unordered_set<std::string>& labels) {
  switch (statement.kind()) {
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      labels.insert(label.name());
      if (label.body()) collect_group_labels(*label.body(), labels);
      return;
    }
    case Stmt::Kind::Block: {
      for (const StmtPtr& child : static_cast<const BlockStmt&>(statement).statements())
        collect_group_labels(*child, labels);
      return;
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(statement);
      collect_group_labels(branch.then_branch(), labels);
      if (branch.else_branch()) collect_group_labels(*branch.else_branch(), labels);
      return;
    }
    case Stmt::Kind::While:
      collect_group_labels(static_cast<const WhileStmt&>(statement).body(), labels);
      return;
    case Stmt::Kind::Switch: {
      for (const SwitchCase& arm : static_cast<const SwitchStmt&>(statement).cases())
        if (arm.body) collect_group_labels(*arm.body, labels);
      return;
    }
    default:
      return;
  }
}

// The success and error payloads of a `Result<T, E>` shape, or false when the type
// is not one. `Ok` and `Err` must both carry a payload, because an attempt always
// needs a value to produce and an error to route.
static bool result_payloads(const Type& subject_type, Type& value_type,
                            Type& error_type, int& ok_tag) {
  if (!subject_type.is_adt()) return false;
  const AdtVariant* ok_variant = nullptr;
  const AdtVariant* err_variant = nullptr;
  for (const AdtVariant& variant : subject_type.adt_variants()) {
    if (variant.name == "Ok") ok_variant = &variant;
    else if (variant.name == "Err") err_variant = &variant;
  }
  if (ok_variant == nullptr || err_variant == nullptr ||
      !ok_variant->has_payload() || !err_variant->has_payload())
    return false;
  value_type = ok_variant->payload_type();
  error_type = err_variant->payload_type();
  ok_tag = ok_variant->tag;
  return true;
}

// The arm list every attempt form shares. `value_type` is invalid for a statement
// group, where `fallback` is still legal but `resolve` is what carries a value out.
void TypeChecker::check_attempt_arms(std::vector<AttemptArm>& arms,
                                     const Type& error_type,
                                     const Type& value_type,
                                     const SourceLocation& location,
                                     bool require_termination) {
  // A payload-carrying error is an ADT; a payload-free one is the ordinary enum
  // catalog, and its variants are the integer constants the arms name.
  std::vector<std::pair<std::string, long long>> error_variants;
  if (error_type.is_adt()) {
    for (const AdtVariant& variant : error_type.adt_variants())
      error_variants.emplace_back(variant.name, variant.tag);
  } else if (error_type.is_enum()) {
    if (const EnumInfo* info = find_enum(error_type.enum_name()))
      error_variants = info->variants;
  }

  bool has_default = false;
  std::unordered_set<long long> covered;
  for (AttemptArm& arm : arms) {
    if (arm.is_default) {
      if (has_default) {
        diagnostics_.error(diag::kTypeMismatch, arm.location,
                           "this 'fetch_error' already routes the remaining "
                           "errors through 'error_type default'");
      }
      has_default = true;
      continue;
    }
    if (error_variants.empty()) {
      diagnostics_.error(diag::kTypeMismatch, arm.location,
                         "'" + error_type.to_string() +
                             "' has no variants to match; route it with "
                             "'error_type default'");
      continue;
    }
    for (const std::string& name : arm.variants) {
      long long matched_tag = -1;
      bool matched = false;
      for (const auto& variant : error_variants) {
        if (variant.first == name) {
          matched_tag = variant.second;
          matched = true;
          break;
        }
      }
      if (!matched) {
        diagnostics_.error(diag::kTypeMismatch, arm.location,
                           "'" + name + "' is not a variant of the error type '" +
                               error_type.to_string() + "'");
        continue;
      }
      if (!covered.insert(matched_tag).second) {
        diagnostics_.error(diag::kTypeMismatch, arm.location,
                           "'error_type " + name +
                               "' is handled by an earlier arm of this "
                               "'fetch_error'");
        continue;
      }
      arm.resolved_tags.push_back(static_cast<int>(matched_tag));
    }
  }
  if (!has_default) {
    for (const auto& variant : error_variants) {
      if (covered.count(variant.second) == 0) {
        diagnostics_.error(diag::kTypeMismatch, location,
                           "this 'fetch_error' does not handle 'error_type " +
                               variant.first + "'; add the arm or an "
                               "'error_type default'");
      }
    }
  }

  attempt_result_types_.push_back(value_type);
  for (AttemptArm& arm : arms) {
    if (!arm.body) continue;
    symbols_.push_scope();
    Symbol error_symbol{"error", error_type, BindingKind::Let, arm.location};
    symbols_.declare(std::move(error_symbol));
    check_statement(*arm.body);
    symbols_.pop_scope();
    if (require_termination && statement_can_fall_through(*arm.body)) {
      diagnostics_.error(diag::kTypeMismatch, arm.location,
                         "every 'fetch_error' arm must leave control: 'resolve "
                         "<value>;', 'fallback <value>;', 'return', or 'panic(...)'");
    }
  }
  attempt_result_types_.pop_back();
}

// `attempt { ... } fetch_error { ... }`. The body decides the error type: every
// `attempt <expr>` inside it must produce the same `E`. `resolve` decides the value
// type; a block with no `resolve` is a statement group and produces nothing.
Type TypeChecker::check_grouped_attempt(AttemptExpr& attempt) {
  attempt_group_stack_.push_back(AttemptGroup{});
  attempt_group_labels_.emplace_back();
  collect_group_labels(attempt.body(), attempt_group_labels_.back());
  for (const std::string& label : attempt_group_labels_.back())
    labels_inside_groups_.insert(label);

  const int prefixes_before = missing_attempt_prefix_count_;
  ++attempt_group_depth_;
  check_block(attempt.body_ref());
  --attempt_group_depth_;
  const AttemptGroup group = attempt_group_stack_.back();

  if (!group.error_type.is_valid()) {
    // A block with no fallible operation of its own is legal: it is a grouping
    // scope whose `resolve` supplies the value. Handlers could never run, so only
    // spelling them is rejected.
    if (!attempt.arms().empty() &&
        missing_attempt_prefix_count_ == prefixes_before) {
      diagnostics_.error(
          diag::kTypeMismatch, attempt.location(),
          "this 'fetch_error' can never run: the block has no 'attempt <expr>' to "
          "produce an error");
    }
  } else {
    attempt.set_error_type(group.error_type);
    attempt.set_ok_tag(-1);
    // An expression block has a value for every arm to produce, so an arm that
    // falls out of the handler leaves the block's slot unset. A statement block has
    // no such obligation: falling through is how it finishes.
    check_attempt_arms(attempt.arms_mut(), group.error_type, group.value_type,
                       attempt.location(),
                       /*require_termination=*/group.value_type.is_valid());
  }

  attempt_group_labels_.pop_back();
  attempt_group_stack_.pop_back();
  if (group.value_type.is_valid()) return group.value_type;
  return Type::void_type();
}

// `attempt <expr> fetch_error { ... }`, and the bare `attempt <expr>` that bubbles to
// the enclosing group.
Type TypeChecker::check_attempt(AttemptExpr& attempt) {
  if (attempt.form() == AttemptForm::Grouped) return check_grouped_attempt(attempt);

  const Type subject_type = check_expression(*attempt.subject_ref());
  if (!subject_type.is_valid()) return Type::error();
  Type value_type;
  Type error_type;
  int ok_tag = -1;
  if (!result_payloads(subject_type, value_type, error_type, ok_tag)) {
    diagnostics_.error(diag::kTypeMismatch, attempt.location(),
                       "'attempt' needs a 'Result<T, E>' value, not '" +
                           subject_type.to_string() + "'");
    return Type::error();
  }
  value_type = resolve_aggregate_type(value_type);
  error_type = resolve_aggregate_type(error_type);
  attempt.set_ok_tag(ok_tag);
  attempt.set_error_type(error_type);

  if (attempt.form() == AttemptForm::Bubble) {
    if (attempt_group_stack_.empty()) {
      diagnostics_.error(diag::kTypeMismatch, attempt.location(),
                         "'attempt <expr>' needs a 'fetch_error' block, or an "
                         "enclosing grouped 'attempt' to bubble to");
      return Type::error();
    }
    AttemptGroup& group = attempt_group_stack_.back();
    if (group.error_type.is_valid() && group.error_type != error_type) {
      diagnostics_.error(diag::kTypeMismatch, attempt.location(),
                         "this 'attempt' produces error '" + error_type.to_string() +
                             "', but the enclosing block handles '" +
                             group.error_type.to_string() + "'");
    } else {
      group.error_type = error_type;
    }
    return value_type;
  }

  check_attempt_arms(attempt.arms_mut(), error_type, value_type, attempt.location(),
                     /*require_termination=*/true);
  return value_type;
}

Type TypeChecker::check_expression(Expr& expr) {
  record_parameter_use(expr, checking_lvalue_ ? BorrowEffectWrite
                                              : BorrowEffectRead);
  Type type = Type::error();
  switch (expr.kind()) {
    case Expr::Kind::IntegerLiteral: {
      const auto& lit = static_cast<const IntegerLiteralExpr&>(expr);
      if (lit.suffix() == "i8") type = Type::i8_type();
      else if (lit.suffix() == "i16") type = Type::i16_type();
      else if (lit.suffix() == "i32") type = Type::i32_type();
      else if (lit.suffix() == "i64") type = Type::i64_type();
      else if (lit.suffix() == "u8") type = Type::u8_type();
      else if (lit.suffix() == "u16") type = Type::u16_type();
      else if (lit.suffix() == "u32") type = Type::u32_type();
      else if (lit.suffix() == "u64") type = Type::u64_type();
      else type = Type::int_type();
      break;
    }
    case Expr::Kind::FloatLiteral: {
      const auto& lit = static_cast<const FloatLiteralExpr&>(expr);
      if (lit.suffix() == "f32") type = Type::f32_type();
      else type = Type::f64_type();
      break;
    }
    case Expr::Kind::CharLiteral:
      type = Type::char_type();
      break;
    case Expr::Kind::Await: {
      // Outside an `async` state machine (or inside a `task_scope`), `await`
      // is valid on a typed `Task<T>` handle and synchronizes with the
      // scheduler using work-helping. Awaiting any non-Task value outside an
      // `async` body remains an error.
      const auto& awaited = static_cast<const AwaitExpr&>(expr);
      const Type op_type = check_expression(const_cast<Expr&>(awaited.operand()));
      if (op_type.is_task()) {
        type = resolve_aggregate_type(op_type.element_type());
        break;
      }
      diagnostics_.error(diag::kInvalidAwait, awaited.location(),
                         "'await' must be a standalone statement in the body of an "
                         "'async' function or await a 'Task<T>' handle");
      type = Type::error();
      break;
    }
    case Expr::Kind::Launch: {
      type = check_launch(static_cast<LaunchExpr&>(expr));
      break;
    }
    case Expr::Kind::Match: {
      type = check_match(static_cast<MatchExpr&>(expr));
      break;
    }
    case Expr::Kind::Attempt: {
      type = check_attempt(static_cast<AttemptExpr&>(expr));
      break;
    }
    case Expr::Kind::Is: {
      auto& test = static_cast<IsExpr&>(expr);
      const Type subject_type = check_expression(const_cast<Expr&>(test.subject()));
      if (!subject_type.is_valid()) {
        type = Type::error();
        break;
      }
      if (!subject_type.is_adt()) {
        diagnostics_.error(diag::kTypeMismatch, test.location(),
                           "'is' tests an enum variant, but the left side has type '" +
                               subject_type.to_string() + "'");
        type = Type::error();
        break;
      }
      // A hand-built or legacy test without a Pattern is lifted to the variant
      // pattern the flat fields describe, so every `is` goes through the shared
      // pattern checker.
      PatternPtr& pattern_ptr = test.pattern_ref();
      if (!pattern_ptr) {
        auto variant = std::make_unique<Pattern>(PatternKind::Variant,
                                                 test.location());
        variant->pattern_enum_name = test.adt_name();
        variant->pattern_variant_name = test.variant_name();
        variant->has_parens = !test.bindings().empty();
        for (const SwitchPatternBinding& binding : test.bindings()) {
          auto element = std::make_unique<Pattern>(PatternKind::Binding,
                                                   binding.location);
          element->binding.name = binding.name;
          element->binding.location = binding.location;
          element->binding.type = binding.type;
          element->binding.has_explicit_type = binding.has_explicit_type;
          variant->elements.push_back(std::move(element));
        }
        pattern_ptr = std::move(variant);
      }
      Pattern& pattern = *pattern_ptr;
      // A unit variant spelled as a dotted path (`Status.Waiting`) arrives as a
      // literal label and a bare variant name (`Waiting`) as a binding; both are
      // resolved to a variant pattern by the shared checker below. Anything else
      // cannot be tested by `is`.
      if (pattern.kind != PatternKind::Variant &&
          pattern.kind != PatternKind::Literal &&
          pattern.kind != PatternKind::Binding) {
        diagnostics_.error(diag::kTypeMismatch, pattern.location,
                           "'is' tests a variant pattern");
        type = Type::error();
        break;
      }
      std::vector<Symbol> collected;
      PatternCheckContext context;
      context.construct = "is";
      context.consuming = false;
      context.binding_kind = BindingKind::Let;
      context.bindings = &collected;
      check_pattern(pattern, subject_type, context);
      if (pattern.kind != PatternKind::Variant) {
        if (!context.had_error) {
          diagnostics_.error(diag::kTypeMismatch, pattern.location,
                             "'is' tests a variant pattern");
        }
        type = Type::error();
        break;
      }
      test.set_resolved_tag(pattern.resolved_adt_tag);
      // Keep the flat binding list populated for consumers that have not moved
      // to the Pattern tree yet.
      std::vector<SwitchPatternBinding> flattened;
      flattened.reserve(collected.size());
      for (const Symbol& symbol : collected) {
        SwitchPatternBinding binding;
        binding.name = symbol.name;
        binding.type = symbol.type;
        binding.location = symbol.location;
        flattened.push_back(std::move(binding));
      }
      test.bindings_mut() = std::move(flattened);
      type = Type::bool_type();
      break;
    }
    case Expr::Kind::Closure: {
      type = check_closure(static_cast<ClosureExpr&>(expr));
      break;
    }
    case Expr::Kind::Cast: {
      auto& cast = static_cast<CastExpr&>(expr);
      const Type op_type = check_expression(const_cast<Expr&>(cast.operand()));
      const Type target = resolve_aggregate_type(cast.target_type());
      cast.set_target_type(target);
      if (op_type.is_valid() && target.is_valid()) {
        bool valid_cast = false;
        if (op_type.is_numeric() && target.is_numeric()) valid_cast = true;
        else if (op_type.is_bool() && target.is_integer()) valid_cast = true;
        else if (op_type.is_integer() && target.is_bool()) valid_cast = true;
        else if (op_type.is_char() && target.is_integer()) valid_cast = true;
        else if (op_type.is_integer() && target.is_char()) valid_cast = true;
        else if (op_type.is_pointer() && target.is_pointer() &&
                 !op_type.is_owned_pointer() && !op_type.is_shared_pointer() &&
                 !target.is_owned_pointer() && !target.is_shared_pointer()) {
          // Raw FFI pointer reinterpret cast (e.g. ptr void -> ptr fn(...),
          // ptr uint8 -> ptr uint32 for SPIR-V bytecode).
          valid_cast = true;
        } else if (op_type.is_string() && target.is_pointer() &&
                   !target.is_owned_pointer() && !target.is_shared_pointer() &&
                   ((target.element_type().is_integer() &&
                     target.element_type().bit_width() == 8) ||
                    target.element_type().is_void())) {
          // Null-terminated Nirqoba string literal/slice to C string pointer.
          valid_cast = true;
        }

        if (!valid_cast) {
          diagnostics_.error(diag::kTypeMismatch, cast.location(),
                             "cannot cast value of type '" + op_type.to_string() +
                             "' to '" + target.to_string() + "'");
          type = Type::error();
        } else {
          type = target;
        }
      }
      break;
    }
        case Expr::Kind::Conditional: {
      auto& conditional = static_cast<ConditionalExpr&>(expr);
      const Type cond_type =
          check_expression(const_cast<Expr&>(conditional.condition()));
      if (cond_type.is_valid() && !cond_type.is_bool()) {
        diagnostics_.error(diag::kTypeMismatch,
                           conditional.condition().location(),
                           "'?:' condition must be 'bool', not '" +
                               cond_type.to_string() + "'");
      }
      const Type then_type =
          check_expression(const_cast<Expr&>(conditional.then_value()));
      const Type else_type =
          check_expression(const_cast<Expr&>(conditional.else_value()));
      if (!then_type.is_valid() || !else_type.is_valid()) break;
      if (then_type != else_type) {
        diagnostics_.error(
            diag::kTypeMismatch, conditional.location(),
            "both branches of '?:' must have the same type; the true branch is '" +
                then_type.to_string() + "' and the false branch is '" +
                else_type.to_string() + "'");
        type = Type::error();
        break;
      }
      // A branch that owns a buffer would leave by moving, and a conditional has
      // one destination for two paths: the result would be an owner whose source
      // is still an owner. Choosing which binding to use is fine; choosing which
      // buffer to own is not.
      if (then_type.is_owned_string() || then_type.is_owned_array() ||
          then_type.is_dynamic_array() || then_type.is_owned_pointer()) {
        diagnostics_.error(
            diag::kTypeMismatch, conditional.location(),
            "a '?:' cannot choose between values of type '" +
                then_type.to_string() +
                "': each branch owns a buffer, so the result would have two "
                "possible owners");
        type = Type::error();
        break;
      }
      type = then_type;
      break;
    }
    case Expr::Kind::StringLiteral:
      type = Type::string_type();
      break;
    case Expr::Kind::BoolLiteral:
      type = Type::bool_type();
      break;
    case Expr::Kind::Name: {
      auto& name = static_cast<NameExpr&>(expr);
      const Symbol* symbol = lookup_symbol_or_capture(name.name());
      if (symbol == nullptr) {
        if (const ConstInfo* constant = find_const(name.name())) {
          name.set_folded_constant(constant->value);
          type = constant->type;
          name.set_ownership(ValueOwnership::Trivial);
        } else if (const FunctionSignature* fn_sig = find_function(name.name())) {
          if (!current_module_.empty() && !fn_sig->module_name.empty() &&
              current_module_ != fn_sig->module_name &&
              fn_sig->visibility == Visibility::Private) {
            diagnostics_.error(diag::kPrivateAccessViolation, name.location(),
                               "cannot access private function '" + fn_sig->name +
                                   "' from outside module '" + fn_sig->module_name + "'");
            type = Type::error();
          } else {
            name.set_function_ref_symbol(
                ensure_function_ref_thunk(*fn_sig, name.location()));
            name.set_c_fn_symbol(fn_sig->symbol);
            type = Type::function_type(fn_sig->parameter_types, fn_sig->return_type);
            name.set_ownership(ValueOwnership::Trivial);
          }
        } else {
          diagnostics_.error(diag::kUndefinedName, name.location(),
                             "use of undeclared variable '" + name.name() + "'");
        }
      } else {
        type = symbol->type;
        if (symbol->readonly_detached) {
          diagnostics_.error(diag::kUseAfterFree, name.location(),
                             "working value '" + name.name() +
                                 "' was detached; assign the value returned by "
                                 "detach() before using it");
        }
        if (symbol->arena_id != 0) {
          name.set_arena_id(symbol->arena_id);
          name.set_arena_kind(symbol->arena_kind);
        }
        if (symbol->borrowed)
          name.set_ownership(symbol->mutable_borrow
              ? ValueOwnership::MutableBorrowed : ValueOwnership::Borrowed);
        else if (symbol->shared_allocation)
          name.set_ownership(ValueOwnership::Shared);
        else if (symbol->arena_bound)
          name.set_ownership(ValueOwnership::ArenaBound);
        else if (symbol->manual_allocation)
          name.set_ownership(ValueOwnership::Manual);
        else if (symbol->owns_allocation)
          name.set_ownership(ValueOwnership::Owned);
        else if (symbol->type.is_managed_pointer())
          name.set_ownership(ValueOwnership::GcManaged);
        else if (symbol->type.is_pointer())
          name.set_ownership(ValueOwnership::Raw);
        if (symbol->borrowed && !borrow_owner_is_live(*symbol)) {
          diagnostics_.error(diag::kTypeMismatch, name.location(),
                             "borrow of '" + borrow_owner_name(*symbol) +
                                 "' is used after its owner's lifetime");
        }
        if (symbol->moved) {
          diagnostics_.error(diag::kUseAfterFree, name.location(),
                             "use of '" + name.name() +
                                 "' after its allocation was deallocated");
        }
        if (!checking_lvalue_ && !checking_aggregate_base_ &&
            !checking_borrow_operand_ && symbol->type.is_struct() &&
            has_live_mutable_access(symbol->allocation_id, {})) {
          diagnostics_.error(diag::kTypeMismatch, name.location(),
                             "cannot read aggregate '" + name.name() +
                                 "' while a mutable borrow of it is live");
        }
        // A partially initialized aggregate may only be used field by field; copy,
        // move, return, argument passing and other whole-value uses are rejected.
        if (!checking_lvalue_ && !checking_aggregate_base_ &&
            symbol->type.is_struct() && !symbol->uninitialized_fields.empty()) {
          diagnostics_.error(diag::kTypeMismatch, name.location(),
                             "aggregate '" + name.name() +
                                 "' is partially initialized; initialize all of its "
                                 "fields before using it as a whole");
        }
      }
      break;
    }
    case Expr::Kind::Readonly:
      type = check_readonly_expression(static_cast<ReadonlyExpr&>(expr));
      break;
    case Expr::Kind::Call:
      type = check_call(static_cast<CallExpr&>(expr));
      // A call that produces an owned string produces a buffer, exactly like one
      // that produces a pointer: the value is owned whatever the callee was.
      if (type.is_owned_string()) expr.set_ownership(ValueOwnership::Owned);
      if (type.is_pointer()) {
        auto& call = static_cast<CallExpr&>(expr);
        const FunctionSignature* signature = find_function(call.callee());
        if (call.arena_id() != 0) {
          // An allocation from a tracked arena/pool keeps its arena identity
          // instead of falling back to the ordinary owned-pointer category.
          expr.set_ownership(ValueOwnership::ArenaBound);
        } else if (call.callee() == "memory.manual_allocate")
          expr.set_ownership(ValueOwnership::Manual);
        else if (call.callee() == "memory.shared_allocate" ||
                 call.callee() == "memory.shared_retain")
          expr.set_ownership(ValueOwnership::Shared);
        else if (signature && signature->returns_borrowed)
          expr.set_ownership(signature->returns_mutable_borrow
                                 ? ValueOwnership::MutableBorrowed
                                 : ValueOwnership::Borrowed);
        else if (signature && signature->returns_shared)
          expr.set_ownership(ValueOwnership::Shared);
        else
          expr.set_ownership(expression_creates_owned_pointer(expr) ||
                                     (signature && !signature->is_external &&
                                      signature->return_type.is_pointer())
                                 ? ValueOwnership::Owned : ValueOwnership::Raw);
      } else if (type.is_managed_pointer()) {
        expr.set_ownership(ValueOwnership::GcManaged);
      } else if (type.is_owned_array()) {
        expr.set_ownership(ValueOwnership::Owned);
      } else if (type.is_dynamic_array()) {
        // A dynamic array owns its element buffer exactly like an owned array;
        // only the growth path differs. Classifying the value as owned is what
        // lets a move recognize it later, when the destructor is installed.
        expr.set_ownership(ValueOwnership::Owned);
      } else if (contains_owned_array(type) || is_owned_element_type(type)) {
        if (expr.kind() == Expr::Kind::Call || expr.kind() == Expr::Kind::StructInit ||
            expr.kind() == Expr::Kind::TupleLiteral || expr.kind() == Expr::Kind::Name)
          expr.set_ownership(ValueOwnership::Owned);
      } else if (type.is_array_view()) {
        bool mutable_view = false;
        if (expr.kind() == Expr::Kind::Call) {
          const auto& call = static_cast<const CallExpr&>(expr);
          const FunctionSignature* signature = find_function(call.callee());
          mutable_view = call.callee() == "memory.array_view_mut" ||
                         (signature && signature->returns_mutable_borrow);
        } else if (expr.kind() == Expr::Kind::Name) {
          const Symbol* symbol = symbols_.lookup(
              static_cast<const NameExpr&>(expr).name());
          mutable_view = symbol && symbol->mutable_borrow;
        }
        expr.set_ownership(
            mutable_view ? ValueOwnership::MutableBorrowed
                         : ValueOwnership::Borrowed);
      }
      break;
    case Expr::Kind::Unary: {
      auto& unary = static_cast<UnaryExpr&>(expr);
      const bool previous_borrow_operand = checking_borrow_operand_;
      if (unary.op() == UnaryOp::AddressOf) checking_borrow_operand_ = true;
      const Type operand_type = check_expression(const_cast<Expr&>(unary.operand()));
      checking_borrow_operand_ = previous_borrow_operand;
      if (!operand_type.is_valid()) break;

      switch (unary.op()) {
        case UnaryOp::PreIncrement:
        case UnaryOp::PreDecrement:
        case UnaryOp::PostIncrement:
        case UnaryOp::PostDecrement: {
          // `++`/`--` read a stored value, add or subtract one, and write it back.
          // The operand therefore has to name writable storage the program may
          // mutate; a computed value has nowhere for the update to land.
          const bool adds = unary.op() == UnaryOp::PreIncrement ||
                            unary.op() == UnaryOp::PostIncrement;
          const string spelling = adds ? "++" : "--";
          const Expr::Kind operand_kind = unary.operand().kind();
          const bool writable =
              operand_kind == Expr::Kind::Name ||
              operand_kind == Expr::Kind::MemberAccess ||
              operand_kind == Expr::Kind::Index ||
              (operand_kind == Expr::Kind::Unary &&
               static_cast<const UnaryExpr&>(unary.operand()).op() ==
                   UnaryOp::Dereference);
          const Symbol* symbol =
              writable ? find_root_symbol(unary.operand(), symbols_) : nullptr;
          string immutable_subject;
          bool immutable_is_field = false;
          if (!writable) {
            diagnostics_.error(
                diag::kTypeMismatch, unary.location(),
                "operator '" + spelling +
                    "' updates a stored value, so it needs a variable, field, "
                    "element or dereference");
            type = Type::error();
          } else if (!operand_type.is_numeric()) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "operator '" + spelling +
                                   "' requires a numeric operand, not '" +
                                   operand_type.to_string() + "'");
            type = Type::error();
          } else if (write_through_immutable_borrow(
                         unary.operand(), immutable_subject,
                         immutable_is_field)) {
            diagnostics_.error(
                diag::kTypeMismatch, unary.location(),
                immutable_is_field
                    ? "cannot write through borrowed field '" +
                          immutable_subject + "'; declare it 'borrow mut'"
                    : "cannot write through immutable borrowed pointer '" +
                          immutable_subject + "'");
            type = Type::error();
          } else if (write_through_immutable_pointer(
                         unary.operand(), immutable_subject)) {
            diagnostics_.error(
                diag::kImmutableAssignment, unary.location(),
                "cannot write through a pointer to '" + immutable_subject +
                    "', which was declared immutable; declare it with 'var' to "
                    "mutate it");
            type = Type::error();
          } else if (symbol == nullptr && operand_kind == Expr::Kind::Name &&
                     static_cast<const NameExpr&>(unary.operand()).folded_constant().is_valid()) {
            diagnostics_.error(
                diag::kImmutableAssignment, unary.location(),
                "cannot mutate module constant '" +
                    static_cast<const NameExpr&>(unary.operand()).name() + "'");
            type = Type::error();
          } else if (symbol != nullptr && !symbol->is_mutable()) {
            diagnostics_.error(
                diag::kImmutableAssignment, unary.location(),
                "'" + symbol->name + "' was declared as " +
                    string(binding_kind_spelling(symbol->binding)) +
                    " and cannot be mutated; declare it with 'var' to mutate it");
            type = Type::error();
          } else {
            type = operand_type;
          }
          break;
        }
        case UnaryOp::Negate:
        case UnaryOp::Plus:
          if (!operand_type.is_numeric()) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "operator '" + string(unary_op_spelling(unary.op())) +
                                   "' requires a numeric operand, not '" +
                                   operand_type.to_string() + "'");
            type = Type::error();
          } else {
            type = operand_type;
          }
          break;
        case UnaryOp::LogicalNot:
          if (!operand_type.is_bool()) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "operator '!' requires a 'bool' operand, not '" +
                                   operand_type.to_string() + "'");
            type = Type::error();
          } else {
            type = Type::bool_type();
          }
          break;
        case UnaryOp::BitwiseNot:
          if (!operand_type.is_integer()) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "operator '~' requires an integer operand, not '" +
                                   operand_type.to_string() + "'");
            type = Type::error();
          } else {
            type = operand_type;
          }
          break;
        case UnaryOp::AddressOf: {
          // §8.2: only expressions with a stable storage location have an address.
          const Expr::Kind operand_kind = unary.operand().kind();
          const bool addressable =
              operand_kind == Expr::Kind::Name ||
              operand_kind == Expr::Kind::MemberAccess ||
              operand_kind == Expr::Kind::Index ||
              (operand_kind == Expr::Kind::Unary &&
               static_cast<const UnaryExpr&>(unary.operand()).op() ==
                   UnaryOp::Dereference);
          const bool is_folded_const =
              (operand_kind == Expr::Kind::Name &&
               static_cast<const NameExpr&>(unary.operand()).folded_constant().is_valid()) ||
              (operand_kind == Expr::Kind::MemberAccess &&
               static_cast<const MemberAccessExpr&>(unary.operand()).folded_constant().is_valid());
          // A `register` binding has no address at all: it is the SSA value it
          // names, which is what lets lowering keep it out of the stack.
          if (const Symbol* origin = find_root_symbol(unary.operand(), symbols_)) {
            if (origin->tracked_working) {
              diagnostics_.error(
                  diag::kTypeMismatch, unary.location(),
                  "cannot take the address of tracked working value '" +
                      origin->name + "'; use it as a value or mutate it in place");
              type = Type::error();
              break;
            }
            if (symbols_.has_readonly_working_for(origin->name)) {
              diagnostics_.error(
                  diag::kTypeMismatch, unary.location(),
                  "cannot take the address of '" + origin->name +
                      "' while a tracked working value shares its storage");
              type = Type::error();
              break;
            }
            if (Symbol* mutable_origin = symbols_.lookup_mut(origin->name))
              mutable_origin->readonly_address_taken = true;
          }
          if (operand_kind == Expr::Kind::Name) {
            const string& name = static_cast<const NameExpr&>(unary.operand()).name();
            if (const Symbol* binding = lookup_symbol_or_capture(name);
                binding != nullptr && binding->register_binding) {
              diagnostics_.error(diag::kTypeMismatch, unary.location(),
                                 "cannot take the address of '" + name +
                                     "', which was declared with 'register'");
              type = Type::error();
              break;
            }
          }
          // A packed array element is a bit field inside a byte: it has no byte
          // of its own to address, so the address is refused rather than formed
          // at an offset that points into the neighbouring element.
          if (operand_kind == Expr::Kind::Index &&
              unary.operand().type().is_bit_packed_element()) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "cannot take the address of a packed array "
                               "element; read or write it by index");
            type = Type::error();
            break;
          }
          if (!addressable || is_folded_const) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               is_folded_const
                                   ? "cannot take the address of compile-time constant"
                                   : "operator '&' requires a variable, field, element or "
                                     "dereference with a stable address");
            type = Type::error();
          } else if (!operand_type.is_numeric() && !operand_type.is_bool() &&
                     !operand_type.is_pointer() && !operand_type.is_struct() &&
                     !operand_type.is_string() && !operand_type.is_char() &&
                     !operand_type.is_adt()) {
            // Owned containers, views, tuples, fixed arrays and managed references
            // are not addressable yet: a raw alias into them could bypass
            // deterministic destruction or the collector's write barrier.
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "taking the address of '" + operand_type.to_string() +
                                   "' is not supported yet");
            type = Type::error();
          } else {
            string immutable_subject;
            bool immutable_is_field = false;
            if (operand_kind == Expr::Kind::Unary &&
                static_cast<const UnaryExpr&>(unary.operand()).op() ==
                    UnaryOp::Dereference &&
                write_through_immutable_borrow(unary.operand(),
                                               immutable_subject,
                                               immutable_is_field)) {
              diagnostics_.error(
                  diag::kTypeMismatch, unary.location(),
                  immutable_is_field
                      ? "cannot take an address through immutable borrowed field '" +
                            immutable_subject + "'"
                      : "cannot take an address through immutable borrowed pointer '" +
                            immutable_subject + "'");
              type = Type::error();
              break;
            }
            const Symbol* origin = find_borrow_origin(unary.operand());
            const BorrowPathSet paths = find_borrow_paths(unary);
            const Symbol* conflict = origin && origin->allocation_id != 0
                ? symbols_.find_conflicting_borrow(
                      origin->allocation_id, false, paths,
                      origin->borrowed ? origin->name : std::string{})
                : nullptr;
            if (origin && origin->borrowed && !origin->borrow_targets.empty()) {
              diagnostics_.error(
                  diag::kTypeMismatch, unary.location(),
                  "borrow of '" + origin->name +
                      "' selects between multiple owners");
              type = Type::error();
            } else if (origin && origin->borrowed && origin->borrow_conditional) {
              diagnostics_.error(
                  diag::kTypeMismatch, unary.location(),
                  "borrow of '" + origin->name +
                      "' may not be live on every branch");
              type = Type::error();
            } else if (conflict ||
                       (origin && active_borrow_conflicts(
                                      origin->allocation_id, paths, false))) {
              diagnostics_.error(
                  diag::kTypeMismatch, unary.location(),
                  "cannot create a borrow of '" +
                      borrow_display(borrow_owner_name(*origin), paths) +
                      "' while a mutable borrow is live");
              if (conflict)
                diagnostics_.note(diag::kTypeMismatch, conflict->location,
                                  "conflicting borrow is active here");
              type = Type::error();
            } else {
              type = Type::pointer_type(operand_type);
            }
          }
          break;
        }
        case UnaryOp::Dereference: {
          if (!operand_type.is_pointer() || operand_type.is_managed_pointer()) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "operator '*' requires a raw pointer operand, not '" +
                                   operand_type.to_string() + "'");
            type = Type::error();
            break;
          }
          const Symbol* pointer_symbol = nullptr;
          if (unary.operand().kind() == Expr::Kind::Name)
            pointer_symbol = symbols_.lookup(
                static_cast<const NameExpr&>(unary.operand()).name());
          if (pointer_symbol && pointer_symbol->nullable &&
              nonnull_proven_.count(pointer_symbol->name) == 0) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "'*' requires a non-null pointer; check '" +
                                   pointer_symbol->name + "' with 'is nullptr' first");
            type = Type::error();
          } else {
            type = operand_type.element_type();
          }
          break;
        }
      }
      break;
    }
    case Expr::Kind::Binary: {
      auto& binary = static_cast<BinaryExpr&>(expr);
      const Type lhs_type = check_expression(const_cast<Expr&>(binary.lhs()));
      const Type rhs_type = check_expression(const_cast<Expr&>(binary.rhs()));
      if (!lhs_type.is_valid() || !rhs_type.is_valid()) break;

      const string spelling(binary_op_spelling(binary.op()));

      if (binary.op() == BinaryOp::Divide || binary.op() == BinaryOp::Remainder) {
        if (binary.rhs().kind() == Expr::Kind::IntegerLiteral) {
          const auto& lit = static_cast<const IntegerLiteralExpr&>(binary.rhs());
          if (lit.value() == 0) {
            diagnostics_.error(diag::kConstDivisionByZero, binary.rhs().location(),
                               "division by constant zero");
          }
        }
      }

      switch (binary.op()) {
        case BinaryOp::Add:
        case BinaryOp::Subtract:
        case BinaryOp::Multiply:
        case BinaryOp::Divide:
        case BinaryOp::Exponentiate:
          // `+` on strings concatenates. The result is a fresh buffer, so it is
          // owned: nothing else can be responsible for releasing it, and both
          // string kinds mix freely because the bytes are what matter.
          if (lhs_type.is_string() && rhs_type.is_string()) {
            if (binary.op() != BinaryOp::Add) {
              diagnostics_.error(diag::kTypeMismatch, binary.location(),
                                 "operator '" + spelling + "' is not defined for strings");
              type = Type::error();
            } else {
              type = Type::owned_string_type();
              expr.set_ownership(ValueOwnership::Owned);
            }
            break;
          }
          // An operator on a trait type is the trait's method. Rewriting the tree
          // here means ownership, borrow checking and code generation all follow
          // the ordinary method call, with no second path to keep in step.
          if (lhs_type.is_struct() && !lhs_type.is_string() &&
              (binary.op() == BinaryOp::Add ||
               binary.op() == BinaryOp::Subtract)) {
            const char* interface_name =
                binary.op() == BinaryOp::Add ? "Add" : "Sub";
            const std::string key =
                std::string(interface_name) + " for " + lhs_type.struct_name();
            if (impls_.count(key) != 0) {
              const std::string method =
                  binary.op() == BinaryOp::Add ? "add" : "sub";
              std::vector<ExprPtr> operands;
              operands.push_back(std::move(binary.rhs_ref()));
              auto call = std::make_unique<CallExpr>(
                  binary.location(), std::move(binary.lhs_ref()), method,
                  std::move(operands));
              binary.set_desugared(std::move(call));
              type = check_expression(const_cast<Expr&>(binary.desugared()));
              break;
            }
          }
          if (!lhs_type.is_numeric() || !rhs_type.is_numeric()) {
            diagnostics_.error(diag::kTypeMismatch, binary.location(),
                               "operator '" + spelling + "' requires numeric operands, found '" +
                                   lhs_type.to_string() + "' and '" + rhs_type.to_string() + "'");
            type = Type::error();
          } else if (lhs_type != rhs_type) {
            diagnostics_.error(diag::kTypeMismatch, binary.location(),
                               "mismatched operand types for '" + spelling + "': '" +
                                   lhs_type.to_string() + "' and '" + rhs_type.to_string() + "'");
            type = Type::error();
          } else {
            type = lhs_type;
          }
          break;
        case BinaryOp::Remainder:
        case BinaryOp::BitwiseAnd:
        case BinaryOp::BitwiseOr:
        case BinaryOp::BitwiseXor:
        case BinaryOp::ShiftLeft:
        case BinaryOp::ShiftRight:
          if (!lhs_type.is_integer() || !rhs_type.is_integer()) {
            diagnostics_.error(diag::kTypeMismatch, binary.location(),
                               "operator '" + spelling + "' requires integer operands, found '" +
                                   lhs_type.to_string() + "' and '" + rhs_type.to_string() + "'");
            type = Type::error();
          } else if (lhs_type != rhs_type) {
            diagnostics_.error(diag::kTypeMismatch, binary.location(),
                               "mismatched operand types for '" + spelling + "': '" +
                                   lhs_type.to_string() + "' and '" + rhs_type.to_string() + "'");
            type = Type::error();
          } else {
            type = lhs_type;
          }
          break;
        case BinaryOp::Equal:
        case BinaryOp::NotEqual:
          if (is_null_pointer_literal(binary.lhs()) ||
              is_null_pointer_literal(binary.rhs())) {
            // `nullptr` adopts the other operand's pointer type, so `p is nullptr`
            // compares two pointers rather than a pointer and an integer zero.
            const Type& other = is_null_pointer_literal(binary.lhs()) ? rhs_type : lhs_type;
            // A `@Nullable` scalar answers the same question a nullable pointer
            // does - is there a value? - so `@Nullable int` compares against
            // nullptr without the payload having to pretend to be a pointer.
            if (!other.is_pointer() && !other.is_nullable_scalar()) {
              diagnostics_.error(diag::kTypeMismatch, binary.location(),
                                 "nullptr can only be compared with a pointer or a "
                                 "'@Nullable' value, not '" +
                                     other.to_string() + "'");
              type = Type::error();
              break;
            }
            if (is_null_pointer_literal(binary.lhs()))
              const_cast<Expr&>(binary.lhs()).set_type(other);
            else
              const_cast<Expr&>(binary.rhs()).set_type(other);
            type = Type::bool_type();
            break;
          }
          // `a == b` on a type that implements `Eq` is `a.eq(b)`, which is the
          // only way a struct says what its equality means.
          if (lhs_type.is_struct() && !lhs_type.is_string() &&
              (binary.op() == BinaryOp::Equal ||
               binary.op() == BinaryOp::NotEqual) &&
              impls_.count("Eq for " + lhs_type.struct_name()) != 0) {
            std::vector<ExprPtr> operands;
            operands.push_back(std::move(binary.rhs_ref()));
            auto call = std::make_unique<CallExpr>(
                binary.location(), std::move(binary.lhs_ref()), "eq",
                std::move(operands));
            ExprPtr desugared = std::move(call);
            // `a != b` is the negation of the equality: `!a.eq(b)`. The
            // trait decides what equality means, and the operator only negates
            // its answer.
            if (binary.op() == BinaryOp::NotEqual) {
              desugared = std::make_unique<UnaryExpr>(
                  binary.location(), UnaryOp::LogicalNot, std::move(desugared));
            }
            binary.set_desugared(std::move(desugared));
            type = check_expression(const_cast<Expr&>(binary.desugared()));
            break;
          }
          // Text compares by content, never by address, and the two string
          // kinds compare with each other because both name byte buffers.
          if (lhs_type.is_string() && rhs_type.is_string()) {
            type = Type::bool_type();
            break;
          }
          if (lhs_type != rhs_type) {
            diagnostics_.error(diag::kTypeMismatch, binary.location(),
                               "cannot compare values of different types for equality: '" +
                                   lhs_type.to_string() + "' and '" + rhs_type.to_string() + "'");
            type = Type::error();
          } else {
            type = Type::bool_type();
          }
          break;
        case BinaryOp::Less:
        case BinaryOp::LessEqual:
        case BinaryOp::Greater:
        case BinaryOp::GreaterEqual:
          // `char` is an ordered code unit, so range checks such as
          // `c >= '0' && c <= '9'` are ordinary comparisons.
          if ((!lhs_type.is_numeric() && !lhs_type.is_char()) ||
              (!rhs_type.is_numeric() && !rhs_type.is_char())) {
            diagnostics_.error(diag::kTypeMismatch, binary.location(),
                               "comparison operator '" + spelling + "' requires numeric operands, found '" +
                                   lhs_type.to_string() + "' and '" + rhs_type.to_string() + "'");
            type = Type::error();
          } else if (lhs_type != rhs_type) {
            diagnostics_.error(diag::kTypeMismatch, binary.location(),
                               "mismatched operand types for comparison '" + spelling + "': '" +
                                   lhs_type.to_string() + "' and '" + rhs_type.to_string() + "'");
            type = Type::error();
          } else {
            type = Type::bool_type();
          }
          break;
        case BinaryOp::LogicalAnd:
        case BinaryOp::LogicalOr:
          if (!lhs_type.is_bool() || !rhs_type.is_bool()) {
            diagnostics_.error(diag::kTypeMismatch, binary.location(),
                               "logical operator '" + spelling + "' requires 'bool' operands, found '" +
                                   lhs_type.to_string() + "' and '" + rhs_type.to_string() + "'");
            type = Type::error();
          } else {
            type = Type::bool_type();
          }
          break;
      }
      break;
    }
    case Expr::Kind::ArrayLiteral:
      type = check_array_literal(static_cast<ArrayLiteralExpr&>(expr));
      break;
    case Expr::Kind::TupleLiteral:
      type = check_tuple_literal(static_cast<TupleLiteralExpr&>(expr));
      break;
    case Expr::Kind::Index:
      type = check_index_expr(static_cast<IndexExpr&>(expr));
      break;
    case Expr::Kind::MemberAccess:
      type = check_member_access(static_cast<MemberAccessExpr&>(expr));
      break;
    case Expr::Kind::StructInit:
      type = check_struct_init(static_cast<StructInitExpr&>(expr));
      break;
  }
  if ((contains_owned_array(type) || is_owned_element_type(type)) &&
      (expr.kind() == Expr::Kind::StructInit || expr.kind() == Expr::Kind::TupleLiteral ||
       expr.kind() == Expr::Kind::Call || expr.kind() == Expr::Kind::Name ||
       expr.kind() == Expr::Kind::Attempt || expr.kind() == Expr::Kind::Match))
    expr.set_ownership(ValueOwnership::Owned);
  expr.set_type(type);
  return type;
}

const StructInfo* TypeChecker::find_struct(const string& name) const {
  const string resolved = resolve_module_alias(name);
  // Qualified names are looked up verbatim.
  if (resolved.find('.') != string::npos) {
    auto it = structs_.find(resolved);
    return it != structs_.end() ? &it->second : nullptr;
  }
  // A bare name first means "the struct in the module I am checking", which is
  // what a file uses for its own declarations.
  if (!current_module_.empty()) {
    auto local = structs_.find(current_module_ + "." + resolved);
    if (local != structs_.end()) return &local->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = structs_.find(resolved);
    if (selective != structs_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          structs_, resolved, [](const StructInfo& s) {
            return s.visibility == Visibility::Public;
          }, "type")) {
    return imported;
  }
  // Falling back to the root module keeps single-file programs and the root
  // module's own names working.
  auto it = structs_.find(resolved);
  return it != structs_.end() ? &it->second : nullptr;
}

const TypeAliasInfo* TypeChecker::find_type_alias(const string& name) const {
  const string resolved = resolve_module_alias(name);
  if (resolved.find('.') != string::npos) {
    auto it = type_aliases_.find(resolved);
    return it != type_aliases_.end() ? &it->second : nullptr;
  }
  if (!current_module_.empty()) {
    auto local = type_aliases_.find(current_module_ + "." + resolved);
    if (local != type_aliases_.end()) return &local->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = type_aliases_.find(resolved);
    if (selective != type_aliases_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          type_aliases_, resolved, [](const TypeAliasInfo& a) {
            return a.visibility == Visibility::Public;
          }, "type alias")) {
    return imported;
  }
  auto it = type_aliases_.find(resolved);
  return it != type_aliases_.end() ? &it->second : nullptr;
}

// A member is reachable from another module only when the declaration made it
// public: everything else defaults to private.
static bool member_visible_to(const std::string& module_name,
                              Visibility visibility,
                              const std::string& current_module) {
  if (visibility == Visibility::Public) return true;
  if (module_name.empty()) return true;
  return module_name == current_module;
}

// Defined below, beside the generic instantiation it belongs to.
static std::string mangle_generic_symbol(const std::string& base,
                                         const std::vector<Type>& type_args);

Type TypeChecker::check_static_call(CallExpr& call,
                                    const std::string& type_name) {
  std::string member = call.callee();
  if (const std::size_t dot = member.rfind('.'); dot != std::string::npos)
    member = member.substr(dot + 1);
  const auto check_arguments = [&]() {
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
  };
  // Look up the class directly first (preserving module qualification such as
  // `bank.Account` so classes with the same name in different modules never
  // collide).
  std::string class_name = type_name;
  Type owner_type = Type::struct_type(class_name);
  if (const GenericStructInfo* generic = find_generic_struct(class_name)) {
    if (call.type_arguments().empty()) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "generic class '" + type_name +
                             "' needs its type arguments: name the instance "
                             "the method acts on");
      check_arguments();
      return Type::error();
    }
    unordered_set<string> active;
    owner_type = instantiate_generic_struct(*generic, call.type_arguments(),
                                             call.location(), active, false);
    if (!owner_type.is_struct()) return Type::error();
  }
  const ClassInfo* owner = find_class(owner_type.struct_name());
  if (owner == nullptr) {
    diagnostics_.error(diag::kUndefinedName, call.location(),
                       "undefined class '" + type_name + "'");
    check_arguments();
    return Type::error();
  }
  // Check class-level visibility (in addition to static method visibility) so
  // `private class` declarations remain inaccessible through an alias.
  if (const StructInfo* class_struct =
          find_struct(owner->module_name.empty()
                          ? owner->name
                          : owner->module_name + "." + owner->name)) {
    if (!member_visible_to(class_struct->module_name, class_struct->visibility,
                           checked_module_)) {
      diagnostics_.error(diag::kPrivateAccessViolation, call.location(),
                         "class '" + owner_type.struct_name() + "' is private");
      check_arguments();
      return Type::error();
    }
  }
  const FunctionDecl* resolved_declaration = nullptr;
  std::vector<Type> generic_prechecked;
  if (const GenericMethodInfo* generic_method =
          find_generic_method(owner_type.struct_name(), member)) {
    if (!generic_method->is_static) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "'" + member + "' is a method of '" +
                             owner_type.struct_name() +
                             "'; call it on an instance, not on the class");
      check_arguments();
      return Type::error();
    }
    if (!member_visible_to(owner->module_name, generic_method->visibility,
                           checked_module_)) {
      diagnostics_.error(diag::kPrivateAccessViolation, call.location(),
                         "static method '" + member + "' of '" +
                             owner_type.struct_name() + "' is private");
      check_arguments();
      return Type::error();
    }
    const FunctionDecl* concrete = nullptr;
    const std::string instance = instantiate_generic_method(
        call, *generic_method, &generic_prechecked, &concrete);
    if (instance.empty() || concrete == nullptr) return Type::error();
    resolved_declaration = concrete;
  } else {
    const auto method = owner->methods.find(member);
    if (method == owner->methods.end()) {
      diagnostics_.error(diag::kUnknownField, call.location(),
                         "class '" + owner_type.struct_name() +
                             "' has no static method '" + member + "'");
      check_arguments();
      return Type::error();
    }
    const FunctionDecl& declaration = *method->second;
    if (!declaration.is_static()) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "'" + member + "' is a method of '" +
                             owner_type.struct_name() +
                             "'; call it on an instance, not on the class");
      check_arguments();
      return Type::error();
    }
    if (!member_visible_to(owner->module_name, declaration.visibility(),
                           checked_module_)) {
      diagnostics_.error(diag::kPrivateAccessViolation, call.location(),
                         "static method '" + member + "' of '" +
                             owner_type.struct_name() + "' is private");
      check_arguments();
      return Type::error();
    }
    resolved_declaration = method->second;
  }
  const FunctionDecl& declaration = *resolved_declaration;
  const vector<Parameter>& declared = declaration.parameters();
  if (call.arguments().size() != declared.size()) {
    diagnostics_.error(diag::kPrintArity, call.location(),
                       "static method '" + member + "' of '" +
                           owner_type.struct_name() + "' expects " +
                           to_string(declared.size()) + " argument" +
                           (declared.size() == 1 ? "" : "s") + ", but " +
                           to_string(call.arguments().size()) + " were given");
  }
  const size_t count = std::min(call.arguments().size(), declared.size());
  vector<Type> parameter_types;
  vector<Type> argument_types;
  parameter_types.reserve(count);
  argument_types.reserve(count);
  for (size_t index = 0; index < count; ++index) {
    Type expected = declared[index].type;
    if (!owner->module_name.empty()) {
      const std::string saved_module = current_module_;
      current_module_ = owner->module_name;
      expected = resolve_aggregate_type(expected);
      current_module_ = saved_module;
    } else {
      expected = resolve_aggregate_type(expected);
    }
    const Type outer_expected = expected_value_type_;
    expected_value_type_ = expected;
    const Type actual =
        index < generic_prechecked.size()
            ? generic_prechecked[index]
            : check_expression(const_cast<Expr&>(*call.arguments()[index]));
    expected_value_type_ = outer_expected;
    parameter_types.push_back(expected);
    argument_types.push_back(actual);
    const bool borrowed_owned_text =
        expected.is_string() && !expected.is_owned_string() &&
        actual.is_owned_string();
    if (actual.is_valid() && actual != expected && !borrowed_owned_text &&
        !interface_accepts(expected, actual)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[index]->location(),
                         "argument " + to_string(index + 1) + " of '" +
                             member + "' must be of type '" +
                             expected.to_string() + "', not '" +
                             actual.to_string() + "'");
    }
  }
  transfer_method_arguments(call, declared, parameter_types, argument_types,
                            /*parameter_offset=*/0);
  for (size_t index = count; index < call.arguments().size(); ++index)
    if (index >= generic_prechecked.size())
      check_expression(const_cast<Expr&>(*call.arguments()[index]));
  // The symbol is the one the declaration was emitted under: a module other
  // than the entry one registers its functions under its qualified name.
  const std::string written = owner->module_name.empty()
                                  ? declaration.name()
                                  : owner->module_name + "." + declaration.name();
  const auto emitted_it = functions_.find(written);
  const FunctionSignature* emitted =
      emitted_it != functions_.end() ? &emitted_it->second : find_function(written);
  call.set_resolved_symbol(
      emitted != nullptr && !emitted->symbol.empty() ? emitted->symbol
                                                    : declaration.name());
  if (!owner->module_name.empty()) {
    const std::string saved_module = current_module_;
    current_module_ = owner->module_name;
    const Type resolved_return = resolve_aggregate_type(declaration.return_type());
    current_module_ = saved_module;
    return resolved_return;
  }
  return resolve_aggregate_type(declaration.return_type());
}

bool TypeChecker::admit_instantiation(const std::string& template_key,
                                      const std::vector<Type>& type_args,
                                      const SourceLocation& location,
                                      bool charge) {
  constexpr int kMaxTypeNesting = 32;
  constexpr int kMaxSynchronousDepth = 32;
  constexpr int kMaxTemplateInstances = 128;

  // (a) A type argument has to stay shallow: each instantiation of a template
  // that passes its own argument back in deeper grows this by one, forever.
  for (const Type& argument : type_args) {
    if (type_nesting_depth(argument) <= kMaxTypeNesting) continue;
    if (reported_unbounded_templates_.insert(template_key).second) {
      diagnostics_.error(
          diag::kGenericInstantiationUnbounded, location,
          "template '" + template_key + "' was asked for a type argument nested "
          "more than " + std::to_string(kMaxTypeNesting) +
              " levels deep; the instantiation does not converge");
    }
    return false;
  }

  // (b) The synchronous chain is bounded too, so a recursion that stays shallow
  // at every single step but never reaches an already-built instance still stops.
  if (instantiation_depth_ > kMaxSynchronousDepth) {
    if (reported_unbounded_templates_.insert(template_key).second) {
      diagnostics_.error(
          diag::kGenericInstantiationUnbounded, location,
          "instantiating '" + template_key + "' recursed more than " +
              std::to_string(kMaxSynchronousDepth) +
              " synchronous levels deep; the instantiation does not converge");
    }
    return false;
  }

  // (c) The per-template counter only ever grows. A struct or enum door charges
  // a request made from inside another instantiation: that is the work a
  // recursion creates by re-resolving field trees, and it can explode without
  // ever producing a new spelling. Ordinary top-level mentions of the same
  // template are not charged, so writing `Box<int>` in many signatures is fine.
  // Once the budget is spent, every later request - from a worklist, a field walk
  // or another instance - is refused rather than allowed to keep allocating. The
  // function door only reads the counter here and charges a genuinely new
  // instance separately, so repeated calls to one instantiation cost nothing.
  int& count = template_instantiation_counts_[template_key];
  if (charge) ++count;
  if (count > kMaxTemplateInstances) {
    if (reported_unbounded_templates_.insert(template_key).second) {
      diagnostics_.error(
          diag::kGenericInstantiationUnbounded, location,
          "template '" + template_key + "' needs more than " +
              std::to_string(kMaxTemplateInstances) +
              " instantiations; the instantiation does not converge");
    }
    return false;
  }
  return true;
}

bool TypeChecker::reserve_generic_instance(const std::string& template_key,
                                           const SourceLocation& location) {
  constexpr int kMaxTemplateInstances = 128;
  int& count = template_instantiation_counts_[template_key];
  if (count >= kMaxTemplateInstances) {
    if (reported_unbounded_templates_.insert(template_key).second) {
      diagnostics_.error(
          diag::kGenericInstantiationUnbounded, location,
          "template '" + template_key + "' needs more than " +
              std::to_string(kMaxTemplateInstances) +
              " instantiations; the instantiation does not converge");
    }
    return false;
  }
  ++count;
  return true;
}

Type TypeChecker::instantiate_generic_struct(const GenericStructInfo& info,
                                             const vector<Type>& type_args,
                                             const SourceLocation& location,
                                             unordered_set<string>& active,
                                             bool behind_pointer) {
  SynchronousInstantiationGuard instantiation_guard(instantiation_depth_);
  const string canonical_base =
      (info.module_name.empty() || info.module_name == entry_module_)
          ? info.name
          : info.module_name + "." + info.name;
  if (!admit_instantiation(canonical_base, type_args, location,
                           /*charge=*/instantiation_depth_ > 1))
    return Type::error();
  if (type_args.size() != info.type_parameters.size()) {
    diagnostics_.error(diag::kTypeMismatch, location,
                       "generic struct '" + info.name + "' expects " +
                           to_string(info.type_parameters.size()) +
                           " type argument(s), found " +
                           to_string(type_args.size()));
    return Type::error();
  }
  if (!verify_declared_bounds(info.is_class ? "generic class" : "generic struct",
                              info.name, info.type_parameters, info.bounds,
                              type_args, location))
    return Type::error();
  string canonical = canonical_base + "<";
  for (size_t i = 0; i < type_args.size(); ++i) {
    if (i > 0) canonical += ", ";
    canonical += type_args[i].to_string();
  }
  canonical += ">";

  if (const StructInfo* existing = find_struct(canonical)) {
    // The instance may have been built by struct field validation, before the
    // generic impl blocks were catalogued: no clone was made then. Ask again
    // here, so a later `let Box<int>` still finds `size()` and `drop()`.
    instantiate_generic_impls(info.name, canonical, type_args);
    if (active.count(canonical) != 0) {
      if (!behind_pointer) {
        diagnostics_.error(diag::kTypeMismatch, location,
                           "recursive struct '" + canonical +
                               "' has infinite size without pointer indirection");
        return Type::error();
      }
      return Type::struct_type(canonical, {}, canonical_base, type_args, info.repr_c);
    }
    vector<pair<string, Type>> fields;
    fields.reserve(existing->fields.size());
    active.insert(canonical);
    for (const Parameter& field : existing->fields) {
      fields.emplace_back(field.name,
                          resolve_aggregate_type(field.type, active, false));
    }
    active.erase(canonical);
    return Type::struct_type(canonical, move(fields), canonical_base, type_args,
                             info.repr_c);
  }

  if (instantiating_structs_.count(canonical) != 0) {
    if (!behind_pointer) {
      diagnostics_.error(diag::kTypeMismatch, location,
                         "recursive struct '" + canonical +
                             "' has infinite size without pointer indirection");
      return Type::error();
    }
    return Type::struct_type(canonical, {}, canonical_base, type_args);
  }

  instantiating_structs_.insert(canonical);
  active.insert(canonical);
  unordered_map<string, Type> subst;
  for (size_t i = 0; i < info.type_parameters.size(); ++i) {
    subst.emplace(info.type_parameters[i], type_args[i]);
  }

  StructInfo inst;
  inst.name = canonical;
  inst.location = info.location;
  inst.module_name = info.module_name;
  inst.visibility = info.visibility;
  inst.repr_c = info.repr_c;
  vector<pair<string, Type>> field_pairs;
  field_pairs.reserve(info.fields.size());
  {
    const std::string saved_module = current_module_;
    current_module_ = info.module_name;
    for (const Parameter& template_field : info.fields) {
      Parameter concrete = template_field;
      concrete.type = resolve_aggregate_type(
          substitute_type_variables(template_field.type, subst), active, false);
      if (contains_array_view(concrete.type)) {
        diagnostics_.error(diag::kTypeMismatch, concrete.location,
                           "borrowed array views cannot be stored in aggregates");
      }
      field_pairs.emplace_back(concrete.name, concrete.type);
      inst.fields.push_back(move(concrete));
    }
    current_module_ = saved_module;
  }
  validate_struct_field_contracts(inst.fields, diagnostics_, inst.repr_c);
  active.erase(canonical);
  instantiating_structs_.erase(canonical);

  structs_.emplace(canonical, move(inst));
  struct_field_table_[canonical] = field_pairs;
  // Generic impl blocks are cloned per concrete target, and this is the list of
  // targets the program actually asked for.
  instantiated_generic_structs_.emplace_back(info.name, canonical, type_args);
  // The target now exists, so the generic impl blocks that match it can clone
  // their methods against it. Only the clones' bodies wait for the end of the
  // pass; their signatures and catalog entries are available to any call written
  // after this instantiation.
  instantiate_generic_impls(info.name, canonical, type_args);
  // A generic class's methods are templates too: this instance gets its own
  // clone of each, checked against the concrete receiver.
  if (info.is_class) {
    ClassInfo& owner = classes_[canonical];
    owner.name = canonical;
    owner.module_name = info.module_name;
    for (const FunctionDecl* source : info.methods) {
      if (source == nullptr) continue;
      if (source->is_generic()) {
        // A method with its own type parameters is specialized per call site.
        GenericMethodInfo method;
        method.declaration = source;
        method.name = source->name();
        method.owner_canonical = canonical;
        method.owner_module = info.module_name;
        method.symbol_base = canonical_base + "_" + source->name();
        method.symbol_owner_arguments = type_args;
        method.owner_substitution = subst;
        method.owner_type_parameters = info.type_parameters;
        method.module_name = info.module_name;
        method.visibility = source->visibility();
        method.location = source->location();
        method.type_parameters = source->type_parameters();
        method.bounds = source->bounds();
        method.template_has_self = false;
        method.is_static = source->is_static();
        method.has_concrete_owner = true;
        method.program = info.program;
        register_generic_method_template(method);
        continue;
      }
      const std::string instance_name = canonical_base + "_" + source->name();
      const std::string symbol = mangle_generic_symbol(instance_name, type_args);
      if (!reserve_generic_instance(instance_name, info.location)) continue;
      std::unique_ptr<FunctionDecl> instance =
          instantiate_generic_function(*source, symbol, subst);
      if (!instance) continue;
      instance->set_monomorphization(instance_name, type_args);
      instance->set_link_symbol(symbol);
      instance->set_static(source->is_static());
      if (!source->is_static()) {
        Parameter receiver;
        receiver.name = "self";
        receiver.type = Type::pointer_type(Type::struct_type(canonical));
        receiver.borrowed = true;
        receiver.mutable_borrow = true;
        instance->parameters().insert(instance->parameters().begin(), receiver);
      }
      {
        const std::string saved_module = current_module_;
        current_module_ = info.module_name;
        resolve_declaration_types(*instance);
        current_module_ = saved_module;
      }
      functions_[symbol] = make_signature(*instance, symbol, info.module_name);
      // The module-qualified insert below can rehash `classes_`, which frees the
      // node `owner` refers to. Reaching it through the map again on every use
      // keeps the write inside the live table instead of into freed storage.
      classes_[canonical].methods[source->name()] = instance.get();
      PendingGenericImplMethod pending;
      pending.declaration = std::move(instance);
      pending.receiver = canonical;
      pending.symbol = symbol;
      pending.instance_name = instance_name;
      pending.module_name = info.module_name;
      pending.program = info.program;
      pending_generic_impl_methods_.push_back(std::move(pending));
    }
  }
  if (is_structurally_cyclic(Type::struct_type(canonical, field_pairs),
                             struct_field_table_)) {
    cyclic_structs_.insert(canonical);
  }
  return Type::struct_type(canonical, move(field_pairs), canonical_base, type_args,
                           info.repr_c);
}

Type TypeChecker::instantiate_generic_enum(const GenericEnumInfo& info,
                                           const vector<Type>& type_args,
                                           const SourceLocation& location,
                                           unordered_set<string>& active,
                                           bool behind_pointer) {
  SynchronousInstantiationGuard instantiation_guard(instantiation_depth_);
  const string canonical_base =
      (info.module_name.empty() || info.module_name == entry_module_)
          ? info.name
          : info.module_name + "." + info.name;
  if (!admit_instantiation(canonical_base, type_args, location,
                           /*charge=*/instantiation_depth_ > 1))
    return Type::error();
  if (type_args.size() != info.type_parameters.size()) {
    diagnostics_.error(diag::kTypeMismatch, location,
                       "generic enum '" + info.name + "' expects " +
                           to_string(info.type_parameters.size()) +
                           " type argument(s), found " +
                           to_string(type_args.size()));
    return Type::error();
  }
  if (!verify_declared_bounds("generic enum", info.name, info.type_parameters,
                              info.bounds, type_args, location))
    return Type::error();
  string canonical = canonical_base + "<";
  for (size_t i = 0; i < type_args.size(); ++i) {
    if (i > 0) canonical += ", ";
    canonical += type_args[i].to_string();
  }
  canonical += ">";

  if (const AdtInfo* existing = find_adt(canonical)) {
    if (instantiating_adts_.count(canonical) != 0 ||
        active.count(canonical) != 0) {
      if (!behind_pointer) {
        diagnostics_.error(diag::kTypeMismatch, location,
                           "recursive enum '" + canonical +
                               "' has infinite size without pointer indirection");
        return Type::error();
      }
      return Type::adt_type(canonical, {}, canonical_base, type_args);
    }
    // The enum may have been built before its impl templates were cataloged;
    // ask for the clones again the way the struct path does.
    instantiate_generic_impls(info.name, canonical, type_args);
    return Type::adt_type(canonical, existing->variants, canonical_base, type_args);
  }

  if (instantiating_adts_.count(canonical) != 0) {
    if (!behind_pointer) {
      diagnostics_.error(diag::kTypeMismatch, location,
                         "recursive enum '" + canonical +
                             "' has infinite size without pointer indirection");
      return Type::error();
    }
    return Type::adt_type(canonical, {}, canonical_base, type_args);
  }

  instantiating_adts_.insert(canonical);
  active.insert(canonical);
  unordered_map<string, Type> subst;
  for (size_t i = 0; i < info.type_parameters.size(); ++i) {
    subst.emplace(info.type_parameters[i], type_args[i]);
  }

  AdtInfo inst;
  inst.name = canonical;
  inst.location = info.location;
  inst.module_name = info.module_name;
  inst.visibility = info.visibility;
  inst.generic_base_name = canonical_base;
  inst.type_arguments = type_args;
  int next_tag = 0;
  for (const GenericEnumVariant& tv : info.variants) {
    AdtVariant v;
    v.name = tv.name;
    v.tag = next_tag++;
    for (const Type& pty : tv.payload_types) {
      Type resolved_p =
          resolve_aggregate_type(substitute_type_variables(pty, subst), active, false);
      if (contains_array_view(resolved_p)) {
        diagnostics_.error(diag::kTypeMismatch, tv.location,
                           "borrowed array views cannot be stored in enum variants");
      }
      if (contains_borrowed_field(resolved_p)) {
        diagnostics_.error(diag::kTypeMismatch, tv.location,
                           "aggregates holding borrowed references cannot be stored in enum variants");
      }
      v.payload_types.push_back(move(resolved_p));
    }
    inst.variants.push_back(move(v));
  }
  active.erase(canonical);
  instantiating_adts_.erase(canonical);

  vector<AdtVariant> variants = inst.variants;
  adts_.emplace(canonical, move(inst));
  // `impl<T> Sized for Maybe<T>` clones its methods for this concrete target.
  instantiate_generic_impls(info.name, canonical, type_args);
  return Type::adt_type(canonical, move(variants), canonical_base, type_args);
}

// Collects the symbolic array lengths named in a type tree (`T[N]`). A symbolic
// length only has a meaning inside a generic declaration whose value parameters
// bind the name; anywhere else it is an unresolved length and an error.
static void collect_symbolic_array_lengths(const Type& type,
                                           vector<string>& symbols,
                                           int depth) {
  if (!type.is_valid() || depth > 64) return;
  const auto note = [&](const string& symbol) {
    if (find(symbols.begin(), symbols.end(), symbol) == symbols.end())
      symbols.push_back(symbol);
  };
  if (type.is_symbolic_array()) note(type.array_length_symbol());
  if (type.has_type_arguments()) {
    for (const Type& argument : type.type_arguments())
      collect_symbolic_array_lengths(argument, symbols, depth + 1);
  }
  if (type.is_array() || type.is_dynamic_array() || type.is_owned_array() ||
      type.is_array_view() || type.is_soa() || type.is_task() ||
      type.is_channel() || type.is_stream() || type.is_owned_pointer() ||
      type.is_shared_pointer() || type.is_managed_pointer() ||
      type.is_pointer()) {
    collect_symbolic_array_lengths(type.element_type(), symbols, depth + 1);
    return;
  }
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      collect_symbolic_array_lengths(element, symbols, depth + 1);
    return;
  }
  if (type.is_function() && !type.is_any_function()) {
    for (const Type& parameter : type.function_parameters())
      collect_symbolic_array_lengths(parameter, symbols, depth + 1);
    collect_symbolic_array_lengths(type.function_return_type(), symbols,
                                   depth + 1);
    return;
  }
  if (type.is_struct()) {
    for (const auto& field : type.struct_fields())
      collect_symbolic_array_lengths(field.second, symbols, depth + 1);
  }
}

static bool type_has_symbolic_array(const Type& type) {
  vector<string> symbols;
  collect_symbolic_array_lengths(type, symbols);
  return !symbols.empty();
}

Type TypeChecker::resolve_aggregate_type(const Type& type) {
  unordered_set<string> active;
  return resolve_aggregate_type(type, active, false);
}

Type TypeChecker::resolve_aggregate_type(const Type& type,
                                        unordered_set<string>& active,
                                        bool behind_pointer) {
  if (!type.is_valid()) return type;
  // `Shape` as an annotation is the interface's object, not a struct with fields
  // that no declaration introduced. A generic annotation (`Into<int>`) names one
  // of the template's instances, so the instance is materialized here before its
  // object type is built.
  if (type.is_struct() && type.struct_fields().empty()) {
    if (const InterfaceInfo* iface = instantiate_interface(type))
      return interface_object_type(iface->name);
  }
  if (type.is_array()) {
    const Type element =
        resolve_aggregate_type(type.element_type(), active, behind_pointer);
    if (type.is_symbolic_array())
      return Type::symbolic_array_type(element, type.array_length_symbol());
    return Type::array_type(element, type.array_length());
  }
  if (type.is_dynamic_array()) {
    return Type::dynamic_array_type(
        resolve_aggregate_type(type.element_type(), active, true));
  }
  if (type.is_tuple()) {
    vector<Type> elements;
    elements.reserve(type.tuple_elements().size());
    for (const Type& element : type.tuple_elements()) {
      elements.push_back(
          resolve_aggregate_type(element, active, behind_pointer));
    }
    return Type::tuple_type(move(elements));
  }
  if (type.is_soa())
    return Type::soa_type(
        resolve_aggregate_type(type.element_type(), active, true));
  if (type.is_owned_array())
    return Type::owned_array_type(
        resolve_aggregate_type(type.element_type(), active, true));
  if (type.is_owned_pointer())
    return Type::owned_pointer_type(
        resolve_aggregate_type(type.element_type(), active, true),
        type.resource_domain());
  if (type.is_shared_pointer())
    return Type::shared_pointer_type(
        resolve_aggregate_type(type.element_type(), active, true));
  if (type.is_managed_pointer())
    return Type::managed_pointer_type(
        resolve_aggregate_type(type.element_type(), active, true));
  if (type.is_array_view())
    return Type::array_view_type(
        resolve_aggregate_type(type.element_type(), active, true));
  if (type.is_task())
    return Type::task_type(resolve_aggregate_type(type.element_type(), active, true));
  if (type.is_channel())
    return Type::channel_type(
        resolve_aggregate_type(type.element_type(), active, true));
  if (type.is_stream())
    return Type::stream_type(
        resolve_aggregate_type(type.element_type(), active, true));
  if (type.is_function()) {
    if (type.is_any_function()) return type;
    vector<Type> params;
    params.reserve(type.function_parameters().size());
    for (const Type& param : type.function_parameters())
      params.push_back(resolve_aggregate_type(param, active, true));
    return Type::function_type(
        move(params),
        resolve_aggregate_type(type.function_return_type(), active, true));
  }
  if (type.is_async_mutex()) return Type::async_mutex_type();
  if (type.is_pointer()) {
    const Type resolved_element =
        resolve_aggregate_type(type.element_type(), active, true);
    return type.is_readonly_reference()
               ? Type::readonly_reference_type(resolved_element)
               : Type::pointer_type(resolved_element);
  }

  if (type.is_adt()) {
    if (!type.adt_variants().empty()) return type;
    if (const AdtInfo* adt = find_adt(type.adt_name())) {
      if (instantiating_adts_.count(adt->name) != 0 ||
          active.count(adt->name) != 0) {
        if (!behind_pointer) {
          diagnostics_.error(diag::kTypeMismatch, adt->location,
                             "recursive enum '" + adt->name +
                                 "' has infinite size without pointer indirection");
          return Type::error();
        }
        return Type::adt_type(adt->name, {}, adt->generic_base_name,
                              adt->type_arguments);
      }
      return Type::adt_type(adt->name, adt->variants, adt->generic_base_name,
                            adt->type_arguments);
    }
    return type;
  }

  if (type.has_type_arguments()) {
    const string& base = type.generic_base_name();
    vector<Type> resolved_args;
    resolved_args.reserve(type.type_arguments().size());
    for (const Type& arg : type.type_arguments()) {
      Type r = resolve_aggregate_type(arg, active, behind_pointer);
      if (!r.is_valid()) return Type::error();
      resolved_args.push_back(move(r));
    }
    // A generic alias is expanded before the aggregate catalogs are consulted:
    // `type Pair<T> = Box<T, T>` is transparent and leaves no alias name behind.
    if (const TypeAliasInfo* alias = find_type_alias(base)) {
      if (!alias->is_generic()) {
        diagnostics_.error(diag::kTypeMismatch, SourceLocation{},
                           "type alias '" + alias->name +
                               "' is not generic; it takes no type arguments");
        return Type::error();
      }
      if (!member_visible_to(alias->module_name, alias->visibility,
                             current_module_)) {
        diagnostics_.error(diag::kPrivateAccessViolation, SourceLocation{},
                           "cannot access private type alias '" + base + "'");
        return Type::error();
      }
      if (resolved_args.size() != alias->type_parameters.size()) {
        diagnostics_.error(
            diag::kTypeMismatch, SourceLocation{},
            "generic type alias '" + alias->name + "' expects " +
                to_string(alias->type_parameters.size()) +
                " type argument(s), found " +
                to_string(resolved_args.size()));
        return Type::error();
      }
      const string alias_key = "__galiash__:" +
          (alias->module_name.empty()
               ? alias->name
               : alias->module_name + "." + alias->name);
      if (!active.insert(alias_key).second) {
        diagnostics_.error(diag::kTypeMismatch, SourceLocation{},
                           "generic type alias '" + alias->name +
                               "' refers to itself through its target");
        return Type::error();
      }
      TypeSubstitution substitutions;
      for (size_t i = 0; i < alias->type_parameters.size(); ++i)
        substitutions[alias->type_parameters[i]] = resolved_args[i];
      const Type substituted =
          substitute_type_variables(alias->target, substitutions);
      const string saved_module = current_module_;
      current_module_ = alias->module_name;
      const Type expanded =
          resolve_aggregate_type(substituted, active, behind_pointer);
      current_module_ = saved_module;
      active.erase(alias_key);
      return expanded;
    }
    if (const GenericStructInfo* gs = find_generic_struct(base)) {
      if (!member_visible_to(gs->module_name, gs->visibility, current_module_)) {
        diagnostics_.error(diag::kPrivateAccessViolation, SourceLocation{},
                           "cannot access private generic struct '" + base + "'");
        return Type::error();
      }
      return instantiate_generic_struct(*gs, resolved_args, gs->location,
                                        active, behind_pointer);
    }
    if (const GenericEnumInfo* ge = find_generic_enum(base)) {
      if (!member_visible_to(ge->module_name, ge->visibility, current_module_)) {
        diagnostics_.error(diag::kPrivateAccessViolation, SourceLocation{},
                           "cannot access private generic enum '" + base + "'");
        return Type::error();
      }
      return instantiate_generic_enum(*ge, resolved_args, ge->location,
                                      active, behind_pointer);
    }
    string bare = base;
    if (bare.rfind("memory.", 0) == 0) bare = bare.substr(string("memory.").size());
    // `Result` is the standard library's enum and nothing else. It used to fall
    // back to a compiler-created box here, which is why a program could write
    // `Result<T, E>` without declaring it; that box is gone.
    if (bare == "Result") {
      diagnostics_.error(
          diag::kUndefinedName, SourceLocation{},
          "'Result' is the standard library's enum: add 'import result;' so the "
          "canonical 'enum Result<T, E>' is in scope");
      return Type::error();
    }
    diagnostics_.error(diag::kUndefinedName, SourceLocation{},
                       "unknown generic type '" + base + "'");
    return Type::error();
  }

  if (!type.is_struct() || !type.struct_fields().empty()) return type;

  const string& name = type.struct_name();
  if (current_module_ == checked_module_ &&
      is_suppressed_module_qualifier(name)) {
    return type;
  }
  if (const TypeAliasInfo* alias = find_type_alias(name)) {
    if (!member_visible_to(alias->module_name, alias->visibility, current_module_)) {
      diagnostics_.error(diag::kPrivateAccessViolation, SourceLocation{},
                         "cannot access private type alias '" + name + "'");
      return Type::error();
    }
    if (alias->is_generic()) {
      diagnostics_.error(diag::kTypeMismatch, SourceLocation{},
                         "generic type alias '" + alias->name +
                             "' requires type arguments");
      return Type::error();
    }
    const string alias_key = "__alias__:" +
        (alias->module_name.empty() ? alias->name
                                    : alias->module_name + "." + alias->name);
    if (active.insert(alias_key).second) {
      const std::string saved_module = current_module_;
      current_module_ = alias->module_name;
      const Type resolved =
          resolve_aggregate_type(alias->target, active, behind_pointer);
      current_module_ = saved_module;
      active.erase(alias_key);
      return resolved;
    }
    // The alias is already on the stack: `type A = A;` or a longer cycle.
    diagnostics_.error(diag::kTypeMismatch, SourceLocation{},
                       "type alias '" + name +
                           "' refers to itself through its target");
    return Type::error();
  }
  // An enum or ADT is spelled as a type name the way a struct is, so the catalog decides.
  if (const EnumInfo* en = find_enum(name)) {
    if (!member_visible_to(en->module_name, en->visibility, current_module_)) {
      diagnostics_.error(diag::kPrivateAccessViolation, SourceLocation{},
                         "cannot access private enum '" + name + "'");
      return Type::error();
    }
    return Type::enum_type(en->name);
  }
  if (const AdtInfo* adt = find_adt(name)) {
    if (!member_visible_to(adt->module_name, adt->visibility, current_module_)) {
      diagnostics_.error(diag::kPrivateAccessViolation, SourceLocation{},
                         "cannot access private enum '" + name + "'");
      return Type::error();
    }
    if (instantiating_adts_.count(adt->name) != 0 ||
        active.count(adt->name) != 0) {
      if (!behind_pointer) {
        diagnostics_.error(diag::kTypeMismatch, adt->location,
                           "recursive enum '" + adt->name +
                               "' has infinite size without pointer indirection");
        return Type::error();
      }
      return Type::adt_type(adt->name, {}, adt->generic_base_name,
                            adt->type_arguments);
    }
    return Type::adt_type(adt->name, adt->variants, adt->generic_base_name,
                          adt->type_arguments);
  }
  if (find_generic_struct(name) != nullptr || find_generic_enum(name) != nullptr) {
    diagnostics_.error(diag::kTypeMismatch, SourceLocation{},
                       "generic type '" + name + "' requires type arguments");
    return Type::error();
  }
  const StructInfo* info = find_struct(name);
  if (info == nullptr) {
    return type;
  }
  const string canonical = canonical_struct_name(*info);
  if (!active.insert(canonical).second) {
    if (!behind_pointer) {
      diagnostics_.error(diag::kTypeMismatch, SourceLocation{},
                         "recursive struct '" + canonical +
                             "' has infinite size without pointer indirection");
      return Type::error();
    }
    return Type::struct_type(canonical, {}, {}, {}, info->repr_c);
  }
  vector<pair<string, Type>> fields;
  fields.reserve(info->fields.size());
  {
    const std::string saved_module = current_module_;
    current_module_ = info->module_name;
    for (const Parameter& field : info->fields) {
      fields.emplace_back(field.name,
                          resolve_aggregate_type(field.type, active, false));
    }
    current_module_ = saved_module;
  }
  active.erase(canonical);
  return Type::struct_type(canonical, move(fields), {}, {}, info->repr_c);
}

void TypeChecker::resolve_declaration_types(FunctionDecl& function) {
  function.set_return_type(resolve_aggregate_type(function.return_type()));
  for (Parameter& parameter : function.parameters()) {
    parameter.type = resolve_aggregate_type(parameter.type);
  }
  // A symbolic array length that survives resolution has no compile-time value
  // behind it: the declaration was not generic, or a monomorphized clone named
  // a value that could not be substituted.
  vector<string> unresolved;
  collect_symbolic_array_lengths(function.return_type(), unresolved);
  for (const Parameter& parameter : function.parameters())
    collect_symbolic_array_lengths(parameter.type, unresolved);
  for (const string& symbol : unresolved) {
    diagnostics_.error(
        diag::kTypeMismatch, function.location(),
        "array length '" + symbol + "' in the signature of '" +
            function.name() + "' does not resolve to a compile-time value");
  }
}

std::string TypeChecker::resolve_module_alias(const std::string& name) const {
  const std::size_t dot = name.find('.');
  if (dot == std::string::npos) return name;
  const std::string prefix = name.substr(0, dot);
  const std::string rest = name.substr(dot + 1);
  const auto mod_it = module_import_bindings_.find(current_module_);
  if (mod_it != module_import_bindings_.end()) {
    const auto bind_it = mod_it->second.find(prefix);
    if (bind_it != mod_it->second.end()) {
      return bind_it->second + "." + rest;
    }
  }
  return name;
}

bool TypeChecker::is_suppressed_module_qualifier(const std::string& name) const {
  const std::size_t dot = name.find('.');
  if (dot == std::string::npos) return false;
  const std::string prefix = name.substr(0, dot);
  const auto sup_it = module_suppressed_names_.find(current_module_);
  return sup_it != module_suppressed_names_.end() &&
         sup_it->second.count(prefix) != 0;
}

const FunctionSignature* TypeChecker::find_function(const string& name) const {
  const string resolved = resolve_module_alias(name);
  if (resolved.find('.') != string::npos) {
    auto it = functions_.find(resolved);
    return it != functions_.end() ? &it->second : nullptr;
  }
  if (!current_module_.empty()) {
    auto local = functions_.find(current_module_ + "." + resolved);
    if (local != functions_.end()) return &local->second;
  }
  if (is_selectively_imported(resolved)) {
    auto selective = functions_.find(resolved);
    if (selective != functions_.end()) return &selective->second;
  }
  if (const auto* imported = find_imported_export(
          functions_, resolved, [](const FunctionSignature& sig) {
            return sig.visibility == Visibility::Public;
          }, "function")) {
    return imported;
  }
  auto it = functions_.find(resolved);
  return it != functions_.end() ? &it->second : nullptr;
}

bool TypeChecker::validate_declared_bounds(
    const std::string& owner_name,
    const std::vector<std::string>& type_parameters,
    const std::vector<TypeBound>& bounds, const SourceLocation& location) {
  (void)location;
  bool valid = true;
  unordered_set<string> declared(type_parameters.begin(), type_parameters.end());
  unordered_set<string> started;
  unordered_map<string, unordered_set<string>> seen_traits;
  for (const TypeBound& bound : bounds) {
    if (declared.count(bound.type_parameter) == 0) {
      diagnostics_.error(diag::kTypeMismatch, bound.location,
                         "the 'where' clause of '" + owner_name +
                             "' constrains '" + bound.type_parameter +
                             "', which is not one of its type parameters");
      valid = false;
      continue;
    }
    // The first bound for a parameter starts its clause. A bound joined by `+`
    // continues that clause; another comma-separated `T:` is a repetition, and
    // so is a chain written after a comma-separated repetition.
    if (!bound.continued) {
      if (!started.insert(bound.type_parameter).second) {
        diagnostics_.error(diag::kDuplicateName, bound.location,
                           "the 'where' clause of '" + owner_name +
                               "' constrains '" + bound.type_parameter +
                               "' more than once; put both traits on one bound");
        valid = false;
        continue;
      }
    } else {
      started.insert(bound.type_parameter);
    }
    if (!seen_traits[bound.type_parameter].insert(bound.trait_name).second) {
      diagnostics_.error(diag::kDuplicateName, bound.location,
                         "the 'where' clause of '" + owner_name +
                             "' repeats the trait '" + bound.trait_name +
                             "' on '" + bound.type_parameter + "'");
      valid = false;
      continue;
    }
    if (find_interface(bound.trait_name) == nullptr) {
      diagnostics_.error(diag::kUndefinedName, bound.location,
                         "unknown interface or trait '" + bound.trait_name +
                             "' in the 'where' clause of '" + owner_name + "'");
      valid = false;
    }
  }
  return valid;
}

bool TypeChecker::verify_declared_bounds(
    const std::string& owner_label, const std::string& owner_name,
    const std::vector<std::string>& type_parameters,
    const std::vector<TypeBound>& bounds,
    const std::vector<Type>& type_arguments, const SourceLocation& location,
    bool report) {
  bool satisfied = true;
  for (const TypeBound& bound : bounds) {
    const auto parameter = std::find(type_parameters.begin(),
                                     type_parameters.end(), bound.type_parameter);
    // A bound that names something the declaration never introduced was reported
    // when the declaration was registered; there is nothing to check here.
    if (parameter == type_parameters.end()) continue;
    const InterfaceInfo* iface = find_interface(bound.trait_name);
    if (iface == nullptr) continue;
    const size_t index = static_cast<size_t>(parameter - type_parameters.begin());
    if (index >= type_arguments.size()) continue;
    const Type& concrete = type_arguments[index];
    // An `impl` names a declared type, so the bound is answered from the type's
    // own name rather than from a layout spelling.
    const std::string target =
        concrete.is_struct() ? concrete.struct_name() : concrete.to_string();
    if (implements_interface(iface->name, target)) continue;
    satisfied = false;
    if (report) {
      diagnostics_.error(
          diag::kTypeMismatch, location,
          owner_label + " '" + owner_name +
              "' requires the type argument for '" + bound.type_parameter +
              "' to implement '" + iface->name + "', but no 'impl " +
              iface->name + " for " + target + "' exists; the instantiation "
              "cannot proceed");
    }
  }
  return satisfied;
}

// Two generic declarations are the same overload when their generic parameter
// lists, declared constraints, run-time parameter shapes and return types agree
// up to renaming of the generic parameters. The comparison substitutes unique
// placeholders for each parameter so `identity<T>(T value)` and
// `identity<U>(U value)` are recognized as the same template, while `T[N]` and
// `T[M]` with a different shape stay distinct.
static bool generic_declarations_equivalent(const FunctionDecl& a,
                                            const FunctionDecl& b) {
  if (a.type_parameters().size() != b.type_parameters().size() ||
      a.value_parameters().size() != b.value_parameters().size() ||
      a.parameters().size() != b.parameters().size()) {
    return false;
  }
  vector<bool> order_a = a.generic_parameter_order();
  vector<bool> order_b = b.generic_parameter_order();
  if (order_a.empty()) order_a.assign(a.type_parameters().size(), false);
  if (order_b.empty()) order_b.assign(b.type_parameters().size(), false);
  if (order_a != order_b) return false;

  TypeSubstitution types_a;
  TypeSubstitution types_b;
  for (size_t i = 0; i < a.type_parameters().size(); ++i) {
    const string placeholder =
        "__nirqoba_overload_type_parameter_" + to_string(i);
    types_a.emplace(a.type_parameters()[i], Type::struct_type(placeholder));
    types_b.emplace(b.type_parameters()[i], Type::struct_type(placeholder));
  }
  ValueSubstitution values_a;
  ValueSubstitution values_b;
  for (size_t i = 0; i < a.value_parameters().size(); ++i) {
    const long long placeholder = 1000000000LL + static_cast<long long>(i);
    values_a.emplace(a.value_parameters()[i].name, placeholder);
    values_b.emplace(b.value_parameters()[i].name, placeholder);
  }

  const auto bounds_key = [](const FunctionDecl& declaration) {
    vector<string> keys;
    keys.reserve(declaration.bounds().size());
    for (const TypeBound& bound : declaration.bounds()) {
      const auto parameter =
          find(declaration.type_parameters().begin(),
               declaration.type_parameters().end(), bound.type_parameter);
      if (parameter == declaration.type_parameters().end()) continue;
      keys.push_back(to_string(parameter - declaration.type_parameters().begin()) +
                     ":" + bound.trait_name);
    }
    sort(keys.begin(), keys.end());
    return keys;
  };
  if (bounds_key(a) != bounds_key(b)) return false;

  for (size_t i = 0; i < a.parameters().size(); ++i) {
    const Parameter& left = a.parameters()[i];
    const Parameter& right = b.parameters()[i];
    if (left.borrowed != right.borrowed ||
        left.mutable_borrow != right.mutable_borrow ||
        left.shared != right.shared || left.out != right.out ||
        left.resource_domain != right.resource_domain)
      return false;
    const Type left_type =
        substitute_type_variables(left.type, types_a, values_a);
    const Type right_type =
        substitute_type_variables(right.type, types_b, values_b);
    if (!(left_type == right_type)) return false;
  }
  const Type left_return =
      substitute_type_variables(a.return_type(), types_a, values_a);
  const Type right_return =
      substitute_type_variables(b.return_type(), types_b, values_b);
  return left_return == right_return;
}

const TypeChecker::GenericFunctionInfo* TypeChecker::find_generic_function(
    const string& name) const {
  const auto all = find_generic_functions(name);
  return all.empty() ? nullptr : all.front();
}

std::vector<const TypeChecker::GenericFunctionInfo*>
TypeChecker::find_generic_functions(const string& name) const {
  vector<const GenericFunctionInfo*> result;
  const string resolved = resolve_module_alias(name);
  const auto has_key = [&](const string& key) {
    if (generic_functions_.count(key) != 0) return true;
    const auto overloads = generic_function_overloads_.find(key);
    return overloads != generic_function_overloads_.end() &&
           !overloads->second.empty();
  };
  const auto has_public_export = [&](const string& key) {
    const auto primary = generic_functions_.find(key);
    if (primary != generic_functions_.end() &&
        primary->second.visibility == Visibility::Public)
      return true;
    const auto overloads = generic_function_overloads_.find(key);
    if (overloads == generic_function_overloads_.end()) return false;
    for (const GenericFunctionInfo& info : overloads->second)
      if (info.visibility == Visibility::Public) return true;
    return false;
  };
  const auto append_key = [&](const string& key, bool require_public) {
    const auto primary = generic_functions_.find(key);
    if (primary != generic_functions_.end() &&
        (!require_public || primary->second.visibility == Visibility::Public))
      result.push_back(&primary->second);
    const auto overloads = generic_function_overloads_.find(key);
    if (overloads == generic_function_overloads_.end()) return;
    for (const GenericFunctionInfo& info : overloads->second)
      if (!require_public || info.visibility == Visibility::Public)
        result.push_back(&info);
  };

  if (resolved.find('.') != string::npos) {
    append_key(resolved, false);
    return result;
  }
  if (!current_module_.empty()) {
    const string local = current_module_ + "." + resolved;
    if (has_key(local)) {
      append_key(local, false);
      return result;
    }
  }
  if (is_selectively_imported(resolved) && has_key(resolved)) {
    append_key(resolved, false);
    return result;
  }

  // An unqualified name can be exported by several whole-module imports. Exactly
  // one module provides the candidates; two or more are an import ambiguity, just
  // as for a single function or type.
  const auto imports = module_unqualified_imports_.find(current_module_);
  if (imports != module_unqualified_imports_.end()) {
    vector<string> matches;
    for (const string& module : imports->second) {
      const string key = module + "." + resolved;
      if (!has_public_export(key)) continue;
      if (find(matches.begin(), matches.end(), key) == matches.end())
        matches.push_back(key);
    }
    if (matches.size() == 1) {
      append_key(matches.front(), true);
      return result;
    }
    if (matches.size() > 1) {
      sort(matches.begin(), matches.end());
      const string dedup_key =
          current_module_ + "|generic function|" + resolved;
      if (reported_import_ambiguities_.insert(dedup_key).second) {
        string modules;
        for (const string& key : matches) {
          if (!modules.empty()) modules += ", ";
          modules += "'" +
                     key.substr(0, key.size() - resolved.size() - 1) + "'";
        }
        diagnostics_.error(
            diag::kAmbiguousImport, SourceLocation{},
            "ambiguous generic function '" + resolved +
                "' is exported by multiple imported modules (" + modules +
                "); qualify it as '" + matches.front() + "'");
      }
      return result;
    }
  }

  if (has_key(resolved)) append_key(resolved, false);
  return result;
}

bool TypeChecker::implements_interface(const std::string& interface_name,
                                       const std::string& type_name) const {
  return impls_.count(interface_name + " for " + type_name) != 0;
}

void TypeChecker::register_generic_function(const FunctionDecl& function,
                                            const std::string& module_name,
                                            bool register_bare) {
  GenericFunctionInfo info;
  info.name = function.name();
  info.symbol = module_name.empty() || function.name() == "main"
                    ? function.name()
                    : module_name + "." + function.name();
  info.type_parameters = function.type_parameters();
  info.value_parameters = function.value_parameters();
  info.generic_parameter_order = function.generic_parameter_order();
  info.bounds = function.bounds();
  info.declaration = &function;
  info.module_name = module_name;
  info.visibility = function.visibility();
  info.location = function.location();

  // The declaration's own constraints are validated once, here: a call site must
  // not be blamed for a `where` clause that names something the declaration never
  // introduced.
  unordered_set<string> declared;
  for (const string& parameter : info.type_parameters) {
    if (!declared.insert(parameter).second) {
      diagnostics_.error(diag::kDuplicateName, function.location(),
                         "generic function '" + function.name() +
                             "' declares the type parameter '" + parameter +
                             "' more than once");
    }
  }
  unordered_set<string> value_parameter_names;
  for (const GenericValueParameter& parameter : info.value_parameters) {
    value_parameter_names.insert(parameter.name);
    if (!declared.insert(parameter.name).second) {
      diagnostics_.error(diag::kDuplicateName, parameter.location,
                         "generic function '" + function.name() +
                             "' declares the generic parameter '" +
                             parameter.name + "' more than once");
    }
  }
  const vector<bool>& declared_order = info.generic_parameter_order;
  if (!declared_order.empty()) {
    const size_t value_count = static_cast<size_t>(
        count(declared_order.begin(), declared_order.end(), true));
    const size_t type_count = declared_order.size() - value_count;
    if (declared_order.size() !=
            info.type_parameters.size() + info.value_parameters.size() ||
        value_count != info.value_parameters.size() ||
        type_count != info.type_parameters.size()) {
      diagnostics_.error(diag::kTypeMismatch, function.location(),
                         "generic function '" + function.name() +
                             "' has an inconsistent generic parameter list");
    }
  }
  // A runtime parameter cannot reuse a generic parameter's name: the body would
  // have no way to say which one a name meant.
  for (const Parameter& parameter : function.parameters()) {
    if (declared.count(parameter.name) != 0) {
      diagnostics_.error(diag::kDuplicateName, parameter.location,
                         "parameter '" + parameter.name +
                             "' of generic function '" + function.name() +
                             "' shadows a generic parameter");
    }
  }
  // Every symbolic array length in the signature has to be bound by one of the
  // declaration's compile-time value parameters.
  vector<string> signature_lengths;
  collect_symbolic_array_lengths(function.return_type(), signature_lengths);
  for (const Parameter& parameter : function.parameters())
    collect_symbolic_array_lengths(parameter.type, signature_lengths);
  vector<string> reported_lengths;
  for (const string& symbol : signature_lengths) {
    if (value_parameter_names.count(symbol) != 0) continue;
    if (find(reported_lengths.begin(), reported_lengths.end(), symbol) !=
        reported_lengths.end())
      continue;
    reported_lengths.push_back(symbol);
    const string detail =
        declared.count(symbol) != 0
            ? "array length '" + symbol + "' names a type parameter, not a compile-time value parameter"
            : "array length '" + symbol +
                  "' does not name one of its compile-time value parameters";
    diagnostics_.error(diag::kUndefinedName, function.location(),
                       detail + " in the signature of '" + function.name() +
                           "'");
  }
  validate_declared_bounds(function.name(), info.type_parameters, info.bounds,
                           function.location());
  if (function.is_async()) {
    diagnostics_.error(
        diag::kTypeMismatch, function.location(),
        "a generic function cannot be 'async' yet: the coroutine frame is laid out "
        "before the type arguments of a call are known");
  }
  if (function.name() == "main") {
    diagnostics_.error(diag::kTypeMismatch, function.location(),
                       "the entry point 'main' cannot be generic: nothing calls it "
                       "with type arguments");
  }

  const string canonical_key =
      module_name.empty() ? info.name : module_name + "." + info.name;
  // A generic template and an ordinary function cannot share a name: an ordinary
  // call always resolves to the declared function first, so the generic overload
  // would be silently unreachable. Reject the collision where it is declared
  // rather than leaving one of the two dead.
  if (functions_.count(canonical_key) != 0 ||
      (register_bare && functions_.count(info.name) != 0)) {
    diagnostics_.error(
        diag::kDuplicateFunction, function.location(),
        "generic function '" + function.name() +
            "' conflicts with an existing function of the same name");
    return;
  }
  vector<const GenericFunctionInfo*> existing;
  const auto primary = generic_functions_.find(canonical_key);
  if (primary != generic_functions_.end())
    existing.push_back(&primary->second);
  const auto overloads = generic_function_overloads_.find(canonical_key);
  if (overloads != generic_function_overloads_.end())
    for (const GenericFunctionInfo& entry : overloads->second)
      existing.push_back(&entry);
  for (const GenericFunctionInfo* entry : existing) {
    if (entry->declaration != nullptr &&
        generic_declarations_equivalent(*entry->declaration, function)) {
      diagnostics_.error(diag::kDuplicateFunction, function.location(),
                         "generic function '" + function.name() +
                             "' is already defined");
      return;
    }
  }
  if (!existing.empty()) {
    const bool comptime_involved =
        function.is_comptime() ||
        any_of(existing.begin(), existing.end(),
               [](const GenericFunctionInfo* entry) {
                 return entry->declaration != nullptr &&
                        entry->declaration->is_comptime();
               });
    if (comptime_involved) {
      diagnostics_.error(
          diag::kDuplicateFunction, function.location(),
          "generic comptime function '" + function.name() +
              "' cannot be overloaded");
      return;
    }
    info.overload_index = existing.size();
    info.symbol += "__ov" + to_string(info.overload_index);
  }

  // A runtime generic function may have several overloads under one name. The
  // first declaration stays in `generic_functions_`, so single-template lookups
  // and import ambiguity checks keep their one-entry-per-module view; later
  // declarations are appended in source order. The module key and the entry
  // unit's bare spelling receive the same declaration and overload index.
  const auto add = [&](const std::string& key) {
    if (generic_functions_.count(key) == 0) {
      generic_functions_.emplace(key, info);
      return;
    }
    generic_function_overloads_[key].push_back(info);
  };
  if (!module_name.empty()) add(module_name + "." + info.name);
  if (register_bare) add(info.name);
}

bool TypeChecker::verify_generic_bounds(const GenericFunctionInfo& info,
                                        const std::vector<Type>& type_arguments,
                                        const SourceLocation& location) {
  return verify_declared_bounds("generic function", info.name,
                                info.type_parameters, info.bounds,
                                type_arguments, location);
}

std::string TypeChecker::canonical_type_name(
    const std::string& name, const std::string& module_name) const {
  if (module_name.empty() || module_name == entry_module_) return name;
  const std::string prefix = module_name + ".";
  if (name.rfind(prefix, 0) == 0) return name;
  return prefix + name;
}

void TypeChecker::validate_generic_method_template(
    const std::string& key, const GenericMethodInfo& info) {
  if (!validated_generic_methods_.insert(key).second) return;
  if (info.declaration == nullptr) return;
  const std::string owner_base = info.owner_canonical.substr(
      0, info.owner_canonical.find('<'));
  const std::string owner_label = owner_base + "." + info.name;
  unordered_set<string> declared;
  for (const string& parameter : info.type_parameters) {
    if (!declared.insert(parameter).second) {
      diagnostics_.error(diag::kDuplicateName, info.declaration->location(),
                         "generic method '" + owner_label +
                             "' declares the type parameter '" + parameter +
                             "' more than once");
    }
  }
  for (const string& parameter : info.type_parameters) {
    if (std::find(info.owner_type_parameters.begin(),
                  info.owner_type_parameters.end(),
                  parameter) != info.owner_type_parameters.end()) {
      diagnostics_.error(
          diag::kDuplicateName, info.declaration->location(),
          "generic method '" + owner_label + "' declares the type parameter '" +
              parameter + "', which shadows a type parameter of '" +
              owner_base + "'");
    }
  }
  validate_declared_bounds(owner_label, info.type_parameters, info.bounds,
                           info.declaration->location());
  if (info.declaration->is_async()) {
    diagnostics_.error(
        diag::kTypeMismatch, info.declaration->location(),
        "a generic method cannot be 'async' yet: the coroutine frame is laid "
        "out before the type arguments of a call are known");
  }
  if (info.name == "drop") {
    diagnostics_.error(
        diag::kTypeMismatch, info.declaration->location(),
        "a destructor 'drop' cannot declare type parameters: the destructor "
        "runs for one concrete value type");
  }
}

void TypeChecker::register_generic_method_template(
    const GenericMethodInfo& info) {
  if (info.declaration == nullptr) return;
  const std::string key = info.owner_canonical + "::" + info.name;
  const auto existing = generic_methods_.find(key);
  if (existing != generic_methods_.end()) {
    if (existing->second.declaration == info.declaration) return;
    diagnostics_.error(diag::kDuplicateName, info.declaration->location(),
                       "'" + info.name + "' is declared more than once for '" +
                           info.owner_canonical + "'");
    return;
  }
  generic_methods_.emplace(key, info);
  if (generic_method_bounds_ready_)
    validate_generic_method_template(key, info);
}

void TypeChecker::validate_generic_method_bounds() {
  generic_method_bounds_ready_ = true;
  for (const auto& entry : generic_methods_)
    validate_generic_method_template(entry.first, entry.second);
}

const GenericMethodInfo* TypeChecker::find_generic_method(
    const std::string& owner_name, const std::string& member) const {
  vector<string> candidates;
  const auto add_candidate = [&](const std::string& name) {
    if (name.empty()) return;
    if (std::find(candidates.begin(), candidates.end(), name) ==
        candidates.end())
      candidates.push_back(name);
  };
  add_candidate(owner_name);
  add_candidate(resolve_module_alias(owner_name));
  add_candidate(canonical_type_name(owner_name, current_module_));
  if (const ClassInfo* cls = find_class(owner_name)) {
    add_candidate(canonical_type_name(cls->name, cls->module_name));
    if (!cls->module_name.empty()) add_candidate(cls->module_name + "." + cls->name);
    add_candidate(cls->name);
  }
  if (const StructInfo* sinfo = find_struct(owner_name))
    add_candidate(canonical_struct_name(*sinfo));
  if (const AdtInfo* adt = find_adt(owner_name)) add_candidate(adt->name);
  for (const string& candidate : candidates) {
    const auto it = generic_methods_.find(candidate + "::" + member);
    if (it != generic_methods_.end()) return &it->second;
  }
  return nullptr;
}

std::string TypeChecker::instantiate_generic_method(
    CallExpr& call, const GenericMethodInfo& info,
    std::vector<Type>* prechecked_arguments,
    const FunctionDecl** concrete_declaration) {
  if (concrete_declaration != nullptr) *concrete_declaration = nullptr;
  if (info.declaration == nullptr) return {};
  const std::vector<std::string>& parameters = info.type_parameters;
  const Type expected_result = expected_value_type_;
  const std::vector<Type>& written_arguments = call.method_type_arguments();
  std::string spelled;
  for (size_t i = 0; i < parameters.size(); ++i) {
    if (i != 0) spelled += ", ";
    spelled += parameters[i];
  }
  bool arguments_checked = false;
  const auto check_written_arguments = [&]() {
    if (arguments_checked) return;
    for (const ExprPtr& argument : call.arguments()) {
      const Type actual = check_expression(const_cast<Expr&>(*argument));
      if (prechecked_arguments != nullptr) prechecked_arguments->push_back(actual);
    }
    arguments_checked = true;
  };

  SynchronousInstantiationGuard instantiation_guard(instantiation_depth_);

  // The source declaration's parameters still use the owner's type names for a
  // generic class or impl, so the owner substitution is applied first and the
  // method's own parameters remain variables for deduction.
  const size_t offset = info.template_has_self ? 1 : 0;
  const auto pattern_type = [&](size_t parameter_index) {
    if (parameter_index >= info.declaration->parameters().size()) return Type{};
    return substitute_type_variables(
        info.declaration->parameters()[parameter_index].type,
        info.owner_substitution);
  };

  std::vector<Type> type_arguments;
  type_arguments.reserve(parameters.size());
  if (written_arguments.empty()) {
    std::vector<Type> local_checked;
    std::vector<Type>& checked =
        prechecked_arguments != nullptr ? *prechecked_arguments : local_checked;
    checked.clear();
    checked.reserve(call.arguments().size());
    bool arguments_ok = true;
    for (const ExprPtr& argument : call.arguments()) {
      const Type actual = check_expression(const_cast<Expr&>(*argument));
      checked.push_back(actual);
      if (!actual.is_valid()) arguments_ok = false;
    }
    arguments_checked = true;
    if (!arguments_ok) return {};

    const std::unordered_set<std::string> parameter_set(parameters.begin(),
                                                        parameters.end());
    std::unordered_map<std::string, Type> inferred;
    bool deduction_failed = false;
    const size_t declared_count = info.declaration->parameters().size() > offset
                                      ? info.declaration->parameters().size() - offset
                                      : 0;
    const size_t argument_count = std::min(checked.size(), declared_count);
    for (size_t i = 0; i < argument_count; ++i) {
      GenericInferenceConflict conflict;
      const Type pattern = pattern_type(offset + i);
      if (!unify_generic_type_impl(pattern, checked[i], parameter_set, inferred,
                                   &conflict)) {
        if (!conflict.parameter.empty()) {
          diagnostics_.error(
              diag::kTypeMismatch, call.arguments()[i]->location(),
              "cannot infer type argument for '" + conflict.parameter +
                  "' in call to '" + info.name + "': it would have to be both '" +
                  conflict.first.to_string() + "' and '" +
                  conflict.second.to_string() + "'");
        } else {
          diagnostics_.error(
              diag::kTypeMismatch, call.arguments()[i]->location(),
              "cannot infer the type arguments of '" + info.name +
                  "' from argument " + to_string(i + 1) + " of type '" +
                  checked[i].to_string() + "'");
        }
        deduction_failed = true;
        break;
      }
    }

    bool unresolved = false;
    for (const std::string& parameter : parameters)
      if (inferred.count(parameter) == 0) unresolved = true;
    if (!deduction_failed && unresolved && expected_result.is_valid() &&
        !expected_result.is_void()) {
      const Type returned = substitute_type_variables(
          info.declaration->return_type(), info.owner_substitution);
      if (returned.is_valid() && !returned.is_void()) {
        GenericInferenceConflict conflict;
        if (!unify_generic_type_impl(returned, expected_result, parameter_set,
                                     inferred, &conflict)) {
          if (!conflict.parameter.empty()) {
            diagnostics_.error(
                diag::kTypeMismatch, call.location(),
                "cannot infer type argument for '" + conflict.parameter +
                    "' in call to '" + info.name + "': the arguments require '" +
                    conflict.first.to_string() +
                    "' but the expected result requires '" +
                    conflict.second.to_string() + "'");
            deduction_failed = true;
          }
        }
      }
    }
    if (deduction_failed) return {};

    size_t unresolved_count = 0;
    std::string missing;
    for (const std::string& parameter : parameters) {
      if (inferred.count(parameter) != 0) continue;
      if (!missing.empty()) missing += ", ";
      missing += "'" + parameter + "'";
      ++unresolved_count;
    }
    if (unresolved_count != 0) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "cannot infer type argument" +
              std::string(unresolved_count == 1 ? "" : "s") + " " + missing +
              " for '" + info.name + "': " +
              (unresolved_count == 1 ? "it does not" : "they do not") +
              " appear in the argument types; name the types this call is "
              "written for: '" +
              info.name + "<" + spelled + ">(...)'");
      return {};
    }
    for (const std::string& parameter : parameters) {
      const Type inferred_type = inferred[parameter];
      if (inferred_type.is_void() || inferred_type.is_function() ||
          inferred_type.is_c_function_pointer()) {
        diagnostics_.error(
            diag::kTypeMismatch, call.location(),
            "'" + inferred_type.to_string() +
                "' cannot be a type argument: an instance has to be able to "
                "store and return a value of it");
        return {};
      }
      type_arguments.push_back(inferred_type);
    }
  } else {
    if (written_arguments.size() != parameters.size()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "generic method '" + info.name + "' expects " +
                             to_string(parameters.size()) + " type argument" +
                             (parameters.size() == 1 ? "" : "s") + ", found " +
                             to_string(written_arguments.size()));
      check_written_arguments();
      return {};
    }
    for (const Type& written : written_arguments) {
      const Type resolved = resolve_aggregate_type(written);
      if (!resolved.is_valid()) {
        check_written_arguments();
        return {};
      }
      if (resolved.is_void() || resolved.is_function() ||
          resolved.is_c_function_pointer()) {
        diagnostics_.error(diag::kTypeMismatch, call.location(),
                           "'" + resolved.to_string() +
                               "' cannot be a type argument: an instance has to "
                               "be able to store and return a value of it");
        check_written_arguments();
        return {};
      }
      type_arguments.push_back(resolved);
    }
  }
  if (!admit_instantiation(info.symbol_base, type_arguments, call.location(),
                           /*charge=*/false)) {
    check_written_arguments();
    return {};
  }
  call.set_method_type_arguments(type_arguments);
  if (!verify_declared_bounds("generic method", info.name,
                              info.type_parameters, info.bounds,
                              type_arguments, call.location())) {
    check_written_arguments();
    return {};
  }

  std::string key = info.owner_canonical + "::" + info.name + "<";
  for (size_t i = 0; i < type_arguments.size(); ++i) {
    if (i != 0) key += ", ";
    key += type_arguments[i].to_string();
  }
  key += ">";
  const auto existing = generic_method_instances_.find(key);
  if (existing != generic_method_instances_.end()) {
    const auto declaration =
        generic_method_instance_declarations_.find(existing->second);
    if (declaration != generic_method_instance_declarations_.end())
      if (concrete_declaration != nullptr)
        *concrete_declaration = declaration->second;
    return existing->second;
  }

  std::vector<Type> symbol_arguments = info.symbol_owner_arguments;
  symbol_arguments.insert(symbol_arguments.end(), type_arguments.begin(),
                          type_arguments.end());
  const std::string symbol =
      mangle_generic_symbol(info.symbol_base, symbol_arguments);
  if (!reserve_generic_instance(info.symbol_base, call.location())) {
    check_written_arguments();
    return {};
  }
  TypeSubstitution substitution = info.owner_substitution;
  for (size_t i = 0; i < parameters.size(); ++i)
    substitution[parameters[i]] = type_arguments[i];
  auto instance =
      instantiate_generic_function(*info.declaration, symbol, substitution);
  if (!instance) return {};
  instance->set_monomorphization(info.name, type_arguments);
  instance->set_link_symbol(symbol);
  instance->set_static(info.is_static);
  if (info.has_concrete_owner && info.template_has_self) {
    if (!instance->parameters().empty()) {
      const Type owner_type =
          info.owner_is_enum ? Type::adt_type(info.owner_canonical)
                             : Type::struct_type(info.owner_canonical);
      Parameter& self = instance->parameters().front();
      self.name = "self";
      self.type = Type::pointer_type(owner_type);
      self.borrowed = true;
      self.mutable_borrow = true;
    }
  } else if (!info.template_has_self && !info.is_static) {
    const Type owner_type =
        info.owner_is_enum ? Type::adt_type(info.owner_canonical)
                           : Type::struct_type(info.owner_canonical);
    Parameter receiver;
    receiver.name = "self";
    receiver.type = Type::pointer_type(owner_type);
    receiver.borrowed = true;
    receiver.mutable_borrow = true;
    instance->parameters().insert(instance->parameters().begin(), receiver);
  }

  FunctionDecl* concrete = instance.get();
  const std::string saved_module = current_module_;
  current_module_ = info.module_name;
  resolve_declaration_types(*instance);
  functions_[symbol] = make_signature(*instance, symbol, info.module_name);
  functions_[symbol].declaration = concrete;
  generic_method_instances_.emplace(key, symbol);
  generic_method_instance_declarations_[symbol] = concrete;
  pending_generic_functions_.push_back(PendingGenericFunction{
      current_program_ != nullptr ? current_program_ : info.program,
      std::move(instance)});
  check_function(*concrete);
  current_module_ = saved_module;
  if (concrete_declaration != nullptr) *concrete_declaration = concrete;
  return symbol;
}

// The link symbol of one instance. Only identifier characters survive, because the
// name is emitted as a function symbol; `Box<int>` becomes `Box_int`.
static std::string mangle_generic_symbol(const std::string& base,
                                         const std::vector<Type>& type_arguments) {
  // Each argument is spelled by the type mangler and then escaped byte by byte:
  // alphanumerics stand and everything else becomes `_hh`. Collapsing a run of
  // punctuation to a single `_` made `f<int>`, `f<int*>` and `f<int[]>` the same
  // symbol, so one instantiation overwrote another's body and every caller of
  // either bound to whichever was emitted last.
  static constexpr char kHex[] = "0123456789abcdef";
  std::string symbol = base;
  for (const Type& argument : type_arguments) {
    std::string escaped;
    for (const char character : argument.mangle()) {
      const unsigned char byte = static_cast<unsigned char>(character);
      if (std::isalnum(byte) != 0) {
        escaped.push_back(static_cast<char>(byte));
      } else {
        escaped.push_back('_');
        escaped.push_back(kHex[byte >> 4]);
        escaped.push_back(kHex[byte & 0x0F]);
      }
    }
    symbol += "__" + std::to_string(escaped.size()) + "_" + escaped;
  }
  return symbol;
}

// The link symbol of an instance whose generic parameters mix types and
// compile-time values. Each parameter is encoded in declaration order: a type
// keeps the pure-type spelling, and a value gets a distinct `__v<value>_` tag so
// it can never collide with an escaped type name.
static std::string mangle_generic_symbol(
    const std::string& base, const std::vector<Type>& type_arguments,
    const std::vector<long long>& value_arguments,
    const std::vector<bool>& declared_order) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string symbol = base;
  std::size_t type_index = 0;
  std::size_t value_index = 0;
  for (const bool is_value : declared_order) {
    if (is_value) {
      symbol += "__v" + std::to_string(value_arguments[value_index++]) + "_";
      continue;
    }
    std::string escaped;
    for (const char character : type_arguments[type_index++].mangle()) {
      const unsigned char byte = static_cast<unsigned char>(character);
      if (std::isalnum(byte) != 0) {
        escaped.push_back(static_cast<char>(byte));
      } else {
        escaped.push_back('_');
        escaped.push_back(kHex[byte >> 4]);
        escaped.push_back(kHex[byte & 0x0F]);
      }
    }
    symbol += "__" + std::to_string(escaped.size()) + "_" + escaped;
  }
  return symbol;
}

FunctionSignature TypeChecker::make_signature(const FunctionDecl& function,
                                              const std::string& symbol,
                                              const std::string& module_name) const {
  std::vector<Type> parameter_types;
  parameter_types.reserve(function.parameters().size());
  for (const Parameter& parameter : function.parameters())
    parameter_types.push_back(parameter.type);

  FunctionSignature signature{function.name(),
                              function.return_type(),
                              std::move(parameter_types),
                              function.location(),
                              module_name,
                              function.visibility(),
                              symbol};
  signature.returns_shared = function.returns_shared();
  signature.returns_borrowed = !function.return_borrow_parameter().empty();
  signature.return_resource_domain = function.return_resource_domain();
  signature.return_borrow_parameter = function.return_borrow_parameter();
  signature.returns_mutable_borrow = function.returns_mutable_borrow();
  signature.is_external = function.is_external();
  signature.is_variadic = function.is_external() && function.is_variadic();
  signature.calling_convention = function.calling_convention();
  for (const Parameter& parameter : function.parameters()) {
    signature.parameter_borrowed.push_back(parameter.borrowed);
    signature.parameter_mutable_borrow.push_back(parameter.mutable_borrow);
    signature.parameter_shared.push_back(parameter.shared);
    signature.parameter_out.push_back(parameter.out);
    signature.parameter_resource_domains.push_back(parameter.resource_domain);
    signature.parameter_names.push_back(parameter.name);
  }
  const auto return_source =
      std::find(signature.parameter_names.begin(), signature.parameter_names.end(),
                signature.return_borrow_parameter);
  if (return_source != signature.parameter_names.end())
    signature.return_borrow_parameter_index =
        static_cast<int>(return_source - signature.parameter_names.begin());
  signature.parameter_effects.assign(signature.parameter_names.size(), 0);
  for (size_t i = 0; i < signature.parameter_names.size(); ++i) {
    if (i < signature.parameter_borrowed.size() && signature.parameter_borrowed[i]) {
      signature.parameter_effects[i] |= BorrowEffectRead;
      if (signature.parameter_mutable_borrow[i])
        signature.parameter_effects[i] |= BorrowEffectWrite;
    }
    if (static_cast<int>(i) == signature.return_borrow_parameter_index)
      signature.parameter_effects[i] |= BorrowEffectEscape;
  }
  return signature;
}

bool TypeChecker::evaluate_generic_candidate(
    const CallExpr& call, const GenericFunctionInfo& info,
    const std::vector<Type>& argument_types, const Type& expected_result,
    std::vector<Type>& type_arguments,
    std::vector<long long>& value_arguments, bool& generic_ok,
    bool& signature_ok, bool& bounds_ok, std::string& failure) {
  type_arguments.clear();
  value_arguments.clear();
  generic_ok = false;
  signature_ok = false;
  bounds_ok = false;
  failure.clear();
  const FunctionDecl* declaration = info.declaration;
  if (declaration == nullptr) {
    failure = "its declaration is unavailable";
    return false;
  }
  vector<bool> declared_order = info.generic_parameter_order;
  if (declared_order.empty())
    declared_order.assign(info.type_parameters.size(), false);
  if (declared_order.size() !=
      info.type_parameters.size() + info.value_parameters.size()) {
    failure = "its generic parameter list is inconsistent";
    return false;
  }
  const bool declared_has_values =
      !info.value_parameters.empty() ||
      find(declared_order.begin(), declared_order.end(), true) !=
          declared_order.end();

  vector<bool> provided_order = call.generic_argument_order();
  if (provided_order.empty()) {
    provided_order.assign(call.type_arguments().size(), false);
    provided_order.insert(provided_order.end(),
                          call.value_arguments().size(), true);
  }
  size_t provided_types = 0;
  size_t provided_values = 0;
  for (const bool is_value : provided_order)
    (is_value ? provided_values : provided_types)++;
  if (provided_order.size() !=
          call.type_arguments().size() + call.value_arguments().size() ||
      provided_types != call.type_arguments().size() ||
      provided_values != call.value_arguments().size()) {
    failure = "the call has a malformed generic argument list";
    return false;
  }
  const bool call_has_values =
      !call.value_arguments().empty() ||
      find(provided_order.begin(), provided_order.end(), true) !=
          provided_order.end();

  if (declared_has_values || call_has_values) {
    // A runtime value-generic template is never partially inferred: the call has
    // to name every type and value parameter in the declared order.
    if (provided_order.size() != declared_order.size()) {
      const size_t type_count = info.type_parameters.size();
      const size_t value_count = info.value_parameters.size();
      failure = "it expects " + to_string(declared_order.size()) +
                " generic argument" + (declared_order.size() == 1 ? "" : "s") +
                " (" + to_string(type_count) + " type" +
                (type_count == 1 ? "" : "s") + ", " + to_string(value_count) +
                " compile-time value" + (value_count == 1 ? "" : "s") +
                "), found " + to_string(provided_order.size());
      return false;
    }
    for (size_t i = 0; i < declared_order.size(); ++i) {
      if (provided_order[i] == declared_order[i]) continue;
      failure = "generic argument " + to_string(i + 1) +
                " has the wrong kind (expected " +
                (declared_order[i] ? "compile-time value" : "type") + ")";
      return false;
    }
    for (const Type& written : call.type_arguments()) {
      const Type resolved = resolve_aggregate_type(written);
      if (!resolved.is_valid()) {
        failure = "a written type argument is not a known type";
        return false;
      }
      if (resolved.is_void() || resolved.is_function() ||
          resolved.is_c_function_pointer()) {
        failure = "'" + resolved.to_string() +
                  "' cannot be a type argument: an instance has to be able to "
                  "store and return a value of it";
        return false;
      }
      type_arguments.push_back(resolved);
    }
    for (size_t i = 0; i < call.value_arguments().size(); ++i) {
      const Expr& value_expr = *call.value_arguments()[i];
      const string parameter_name =
          i < info.value_parameters.size() ? info.value_parameters[i].name : "?";
      FoldedConstant folded;
      string eval_error;
      if (!eval_comptime_expression(value_expr, Type::int_type(), folded,
                                    eval_error) ||
          folded.kind != FoldedConstant::Kind::Int) {
        failure = "compile-time value argument for '" + parameter_name +
                  "' must be an integer constant" +
                  (eval_error.empty() ? "" : ": " + eval_error);
        return false;
      }
      if (folded.int_value < 0) {
        failure = "compile-time value argument for '" + parameter_name +
                  "' must be non-negative, found " +
                  to_string(folded.int_value);
        return false;
      }
      value_arguments.push_back(folded.int_value);
    }
  } else if (!call.type_arguments().empty()) {
    if (call.type_arguments().size() != info.type_parameters.size()) {
      failure = "it expects " + to_string(info.type_parameters.size()) +
                " type argument" +
                (info.type_parameters.size() == 1 ? "" : "s") + ", found " +
                to_string(call.type_arguments().size());
      return false;
    }
    for (const Type& written : call.type_arguments()) {
      const Type resolved = resolve_aggregate_type(written);
      if (!resolved.is_valid()) {
        failure = "a written type argument is not a known type";
        return false;
      }
      if (resolved.is_void() || resolved.is_function() ||
          resolved.is_c_function_pointer()) {
        failure = "'" + resolved.to_string() +
                  "' cannot be a type argument: an instance has to be able to "
                  "store and return a value of it";
        return false;
      }
      type_arguments.push_back(resolved);
    }
  } else {
    const unordered_set<string> parameter_set(info.type_parameters.begin(),
                                               info.type_parameters.end());
    unordered_map<string, Type> inferred;
    const size_t declared_count = declaration->parameters().size();
    const size_t argument_count = min(argument_types.size(), declared_count);
    for (size_t i = 0; i < argument_count; ++i) {
      GenericInferenceConflict conflict;
      const Type& pattern = declaration->parameters()[i].type;
      if (!unify_generic_type_impl(pattern, argument_types[i], parameter_set,
                                   inferred, &conflict)) {
        if (!conflict.parameter.empty()) {
          failure = "cannot infer type argument for '" + conflict.parameter +
                    "': it would have to be both '" +
                    conflict.first.to_string() + "' and '" +
                    conflict.second.to_string() + "'";
        } else {
          failure = "cannot infer its type arguments from argument " +
                    to_string(i + 1) + " of type '" +
                    argument_types[i].to_string() + "'";
        }
        return false;
      }
    }
    bool unresolved = false;
    for (const string& parameter : info.type_parameters)
      if (inferred.count(parameter) == 0) unresolved = true;
    if (unresolved && declaration->return_type().is_valid() &&
        !declaration->return_type().is_void() && expected_result.is_valid() &&
        !expected_result.is_void()) {
      GenericInferenceConflict conflict;
      if (!unify_generic_type_impl(declaration->return_type(), expected_result,
                                   parameter_set, inferred, &conflict)) {
        if (!conflict.parameter.empty()) {
          failure = "cannot infer type argument for '" + conflict.parameter +
                    "': the arguments require '" +
                    conflict.first.to_string() +
                    "' but the expected result requires '" +
                    conflict.second.to_string() + "'";
          return false;
        }
      }
    }
    for (const string& parameter : info.type_parameters) {
      if (inferred.count(parameter) != 0) continue;
      failure = "cannot infer type argument '" + parameter + "'";
      return false;
    }
    for (const string& parameter : info.type_parameters) {
      const Type inferred_type = inferred[parameter];
      if (inferred_type.is_void() || inferred_type.is_function() ||
          inferred_type.is_c_function_pointer()) {
        failure = "'" + inferred_type.to_string() +
                  "' cannot be a type argument: an instance has to be able to "
                  "store and return a value of it";
        return false;
      }
      type_arguments.push_back(inferred_type);
    }
  }
  generic_ok = true;

  bounds_ok = verify_declared_bounds("generic function", info.name,
                                     info.type_parameters, info.bounds,
                                     type_arguments, call.location(),
                                     /*report=*/false);
  if (!bounds_ok) failure = "the type arguments do not satisfy its 'where' constraints";

  if (argument_types.size() != declaration->parameters().size()) {
    failure = "it expects " + to_string(declaration->parameters().size()) +
              " argument" +
              (declaration->parameters().size() == 1 ? "" : "s") + ", found " +
              to_string(argument_types.size());
    return false;
  }
  TypeSubstitution type_substitution;
  for (size_t i = 0; i < info.type_parameters.size(); ++i)
    type_substitution.emplace(info.type_parameters[i], type_arguments[i]);
  ValueSubstitution value_substitution;
  for (size_t i = 0; i < info.value_parameters.size(); ++i)
    value_substitution.emplace(info.value_parameters[i].name,
                               value_arguments[i]);
  const string saved_module = current_module_;
  current_module_ = info.module_name;
  bool compatible = true;
  for (size_t i = 0; i < declaration->parameters().size(); ++i) {
    Type expected = substitute_type_variables(
        declaration->parameters()[i].type, type_substitution,
        value_substitution);
    expected = resolve_aggregate_type(expected);
    const Type& actual = argument_types[i];
    const bool borrowed_owned_text =
        expected.is_string() && !expected.is_owned_string() &&
        actual.is_owned_string();
    const bool readonly_reference_argument =
        expected.is_readonly_reference() && actual.is_pointer() &&
        actual.element_type() == expected.element_type();
    const bool matches =
        expected.is_valid() && actual.is_valid() &&
        (expected == actual || borrowed_owned_text ||
         readonly_reference_argument || interface_accepts(expected, actual));
    if (!matches) {
      failure = "argument " + to_string(i + 1) + " must be of type '" +
                expected.to_string() + "', not '" + actual.to_string() + "'";
      compatible = false;
      break;
    }
  }
  current_module_ = saved_module;
  if (!compatible) return false;
  signature_ok = true;
  return generic_ok && signature_ok && bounds_ok;
}

std::string TypeChecker::resolve_generic_call(
    CallExpr& call, const std::vector<const GenericFunctionInfo*>& candidates,
    std::vector<Type>* prechecked_arguments) {
  if (candidates.empty()) return {};
  if (candidates.size() == 1)
    return instantiate_generic_call(call, *candidates.front(),
                                    prechecked_arguments);

  const Type expected_result = expected_value_type_;
  vector<Type> checked;
  checked.reserve(call.arguments().size());
  bool arguments_ok = true;
  for (const ExprPtr& argument : call.arguments()) {
    const Type actual = check_expression(const_cast<Expr&>(*argument));
    checked.push_back(actual);
    if (!actual.is_valid()) arguments_ok = false;
  }
  if (prechecked_arguments != nullptr) *prechecked_arguments = checked;
  if (!arguments_ok) return {};

  struct EvaluatedCandidate {
    const GenericFunctionInfo* info = nullptr;
    vector<Type> type_arguments;
    vector<long long> value_arguments;
    bool generic_ok = false;
    bool signature_ok = false;
    bool bounds_ok = false;
    string failure;
  };
  vector<EvaluatedCandidate> evaluated;
  evaluated.reserve(candidates.size());
  for (const GenericFunctionInfo* info : candidates) {
    EvaluatedCandidate entry;
    entry.info = info;
    evaluate_generic_candidate(call, *info, checked, expected_result,
                               entry.type_arguments, entry.value_arguments,
                               entry.generic_ok, entry.signature_ok,
                               entry.bounds_ok, entry.failure);
    evaluated.push_back(std::move(entry));
  }

  vector<size_t> viable;
  for (size_t i = 0; i < evaluated.size(); ++i)
    if (evaluated[i].generic_ok && evaluated[i].signature_ok &&
        evaluated[i].bounds_ok)
      viable.push_back(i);
  if (viable.empty()) {
    // A candidate whose generic and run-time argument shapes both work but whose
    // constraints fail gets the same focused unsatisfied-bound diagnostic a
    // single template would.
    for (const EvaluatedCandidate& entry : evaluated) {
      if (entry.generic_ok && entry.signature_ok && !entry.bounds_ok) {
        verify_generic_bounds(*entry.info, entry.type_arguments,
                              call.location());
        return {};
      }
    }
    size_t diagnostic_index = evaluated.size();
    for (size_t i = 0; i < evaluated.size(); ++i)
      if (evaluated[i].generic_ok) {
        diagnostic_index = i;
        break;
      }
    if (diagnostic_index == evaluated.size()) diagnostic_index = 0;
    string message = "no overload of generic function '" + call.callee() +
                     "' matches these arguments";
    if (!evaluated[diagnostic_index].failure.empty())
      message += ": " + evaluated[diagnostic_index].failure;
    diagnostics_.error(diag::kTypeMismatch, call.location(), message);
    return {};
  }

  // More `where` constraints is more specific. Two overloads that both match
  // with the same top count are ambiguous; no declaration-order winner is
  // chosen behind the caller's back.
  size_t best_specificity = 0;
  for (const size_t index : viable)
    best_specificity =
        max(best_specificity, evaluated[index].info->bounds.size());
  vector<size_t> top;
  for (const size_t index : viable)
    if (evaluated[index].info->bounds.size() == best_specificity)
      top.push_back(index);
  if (top.size() > 1) {
    string message = "call to generic function '" + call.callee() +
                     "' is ambiguous: " + to_string(top.size()) +
                     " overloads match these arguments equally well";
    if (best_specificity != 0)
      message += " (" + to_string(best_specificity) + " 'where' constraint" +
                 (best_specificity == 1 ? "" : "s") + ")";
    diagnostics_.error(diag::kTypeMismatch, call.location(), message);
    return {};
  }
  const EvaluatedCandidate& chosen = evaluated[top.front()];
  return instantiate_generic_call(call, *chosen.info, &checked,
                                  /*arguments_prechecked=*/true);
}

std::string TypeChecker::instantiate_generic_call(
    CallExpr& call, const GenericFunctionInfo& info,
    std::vector<Type>* prechecked_arguments, bool arguments_prechecked) {
  const std::vector<std::string>& parameters = info.type_parameters;
  const Type expected_result = expected_value_type_;
  std::string spelled;
  for (size_t i = 0; i < parameters.size(); ++i) {
    if (i != 0) spelled += ", ";
    spelled += parameters[i];
  }
  bool arguments_checked = false;
  const bool reuse_prechecked =
      arguments_prechecked && prechecked_arguments != nullptr &&
      prechecked_arguments->size() == call.arguments().size();
  const auto check_written_arguments = [&]() {
    if (arguments_checked) return;
    if (reuse_prechecked) {
      arguments_checked = true;
      return;
    }
    arguments_checked = true;
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
  };

  // Bounded monomorphization front door: the type arguments are read before any
  // mangling, cloning or signature resolution, so a polymorphic recursion that
  // grows its own argument cannot allocate its way past this point.
  SynchronousInstantiationGuard instantiation_guard(instantiation_depth_);

  const bool declared_has_values =
      !info.value_parameters.empty() ||
      find(info.generic_parameter_order.begin(),
           info.generic_parameter_order.end(), true) !=
          info.generic_parameter_order.end();
  const bool call_has_values =
      !call.value_arguments().empty() ||
      find(call.generic_argument_order().begin(),
           call.generic_argument_order().end(), true) !=
          call.generic_argument_order().end();
  if (declared_has_values || call_has_values) {
    const auto finish_error = [&]() {
      check_written_arguments();
      return std::string{};
    };
    vector<bool> declared_order = info.generic_parameter_order;
    if (declared_order.empty())
      declared_order.assign(info.type_parameters.size(), false);
    vector<string> declared_names;
    declared_names.reserve(declared_order.size());
    std::size_t type_name_index = 0;
    std::size_t value_name_index = 0;
    for (const bool is_value : declared_order) {
      if (is_value) {
        declared_names.push_back(
            value_name_index < info.value_parameters.size()
                ? info.value_parameters[value_name_index].name
                : "?");
        ++value_name_index;
      } else {
        declared_names.push_back(type_name_index < info.type_parameters.size()
                                     ? info.type_parameters[type_name_index]
                                     : "?");
        ++type_name_index;
      }
    }
    vector<bool> provided_order = call.generic_argument_order();
    if (provided_order.empty()) {
      provided_order.assign(call.type_arguments().size(), false);
      provided_order.insert(provided_order.end(),
                            call.value_arguments().size(), true);
    }
    std::size_t provided_types = 0;
    std::size_t provided_values = 0;
    for (const bool is_value : provided_order)
      (is_value ? provided_values : provided_types)++;
    const bool consistent =
        provided_order.size() ==
            call.type_arguments().size() + call.value_arguments().size() &&
        provided_types == call.type_arguments().size() &&
        provided_values == call.value_arguments().size();
    if (!consistent) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "generic function '" + info.name +
              "' has a malformed generic argument list: the type and value "
              "arguments do not match its entries");
      return finish_error();
    }
    if (provided_order.size() != declared_order.size()) {
      const size_t type_count = info.type_parameters.size();
      const size_t value_count = info.value_parameters.size();
      diagnostics_.error(
          diag::kPrintArity, call.location(),
          "generic function '" + info.name + "' expects " +
              to_string(declared_order.size()) + " generic argument" +
              (declared_order.size() == 1 ? "" : "s") + " (" +
              to_string(type_count) + " type" + (type_count == 1 ? "" : "s") +
              ", " + to_string(value_count) + " compile-time value" +
              (value_count == 1 ? "" : "s") + "), found " +
              to_string(provided_order.size()));
      return finish_error();
    }
    for (std::size_t i = 0; i < declared_order.size(); ++i) {
      if (provided_order[i] == declared_order[i]) continue;
      const bool expects_value = declared_order[i];
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "generic argument " + to_string(i + 1) + " of '" + info.name +
              "' for parameter '" + declared_names[i] + "' must be a " +
              (expects_value ? "compile-time value" : "type") +
              ", but a " +
              (provided_order[i] ? "compile-time value" : "type") +
              " was given");
      return finish_error();
    }

    vector<Type> type_arguments;
    type_arguments.reserve(call.type_arguments().size());
    for (const Type& written : call.type_arguments()) {
      const Type resolved = resolve_aggregate_type(written);
      if (!resolved.is_valid()) return finish_error();
      if (resolved.is_void() || resolved.is_function() ||
          resolved.is_c_function_pointer()) {
        diagnostics_.error(
            diag::kTypeMismatch, call.location(),
            "'" + resolved.to_string() +
                "' cannot be a type argument: an instance has to be able to "
                "store and return a value of it");
        return finish_error();
      }
      type_arguments.push_back(resolved);
    }

    vector<long long> value_arguments;
    value_arguments.reserve(call.value_arguments().size());
    for (std::size_t i = 0; i < call.value_arguments().size(); ++i) {
      const Expr& value_expr = *call.value_arguments()[i];
      const string parameter_name =
          i < info.value_parameters.size() ? info.value_parameters[i].name : "?";
      FoldedConstant folded;
      string eval_error;
      if (!eval_comptime_expression(value_expr, Type::int_type(), folded,
                                    eval_error) ||
          folded.kind != FoldedConstant::Kind::Int) {
        diagnostics_.error(
            diag::kTypeMismatch, value_expr.location(),
            "compile-time value argument for '" + parameter_name + "' of '" +
                info.name + "' must be an integer constant" +
                (eval_error.empty() ? "" : ": " + eval_error));
        return finish_error();
      }
      if (folded.int_value < 0) {
        diagnostics_.error(
            diag::kTypeMismatch, value_expr.location(),
            "compile-time value argument for '" + parameter_name + "' of '" +
                info.name + "' must be non-negative, found " +
                to_string(folded.int_value));
        return finish_error();
      }
      value_arguments.push_back(folded.int_value);
    }

    if (!admit_instantiation(info.symbol, type_arguments, call.location(),
                             /*charge=*/false))
      return finish_error();
    call.set_type_arguments(type_arguments);
    if (!verify_generic_bounds(info, type_arguments, call.location()))
      return finish_error();

    string key = info.symbol + "<";
    std::size_t key_type_index = 0;
    std::size_t key_value_index = 0;
    bool first = true;
    for (const bool is_value : declared_order) {
      if (!first) key += ", ";
      first = false;
      if (is_value) {
        key += "const " +
               (key_value_index < info.value_parameters.size()
                    ? info.value_parameters[key_value_index].name
                    : string("N")) +
               " = " + to_string(value_arguments[key_value_index]);
        ++key_value_index;
      } else {
        key += type_arguments[key_type_index++].to_string();
      }
    }
    key += ">";
    const auto existing = generic_instances_.find(key);
    if (existing != generic_instances_.end()) return existing->second;

    const string symbol = mangle_generic_symbol(
        info.symbol, type_arguments, value_arguments, declared_order);
    if (!reserve_generic_instance(info.symbol, call.location()))
      return finish_error();
    TypeSubstitution substitution;
    for (std::size_t i = 0; i < info.type_parameters.size(); ++i)
      substitution.emplace(info.type_parameters[i], type_arguments[i]);
    ValueSubstitution value_substitution;
    for (std::size_t i = 0; i < info.value_parameters.size(); ++i)
      value_substitution.emplace(info.value_parameters[i].name,
                                 value_arguments[i]);
    auto instance = instantiate_generic_function(
        *info.declaration, symbol, substitution, value_substitution);
    instance->set_monomorphization(info.name, type_arguments);
    instance->set_link_symbol(symbol);
    const string saved_module = current_module_;
    current_module_ = info.module_name;
    resolve_declaration_types(*instance);
    functions_[symbol] = make_signature(*instance, symbol, info.module_name);
    generic_instances_.emplace(key, symbol);
    pending_generic_functions_.push_back(
        PendingGenericFunction{current_program_, std::move(instance)});
    check_function(*pending_generic_functions_.back().declaration);
    current_module_ = saved_module;
    return symbol;
  }

  std::vector<Type> type_arguments;
  type_arguments.reserve(parameters.size());
  if (call.type_arguments().empty()) {
    // Infer from the argument types. Each argument is checked exactly once here
    // and its type is handed back to the caller, so the ordinary argument rules
    // (ownership, borrows and interface coercion) run against the deduced
    // signature without evaluating the expression a second time. An overload
    // resolver that already checked the arguments passes their types in so the
    // expressions are not evaluated again for the chosen template.
    bool arguments_ok = true;
    std::vector<Type> local_checked;
    std::vector<Type>* checked_ptr = &local_checked;
    if (reuse_prechecked) {
      checked_ptr = prechecked_arguments;
    } else {
      if (prechecked_arguments != nullptr) checked_ptr = prechecked_arguments;
      else checked_ptr = &local_checked;
      checked_ptr->clear();
      checked_ptr->reserve(call.arguments().size());
      for (const ExprPtr& argument : call.arguments()) {
        const Type actual = check_expression(const_cast<Expr&>(*argument));
        checked_ptr->push_back(actual);
        if (!actual.is_valid()) arguments_ok = false;
      }
    }
    std::vector<Type>& checked = *checked_ptr;
    arguments_checked = true;
    if (!arguments_ok) return {};

    const std::unordered_set<std::string> parameter_set(
        parameters.begin(), parameters.end());
    std::unordered_map<std::string, Type> inferred;
    bool deduction_failed = false;
    const size_t declared_count =
        info.declaration != nullptr ? info.declaration->parameters().size() : 0;
    const size_t argument_count = std::min(checked.size(), declared_count);
    for (size_t i = 0; i < argument_count; ++i) {
      GenericInferenceConflict conflict;
      const Type& pattern = info.declaration->parameters()[i].type;
      if (!unify_generic_type_impl(pattern, checked[i], parameter_set, inferred,
                                   &conflict)) {
        if (!conflict.parameter.empty()) {
          diagnostics_.error(
              diag::kTypeMismatch, call.arguments()[i]->location(),
              "cannot infer type argument for '" + conflict.parameter +
                  "' in call to '" + info.name + "': it would have to be both '" +
                  conflict.first.to_string() + "' and '" +
                  conflict.second.to_string() + "'");
        } else {
          diagnostics_.error(
              diag::kTypeMismatch, call.arguments()[i]->location(),
              "cannot infer the type arguments of '" + info.name +
                  "' from argument " + to_string(i + 1) + " of type '" +
                  checked[i].to_string() + "'");
        }
        deduction_failed = true;
        break;
      }
    }

    // A parameter that appears only in the result can still be deduced when the
    // surrounding context supplies an expected result type (`let n: int = zero()`).
    bool unresolved = false;
    for (const std::string& parameter : parameters)
      if (inferred.count(parameter) == 0) unresolved = true;
    if (!deduction_failed && unresolved && info.declaration != nullptr &&
        expected_result.is_valid() && !expected_result.is_void()) {
      const Type& returned = info.declaration->return_type();
      if (returned.is_valid() && !returned.is_void()) {
        GenericInferenceConflict conflict;
        if (!unify_generic_type_impl(returned, expected_result, parameter_set,
                                     inferred, &conflict)) {
          if (!conflict.parameter.empty()) {
            diagnostics_.error(
                diag::kTypeMismatch, call.location(),
                "cannot infer type argument for '" + conflict.parameter +
                    "' in call to '" + info.name +
                    "': the arguments require '" + conflict.first.to_string() +
                    "' but the expected result requires '" +
                    conflict.second.to_string() + "'");
            deduction_failed = true;
          }
        }
      }
    }
    if (deduction_failed) return {};

    size_t unresolved_count = 0;
    std::string missing;
    for (const std::string& parameter : parameters) {
      if (inferred.count(parameter) != 0) continue;
      if (!missing.empty()) missing += ", ";
      missing += "'" + parameter + "'";
      ++unresolved_count;
    }
    if (unresolved_count != 0) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "cannot infer type argument" + std::string(unresolved_count == 1 ? "" : "s") +
              " " + missing + " for '" + info.name + "': " +
              (unresolved_count == 1 ? "it does not" : "they do not") +
              " appear in the argument types; name the types this call is written for: '" +
              info.name + "<" + spelled + ">(...)'");
      return {};
    }
    for (const std::string& parameter : parameters) {
      const Type inferred_type = inferred[parameter];
      if (inferred_type.is_void() || inferred_type.is_function() ||
          inferred_type.is_c_function_pointer()) {
        diagnostics_.error(
            diag::kTypeMismatch, call.location(),
            "'" + inferred_type.to_string() +
                "' cannot be a type argument: an instance has to be able to store "
                "and return a value of it");
        return {};
      }
      type_arguments.push_back(inferred_type);
    }
  } else {
    if (call.type_arguments().size() != parameters.size()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "generic function '" + info.name + "' expects " +
                             to_string(parameters.size()) + " type argument" +
                             (parameters.size() == 1 ? "" : "s") + ", found " +
                             to_string(call.type_arguments().size()));
      check_written_arguments();
      return {};
    }

    // The written types belong to the caller's scope. A generic caller has already
    // been instantiated, so its own type variables are concrete by this point.
    for (const Type& written : call.type_arguments()) {
      const Type resolved = resolve_aggregate_type(written);
      if (!resolved.is_valid()) {
        check_written_arguments();
        return {};
      }
      if (resolved.is_void() || resolved.is_function() ||
          resolved.is_c_function_pointer()) {
        diagnostics_.error(diag::kTypeMismatch, call.location(),
                           "'" + resolved.to_string() +
                               "' cannot be a type argument: an instance has to be able "
                               "to store and return a value of it");
        check_written_arguments();
        return {};
      }
      type_arguments.push_back(resolved);
    }
  }
  if (!admit_instantiation(info.symbol, type_arguments, call.location(),
                           /*charge=*/false)) {
    check_written_arguments();
    return {};
  }
  // Canonical spellings travel with the call, so a later stage reads the types the
  // instance was actually built for.
  call.set_type_arguments(type_arguments);

  // Bounds are checked before monomorphization: a type that does not implement the
  // required trait has no body to check, only a promise it cannot keep.
  if (!verify_generic_bounds(info, type_arguments, call.location())) {
    check_written_arguments();
    return {};
  }

  std::string key = info.symbol + "<";
  for (size_t i = 0; i < type_arguments.size(); ++i) {
    if (i != 0) key += ", ";
    key += type_arguments[i].to_string();
  }
  key += ">";
  const auto existing = generic_instances_.find(key);
  if (existing != generic_instances_.end()) return existing->second;

  const std::string symbol = mangle_generic_symbol(info.symbol, type_arguments);
  if (!reserve_generic_instance(info.symbol, call.location())) {
    check_written_arguments();
    return {};
  }
  TypeSubstitution substitution;
  for (size_t i = 0; i < parameters.size(); ++i)
    substitution.emplace(parameters[i], type_arguments[i]);
  auto instance = instantiate_generic_function(*info.declaration, symbol, substitution);
  instance->set_monomorphization(info.name, type_arguments);
  instance->set_link_symbol(symbol);
  const std::string saved_module = current_module_;
  current_module_ = info.module_name;
  // The copy's annotations are concrete but still written as names: `Box<int>` is
  // a generic spelling until the struct catalog expands it, exactly as a declared
  // function's signature is resolved once before its body is checked.
  resolve_declaration_types(*instance);

  // The signature is registered before the body is checked, so a recursive generic
  // call resolves to the instance it is part of instead of instantiating forever,
  // and so this call site can finish against concrete parameter types.
  functions_[symbol] = make_signature(*instance, symbol, info.module_name);
  generic_instances_.emplace(key, symbol);

  // The instance is owned by its own pointer (never by the vector's storage), so
  // instantiating another function while this body is checked cannot move it.
  pending_generic_functions_.push_back(
      PendingGenericFunction{current_program_, std::move(instance)});
  check_function(*pending_generic_functions_.back().declaration);
  current_module_ = saved_module;
  return symbol;
}

void TypeChecker::flush_pending_generics(Program* fallback) {
  if (pending_generic_functions_.empty()) return;
  std::vector<PendingGenericFunction> queued;
  queued.swap(pending_generic_functions_);
  for (PendingGenericFunction& pending : queued) {
    Program* program = pending.program != nullptr ? pending.program : fallback;
    if (program == nullptr || pending.declaration == nullptr) continue;
    program->functions().push_back(std::move(pending.declaration));
  }
}

void TypeChecker::flush_pending_closures(Program* fallback) {
  if (pending_closure_functions_.empty()) return;
  std::vector<PendingClosureFunction> queued;
  queued.swap(pending_closure_functions_);
  for (PendingClosureFunction& pending : queued) {
    Program* program = pending.program != nullptr ? pending.program : fallback;
    if (program == nullptr || pending.declaration == nullptr) continue;
    program->functions().push_back(std::move(pending.declaration));
  }
}

void TypeChecker::flush_generic_worklist(Program* fallback) {
  // A clone's body may build a closure, call another generic function, or name a
  // generic struct that brings new impl clones with it. Those all preserve the
  // invariant that the work is finite for a well-formed program, but one pass
  // cannot see them, so the queues are drained until nothing is left. The bound
  // is a safety net: polymorphic recursion that grows its own argument never
  // converges, and the loop must stop with a diagnostic rather than run away.
  constexpr int kMaxFlushPasses = 64;
  std::size_t next_struct = 0;
  for (int pass = 0; pass < kMaxFlushPasses; ++pass) {
    flush_pending_closures(fallback);
    flush_pending_generics(fallback);
    // Impl clones are queued by both struct and enum instantiation, so they are
    // drained even when the program never asked for a generic struct.
    flush_generic_impl_instances();
    while (next_struct < instantiated_generic_structs_.size()) {
      const auto entry = instantiated_generic_structs_[next_struct++];
      instantiate_generic_impls(std::get<0>(entry), std::get<1>(entry),
                                std::get<2>(entry));
      flush_generic_impl_instances();
    }
    if (pending_closure_functions_.empty() &&
        pending_generic_functions_.empty() &&
        pending_generic_impl_methods_.empty() &&
        next_struct >= instantiated_generic_structs_.size()) {
      return;
    }
  }
  SourceLocation where;
  if (fallback != nullptr && !fallback->functions().empty() &&
      fallback->functions().front() != nullptr) {
    where = fallback->functions().front()->location();
  }
  diagnostics_.error(
      diag::kGenericInstantiationUnbounded, where,
      "generic instantiation did not converge after " +
          std::to_string(kMaxFlushPasses) +
          " passes; a template keeps asking for a new specialization of itself");
}

void TypeChecker::instantiate_generic_impls(const std::string& base,
                                            const std::string& canonical,
                                            const std::vector<Type>& type_args) {
  // One pass per concrete target: the caller walks the instance list in order,
  // and a target is cloned once however many times the program names it.
  //
  // A target can be built before its impl blocks are known: a struct field
  // (`Box<int> inner;`) instantiates it during catalog validation, before
  // `check_impls` reads `impl<T> Sized for Box<T>`. Marking the target then
  // would hide it from every later walk, so a target is remembered only once an
  // impl block for it exists.
  // `generic_impls_` is an unordered map, so the blocks that apply to one target
  // are collected and ordered by their `interface for target` key before any of
  // them clone methods. That makes method table overwrites, duplicate-impl
  // winners and diagnostics identical from run to run.
  vector<const GenericImplInfo*> matching_impls;
  for (const auto& entry : generic_impls_) {
    if (entry.second.target_name == base)
      matching_impls.push_back(&entry.second);
  }
  if (matching_impls.empty()) return;
  sort(matching_impls.begin(), matching_impls.end(),
       [](const GenericImplInfo* left, const GenericImplInfo* right) {
         if (left->interface_name != right->interface_name)
           return left->interface_name < right->interface_name;
         return left->location.line < right->location.line;
       });
  if (!instantiated_generic_impl_targets_.insert(canonical).second) return;
  for (const GenericImplInfo* impl_entry : matching_impls) {
    const GenericImplInfo& info = *impl_entry;
    // A conditional impl (`impl<T> Show for Box<T> where T: Show`) applies only
    // when the concrete argument keeps its promise. When it does not, the target
    // simply has no impl from this block; a later call that requires the
    // interface reports the missing impl where the interface is needed.
    if (!info.bounds.empty() &&
        !verify_declared_bounds("generic impl", info.target_name,
                                info.type_parameters, info.bounds, type_args,
                                info.location, /*report=*/false))
      continue;
    TypeSubstitution substitution;
    for (size_t i = 0; i < info.type_parameters.size() && i < type_args.size(); ++i)
      substitution.emplace(info.type_parameters[i], type_args[i]);
    // A generic interface template is specialized for this target: `impl<T>
    // Into<T> for Box<T>` supplies `Into<int>` to `Box<int>`. The instance has
    // to exist before the interface's method shapes or a fat pointer can name it.
    std::string concrete_interface = info.interface_name;
    std::vector<Type> concrete_interface_arguments;
    if (info.interface_is_template) {
      for (const Type& argument : info.interface_arguments) {
        Type substituted = substitute_type_variables(argument, substitution);
        const std::string saved_module = current_module_;
        if (!info.module_name.empty()) current_module_ = info.module_name;
        substituted = resolve_aggregate_type(substituted);
        current_module_ = saved_module;
        concrete_interface_arguments.push_back(substituted);
      }
      const InterfaceInfo* specialized = instantiate_interface(
          Type::generic_type(info.interface_name, concrete_interface_arguments));
      if (specialized == nullptr) {
        diagnostics_.error(
            diag::kTypeMismatch, info.location,
            "cannot instantiate interface template '" + info.interface_name +
                "' for concrete target '" + canonical + "'");
        continue;
      }
      concrete_interface = specialized->name;
    }
    const bool destructor_block = is_drop_interface(concrete_interface);
    const std::string impl_key = concrete_interface + " for " + canonical;
    if (impls_.count(impl_key) != 0) {
      // Two templates can collapse to the same concrete implementation (or a
      // template can collide with a hand-written impl). One impl per pair wins.
      const std::string duplicate_key = impl_key + "|" + info.interface_name;
      if (reported_duplicate_generic_impls_.insert(duplicate_key).second) {
        diagnostics_.error(diag::kDuplicateName, info.location,
                           "'" + canonical + "' already implements '" +
                               concrete_interface + "'");
      }
      continue;
    }
    ImplInfo entry;
    entry.interface_name = concrete_interface;
    entry.target_name = canonical;
    auto cataloged = impls_.emplace(impl_key, std::move(entry)).first;
    const std::string target_base =
        canonical.find('<') == std::string::npos
            ? canonical
            : canonical.substr(0, canonical.find('<'));
    std::vector<Type> symbol_arguments = type_args;
    if (info.interface_is_template) {
      symbol_arguments.insert(symbol_arguments.end(),
                              concrete_interface_arguments.begin(),
                              concrete_interface_arguments.end());
    }
    std::unordered_set<std::string> generic_method_names;
    for (const FunctionDecl* source : info.methods) {
      if (source == nullptr) continue;
      if (source->is_generic()) {
        generic_method_names.insert(source->name());
        GenericMethodInfo method;
        method.declaration = source;
        method.name = source->name();
        method.owner_canonical = canonical;
        method.owner_module = info.module_name;
        method.symbol_base =
            target_base + "_" + info.interface_name + "_" + source->name();
        method.symbol_owner_arguments = symbol_arguments;
        method.owner_substitution = substitution;
        method.owner_type_parameters = info.type_parameters;
        method.module_name = info.module_name;
        method.visibility = source->visibility();
        method.location = source->location();
        method.type_parameters = source->type_parameters();
        method.bounds = source->bounds();
        method.template_has_self = true;
        method.is_static = source->is_static();
        method.owner_is_enum = info.target_is_enum;
        method.has_concrete_owner = true;
        method.program = info.program;
        register_generic_method_template(method);
        continue;
      }
      const std::string instance_name =
          target_base + "_" + info.interface_name + "_" + source->name();
      const std::string symbol =
          mangle_generic_symbol(instance_name, symbol_arguments);
      std::unique_ptr<FunctionDecl> instance =
          instantiate_generic_function(*source, symbol, substitution);
      if (!instance) continue;
      instance->set_monomorphization(instance_name, type_args);
      instance->set_link_symbol(symbol);
      // The receiver is the concrete aggregate behind the block's pointer. The
      // clone's body still writes `self.field`, which now names a laid-out type.
      if (!instance->parameters().empty()) {
        Parameter& self = instance->parameters().front();
        self.name = "self";
        self.type = Type::pointer_type(
            info.target_is_enum ? Type::adt_type(canonical)
                                : Type::struct_type(canonical));
        self.borrowed = true;
        self.mutable_borrow = true;
      }
      // The clone is registered here, while the concrete target is being
      // instantiated, so a call written after it resolves: `values.size()` names
      // the method the target's instantiation created. Only the body waits.
      resolve_declaration_types(*instance);
      functions_[symbol] = make_signature(*instance, symbol, info.module_name);
      cataloged->second.methods.emplace(source->name(), instance.get());
      // `value.method(...)` resolves through the class catalog, which is how a
      // hand-written `impl` block's methods become callable. The instance is keyed
      // by the concrete target, so `Registry<int>` and `Registry<string>` answer
      // with their own clones.
      if (!destructor_block) {
        ClassInfo& callable = classes_[canonical];
        callable.name = canonical;
        callable.methods[source->name()] = instance.get();
      }
      if (destructor_block) {
        instance->mark_destructor();
        destructors_[canonical] = instance.get();
      }
      if (info.program != nullptr) {
        info.program->impl_methods().push_back(Program::ImplMethodLink{
            concrete_interface, canonical, source->name(), instance.get()});
      }
      PendingGenericImplMethod pending;
      pending.declaration = std::move(instance);
      pending.interface_name = concrete_interface;
      pending.receiver = canonical;
      pending.symbol = symbol;
      pending.instance_name = instance_name;
      pending.module_name = info.module_name;
      pending.program = info.program;
      pending.is_destructor = destructor_block;
      pending_generic_impl_methods_.push_back(std::move(pending));
    }
    // Generic impl blocks are not visited by `check_impls`; each specialization
    // is checked here against the interface it claims to implement, including
    // missing and extra methods, before its target can be used through it.
    if (!destructor_block) {
      const InterfaceInfo* concrete = find_interface(concrete_interface);
      const auto implemented_entry = impls_.find(impl_key);
      if (concrete != nullptr && implemented_entry != impls_.end() &&
          !concrete->operator_trait) {
        const auto& implemented_methods = implemented_entry->second.methods;
        for (const FunctionDecl* signature : concrete->methods) {
          if (generic_method_names.count(signature->name()) != 0) continue;
          const auto implemented = implemented_methods.find(signature->name());
          if (implemented == implemented_methods.end()) {
            std::string expected_list;
            for (const FunctionDecl* method : concrete->methods) {
              if (!expected_list.empty()) expected_list += ", ";
              expected_list += method->name();
            }
            diagnostics_.error(
                diag::kTypeMismatch, info.location,
                "'impl " + concrete_interface + " for " + canonical +
                    "' is incomplete: it does not implement '" +
                    signature->name() + "'. The interface declares: " +
                    expected_list);
            continue;
          }
          const FunctionDecl& body = *implemented->second;
          const std::string& method_name = implemented->first;
          const Type want_return =
              resolve_aggregate_type(signature->return_type());
          const Type got_return = resolve_aggregate_type(body.return_type());
          if (want_return != got_return) {
            diagnostics_.error(
                diag::kTypeMismatch, body.location(),
                "'" + method_name + "' implements '" + signature->name() +
                    "' as returning '" + got_return.to_string() +
                    "', but the interface declares '" + want_return.to_string() +
                    "'");
          }
          const std::vector<Parameter>& want = signature->parameters();
          const std::vector<Parameter>& got = body.parameters();
          if (got.empty() || want.size() + 1 != got.size()) {
            const std::size_t got_args = got.empty() ? 0 : got.size() - 1;
            diagnostics_.error(
                diag::kPrintArity, body.location(),
                "'" + method_name + "' takes " + std::to_string(got_args) +
                    " argument" + (got_args == 1 ? "" : "s") + ", but '" +
                    signature->name() + "' declares " +
                    std::to_string(want.size()));
            continue;
          }
          for (std::size_t i = 0; i < want.size(); ++i) {
            const Type want_type = resolve_aggregate_type(want[i].type);
            const Type got_type = resolve_aggregate_type(got[i + 1].type);
            if (want_type != got_type) {
              diagnostics_.error(
                  diag::kTypeMismatch, got[i + 1].location,
                  "parameter " + std::to_string(i + 1) + " of '" +
                      method_name + "' is '" + got_type.to_string() +
                      "', but the interface declares '" + want_type.to_string() +
                      "'");
            }
          }
        }
        for (const auto& method_entry : implemented_methods) {
          if (concrete->method_index.count(method_entry.first) == 0) {
            diagnostics_.error(
                diag::kUndefinedName, method_entry.second->location(),
                "'" + method_entry.first + "' is not a method of interface '" +
                    concrete_interface + "'");
          }
        }
      }
    }
  }
}

void TypeChecker::flush_generic_impl_instances() {
  // A clone's body may name another generic target, which queues its own clones,
  // so the queue is drained rather than read once.
  while (!pending_generic_impl_methods_.empty()) {
  std::vector<PendingGenericImplMethod> queued;
  queued.swap(pending_generic_impl_methods_);
  for (PendingGenericImplMethod& pending : queued) {
    Program* program = pending.program != nullptr ? pending.program : current_program_;
    if (program == nullptr) continue;
    Program* saved_program = current_program_;
    const std::string saved_module = current_module_;
    current_program_ = program;
    if (!pending.module_name.empty()) current_module_ = pending.module_name;
    // The signature, the catalog entry and the TIR link were registered when the
    // target was instantiated; only the body waits for a complete catalog.
    check_function(*pending.declaration);
    program->functions().push_back(std::move(pending.declaration));
    current_program_ = saved_program;
    current_module_ = saved_module;
  }
  }
}

// --------------------- function-level state save and restore -------------------

TypeChecker::FunctionStateSnapshot TypeChecker::capture_function_state() const {
  FunctionStateSnapshot state;
  state.current_function_body = current_function_body_;
  state.function_labels = function_labels_;
  state.loop_depth = loop_depth_;
  state.switch_depth = switch_depth_;
  state.loop_break_states = loop_break_states_;
  state.loop_continue_states = loop_continue_states_;
  state.loop_deferred_scope_depths = loop_deferred_scope_depths_;
  state.return_type = current_return_type_;
  state.return_shared = current_return_shared_;
  state.return_resource_domain = current_return_resource_domain_;
  state.return_borrow_parameter = current_return_borrow_parameter_;
  state.return_borrow_allocation_id = current_return_borrow_allocation_id_;
  state.return_mutable_borrow = current_return_mutable_borrow_;
  state.tracking_function_effects = tracking_function_effects_;
  state.parameter_effects = current_parameter_effects_;
  state.parameter_indices = current_parameter_indices_;
  state.attempt_result_types = attempt_result_types_;
  state.attempt_groups = attempt_group_stack_;
  state.attempt_group_labels = attempt_group_labels_;
  state.labels_inside_groups = labels_inside_groups_;
  state.attempt_group_depth = attempt_group_depth_;
  state.missing_attempt_prefix_count = missing_attempt_prefix_count_;
  state.nonnull_proven = nonnull_proven_;
  state.active_call_borrows = active_call_borrows_;
  state.deferred_calls = deferred_calls_;
  state.expected_value_type = expected_value_type_;
  state.expected_result_type = expected_result_type_;
  state.checked_module = checked_module_;
  state.symbols = symbols_;
  state.enclosing_frames = enclosing_frames_;
  state.active_closures = active_closures_;
  state.current_module = current_module_;
  state.checking_comptime_function = checking_comptime_function_;
  return state;
}

void TypeChecker::restore_function_state(FunctionStateSnapshot& state) {
  current_function_body_ = state.current_function_body;
  function_labels_ = std::move(state.function_labels);
  loop_depth_ = state.loop_depth;
  switch_depth_ = state.switch_depth;
  loop_break_states_ = std::move(state.loop_break_states);
  loop_continue_states_ = std::move(state.loop_continue_states);
  loop_deferred_scope_depths_ = std::move(state.loop_deferred_scope_depths);
  current_return_type_ = state.return_type;
  current_return_shared_ = state.return_shared;
  current_return_resource_domain_ = std::move(state.return_resource_domain);
  current_return_borrow_parameter_ = std::move(state.return_borrow_parameter);
  current_return_borrow_allocation_id_ = state.return_borrow_allocation_id;
  current_return_mutable_borrow_ = state.return_mutable_borrow;
  tracking_function_effects_ = state.tracking_function_effects;
  current_parameter_effects_ = std::move(state.parameter_effects);
  current_parameter_indices_ = std::move(state.parameter_indices);
  attempt_result_types_ = std::move(state.attempt_result_types);
  attempt_group_stack_ = std::move(state.attempt_groups);
  attempt_group_labels_ = std::move(state.attempt_group_labels);
  labels_inside_groups_ = std::move(state.labels_inside_groups);
  attempt_group_depth_ = state.attempt_group_depth;
  missing_attempt_prefix_count_ = state.missing_attempt_prefix_count;
  nonnull_proven_ = std::move(state.nonnull_proven);
  active_call_borrows_ = std::move(state.active_call_borrows);
  deferred_calls_ = std::move(state.deferred_calls);
  expected_value_type_ = state.expected_value_type;
  expected_result_type_ = state.expected_result_type;
  checked_module_ = std::move(state.checked_module);
  symbols_ = std::move(state.symbols);
  enclosing_frames_ = std::move(state.enclosing_frames);
  active_closures_ = std::move(state.active_closures);
  current_module_ = std::move(state.current_module);
  checking_comptime_function_ = state.checking_comptime_function;
}

Type TypeChecker::check_array_literal(ArrayLiteralExpr& expr) {
  const vector<ExprPtr>& elements = expr.elements();
  if (elements.empty()) {
    // Empty array literal: type is inferred from context; return error for now.
    diagnostics_.error(diag::kTypeMismatch, expr.location(),
                       "empty array literal requires an explicit type annotation");
    return Type::error();
  }

  Type elem_type = check_expression(const_cast<Expr&>(*elements[0]));
  bool ok = elem_type.is_valid();
  for (size_t i = 1; i < elements.size(); ++i) {
    Type t = check_expression(const_cast<Expr&>(*elements[i]));
    if (ok && t.is_valid() && t != elem_type) {
      diagnostics_.error(diag::kTypeMismatch, elements[i]->location(),
                         "array literal element " + to_string(i) +
                             " has type '" + t.to_string() +
                             "', expected '" + elem_type.to_string() + "'");
      ok = false;
    }
  }

  if (elem_type.is_pointer()) {
    for (const ExprPtr& element : elements) {
      if (has_untracked_pointer_ownership(element->type(), element->ownership()))
        diagnostics_.error(diag::kTypeMismatch, element->location(),
                           "owned, shared, and borrowed pointers cannot be embedded in arrays");
    }
  }

  if (!ok) return Type::error();
  if (contains_array_view(elem_type)) {
    diagnostics_.error(diag::kTypeMismatch, expr.location(),
                       "borrowed array views cannot be embedded in arrays");
    return Type::error();
  }
  if (elem_type.is_dynamic_array()) {
    // An array of arrays copies each header into the storage and never releases
    // the element buffers, so the element kind stays closed until element
    // destruction exists.
    diagnostics_.error(diag::kTypeMismatch, expr.location(),
                       "a dynamic_array cannot be embedded in an array: element "
                       "destruction is not implemented yet");
    return Type::error();
  }
  if (contains_owned_array(elem_type)) {
    for (const ExprPtr& element : elements) {
      Expr& value = const_cast<Expr&>(*element);
      consume_field_move(value, elem_type);
      const Symbol* source = value.kind() == Expr::Kind::Name
                                 ? find_root_symbol(value, symbols_) : nullptr;
      if (source && source->owns_allocation && !source->moved) {
        if (reject_move_after_defer(*source, value.location(), "move")) {
        } else if (symbols_.has_live_borrow(source->allocation_id))
          diagnostics_.error(diag::kTypeMismatch, value.location(),
                             "cannot move an owner while an array view is live");
        else {
          value.set_transfers_ownership();
          symbols_.mark_allocation_moved(source->allocation_id);
        }
      } else if (value.ownership() != ValueOwnership::Owned) {
        diagnostics_.error(diag::kTypeMismatch, value.location(),
                           "resource-bearing array elements require an owned value");
      }
    }
  }
  return Type::array_type(elem_type, elements.size());
}

Type TypeChecker::check_tuple_literal(TupleLiteralExpr& expr) {
  vector<Type> element_types;
  element_types.reserve(expr.elements().size());
  bool ok = true;
  // A tuple being initialized where a tuple is expected can start an owning
  // element as a null owner, exactly as a single owning binding can.
  const bool expected_tuple =
      expected_value_type_.is_valid() && expected_value_type_.is_tuple() &&
      expected_value_type_.tuple_elements().size() == expr.elements().size();
  for (std::size_t element_index = 0; element_index < expr.elements().size();
       ++element_index) {
    const ExprPtr& elem = expr.elements()[element_index];
    if (expected_tuple && is_null_pointer_literal(*elem) &&
        expected_value_type_.tuple_elements()[element_index]
            .is_owned_string()) {
      const Type element =
          expected_value_type_.tuple_elements()[element_index];
      const_cast<Expr&>(*elem).set_type(element);
      element_types.push_back(element);
      continue;
    }
    Type t = check_expression(const_cast<Expr&>(*elem));
    element_types.push_back(t);
    if (!t.is_valid()) ok = false;
    if (contains_array_view(t))
      diagnostics_.error(diag::kTypeMismatch, elem->location(),
                         "borrowed array views cannot be embedded in tuples");
    if (has_untracked_pointer_ownership(t, elem->ownership()))
      diagnostics_.error(diag::kTypeMismatch, elem->location(),
                         "owned, shared, and borrowed pointers cannot be embedded in tuples");
    if (t.is_dynamic_array()) {
      // A tuple is a flat value with no element teardown; carrying a header here
      // would leave the buffer to whoever still holds the original binding.
      diagnostics_.error(diag::kTypeMismatch, elem->location(),
                         "a dynamic_array cannot be embedded in a tuple: element "
                         "destruction is not implemented yet");
    }
    if (contains_owned_array(t)) {
      Expr& value = const_cast<Expr&>(*elem);
      consume_field_move(value, t);
      const Symbol* source = value.kind() == Expr::Kind::Name
                                 ? find_root_symbol(value, symbols_) : nullptr;
      if (source && source->owns_allocation && !source->moved) {
        if (reject_move_after_defer(*source, value.location(), "move")) {
        } else if (symbols_.has_live_borrow(source->allocation_id))
          diagnostics_.error(diag::kTypeMismatch, value.location(),
                             "cannot move an owner while an array view is live");
        else {
          value.set_transfers_ownership();
          symbols_.mark_allocation_moved(source->allocation_id);
        }
      } else if (value.ownership() != ValueOwnership::Owned) {
        diagnostics_.error(diag::kTypeMismatch, value.location(),
                           "resource-bearing tuple elements require an owned value");
      }
    }
  }
  if (!ok) return Type::error();
  return Type::tuple_type(move(element_types));
}

Type TypeChecker::check_index_expr(IndexExpr& expr) {
  const Type base_type = check_expression(const_cast<Expr&>(expr.base()));
  const Type index_type = check_expression(const_cast<Expr&>(expr.index()));

  if (!base_type.is_valid() || !index_type.is_valid()) return Type::error();

  // A container element has no array-of-structs address: its fields live in separate
  // columns. The type is still the element struct so a member access can name a
  // column, but a bare `ps[i]` stays an error because there is nothing to load and
  // nothing to assign.
  if (base_type.is_soa()) {
    if (!checking_soa_column_base_) {
      diagnostics_.error(diag::kTypeMismatch, expr.location(),
                         "an element of a container has no value; address a column as ps[i].field");
      return Type::error();
    }
    return base_type.soa_element();
  }

  if (!checking_lvalue_ && !checking_borrow_operand_ &&
      base_type.is_owned_array()) {
    const Symbol* owner = find_root_symbol(expr.base(), symbols_);
    if (owner && !owner->borrowed &&
        has_live_mutable_access(owner->allocation_id, {})) {
      diagnostics_.error(diag::kTypeMismatch, expr.base().location(),
                         "cannot read an owned array while a mutable view is live");
      return Type::error();
    }
  }

  if (base_type.is_pointer()) {
    std::string cleanup_callee;
    const Symbol* owner = find_root_symbol(expr.base(), symbols_);
    if (owner) {
      cleanup_callee = owner->cleanup_callee;
    } else if (expr.base().kind() == Expr::Kind::Call) {
      const auto& call = static_cast<const CallExpr&>(expr.base());
      cleanup_callee = cleanup_for_owner_producer(call.callee());
      if (cleanup_callee.empty()) {
        const FunctionSignature* signature = find_function(call.callee());
        if (signature && !signature->return_resource_domain.empty())
          cleanup_callee = cleanup_for_return_domain(
              signature->return_resource_domain);
      }
    }
    if (!cleanup_callee.empty() && !is_plain_memory_cleanup(cleanup_callee) &&
        cleanup_callee != "memory.secure_release") {
      diagnostics_.error(diag::kTypeMismatch, expr.base().location(),
                         "opaque resource handles cannot be indexed; use the "
                         "resource API or checked mapped accessors");
      return Type::error();
    }
  }

  if (!index_type.is_integer()) {
    diagnostics_.error(diag::kTypeMismatch, expr.index().location(),
                       "array index must be an integer, not '" + index_type.to_string() + "'");
    return Type::error();
  }

  if (base_type.is_readonly_reference() &&
      base_type.element_type().is_array()) {
    const Type array_type = base_type.element_type();
    if (expr.index().kind() == Expr::Kind::IntegerLiteral) {
      const auto& lit = static_cast<const IntegerLiteralExpr&>(expr.index());
      const long long idx = lit.value();
      if (idx < 0 || static_cast<size_t>(idx) >= array_type.array_length()) {
        diagnostics_.error(diag::kIndexOutOfBounds, expr.index().location(),
                           "index " + to_string(idx) +
                               " is out of bounds for array of length " +
                               to_string(array_type.array_length()));
        return Type::error();
      }
    }
    return array_type.element_type();
  }

  if (base_type.is_array() || base_type.is_dynamic_array() ||
      base_type.is_owned_array() || base_type.is_array_view() ||
      base_type.is_pointer() || base_type.is_managed_pointer()) {
    // Constant-index bounds check for fixed arrays.
    if (base_type.is_array() && expr.index().kind() == Expr::Kind::IntegerLiteral) {
      const auto& lit = static_cast<const IntegerLiteralExpr&>(expr.index());
      const long long idx = lit.value();
      if (idx < 0 || static_cast<size_t>(idx) >= base_type.array_length()) {
        diagnostics_.error(diag::kIndexOutOfBounds, expr.index().location(),
                           "index " + to_string(idx) + " is out of bounds for array of " +
                               "length " + to_string(base_type.array_length()));
        return Type::error();
      }
    }
    Type element_type = base_type.element_type();
    if (element_type.is_struct() && element_type.struct_fields().empty()) {
      if (const StructInfo* info = find_struct(element_type.struct_name())) {
        vector<pair<string, Type>> fields;
        fields.reserve(info->fields.size());
        for (const Parameter& field : info->fields)
          fields.emplace_back(field.name, field.type);
        element_type = Type::struct_type(element_type.struct_name(), move(fields),
                                         {}, {}, info->repr_c);
      }
    }
    return element_type;
  }

  if (base_type.is_string()) {
    return Type::char_type();
  }

  diagnostics_.error(diag::kTypeMismatch, expr.base().location(),
                     "cannot index into value of type '" + base_type.to_string() +
                         "'; only arrays and strings support indexing");
  return Type::error();
}

Type TypeChecker::check_member_access(MemberAccessExpr& expr) {
  // `Color.Red` or `mod.Color.Red` (including through a module alias) names an
  // enumerator, ADT unit variant, or module constant.
  if (!expr.is_tuple_access()) {
    std::string base_name;
    std::string root_ident;
    if (expr.base().kind() == Expr::Kind::Name) {
      base_name = static_cast<const NameExpr&>(expr.base()).name();
      root_ident = base_name;
    } else if (expr.base().kind() == Expr::Kind::MemberAccess) {
      const auto& inner = static_cast<const MemberAccessExpr&>(expr.base());
      if (!inner.is_tuple_access() && inner.base().kind() == Expr::Kind::Name) {
        root_ident = static_cast<const NameExpr&>(inner.base()).name();
        base_name = root_ident + "." + inner.member();
      }
    }
    if (!base_name.empty() &&
        (!expr.type_arguments().empty() || symbols_.lookup(root_ident) == nullptr)) {
      if (is_suppressed_module_qualifier(root_ident + "." + expr.member())) {
        diagnostics_.error(diag::kUndefinedName, expr.location(),
                           "module '" + root_ident +
                               "' was imported under an alias in '" +
                               current_module_ + "'");
        return Type::error();
      }
      Type adt_type;
      const AdtInfo* adt_info = nullptr;
      if (!expr.type_arguments().empty()) {
        adt_type = resolve_aggregate_type(
            Type::generic_type(base_name, expr.type_arguments()));
        if (adt_type.is_adt()) adt_info = find_adt(adt_type.adt_name());
      } else if (const AdtInfo* direct_adt = find_adt(base_name)) {
        adt_info = direct_adt;
        adt_type = Type::adt_type(direct_adt->name, direct_adt->variants,
                                  direct_adt->generic_base_name,
                                  direct_adt->type_arguments);
      } else if (const GenericEnumInfo* ge = find_generic_enum(base_name)) {
        if (expected_value_type_.is_adt() &&
            (expected_value_type_.generic_base_name() == ge->name ||
             expected_value_type_.generic_base_name() == base_name ||
             pattern_bare_name(expected_value_type_.generic_base_name()) ==
                 pattern_bare_name(base_name))) {
          adt_type = expected_value_type_;
          adt_info = find_adt(adt_type.adt_name());
        } else {
          diagnostics_.error(
              diag::kTypeMismatch, expr.location(),
              "cannot infer type arguments for generic enum '" + base_name + "." +
                  expr.member() + "'; write '" + base_name + "<T>." +
                  expr.member() + "' or provide a type annotation");
          return Type::error();
        }
      }
      if (adt_info != nullptr && adt_type.is_adt()) {
        for (const AdtVariant& variant : adt_info->variants) {
          if (variant.name != expr.member()) continue;
          if (variant.has_payload()) {
            diagnostics_.error(diag::kTypeMismatch, expr.location(),
                               "enum variant '" + adt_info->name + "." +
                                   expr.member() +
                                   "' carries payload fields and must be called "
                                   "like a constructor");
            return Type::error();
          }
          expr.set_adt_unit_variant(adt_type, variant.tag);
          if (adt_owns_resources(adt_type))
            expr.set_ownership(ValueOwnership::Owned);
          return adt_type;
        }
        diagnostics_.error(diag::kUnknownField, expr.location(),
                           "enum '" + adt_info->name + "' has no variant '" +
                               expr.member() + "'");
        return Type::error();
      }
      if (const EnumInfo* info = find_enum(base_name)) {
        for (const auto& variant : info->variants) {
          if (variant.first != expr.member()) continue;
          expr.set_enum_variant(info->name, variant.first, variant.second);
          return Type::enum_type(info->name);
        }
        diagnostics_.error(diag::kUnknownField, expr.location(),
                           "enum '" + info->name + "' has no enumerator '" +
                               expr.member() + "'");
        return Type::error();
      }
      if (const ConstInfo* constant = find_const(base_name + "." + expr.member())) {
        if (!constant->module_name.empty() && constant->module_name != current_module_ &&
            constant->visibility == Visibility::Private) {
          diagnostics_.error(diag::kPrivateAccessViolation, expr.location(),
                             "cannot access private constant '" + base_name + "." +
                                 expr.member() + "'");
          return Type::error();
        }
        expr.set_folded_constant(constant->value);
        return constant->type;
      }
    }
  }
  // `ps[i].field` is the only way to reach a container element: the element has no
  // address and no value of its own, so the index expression is claimed here rather
  // than being checked as an expression in its own right.
  const bool enclosing_soa_column = checking_soa_column_base_;
  const bool enclosing_aggregate_base = checking_aggregate_base_;
  checking_soa_column_base_ = expr.base().kind() == Expr::Kind::Index;
  checking_aggregate_base_ = true;
  Type base_type = check_expression(const_cast<Expr&>(expr.base()));
  checking_aggregate_base_ = enclosing_aggregate_base;
  checking_soa_column_base_ = enclosing_soa_column;
  if (!base_type.is_valid()) return Type::error();
  // A pointer to an aggregate answers field access through its pointee: `self.x`
  // inside a method is the field of the instance the method was handed, so the one
  // dereference the pointer implies is part of the access.
  if (base_type.is_pointer() && base_type.element_type().is_struct()) {
    base_type = base_type.element_type();
    expr.set_deref_access();
  }

  auto check_mutable_read = [&](const MemberAccessExpr& access) {
    if (checking_lvalue_ || checking_aggregate_base_ || checking_borrow_operand_)
      return;
    string root;
    string path;
    if (!field_path(access, root, path)) return;
    const Symbol* owner = symbols_.lookup(root);
    // A borrowed parameter is the borrow: reading through it observes what it has
    // exclusive access to, so only a second live borrow conflicts. Method bodies
    // need this - every field `self` reads is such a read.
    const bool through_own_borrow =
        owner != nullptr && owner->explicit_borrow &&
        current_parameter_indices_.count(owner->name) != 0;
    if (!through_own_borrow && owner &&
        has_live_mutable_access(owner->allocation_id, BorrowPathSet{path})) {
      diagnostics_.error(
          diag::kTypeMismatch, access.location(),
          "cannot read aggregate field '" + field_display(path) +
              "' while a mutable borrow of it is live");
    }
  };

  // Tuple element access: tup.0
  if (expr.is_tuple_access()) {
    if (!base_type.is_tuple()) {
      diagnostics_.error(diag::kTypeMismatch, expr.location(),
                         "numeric field access '.0' requires a tuple, not '" +
                             base_type.to_string() + "'");
      return Type::error();
    }
    const int idx = expr.tuple_index();
    const vector<Type>& elems = base_type.tuple_elements();
    if (idx < 0 || static_cast<size_t>(idx) >= elems.size()) {
      diagnostics_.error(diag::kIndexOutOfBounds, expr.location(),
                         "tuple index " + to_string(idx) +
                             " is out of range for a " + to_string(elems.size()) +
                             "-element tuple");
      return Type::error();
    }
    const Type field_type = elems[static_cast<size_t>(idx)];
    check_mutable_read(expr);
    string root;
    string path;
    if (!checking_lvalue_ && field_path(expr, root, path) &&
        symbols_.field_is_moved(root, path))
      diagnostics_.error(diag::kUseAfterFree, expr.location(),
                         "use of an aggregate field after it was moved");
    if (contains_owned_array(field_type))
      expr.set_ownership(ValueOwnership::Owned);
    else if (contains_shared_pointer(field_type))
      expr.set_ownership(ValueOwnership::Shared);
    return field_type;
  }

  // Struct field access: obj.field
  if (base_type.is_struct()) {
    if (base_type.struct_name() == "GcStatistics" ||
        base_type.struct_name() == "MemoryProfile") {
      for (const auto& field : base_type.struct_fields()) {
        if (field.first == expr.member()) return field.second;
      }
      diagnostics_.error(diag::kUnknownField, expr.location(),
                         "'" + base_type.struct_name() + "' has no field '" +
                             expr.member() + "'");
      return Type::error();
    }
    const string& sname = base_type.struct_name();
    const StructInfo* info = find_struct(sname);
    if (info == nullptr) {
      diagnostics_.error(diag::kUndefinedName, expr.location(),
                         "struct '" + sname + "' is not defined");
      return Type::error();
    }
    for (const Parameter& field : info->fields) {
      if (field.name == expr.member()) {
        // A field is reachable from another module only when the declaration
        // made it public; everything else defaults to private.
        if (!member_visible_to(info->module_name, field.visibility,
                                checked_module_)) {
          diagnostics_.error(diag::kPrivateAccessViolation, expr.location(),
                             "field '" + field.name + "' is private");
          return Type::error();
        }
        Type field_type = field.type;
        if (!info->module_name.empty()) {
          const std::string saved_module = current_module_;
          current_module_ = info->module_name;
          field_type = resolve_aggregate_type(field_type);
          current_module_ = saved_module;
        } else {
          field_type = resolve_aggregate_type(field_type);
        }
        check_mutable_read(expr);
        string root;
        string path;
        if (!checking_lvalue_ && field_path(expr, root, path) &&
            symbols_.field_is_moved(root, path)) {
          diagnostics_.error(diag::kUseAfterFree, expr.location(),
                             "use of an aggregate field after it was moved");
        }
        string uninitialized_root;
        string uninitialized_path;
        // An intermediate projection (o.inner inside o.inner.data) is not a read
        // of the nested aggregate; only the leaf field decides.
        if (!checking_lvalue_ && !checking_aggregate_base_ &&
            field_path(expr, uninitialized_root, uninitialized_path) &&
            symbols_.field_is_uninitialized(uninitialized_root, uninitialized_path)) {
          const std::string field_display =
              !uninitialized_path.empty() && uninitialized_path.front() == '.'
                  ? uninitialized_path.substr(1) : uninitialized_path;
          diagnostics_.error(diag::kUseAfterFree, expr.location(),
                             "read of uninitialized aggregate field '" +
                                 field_display + "'");
        }
        if (field.borrowed)
          expr.set_ownership(field.mutable_borrow
                                 ? ValueOwnership::MutableBorrowed
                                 : ValueOwnership::Borrowed);
        else if (contains_owned_array(field_type))
          expr.set_ownership(ValueOwnership::Owned);
        else if (contains_shared_pointer(field_type))
          expr.set_ownership(ValueOwnership::Shared);
        return field_type;
      }
    }
    diagnostics_.error(diag::kUnknownField, expr.location(),
                       "struct '" + sname + "' has no field '" + expr.member() + "'");
    return Type::error();
  }

  // String .length property
  if (base_type.is_string() && expr.member() == "length") {
    return Type::int_type();
  }

  // Dynamic array .length property (for example `args.length`).
  if ((base_type.is_dynamic_array() || base_type.is_owned_array() ||
       base_type.is_array_view()) &&
      expr.member() == "length") {
    return Type::int_type();
  }

  // A dynamic array's capacity is the number of slots its buffer can hold before
  // it must grow. Both properties are 64-bit counts read from the value itself.
  if (base_type.is_dynamic_array() && expr.member() == "capacity") {
    return Type::int_type();
  }

  diagnostics_.error(diag::kTypeMismatch, expr.location(),
                     "value of type '" + base_type.to_string() +
                         "' has no member '" + expr.member() + "'");
  return Type::error();
}

Type TypeChecker::check_struct_init(StructInitExpr& expr) {
  auto resolve_struct_init_name = [&]() -> Type {
    if (!expr.type_arguments().empty()) {
      Type resolved = resolve_aggregate_type(
          Type::generic_type(expr.struct_name(), expr.type_arguments()));
      if (resolved.is_struct()) expr.set_struct_name(resolved.struct_name());
      return resolved;
    }
    if (const GenericStructInfo* gs = find_generic_struct(expr.struct_name())) {
      if (expected_value_type_.is_struct() &&
          (expected_value_type_.generic_base_name() == gs->name ||
           expected_value_type_.generic_base_name() == expr.struct_name())) {
        expr.set_struct_name(expected_value_type_.struct_name());
        return expected_value_type_;
      }
      if (expr.is_uninitialized()) {
        diagnostics_.error(
            diag::kTypeMismatch, expr.location(),
            "cannot infer type arguments for 'uninit' generic struct '" +
                expr.struct_name() + "'");
        return Type::error();
      }
      // Infer generic arguments from positional or named field initializers.
      unordered_set<string> param_set(gs->type_parameters.begin(),
                                      gs->type_parameters.end());
      unordered_map<string, Type> inferred;
      const Type outer_expected = expected_value_type_;
      expected_value_type_ = Type{};
      if (expr.is_positional()) {
        const size_t n = std::min(expr.positional_inits().size(), gs->fields.size());
        for (size_t i = 0; i < n; ++i) {
          const Type arg_t =
              check_expression(const_cast<Expr&>(*expr.positional_inits()[i]));
          unify_generic_type(gs->fields[i].type, arg_t, param_set, inferred);
        }
      } else {
        for (const auto& kv : expr.field_inits()) {
          const Type arg_t = check_expression(const_cast<Expr&>(*kv.second));
          for (const Parameter& f : gs->fields) {
            if (f.name == kv.first) {
              unify_generic_type(f.type, arg_t, param_set, inferred);
              break;
            }
          }
        }
      }
      expected_value_type_ = outer_expected;
      vector<Type> type_args;
      type_args.reserve(gs->type_parameters.size());
      for (const string& pname : gs->type_parameters) {
        auto it = inferred.find(pname);
        if (it == inferred.end()) {
          diagnostics_.error(
              diag::kTypeMismatch, expr.location(),
              "cannot infer type parameter '" + pname + "' for struct '" +
                  expr.struct_name() + "'");
          return Type::error();
        }
        type_args.push_back(it->second);
      }
      unordered_set<string> active;
      Type resolved = instantiate_generic_struct(*gs, type_args, expr.location(),
                                                 active, false);
      if (resolved.is_struct()) expr.set_struct_name(resolved.struct_name());
      return resolved;
    }
    // An alias is transparent in construction too: `Wrapper { ... }` builds the
    // struct the alias names, whether that is a plain struct or one generic
    // instantiation.
    if (find_type_alias(expr.struct_name()) != nullptr) {
      Type resolved =
          resolve_aggregate_type(Type::struct_type(expr.struct_name()));
      if (!resolved.is_valid()) return Type::error();
      if (resolved.is_struct()) {
        expr.set_struct_name(resolved.struct_name());
        return resolved;
      }
    }
    return Type::struct_type(expr.struct_name());
  };

  const Type explicit_generic_resolved = resolve_struct_init_name();
  if (!expr.type_arguments().empty() && !explicit_generic_resolved.is_valid())
    return Type::error();
  if (!explicit_generic_resolved.is_valid()) return Type::error();
  if (expr.is_uninitialized()) {
    if (find_struct(expr.struct_name()) == nullptr) {
      diagnostics_.error(diag::kTypeMismatch, expr.location(),
                         "unknown struct type '" + expr.struct_name() + "'");
      return Type::error();
    }
    return resolve_aggregate_type(Type::struct_type(expr.struct_name()));
  }
  if (is_suppressed_module_qualifier(expr.struct_name())) {
    diagnostics_.error(diag::kUndefinedName, expr.location(),
                       "undefined struct '" + expr.struct_name() +
                           "' (module was imported under an alias)");
    return Type::error();
  }
  const StructInfo* info = find_struct(expr.struct_name());
  if (info == nullptr) {
    diagnostics_.error(diag::kUndefinedName, expr.location(),
                       "undefined struct '" + expr.struct_name() + "'");
    // Still check sub-expressions.
    if (expr.is_positional()) {
      for (const ExprPtr& e : expr.positional_inits())
        check_expression(const_cast<Expr&>(*e));
    } else {
      for (const auto& kv : expr.field_inits())
        check_expression(const_cast<Expr&>(*kv.second));
    }
    return Type::error();
  }
  if (!member_visible_to(info->module_name, info->visibility, checked_module_)) {
    diagnostics_.error(diag::kPrivateAccessViolation, expr.location(),
                       "cannot construct private struct '" + expr.struct_name() + "'");
    return Type::error();
  }
  const std::string canonical_name =
      (expr.type_arguments().empty() &&
       explicit_generic_resolved.generic_base_name().empty())
          ? canonical_struct_name(*info)
          : expr.struct_name();
  expr.set_struct_name(canonical_name);
  auto resolve_field_type = [&](const Type& raw) -> Type {
    if (!info->module_name.empty()) {
      const std::string saved_module = current_module_;
      current_module_ = info->module_name;
      const Type resolved = resolve_aggregate_type(raw);
      current_module_ = saved_module;
      return resolved;
    }
    return resolve_aggregate_type(raw);
  };

  // A type with private state cannot be built from a struct literal in another
  // module: the constructor method is the only way in, and it is what keeps the
  // invariants those fields carry.
  if (!info->module_name.empty() && info->module_name != checked_module_) {
    for (const Parameter& field : info->fields) {
      if (field.visibility != Visibility::Private) continue;
      diagnostics_.error(
          diag::kPrivateAccessViolation, expr.location(),
          "cannot build '" + expr.struct_name() +
              "' with a struct literal outside its module: field '" +
              field.name + "' is private");
      if (expr.is_positional()) {
        for (const ExprPtr& value : expr.positional_inits())
          check_expression(const_cast<Expr&>(*value));
      } else {
        for (const auto& value : expr.field_inits())
          check_expression(const_cast<Expr&>(*value.second));
      }
      return Type::error();
    }
  }

  const vector<Parameter>& fields = info->fields;
  aggregate_borrows_[&expr].clear();
  const auto record_field_borrow = [&](const Parameter& field,
                                       const Expr& value) {
    const auto conflicts_with_existing = [&](const BorrowTarget& candidate) {
      for (const BorrowTarget& existing : aggregate_borrows_[&expr]) {
        if (existing.allocation_id == candidate.allocation_id &&
            existing.paths.overlaps(candidate.paths) &&
            (existing.mutable_borrow || candidate.mutable_borrow))
          return true;
      }
      return false;
    };
    if (field.borrowed) {
      record_parameter_use(value, BorrowEffectRead | BorrowEffectAlias);
      const Symbol* origin = find_borrow_origin(value);
      if (!origin || origin->moved) {
        diagnostics_.error(diag::kTypeMismatch, value.location(),
                           "borrowed field '" + field.name +
                               "' requires a live borrow origin");
      } else if (!origin->borrow_targets.empty()) {
        diagnostics_.error(diag::kTypeMismatch, value.location(),
                           "borrowed field '" + field.name +
                               "' cannot select between multiple owners");
      } else if (origin->borrow_conditional) {
        diagnostics_.error(diag::kTypeMismatch, value.location(),
                           "borrowed field '" + field.name +
                               "' must be live on every branch");
      } else if (field.mutable_borrow &&
                 !(origin->borrowed ? origin->mutable_borrow
                                     : origin->is_mutable())) {
        diagnostics_.error(
            diag::kTypeMismatch, value.location(),
            "mutable borrowed field '" + field.name +
                "' requires a mutable source");
      } else {
        uint64_t allocation_id = origin->allocation_id;
        if (allocation_id == 0)
          allocation_id = symbols_.ensure_allocation_id(
              origin->name, next_allocation_id_++);
        const BorrowTarget candidate{
            allocation_id, borrow_owner_name(*origin),
            find_borrow_paths(value), field.mutable_borrow};
        if (conflicts_with_existing(candidate)) {
          diagnostics_.error(
              diag::kTypeMismatch, value.location(),
              "borrowed fields in one aggregate cannot create conflicting aliases");
        } else {
          aggregate_borrows_[&expr].push_back(candidate);
        }
      }
    }
    const std::vector<BorrowTarget> nested_borrows =
        aggregate_borrows_for(value);
    if (value.kind() == Expr::Kind::Name &&
        has_mutable_borrow_target(nested_borrows)) {
      diagnostics_.error(
          diag::kTypeMismatch, value.location(),
          "an aggregate with a mutable borrowed field cannot be copied; "
          "construct a fresh borrow instead");
    }
    if (value.kind() == Expr::Kind::MemberAccess &&
        contains_borrowed_field(resolve_field_type(field.type))) {
      diagnostics_.error(
          diag::kTypeMismatch, value.location(),
          "an aggregate holding borrowed references cannot be copied through "
          "a field projection");
    }
    for (const BorrowTarget& nested : nested_borrows) {
      const auto duplicate = std::find_if(
          aggregate_borrows_[&expr].begin(), aggregate_borrows_[&expr].end(),
          [&](const BorrowTarget& existing) {
            return existing.allocation_id == nested.allocation_id &&
                   existing.owner == nested.owner &&
                   existing.paths.path == nested.paths.path &&
                   existing.paths.alternatives == nested.paths.alternatives;
          });
      if (duplicate == aggregate_borrows_[&expr].end()) {
        if (conflicts_with_existing(nested)) {
          diagnostics_.error(
              diag::kTypeMismatch, value.location(),
              "borrowed fields in one aggregate cannot create conflicting aliases");
        } else {
          aggregate_borrows_[&expr].push_back(nested);
        }
      }
    }
  };

  if (expr.is_positional()) {
    if (expr.positional_inits().size() != fields.size()) {
      diagnostics_.error(diag::kDestructuringMismatch, expr.location(),
                         "struct '" + expr.struct_name() + "' has " +
                             to_string(fields.size()) + " field(s) but " +
                             to_string(expr.positional_inits().size()) +
                             " value(s) were given");
    }
    const size_t count = min(expr.positional_inits().size(), fields.size());
    for (size_t i = 0; i < count; ++i) {
      const Type field_type = resolve_field_type(fields[i].type);
      const Type outer_expected = expected_value_type_;
      expected_value_type_ = field_type;
      const Type init_type = check_expression(const_cast<Expr&>(*expr.positional_inits()[i]));
      expected_value_type_ = outer_expected;
      consume_field_move(const_cast<Expr&>(*expr.positional_inits()[i]), field_type);
      if (is_null_pointer_literal(*expr.positional_inits()[i]) &&
          (field_type.is_pointer() || field_type.is_managed_pointer() ||
           field_type.is_task() || is_owning_aggregate_type(field_type))) {
        // The machine's hoisted binding starts empty, so the null takes the
        // field's type and the slot holds a word no destructor will follow.
        const_cast<Expr&>(*expr.positional_inits()[i]).set_type(field_type);
      } else if (field_type.is_c_function_pointer() &&
                 (init_type.is_function() || init_type.is_c_function_pointer())) {
        try_degrade_to_c_fn_ptr(const_cast<Expr&>(*expr.positional_inits()[i]),
                                field_type, expr.positional_inits()[i]->location());
      } else if (field_type.is_pointer() &&
                 ((field_type.element_type().is_integer() &&
                   field_type.element_type().bit_width() == 8) ||
                  field_type.element_type().is_char()) &&
                 init_type.is_string() && !init_type.is_owned_string()) {
        // Static `string` literals live for the process lifetime and lower to
        // raw `ptr`, matching C `const char*` / `LPCSTR` fields directly.
      } else if (init_type.is_valid() && init_type != field_type &&
          !(field_type.is_owned_pointer() && init_type.is_pointer() &&
            !init_type.is_owned_pointer() &&
            init_type.element_type() == field_type.element_type()) &&
          !(field_type.is_shared_pointer() && init_type.is_pointer() &&
            !init_type.is_shared_pointer() &&
            init_type.element_type() == field_type.element_type())) {
        diagnostics_.error(diag::kTypeMismatch, expr.positional_inits()[i]->location(),
                           "field '" + fields[i].name + "' of struct '" +
                               expr.struct_name() + "' has type '" +
                                field_type.to_string() + "', but was given '" +
                               init_type.to_string() + "'");
      }
      const ValueOwnership positional_ownership =
          expr.positional_inits()[i]->ownership();
      if (borrowed_field_value_violation(fields[i], *expr.positional_inits()[i])) {
        diagnostics_.error(diag::kTypeMismatch,
                           expr.positional_inits()[i]->location(),
                           "borrowed field '" + fields[i].name +
                               "' must be initialized with a borrow");
      } else if (!fields[i].borrowed &&
                 !info->repr_c &&
                 has_untracked_pointer_ownership(fields[i].type,
                                                 positional_ownership) &&
                 !is_null_pointer_literal(*expr.positional_inits()[i]) &&
                 !is_async_state_struct(expr.struct_name())) {
        diagnostics_.error(diag::kTypeMismatch,
                           expr.positional_inits()[i]->location(),
                           "owned, shared, and borrowed pointers cannot be stored in aggregate fields");
      }
      if (!fields[i].borrowed)
        check_resource_field_value(fields[i], field_type,
                                   *expr.positional_inits()[i], symbols_,
                                   diagnostics_);
      record_field_borrow(fields[i], *expr.positional_inits()[i]);
      if (!is_null_pointer_literal(*expr.positional_inits()[i]) &&
          (contains_owned_array(field_type) || field_type.is_owned_string() ||
           field_type.is_dynamic_array() || is_owned_element_type(field_type))) {
        Expr& value = const_cast<Expr&>(*expr.positional_inits()[i]);
        const Symbol* source = value.kind() == Expr::Kind::Name
                                   ? find_root_symbol(value, symbols_) : nullptr;
        if (source && source->owns_allocation && !source->moved) {
          if (reject_move_after_defer(*source, value.location(), "move")) {
          } else if (symbols_.has_live_borrow(source->allocation_id))
            diagnostics_.error(diag::kTypeMismatch, value.location(),
                               "cannot move an owner while an array view is live");
          else {
            value.set_transfers_ownership();
            symbols_.mark_allocation_moved(source->allocation_id);
          }
        } else if (init_type == field_type &&
                   value.ownership() != ValueOwnership::Owned) {
          diagnostics_.error(diag::kTypeMismatch, value.location(),
                             "resource-bearing struct fields require an owned value");
        }
      }
    }
    for (size_t i = count; i < expr.positional_inits().size(); ++i)
      check_expression(const_cast<Expr&>(*expr.positional_inits()[i]));
  } else {
    // Named-field init: validate each provided field name and type.
    for (const auto& kv : expr.field_inits()) {
      const string& field_name = kv.first;
      // Find the field in the struct definition first so nested generic initializers
      // can inherit the expected field type.
      const Parameter* field_def = nullptr;
      for (const Parameter& f : fields) {
        if (f.name == field_name) { field_def = &f; break; }
      }
      const Type outer_expected = expected_value_type_;
      const Type expected_field_type =
          field_def ? resolve_field_type(field_def->type) : Type{};
      if (field_def) expected_value_type_ = expected_field_type;
      const Type init_type = check_expression(const_cast<Expr&>(*kv.second));
      expected_value_type_ = outer_expected;
      if (field_def == nullptr) {
        diagnostics_.error(diag::kUnknownField, kv.second->location(),
                           "struct '" + expr.struct_name() + "' has no field '" +
                               field_name + "'");
      } else if (expected_field_type.is_c_function_pointer() &&
                 (init_type.is_function() || init_type.is_c_function_pointer())) {
        try_degrade_to_c_fn_ptr(const_cast<Expr&>(*kv.second),
                                expected_field_type, kv.second->location());
      } else if (expected_field_type.is_pointer() &&
                 ((expected_field_type.element_type().is_integer() &&
                   expected_field_type.element_type().bit_width() == 8) ||
                  expected_field_type.element_type().is_char()) &&
                 init_type.is_string() && !init_type.is_owned_string()) {
        // Static `string` literals live for the process lifetime and lower to
        // raw `ptr`, matching C `const char*` / `LPCSTR` fields directly.
      } else if (init_type.is_valid() &&
                 init_type != expected_field_type &&
                 // A null pointer literal fills a pointer field of any ownership:
                 // a null owner owns nothing, so it needs no transfer and holds no
                 // resource. Without this the last node of a list could not say
                 // where the list ends.
                 !(is_null_pointer_literal(*kv.second) &&
                   (expected_field_type.is_pointer() ||
                    expected_field_type.is_managed_pointer() ||
                    expected_field_type.is_task() ||
                    is_owning_aggregate_type(expected_field_type))) &&
                 !(expected_field_type.is_owned_pointer() &&
                   init_type.is_pointer() && !init_type.is_owned_pointer() &&
                   init_type.element_type() == expected_field_type.element_type()) &&
                 !(expected_field_type.is_shared_pointer() &&
                   init_type.is_pointer() && !init_type.is_shared_pointer() &&
                   init_type.element_type() == expected_field_type.element_type())) {
        diagnostics_.error(diag::kTypeMismatch, kv.second->location(),
                           "field '" + field_name + "' of struct '" + expr.struct_name() +
                           "' has type '" + expected_field_type.to_string() +
                               "', but was given '" + init_type.to_string() + "'");
      }
      if (field_def && is_null_pointer_literal(*kv.second)) {
        // The literal takes the field's type, so the aggregate it is packed into
        // holds a pointer word where the layout expects one.
        if (expected_field_type.is_pointer() || expected_field_type.is_managed_pointer() ||
            expected_field_type.is_task() || is_owning_aggregate_type(expected_field_type))
          const_cast<Expr&>(*kv.second).set_type(expected_field_type);
      }
      if (field_def)
        consume_field_move(const_cast<Expr&>(*kv.second), expected_field_type);
      if (field_def && borrowed_field_value_violation(*field_def, *kv.second)) {
        diagnostics_.error(diag::kTypeMismatch, kv.second->location(),
                           "borrowed field '" + field_def->name +
                               "' must be initialized with a borrow");
      } else if (field_def &&
                 !field_def->borrowed &&
                 !info->repr_c &&
                 !(is_null_pointer_literal(*kv.second) &&
                   expected_field_type.is_pointer()) &&
                 has_untracked_pointer_ownership(field_def->type,
                                                 kv.second->ownership()) &&
                 !(is_async_state_struct(
                     static_cast<const StructInitExpr&>(expr).struct_name()))) {
        diagnostics_.error(diag::kTypeMismatch, kv.second->location(),
                           "owned, shared, and borrowed pointers cannot be stored in aggregate fields");
      }
      if (field_def && !field_def->borrowed &&
          !is_null_pointer_literal(*kv.second))
        check_resource_field_value(*field_def, expected_field_type,
                                   *kv.second, symbols_, diagnostics_);
      if (field_def) record_field_borrow(*field_def, *kv.second);
      if (field_def && !is_null_pointer_literal(*kv.second) &&
          (contains_owned_array(expected_field_type) ||
           expected_field_type.is_owned_string() ||
           expected_field_type.is_dynamic_array() ||
           is_owned_element_type(expected_field_type))) {
        Expr& value = const_cast<Expr&>(*kv.second);
        const Symbol* source = value.kind() == Expr::Kind::Name
                                   ? find_root_symbol(value, symbols_) : nullptr;
        if (source && source->owns_allocation && !source->moved) {
          if (reject_move_after_defer(*source, value.location(), "move")) {
          } else if (symbols_.has_live_borrow(source->allocation_id))
            diagnostics_.error(diag::kTypeMismatch, value.location(),
                               "cannot move an owner while an array view is live");
          else {
            value.set_transfers_ownership();
            symbols_.mark_allocation_moved(source->allocation_id);
          }
        } else if (init_type == expected_field_type &&
                   value.ownership() != ValueOwnership::Owned) {
          diagnostics_.error(diag::kTypeMismatch, value.location(),
                             "resource-bearing struct fields require an owned value");
        }
      }
    }
  }

  vector<pair<string, Type>> resolved_fields;
  resolved_fields.reserve(fields.size());
  for (const Parameter& field : fields)
    resolved_fields.emplace_back(field.name, resolve_field_type(field.type));
  return Type::struct_type(canonical_name, move(resolved_fields),
                           explicit_generic_resolved.generic_base_name(),
                           explicit_generic_resolved.type_arguments(),
                           info->repr_c);
}

// An element kind whose values own storage has to be destroyed element by
// element when the container dies, so a container may only hold kinds its
// destructor can express. Owned strings are the one owning kind with an element
// teardown today; the rest stay refused rather than accepted and leaked.
static bool element_needs_teardown(const Type& type) {
  return type.is_owned_string() || type.is_owned_pointer() ||
         type.is_owned_array() || type.is_soa() || type.is_dynamic_array() ||
         type.is_shared_pointer() || type.is_managed_pointer() ||
         (type.is_adt() && adt_owns_resources(type));
}

// A call to a C symbol. C has no destructor and no ownership table, so the only
// contract it can honour is a handoff: when a raw pointer parameter receives an
// owned aggregate, the buffer belongs to C from that point on. Nirqoba discharges
// the destruction obligation by not emitting it, and the binding stops owning the
// storage so a later use is a use-after-move rather than a second owner.
Type TypeChecker::check_external_call(CallExpr& call,
                                      const FunctionSignature& signature) {
  // An `out` parameter receives an address instead of a value, so the ABI type
  // recorded for it is the pointer C writes through.
  std::vector<Type> abi_parameter_types = signature.parameter_types;
  std::vector<bool> out_parameters(abi_parameter_types.size(), false);
  for (size_t i = 0; i < abi_parameter_types.size(); ++i) {
    if (abi_parameter_types[i].is_function() ||
        abi_parameter_types[i].is_c_function_pointer()) {
      abi_parameter_types[i] = Type::pointer_type(Type::void_type());
    }
    if (i >= signature.parameter_out.size() || !signature.parameter_out[i]) continue;
    out_parameters[i] = true;
    if (abi_parameter_types[i].is_dynamic_array())
      abi_parameter_types[i] = Type::pointer_type(abi_parameter_types[i].element_type());
  }
  // A variadic declaration fixes only its prefix. Each argument past it is passed
  // by its own type, promoted the way a C call promotes it, because the callee
  // has no parameter whose type could say otherwise.
  const size_t fixed_parameters = signature.parameter_types.size();
  if (signature.is_variadic) {
    for (size_t i = fixed_parameters; i < call.arguments().size(); ++i) {
      const Type argument_type =
          check_expression(const_cast<Expr&>(*call.arguments()[i]));
      if (!argument_type.is_valid()) {
        abi_parameter_types.push_back(Type::error());
        out_parameters.push_back(false);
        continue;
      }
      if (!is_variadic_argument_type(argument_type)) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "a variadic argument of '" + call.callee() +
                               "' must be an integer, float, bool, char, "
                               "pointer, string or C function pointer, not '" +
                               argument_type.to_string() + "'");
      }
      abi_parameter_types.push_back(variadic_argument_type(argument_type));
      out_parameters.push_back(false);
    }
  }
  call.set_external_abi(std::move(abi_parameter_types), std::move(out_parameters));
  call.set_external_fixed_parameter_count(fixed_parameters);
  if (signature.is_variadic) call.set_external_variadic();
  call.set_external_calling_convention(signature.calling_convention);
  const size_t count = min(call.arguments().size(), signature.parameter_types.size());
  for (size_t i = 0; i < count; ++i) {
    Expr& argument = const_cast<Expr&>(*call.arguments()[i]);
    const Type argument_type = check_expression(argument);
    const Type& parameter_type = signature.parameter_types[i];
    if (!argument_type.is_valid()) continue;

    // C-FFI callback parameter: degrade capture-free closures or named functions
    // to raw C function pointers; reject capturing closures.
    if (parameter_type.is_function() || parameter_type.is_c_function_pointer()) {
      const Type expected_c = parameter_type.is_c_function_pointer()
                                  ? parameter_type
                                  : Type::pointer_type(parameter_type);
      try_degrade_to_c_fn_ptr(argument, expected_c, argument.location());
      continue;
    }

    // `out`: C constructs the value in the caller's own storage. Nothing leaves
    // Nirqoba, so the binding stays the owner; only its release changes, because
    // the buffer C installs came from the foreign allocator.
    if (i < signature.parameter_out.size() && signature.parameter_out[i]) {
      if (!parameter_type.is_dynamic_array()) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "out parameters are only supported for dynamic_array<T>");
      } else if (argument.kind() != Expr::Kind::Name) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "an out argument must name a local binding: C writes "
                           "through the address of the caller's storage");
      } else {
        const std::string& name = static_cast<const NameExpr&>(argument).name();
        const Symbol* source = symbols_.lookup(name);
        if (!source || source->type != parameter_type) {
          diagnostics_.error(diag::kTypeMismatch, argument.location(),
                             "out argument '" + name + "' must be a '" +
                                 parameter_type.to_string() + "' binding");
        } else if (source->borrowed) {
          diagnostics_.error(diag::kTypeMismatch, argument.location(),
                             "a borrowed value cannot be filled in place");
        } else if (source->moved) {
          diagnostics_.error(diag::kUseAfterFree, argument.location(),
                             "use of '" + name +
                                 "' after its allocation was deallocated");
        } else if (!source->is_mutable()) {
          diagnostics_.error(diag::kTypeMismatch, argument.location(),
                             "out argument '" + name + "' must be a mutable 'var' "
                                 "binding");
        } else {
          symbols_.set_cleanup_callee(name, "nrq_ffi_free");
        }
      }
      continue;
    }

    // A struct crosses by value in the C ABI's layout. Without `@repr(C)` the
    // language would store its fields in its own order, so the bytes the callee
    // reads would not be the value the caller built.
    if (parameter_type.is_struct() && argument_type.is_struct() &&
        argument_type == parameter_type) {
      if (!parameter_type.is_repr_c()) {
        diagnostics_.error(
            diag::kTypeMismatch, argument.location(),
            "extern parameter " + to_string(i + 1) + " takes '" +
                parameter_type.to_string() +
                "' by value, which needs '@repr(C)' so its bytes are the C ABI's");
        continue;
      }
      // A struct of plain data crosses as a value; nothing is released by
      // either side, so there is no ownership to transfer.
      if (!type_owns_release(parameter_type)) continue;
      const Symbol* source = argument.kind() == Expr::Kind::Name
                                 ? find_root_symbol(argument, symbols_)
                                 : nullptr;
      if (source == nullptr) {
        diagnostics_.error(
            diag::kTypeMismatch, argument.location(),
            "passing '" + parameter_type.to_string() +
                "' to C transfers the fields it releases, so the argument "
                "must name a binding that owns them");
      } else if (source->borrowed) {
        diagnostics_.error(
            diag::kTypeMismatch, argument.location(),
            "a borrowed value cannot be handed to C: the C side has no bound "
            "on how long it keeps the fields");
      } else if (source->moved) {
        diagnostics_.error(diag::kUseAfterFree, argument.location(),
                           "use of '" + source->name +
                               "' after its fields were handed to C");
      } else if (source->allocation_id != 0 &&
                 symbols_.has_live_borrow(source->allocation_id)) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "cannot hand '" + source->name +
                               "' to C while an array view of it is live");
      } else {
        // The C side owns the fields now: the binding's drop walk must not run
        // when the scope exits, or every field it released would be released
        // twice - once by C and once here.
        argument.set_ownership(ValueOwnership::Owned);
        argument.set_transfers_ownership();
        if (source->allocation_id != 0)
          symbols_.mark_allocation_moved(source->allocation_id);
      }
      continue;
    }

    // The handoff has two shapes, and the declaration chooses which one the ABI
    // uses. A pointer parameter takes the buffer alone. A `dynamic_array<T>`
    // parameter takes the whole header, which the ABI flattens into three
    // scalars (pointer, length, capacity) so the C side keeps the bounds it is
    // given. Either shape removes the storage from Nirqoba, so the transfer below
    // is identical for both.
    const bool hands_aggregate = argument_type.is_dynamic_array() ||
                                 argument_type.is_owned_array() ||
                                 contains_owned_array(argument_type);
    const bool destructures = parameter_type.is_dynamic_array();
    const bool receives_buffer = parameter_type.is_pointer() && hands_aggregate;
    if (destructures && argument_type != parameter_type) {
      diagnostics_.error(diag::kTypeMismatch, argument.location(),
                         "extern parameter " + to_string(i + 1) + " takes '" +
                             parameter_type.to_string() + "', which crosses the "
                             "ABI as its pointer, length and capacity; the "
                             "argument must have that type, not '" +
                             argument_type.to_string() + "'");
    } else if (destructures || receives_buffer) {
      const Symbol* source = argument.kind() == Expr::Kind::Name
                                 ? find_root_symbol(argument, symbols_)
                                 : nullptr;
      if (source && source->borrowed) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "a borrowed value cannot be handed to C: the C side "
                           "has no bound on how long it keeps the pointer");
      } else if (source && source->moved) {
        // The earlier use already reported the move; handing the same storage to
        // C twice would be the double free this rule exists to prevent.
        diagnostics_.error(diag::kUseAfterFree, argument.location(),
                           "use of '" + source->name +
                               "' after its allocation was handed to C");
      } else if (source && symbols_.has_live_borrow(source->allocation_id)) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "cannot hand '" + source->name +
                               "' to C while an array view of it is live");
      } else if (source && source->allocation_id != 0) {
        // Ownership leaves Nirqoba with the pointer: the expression becomes an
        // owned move so lowering passes the buffer and stands the caller's
        // cleanup down, and the binding is marked moved so nothing reuses it.
        argument.set_ownership(ValueOwnership::Owned);
        argument.set_transfers_ownership();
        symbols_.mark_allocation_moved(source->allocation_id);
      } else {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "handing an aggregate to C requires a live tracked owner");
      }
      continue;
    }

    // An aggregate the declaration neither destructures nor takes as a pointer
    // would be handed to C as a struct whose layout it cannot know, so that
    // pairing has no ABI.
    if (hands_aggregate) {
      diagnostics_.error(diag::kTypeMismatch, argument.location(),
                         "an extern parameter cannot take '" +
                             argument_type.to_string() + "' by value: declare it "
                             "as the same type to pass its parts, or as a pointer "
                             "to pass its buffer");
      continue;
    }

    // Text crosses the boundary as itself. A Nirqoba string is one null-terminated
    // buffer, which is exactly what a C `char*` parameter reads, so a byte-pointer
    // parameter borrows the buffer: nothing transfers, nothing is freed, and the
    // string stays valid for the process lifetime.
    const Type text_element =
        parameter_type.is_pointer() ? parameter_type.element_type() : Type::error();
    const bool byte_element =
        (text_element.is_integer() && text_element.bit_width() == 8) ||
        text_element.is_char();
    const bool text_to_byte_pointer =
        byte_element && argument_type.is_string();
    if (text_to_byte_pointer) {
      const_cast<Expr&>(argument).set_ownership(ValueOwnership::Borrowed);
      continue;
    }

    if (is_null_pointer_literal(argument) && parameter_type.is_pointer()) {
      argument.set_type(parameter_type);
      continue;
    }

    // In C ABI, any raw pointer (`ptr T`) converts implicitly to `void*` (`ptr void`).
    if (parameter_type.is_pointer() && parameter_type.element_type().is_void() &&
        argument_type.is_pointer() && !argument_type.is_owned_pointer() &&
        !argument_type.is_shared_pointer()) {
      continue;
    }

    const bool borrowed_owned_text =
        parameter_type.is_string() && !parameter_type.is_owned_string() &&
        argument_type.is_owned_string();
    if (borrowed_owned_text) {
      continue;
    }

    if (argument_type != parameter_type) {
      diagnostics_.error(diag::kTypeMismatch, argument.location(),
                         "argument " + to_string(i + 1) + " of extern function '" +
                             call.callee() + "' must be of type '" +
                             parameter_type.to_string() + "', not '" +
                             argument_type.to_string() + "'");
    }
  }
  return signature.return_type;
}

Type TypeChecker::check_launch(LaunchExpr& expr) {
  CallExpr& inner = expr.call_mut();
  // `launch counter.step(...)` names the method through an indirect call on the
  // receiver, so the method name and its owner both come from that expression.
  std::string launched_name = inner.callee();
  Type launched_owner;
  // `instance.method(...)` arrives as one dotted name, so the head is the
  // receiver and the segment after the dot is the method.
  if (const std::size_t dot = launched_name.rfind('.');
      dot != std::string::npos) {
    const std::string head = launched_name.substr(0, dot);
    launched_name = launched_name.substr(dot + 1);
    if (const Symbol* symbol = symbols_.lookup(head))
      launched_owner = symbol->type;
  }
  // The receiver is checked first: its type is what names the class the method
  // belongs to, and it is only known after the call's arguments are typed.
  const Type machine_type = check_call(inner);
  if (launched_owner.is_valid()) {
    // already named by the symbol
  } else if (inner.receiver() != nullptr) {
    launched_owner = inner.receiver()->type();
  }
  if (inner.callee_expr() != nullptr &&
      inner.callee_expr()->kind() == Expr::Kind::MemberAccess) {
    const auto& member = static_cast<const MemberAccessExpr&>(*inner.callee_expr());
    launched_name = member.member();
    launched_owner = member.base().type();
  } else if (inner.receiver() != nullptr) {
    launched_owner = inner.receiver()->type();
  }
  if (launched_owner.is_pointer()) launched_owner = launched_owner.element_type();
  const AsyncInfo* info = find_async_function(launched_name);
  if (info == nullptr && launched_owner.is_struct()) {
    const auto owner = classes_.find(launched_owner.struct_name());
    if (owner != classes_.end()) {
      const auto method = owner->second.methods.find(launched_name);
      if (method != owner->second.methods.end() && method->second != nullptr)
        info = find_async_function(method->second->name());
    }
  }
  inner.set_type(machine_type);
  if (!info) {
    diagnostics_.error(diag::kTypeMismatch, expr.location(),
                       "'" + inner.callee() +
                           "' is not an 'async' function and cannot be launched");
    return Type::error();
  }
  expr.set_step_symbol(info->step_function_name);
  expr.set_drop_symbol(info->drop_function_name);
  expr.set_frame_type(resolve_aggregate_type(machine_type));
  return Type::task_type(resolve_aggregate_type(info->result_type));
}

Type TypeChecker::check_adt_constructor(CallExpr& call,
                                          const std::string& base_name,
                                          const std::string& variant_name) {
  Type adt_type;
  const AdtInfo* adt_info = nullptr;
  vector<Type> arg_types;
  bool args_checked = false;

  if (!call.type_arguments().empty()) {
    adt_type = resolve_aggregate_type(
        Type::generic_type(base_name, call.type_arguments()));
    if (adt_type.is_adt()) adt_info = find_adt(adt_type.adt_name());
  } else if (const AdtInfo* direct = find_adt(base_name)) {
    adt_info = direct;
    adt_type = Type::adt_type(direct->name, direct->variants,
                              direct->generic_base_name, direct->type_arguments);
  } else if (const GenericEnumInfo* ge = find_generic_enum(base_name)) {
    const GenericEnumVariant* tv = nullptr;
    for (const GenericEnumVariant& v : ge->variants) {
      if (v.name == variant_name) {
        tv = &v;
        break;
      }
    }
    if (tv == nullptr) {
      for (const ExprPtr& arg : call.arguments())
        check_expression(const_cast<Expr&>(*arg));
      diagnostics_.error(diag::kUnknownField, call.location(),
                         "enum '" + ge->name + "' has no variant '" +
                             variant_name + "'");
      return Type::error();
    }
    unordered_set<string> param_set(ge->type_parameters.begin(),
                                    ge->type_parameters.end());
    unordered_map<string, Type> inferred;
    if (expected_value_type_.is_adt() &&
        (expected_value_type_.generic_base_name() == ge->name ||
         expected_value_type_.generic_base_name() == base_name) &&
        expected_value_type_.type_arguments().size() ==
            ge->type_parameters.size()) {
      for (size_t i = 0; i < ge->type_parameters.size(); ++i) {
        inferred.emplace(ge->type_parameters[i],
                         expected_value_type_.type_arguments()[i]);
      }
    }
    arg_types.reserve(call.arguments().size());
    for (size_t i = 0; i < call.arguments().size(); ++i) {
      const Type outer_expected = expected_value_type_;
      if (i < tv->payload_types.size()) {
        Type pat = substitute_type_variables(tv->payload_types[i], inferred);
        expected_value_type_ = resolve_aggregate_type(pat);
      } else {
        expected_value_type_ = Type{};
      }
      const Type at = check_expression(const_cast<Expr&>(*call.arguments()[i]));
      expected_value_type_ = outer_expected;
      arg_types.push_back(at);
      if (i < tv->payload_types.size()) {
        unify_generic_type(tv->payload_types[i], at, param_set, inferred);
      }
    }
    args_checked = true;
    vector<Type> type_args;
    type_args.reserve(ge->type_parameters.size());
    for (const string& pname : ge->type_parameters) {
      auto it = inferred.find(pname);
      if (it == inferred.end()) {
        diagnostics_.error(
            diag::kTypeMismatch, call.location(),
            "cannot infer type parameter '" + pname + "' for enum '" +
                base_name + "." + variant_name + "'");
        return Type::error();
      }
      type_args.push_back(it->second);
    }
    unordered_set<string> active;
    adt_type = instantiate_generic_enum(*ge, type_args, call.location(), active,
                                        false);
    if (adt_type.is_adt()) adt_info = find_adt(adt_type.adt_name());
  }

  auto check_remaining_args = [&]() {
    if (args_checked) return;
    for (const ExprPtr& arg : call.arguments())
      check_expression(const_cast<Expr&>(*arg));
  };

  if (adt_info == nullptr || !adt_type.is_adt()) {
    check_remaining_args();
    return Type::error();
  }

  const AdtVariant* variant = nullptr;
  for (const AdtVariant& v : adt_info->variants) {
    if (v.name == variant_name) {
      variant = &v;
      break;
    }
  }
  if (variant == nullptr) {
    check_remaining_args();
    diagnostics_.error(diag::kUnknownField, call.location(),
                       "enum '" + adt_info->name + "' has no variant '" +
                           variant_name + "'");
    return Type::error();
  }
  if (!variant->has_payload()) {
    check_remaining_args();
    diagnostics_.error(diag::kTypeMismatch, call.location(),
                       "unit variant '" + adt_info->name + "." + variant_name +
                           "' takes no arguments; write '" + base_name + "." +
                           variant_name + "' without parentheses");
    return adt_type;
  }

  if (!args_checked) {
    arg_types.reserve(call.arguments().size());
    for (size_t i = 0; i < call.arguments().size(); ++i) {
      const Type outer_expected = expected_value_type_;
      expected_value_type_ = i < variant->payload_types.size()
                                 ? variant->payload_types[i]
                                 : Type{};
      arg_types.push_back(
          check_expression(const_cast<Expr&>(*call.arguments()[i])));
      expected_value_type_ = outer_expected;
    }
  }

  if (call.arguments().size() != variant->payload_types.size()) {
    diagnostics_.error(
        diag::kPrintArity, call.location(),
        "enum variant '" + adt_info->name + "." + variant_name + "' expects " +
            to_string(variant->payload_types.size()) + " argument(s), got " +
            to_string(call.arguments().size()));
  }

  const size_t n = std::min(call.arguments().size(), variant->payload_types.size());
  for (size_t i = 0; i < n; ++i) {
    Expr& arg = const_cast<Expr&>(*call.arguments()[i]);
    const Type& param_ty = variant->payload_types[i];
    const Type& arg_ty = arg_types[i];
    if (is_null_pointer_literal(arg) &&
        (param_ty.is_pointer() || param_ty.is_managed_pointer() ||
         param_ty.is_task())) {
      arg.set_type(param_ty);
    } else if (arg_ty.is_valid() && param_ty.is_valid() && arg_ty != param_ty &&
               !(param_ty.is_owned_pointer() && arg_ty.is_pointer() &&
                 !arg_ty.is_owned_pointer() &&
                 arg_ty.element_type() == param_ty.element_type()) &&
               !(param_ty.is_shared_pointer() && arg_ty.is_pointer() &&
                 !arg_ty.is_shared_pointer() &&
                 arg_ty.element_type() == param_ty.element_type())) {
      if (param_ty.is_c_function_pointer() &&
          (arg_ty.is_function() || arg_ty.is_c_function_pointer())) {
        try_degrade_to_c_fn_ptr(arg, param_ty, arg.location());
      } else {
        diagnostics_.error(
            diag::kTypeMismatch, arg.location(),
            "argument " + to_string(i + 1) + " of '" + adt_info->name + "." +
                variant_name + "' has type '" + arg_ty.to_string() +
                "', expected '" + param_ty.to_string() + "'");
      }
    }
    if (type_needs_deterministic_drop(param_ty)) {
      consume_field_move(arg, param_ty);
      if (arg.kind() == Expr::Kind::Name) {
        const Symbol* src = find_root_symbol(arg, symbols_);
        if (src && src->borrowed) {
          diagnostics_.error(diag::kTypeMismatch, arg.location(),
                             "borrowed value '" + src->name +
                                 "' cannot be moved into an enum variant");
        } else if (src && src->moved) {
          diagnostics_.error(diag::kUseAfterFree, arg.location(),
                             "use of '" + src->name + "' after it was moved");
        } else if (src && src->owns_allocation &&
                   reject_move_after_defer(*src, arg.location(), "move")) {
        } else if (src && src->owns_allocation &&
                   symbols_.has_live_borrow(src->allocation_id)) {
          diagnostics_.error(diag::kTypeMismatch, arg.location(),
                             "cannot move '" + src->name +
                                 "' while a borrow is live");
        } else {
          arg.set_ownership(ValueOwnership::Owned);
          arg.set_transfers_ownership();
          if (src && src->owns_allocation)
            symbols_.mark_allocation_moved(src->allocation_id);
        }
      } else if (!is_null_pointer_literal(arg) && !param_ty.is_shared_pointer() &&
                 param_ty.is_owned_pointer() &&
                 arg.ownership() != ValueOwnership::Owned) {
        diagnostics_.error(diag::kTypeMismatch, arg.location(),
                           "owned pointer payload requires an owned pointer");
      }
    }
  }

  call.set_adt_constructor(adt_type, variant->tag);
  if (adt_owns_resources(adt_type)) call.set_ownership(ValueOwnership::Owned);
  return adt_type;
}

Type TypeChecker::check_adt_method_call(CallExpr& call,
                                          const Type& receiver_type) {
  const AdtInfo* adt_info = find_adt(receiver_type.adt_name());
  const size_t dot = call.callee().rfind('.');
  const std::string member =
      dot != std::string::npos ? call.callee().substr(dot + 1) : call.callee();
  if (adt_info == nullptr) {
    diagnostics_.error(diag::kUndefinedName, call.location(),
                       "unknown enum type '" + receiver_type.adt_name() + "'");
    return Type::error();
  }

  auto find_variant = [&](const std::string& vname) -> const AdtVariant* {
    for (const AdtVariant& v : adt_info->variants) {
      if (v.name == vname) return &v;
    }
    return nullptr;
  };

  if (member == "is_some" || member == "is_ok" ||
      member == "is_none" || member == "is_err") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + member + "' takes no arguments");
      for (const ExprPtr& arg : call.arguments())
        check_expression(const_cast<Expr&>(*arg));
    }
    const AdtVariant* target =
        (member == "is_some") ? find_variant("Some")
        : (member == "is_ok") ? find_variant("Ok")
        : (member == "is_none") ? find_variant("None")
        : find_variant("Err");
    if (target == nullptr) {
      diagnostics_.error(diag::kUndefinedName, call.location(),
                         "enum '" + adt_info->name + "' has no '" + member +
                             "' operation");
      return Type::error();
    }
    call.set_adt_builtin_method(member);
    return Type::bool_type();
  }

  auto consume_adt_receiver = [&]() {
    if (!adt_owns_resources(receiver_type)) return;
    if (call.receiver() != nullptr &&
        call.receiver()->kind() == Expr::Kind::Name) {
      const Symbol* src = find_root_symbol(*call.receiver(), symbols_);
      if (src && src->borrowed) {
        diagnostics_.error(diag::kTypeMismatch, call.receiver()->location(),
                           "cannot consume borrowed value via '." + member + "()'");
      } else if (src && src->moved) {
        diagnostics_.error(diag::kUseAfterFree, call.receiver()->location(),
                           "use of '" + src->name + "' after it was moved");
      } else if (src && src->owns_allocation) {
        if (reject_move_after_defer(*src, call.receiver()->location(), member.c_str())) {
        } else if (symbols_.has_live_borrow(src->allocation_id)) {
          diagnostics_.error(diag::kTypeMismatch, call.receiver()->location(),
                             "cannot consume '" + src->name +
                                 "' while a borrow is live");
        } else {
          call.receiver_ref()->set_ownership(src->shared_allocation
                                                 ? ValueOwnership::Shared
                                                 : ValueOwnership::Owned);
          call.receiver_ref()->set_transfers_ownership();
          symbols_.mark_allocation_moved(src->allocation_id);
        }
      }
    }
  };

  if (member == "unwrap" || member == "unwrap_err") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + member + "' takes no arguments");
      for (const ExprPtr& arg : call.arguments())
        check_expression(const_cast<Expr&>(*arg));
    }
    const AdtVariant* v =
        member == "unwrap"
            ? (find_variant("Some") ? find_variant("Some") : find_variant("Ok"))
            : (find_variant("Err") ? find_variant("Err") : find_variant("None"));
    if (v == nullptr || v->payload_types.size() != 1) {
      diagnostics_.error(diag::kUndefinedName, call.location(),
                         "enum '" + adt_info->name + "' does not support '" +
                             member + "()'");
      return Type::error();
    }
    consume_adt_receiver();
    call.set_adt_builtin_method(member);
    if (type_needs_deterministic_drop(v->payload_types[0]))
      call.set_ownership(ValueOwnership::Owned);
    return v->payload_types[0];
  }

  if (member == "unwrap_or") {
    const AdtVariant* v =
        find_variant("Some") ? find_variant("Some") : find_variant("Ok");
    if (v == nullptr || v->payload_types.size() != 1) {
      for (const ExprPtr& arg : call.arguments())
        check_expression(const_cast<Expr&>(*arg));
      diagnostics_.error(diag::kUndefinedName, call.location(),
                         "enum '" + adt_info->name + "' does not support 'unwrap_or()'");
      return Type::error();
    }
    const Type& expected = v->payload_types[0];
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'unwrap_or' expects 1 argument");
      for (const ExprPtr& arg : call.arguments())
        check_expression(const_cast<Expr&>(*arg));
      return expected;
    }
    const Type outer_expected = expected_value_type_;
    expected_value_type_ = expected;
    const Type fallback_type =
        check_expression(const_cast<Expr&>(*call.arguments()[0]));
    expected_value_type_ = outer_expected;
    if (fallback_type.is_valid() && expected.is_valid() &&
        fallback_type != expected) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'unwrap_or' fallback has type '" +
                             fallback_type.to_string() + "', expected '" +
                             expected.to_string() + "'");
    }
    consume_adt_receiver();
    if (type_needs_deterministic_drop(expected)) {
      Expr& fb = const_cast<Expr&>(*call.arguments()[0]);
      if (fb.kind() == Expr::Kind::Name) {
        const Symbol* src = find_root_symbol(fb, symbols_);
        if (src && src->owns_allocation && !src->moved) {
          fb.set_transfers_ownership();
          symbols_.mark_allocation_moved(src->allocation_id);
        }
      }
      call.set_ownership(ValueOwnership::Owned);
    }
    call.set_adt_builtin_method(member);
    return expected;
  }

  // A method an `impl` block provides for this enum (including a clone of a
  // generic impl such as `impl<T> Sized for Maybe<T>`) resolves statically here,
  // after the language's built-in variant helpers.
  if (const GenericMethodInfo* generic_method =
          find_generic_method(adt_info->name, member)) {
    const FunctionDecl* concrete = nullptr;
    std::vector<Type> prechecked;
    const std::string instance = instantiate_generic_method(
        call, *generic_method, &prechecked, &concrete);
    if (instance.empty() || concrete == nullptr) return Type::error();
    return check_method_call(call, receiver_type, *concrete, &prechecked);
  }
  if (const ClassInfo* owner = find_class(adt_info->name)) {
    const auto method = owner->methods.find(member);
    if (method != owner->methods.end())
      return check_method_call(call, receiver_type, *method->second);
  }
  for (const ExprPtr& arg : call.arguments())
    check_expression(const_cast<Expr&>(*arg));
  diagnostics_.error(diag::kUndefinedName, call.location(),
                     "enum '" + adt_info->name + "' has no method '" +
                         member + "'");
  return Type::error();
}

Type TypeChecker::check_interface_call(CallExpr& call, const Type& receiver_type) {
  const InterfaceInfo* iface = interface_of(receiver_type);
  if (iface == nullptr) return Type::error();
  // The callee arrives dotted (`s.area`), because the name before the dot is read
  // as part of the call; the member is the segment after the last dot.
  std::string member_name = call.callee();
  if (const std::size_t dot = member_name.rfind('.'); dot != std::string::npos)
    member_name = member_name.substr(dot + 1);
  const auto method = iface->method_index.find(member_name);
  if (method == iface->method_index.end()) {
    diagnostics_.error(diag::kUndefinedName, call.location(),
                       "interface '" + iface->name + "' has no method '" +
                           member_name + "'");
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    return Type::error();
  }
  const FunctionDecl& signature = *iface->methods[method->second];
  const std::vector<Parameter>& declared = signature.parameters();
  if (call.arguments().size() != declared.size()) {
    diagnostics_.error(
        diag::kPrintArity, call.location(),
        "method '" + member_name + "' expects " + std::to_string(declared.size()) +
            " argument" + (declared.size() == 1 ? "" : "s") + ", but " +
            std::to_string(call.arguments().size()) + " were given");
  }
  const size_t count = std::min(call.arguments().size(), declared.size());
  for (size_t i = 0; i < count; ++i) {
    const Type expected = resolve_aggregate_type(declared[i].type);
    const Type outer_expected = expected_value_type_;
    expected_value_type_ = expected;
    const Type actual = check_expression(const_cast<Expr&>(*call.arguments()[i]));
    expected_value_type_ = outer_expected;
    const bool borrowed_owned_text =
        expected.is_string() && !expected.is_owned_string() &&
        actual.is_owned_string();
    if (actual.is_valid() && actual != expected && !borrowed_owned_text &&
        !interface_accepts(expected, actual)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "argument " + std::to_string(i + 1) + " of '" + member_name +
                             "' must be of type '" + expected.to_string() + "', not '" +
                             actual.to_string() + "'");
    }
  }
  for (size_t i = count; i < call.arguments().size(); ++i)
    check_expression(const_cast<Expr&>(*call.arguments()[i]));
  return resolve_aggregate_type(signature.return_type());
}

Type TypeChecker::check_call(CallExpr& call) {
  if (call.callee_expr() != nullptr) {
    return check_indirect_call(call);
  }
  // Generic calls with omitted type arguments check their arguments once while
  // deducing the types; the ordinary argument pass below reuses those types.
  std::vector<Type> prechecked_arguments;
  // `static_assert(condition, "message")`: evaluated while checking, producing
  // no run-time call. Statement form arrives here as an ordinary call.
  if (call.callee() == "static_assert") {
    check_static_assert_call(call);
    return Type::void_type();
  }
  // Type-introspection builtins are constants: `sizeof(T)`, `alignof(T)`,
  // `type_name(T)`, and the `is_*_type(T)` predicates.
  {
    const std::string& callee = call.callee();
    const bool introspection =
        callee == "sizeof" || callee == "alignof" || callee == "type_name" ||
        callee == "is_integer_type" || callee == "is_float_type" ||
        callee == "is_bool_type" || callee == "is_pointer_type" ||
        callee == "is_array_type" || callee == "is_struct_type" ||
        callee == "is_enum_type" || callee == "is_unsigned_type";
    if (introspection) {
      if (!check_comptime_introspection(call)) return Type::error();
      if (callee == "type_name") return Type::string_type();
      if (callee.rfind("is_", 0) == 0) return Type::bool_type();
      return Type::int_type();
    }
  }
  // Compile-time functions are not callable at run time and may only call other
  // comptime functions or pure compile-time builtins. Enforce that boundary
  // before any runtime builtin dispatch runs.
  if (checking_comptime_function_) {
    const std::string& callee = call.callee();
    const bool pure_builtin =
        callee == "static_assert" || callee == "sizeof" || callee == "alignof" ||
        callee == "type_name" || callee == "is_integer_type" ||
        callee == "is_float_type" || callee == "is_bool_type" ||
        callee == "is_pointer_type" || callee == "is_array_type" ||
        callee == "is_struct_type" || callee == "is_enum_type" ||
        callee == "is_unsigned_type";
    bool enum_constructor = false;
    if (const std::size_t dot = callee.rfind('.'); dot != std::string::npos) {
      const std::string prefix = callee.substr(0, dot);
      enum_constructor = find_adt(prefix) != nullptr ||
                         find_enum(prefix) != nullptr ||
                         find_generic_enum(prefix) != nullptr;
    }
    const FunctionSignature* callee_sig = find_function(callee);
    bool user_comptime = callee_sig != nullptr && callee_sig->is_comptime;
    if (!user_comptime) {
      if (const GenericFunctionInfo* generic = find_generic_function(callee);
          generic != nullptr && generic->declaration != nullptr &&
          generic->declaration->is_comptime())
        user_comptime = true;
    }
    if (!pure_builtin && !enum_constructor && !user_comptime) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "comptime function may only call comptime functions and compile-time "
          "builtins, not '" + callee + "'");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::error();
    }
  }
  // A call written on a bare working binding arrives as a dotted callee
  // (`w.commit`). Split the head off and resolve it to the tracked working
  // operations before ordinary method/function lookup sees it.
  if (call.receiver() == nullptr) {
    const std::size_t dot = call.callee().rfind('.');
    if (dot != std::string::npos && dot > 0) {
      const std::string head = call.callee().substr(0, dot);
      const std::string member = call.callee().substr(dot + 1);
      if (head.find('.') == std::string::npos) {
        if (Symbol* working = symbols_.lookup_mut(head);
            working != nullptr && working->tracked_working) {
          auto receiver = make_unique<NameExpr>(call.location(), head);
          receiver->set_type(working->type);
          call.set_receiver(std::move(receiver));
          call.set_callee(member);
          return check_readonly_working_call(call, working);
        }
      }
    }
  }
  // `value.operation(...)` names an operation on the value in front of the dot.
  // Only a `Result` has operations - the language has no methods - so the
  // receiver's type is what decides whether the call means anything.
  if (call.receiver() != nullptr) {
    // `Box.new()`: the name before the dot is a class, not a value, so the
    // method it names must be static.
    if (call.receiver()->kind() == Expr::Kind::Name) {
      const std::string& type_name =
          static_cast<const NameExpr&>(*call.receiver()).name();
      // An enum's impl methods make the enum a ClassInfo too; `Shape.Circle(3)`
      // is still a variant constructor, not a static method call.
      const bool enum_type_name = find_adt(type_name) != nullptr ||
                                  find_enum(type_name) != nullptr;
      if (!enum_type_name &&
          (find_class(type_name) != nullptr ||
           find_generic_struct(type_name) != nullptr))
        return check_static_call(call, type_name);
    } else if (call.receiver()->kind() == Expr::Kind::MemberAccess) {
      const auto& ma = static_cast<const MemberAccessExpr&>(*call.receiver());
      if (!ma.is_tuple_access() && ma.base().kind() == Expr::Kind::Name) {
        const std::string qualified =
            static_cast<const NameExpr&>(ma.base()).name() + "." + ma.member();
        if (find_class(qualified) != nullptr ||
            find_generic_struct(qualified) != nullptr)
          return check_static_call(call, qualified);
      }
    }
    const Type receiver_type =
        check_expression(const_cast<Expr&>(*call.receiver()));
    if (!receiver_type.is_valid()) return Type::error();
    if (call.receiver()->kind() == Expr::Kind::Name) {
      Symbol* working = symbols_.lookup_mut(
          static_cast<const NameExpr&>(*call.receiver()).name());
      if (working != nullptr && working->tracked_working)
        return check_readonly_working_call(call, working);
    }
    // A class method: the receiver is the instance the method acts on, whether it
    // is the instance itself or a pointer to it.
    const Type method_owner = receiver_type.is_pointer() && receiver_type.element_type().is_struct()
                                  ? receiver_type.element_type()
                                  : receiver_type;
    if (interface_of(receiver_type) != nullptr)
      return check_interface_call(call, receiver_type);
    if (method_owner.is_struct()) {
      if (call.callee() == "drop" &&
          find_destructor(method_owner.struct_name()) != nullptr) {
        diagnostics_.error(diag::kUndefinedName, call.location(),
                           "'" + method_owner.struct_name() +
                               "' implements Drop: the destructor runs when the "
                               "value's lifetime ends and cannot be called directly");
        for (const ExprPtr& argument : call.arguments())
          check_expression(const_cast<Expr&>(*argument));
        return Type::void_type();
      }
      // Two impls may provide the same method name for one type, as `Into<int>`
      // and `Into<double>` do. The destination's type is what names the one the
      // call means, so it decides before the type's plain method table does.
      {
        Type impl_result;
        if (try_check_impl_method_call(call, receiver_type,
                                       method_owner.struct_name(),
                                       call.callee(), impl_result))
          return impl_result;
      }
      if (const GenericMethodInfo* generic_method =
              find_generic_method(method_owner.struct_name(), call.callee())) {
        const FunctionDecl* concrete = nullptr;
        const std::string instance = instantiate_generic_method(
            call, *generic_method, &prechecked_arguments, &concrete);
        if (instance.empty() || concrete == nullptr) return Type::error();
        return check_method_call(call, receiver_type, *concrete,
                                 &prechecked_arguments);
      }
      const ClassInfo* owner = find_class(method_owner.struct_name());
      if (owner != nullptr) {
        const auto method = owner->methods.find(call.callee());
        if (method != owner->methods.end())
          return check_method_call(call, receiver_type, *method->second);
      }
      // Struct field holding a closure or C function pointer: `obj.cb(args)`.
      if (const StructInfo* sinfo = find_struct(method_owner.struct_name())) {
        for (const Parameter& field : sinfo->fields) {
          if (field.name == call.callee()) {
            Type resolved_field = field.type;
            if (!sinfo->module_name.empty()) {
              const std::string saved_module = current_module_;
              current_module_ = sinfo->module_name;
              resolved_field = resolve_aggregate_type(resolved_field);
              current_module_ = saved_module;
            } else {
              resolved_field = resolve_aggregate_type(resolved_field);
            }
            if (resolved_field.is_function() || resolved_field.is_c_function_pointer()) {
              auto member = make_unique<MemberAccessExpr>(
                  call.location(), move(call.receiver_ref()), call.callee());
              call.set_callee_expr(move(member));
              return check_indirect_call(call);
            }
          }
        }
      }
      if (owner != nullptr) {
        diagnostics_.error(diag::kUnknownField, call.location(),
                           "class '" + method_owner.struct_name() +
                               "' has no method '" + call.callee() + "'");
        for (const ExprPtr& argument : call.arguments())
          check_expression(const_cast<Expr&>(*argument));
        return Type::error();
      }
    }
    if (receiver_type.is_result()) {
      register_generated_struct(receiver_type);
      const std::string& member = call.callee();
      if (!call.arguments().empty())
        diagnostics_.error(diag::kPrintArity, call.location(),
                           "'" + member + "' takes no arguments");
      if (member == "is_ok" || member == "is_err") return Type::bool_type();
      if (member == "unwrap" || member == "unwrap_err") {
        // The payload leaves the Result and becomes the caller's value, so the
        // binding that held the Result stops owning it: otherwise scope exit
        // would release the payload a second time. A temporary Result and a
        // borrowed one have no owner to move.
        if (const Symbol* owner = find_root_symbol(*call.receiver(), symbols_))
          if (!owner->borrowed && !checking_deferred_cleanup_)
            symbols_.mark_allocation_moved(owner->allocation_id);
        return member == "unwrap" ? receiver_type.result_value_type()
                                  : receiver_type.result_error_type();
      }
      diagnostics_.error(diag::kUndefinedName, call.location(),
                         "a 'Result' answers is_ok, is_err, unwrap and "
                         "unwrap_err, not '" + member + "'");
      return Type::error();
    }
    if (receiver_type.is_adt()) {
      return check_adt_method_call(call, receiver_type);
    }
    diagnostics_.error(
        diag::kUndefinedName, call.location(),
        "no operation named '" + call.callee() + "' on a value of type '" +
            receiver_type.to_string() +
            "'; only a 'Result' can answer a call written after a value");
    return Type::error();
  }

  // Coroutine scheduler and structured concurrency task builtins (`task.*`).
  if (call.callee().rfind("task.", 0) == 0) {
    const std::string& name = call.callee();
    auto require_arity = [&](size_t expected) -> bool {
      if (call.arguments().size() == expected) return true;
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + name + "' takes " + std::to_string(expected) +
                             " argument" + (expected == 1 ? "" : "s") +
                             ", found " + std::to_string(call.arguments().size()));
      for (const ExprPtr& arg : call.arguments())
        check_expression(const_cast<Expr&>(*arg));
      return false;
    };
    if (name == "task.configure") {
      if (!require_arity(2)) return Type::void_type();
      const Type cpu_t = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      const Type io_t = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (cpu_t.is_valid() && !cpu_t.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "'task.configure' expects integer worker counts");
      if (io_t.is_valid() && !io_t.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "'task.configure' expects integer worker counts");
      return Type::void_type();
    }
    if (name == "task.is_initialized" || name == "task.is_cancelled" ||
        name == "task.__check_cancel") {
      if (!require_arity(0)) return Type::bool_type();
      return Type::bool_type();
    }
    if (name == "task.cpu_workers" || name == "task.io_workers" ||
        name == "task.completed_count" || name == "task.active_count" ||
        name == "task.scope_error" || name == "task.__poll_step_status") {
      if (!require_arity(0)) return Type::int_type();
      return Type::int_type();
    }
    if (name == "task.shutdown" || name == "task.yield" ||
        name == "task.cancel_scope") {
      if (!require_arity(0)) return Type::void_type();
      return Type::void_type();
    }
    if (name == "task.sleep") {
      if (!require_arity(1)) return Type::task_type(Type::void_type());
      const Type ms_t = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (ms_t.is_valid() && !ms_t.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "'task.sleep' expects an integer millisecond duration");
      return Type::task_type(Type::void_type());
    }
    if (name == "task.__timeout_enter") {
      if (!require_arity(1)) return Type::pointer_type(Type::void_type());
      const Type ms_t = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (ms_t.is_valid() && !ms_t.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "'with_timeout' expects an integer number of "
                           "milliseconds");
      return Type::pointer_type(Type::void_type());
    }
    if (name == "task.__timeout_exit") {
      if (!require_arity(1)) return Type::void_type();
      check_expression(const_cast<Expr&>(*call.arguments()[0]));
      return Type::void_type();
    }
    if (name == "task.io_work") {
      if (!require_arity(2)) return Type::task_type(Type::int_type());
      const Type ms_t = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      const Type val_t = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (ms_t.is_valid() && !ms_t.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "'task.io_work' expects an integer millisecond duration");
      if (val_t.is_valid() && !val_t.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "'task.io_work' expects an integer payload");
      return Type::task_type(Type::int_type());
    }
    if (name == "task.fail") {
      if (!require_arity(1)) return Type::void_type();
      const Type code_t = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (code_t.is_valid() && !code_t.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "'task.fail' expects an integer error code, got '" +
                               code_t.to_string() + "'");
      return Type::void_type();
    }
    if (name == "task.cancel" || name == "task.release") {
      if (!require_arity(1)) return Type::void_type();
      const Type h_t = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (h_t.is_valid() && !h_t.is_task())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "'" + name + "' expects a 'Task<T>' handle, got '" +
                               h_t.to_string() + "'");
      return Type::void_type();
    }
    if (name == "task.status" || name == "task.error_code") {
      if (!require_arity(1)) return Type::int_type();
      const Type h_t = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (h_t.is_valid() && !h_t.is_task())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "'" + name + "' expects a 'Task<T>' handle, got '" +
                               h_t.to_string() + "'");
      return Type::int_type();
    }
    if (name == "task.__await_prepare_stmt") {
      if (!require_arity(1)) return Type::int_type();
      check_expression(const_cast<Expr&>(*call.arguments()[0]));
      return Type::int_type();
    }
    if (name == "task.__await_prepare_val") {
      if (!require_arity(1)) return Type::int_type();
      const Type op_t = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (!op_t.is_task()) {
        if (op_t.is_valid()) {
          diagnostics_.error(diag::kInvalidAwait, call.location(),
                             "'await' in a value expression requires a 'Task<T>' handle");
        }
        return Type::error();
      }
      if (call.has_generic_argument()) {
        const Type expected = resolve_aggregate_type(call.generic_argument());
        if (expected.is_valid() && op_t.element_type() != expected) {
          diagnostics_.error(diag::kTypeMismatch, call.location(),
                             "awaited task produces '" +
                                 op_t.element_type().to_string() +
                                 "', expected '" + expected.to_string() + "'");
        }
      }
      return Type::int_type();
    }
    if (name == "task.__await_suspend") {
      if (!require_arity(1)) return Type::bool_type();
      check_expression(const_cast<Expr&>(*call.arguments()[0]));
      return Type::bool_type();
    }
    if (name == "task.__await_extract") {
      if (!require_arity(1)) return Type::error();
      const Type handle_t = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (call.has_generic_argument()) {
        const Type result_t = resolve_aggregate_type(call.generic_argument());
        call.set_generic_argument(result_t);
        return result_t;
      }
      // Without an explicit type the handle names what it produces, so a joined
      // tuple's element type comes from its task rather than from the writer.
      if (handle_t.is_valid() && handle_t.is_task()) return handle_t.element_type();
      return Type::int_type();
    }
    if (name == "task.__await_suspend_join" ||
        name == "task.__await_suspend_select") {
      // One to four named handles; the parser expands a wider list instead of
      // lowering it, so a call that reaches Sema is already bounded.
      if (call.arguments().empty() || call.arguments().size() > 4) {
        diagnostics_.error(diag::kPrintArity, call.location(),
                           "'" + name + "' takes between one and four task handles");
      }
      for (const ExprPtr& argument : call.arguments()) {
        const Type handle_t = check_expression(const_cast<Expr&>(*argument));
        if (handle_t.is_valid() && !handle_t.is_task()) {
          diagnostics_.error(diag::kTypeMismatch, argument->location(),
                             "'" + name + "' expects 'Task<T>' handles, found '" +
                                 handle_t.to_string() + "'");
        }
      }
      return Type::bool_type();
    }
    if (name == "task.__wait_index") {
      if (!require_arity(0)) return Type::int_type();
      return Type::int_type();
    }
    if (name == "task.__await_extract_at") {
      if (call.arguments().size() < 2) {
        diagnostics_.error(diag::kPrintArity, call.location(),
                           "'task.__await_extract_at' takes the handle list and a "
                           "winner index");
        for (const ExprPtr& argument : call.arguments())
          check_expression(const_cast<Expr&>(*argument));
        return Type::error();
      }
      Type element = Type::error();
      for (std::size_t i = 0; i + 1 < call.arguments().size(); ++i) {
        const Type handle_t =
            check_expression(const_cast<Expr&>(*call.arguments()[i]));
        if (!handle_t.is_valid()) continue;
        if (!handle_t.is_task()) {
          diagnostics_.error(diag::kTypeMismatch,
                             call.arguments()[i]->location(),
                             "'task.select' expects 'Task<T>' handles, found '" +
                                 handle_t.to_string() + "'");
          continue;
        }
        if (element.is_valid() && handle_t.element_type() != element) {
          diagnostics_.error(
              diag::kTypeMismatch, call.arguments()[i]->location(),
              "'task.select' needs homogeneous handles: '#" +
                  std::to_string(i) + "' produces '" +
                  handle_t.element_type().to_string() + "' but '#0' produces '" +
                  element.to_string() + "'");
          continue;
        }
        if (!element.is_valid()) element = handle_t.element_type();
      }
      const Type index_t =
          check_expression(const_cast<Expr&>(*call.arguments().back()));
      if (index_t.is_valid() && !index_t.is_integer()) {
        diagnostics_.error(diag::kTypeMismatch,
                           call.arguments().back()->location(),
                           "'task.select' winner index is an int");
      }
      return element.is_valid() ? element : Type::error();
    }
    if (name == "task.join" || name == "task.select") {
      // The parser expands a direct `await task.join(...)` inside an async
      // function into a multi-wait before Sema runs, so one reaching here was
      // written where nothing can suspend.
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      diagnostics_.error(
          diag::kInvalidAwait, call.location(),
          "'" + name + "' must be awaited directly inside an 'async' function: " +
              "write 'let pair: (int, int) = await " + name + "(a, b)'");
      return Type::error();
    }
    if (name == "task.__await_finish" || name == "task.__release_raw" ||
        name == "task.__set_result") {
      if (!require_arity(1)) return Type::void_type();
      check_expression(const_cast<Expr&>(*call.arguments()[0]));
      return Type::void_type();
    }
  }

  // Typed channels (`Channel<T>`), asynchronous streams (`Stream<T>`), and the
  // coroutine-safe synchronization handles. A message is one 64-bit word, so its
  // type has to be a scalar that fits in one: a type that owned storage would
  // leave the queue holding a value nobody releases.
  //
  // The asynchronous operations are typed as `Task<bool>` rather than as
  // suspending calls of their own: the runtime hands back a completion token for
  // the coroutine to await, so suspension, cancellation and scope lifetimes are
  // the ones `await` already has.
  if (call.callee() == "channel.create" || call.callee() == "stream.create") {
    const bool channel_kind = call.callee() == "channel.create";
    const std::string& name = call.callee();
    Type element;
    if (call.has_generic_argument()) {
      element = resolve_aggregate_type(call.generic_argument());
      call.set_generic_argument(element);
      if (element.is_valid() && !Type::is_message_element(element)) {
        diagnostics_.error(diag::kTypeMismatch, call.location(),
                           "'" + name + "' carries one-word messages, not '" +
                               element.to_string() + "'");
      }
    } else {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "'" + name + "' needs its message type: write '" + name +
                             "<int>(capacity)'");
    }
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + name + "' takes one capacity");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return channel_kind ? Type::channel_type(element)
                          : Type::stream_type(element);
    }
    const Type capacity_type =
        check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (capacity_type.is_valid() && !capacity_type.is_integer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + name + "' capacity must be an integer: 0 is a "
                         "rendezvous, a positive value bounds the buffer and a "
                         "negative value leaves it unbounded");
    }
    return channel_kind ? Type::channel_type(element) : Type::stream_type(element);
  }
  if (call.callee() == "Mutex.create" || call.callee() == "Semaphore.create") {
    const bool mutex_kind = call.callee() == "Mutex.create";
    const size_t wanted = mutex_kind ? 0 : 1;
    if (call.arguments().size() != wanted) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes " +
                             (mutex_kind ? "no arguments" : "one permit count"));
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return mutex_kind ? Type::async_mutex_type()
                        : Type::async_semaphore_type();
    }
    if (!mutex_kind) {
      const Type permits_type =
          check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (permits_type.is_valid() && !permits_type.is_integer()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "'Semaphore.create' takes an integer permit count");
      }
    }
    return mutex_kind ? Type::async_mutex_type()
                      : Type::async_semaphore_type();
  }

  // A handle argument names the queue or lock the operation acts on. Checking it
  // here means every entry below sees one resolved type.
  auto check_handle_argument = [&](size_t index, bool channel_kind,
                                   bool stream_kind, bool mutex_kind,
                                   bool semaphore_kind) -> Type {
    if (index >= call.arguments().size()) return Type::error();
    const Type handle =
        check_expression(const_cast<Expr&>(*call.arguments()[index]));
    if (!handle.is_valid()) return handle;
    const bool matches = (channel_kind && handle.is_channel()) ||
                         (stream_kind && handle.is_stream()) ||
                         (mutex_kind && handle.is_async_mutex()) ||
                         (semaphore_kind && handle.is_async_semaphore());
    if (!matches) {
      const char* expected = channel_kind   ? "Channel<T>"
                             : stream_kind  ? "Stream<T>"
                             : mutex_kind   ? "Mutex"
                                            : "Semaphore";
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[index]->location(),
                         "'" + call.callee() + "' expects a '" + expected +
                             "' handle, found '" + handle.to_string() + "'");
      return Type::error();
    }
    return handle;
  };

  // The receive side writes through the address of a local: the coroutine's
  // frame keeps that slot alive across the suspension, and the runtime writes the
  // message into it when the operation completes.
  auto check_out_slot = [&](size_t index, const Type& element) -> bool {
    if (index >= call.arguments().size()) return false;
    const Expr& argument = *call.arguments()[index];
    const Type slot_type = check_expression(const_cast<Expr&>(argument));
    if (!slot_type.is_valid()) return false;
    const bool is_address_of =
        argument.kind() == Expr::Kind::Unary &&
        static_cast<const UnaryExpr&>(argument).op() == UnaryOp::AddressOf;
    if (!is_address_of || !slot_type.is_pointer() ||
        (element.is_valid() && slot_type.element_type() != element)) {
      diagnostics_.error(
          diag::kTypeMismatch, argument.location(),
          "'" + call.callee() + "' writes through '&' of a '" +
              (element.is_valid() ? element.to_string() : "message") +
              "' local, found '" + slot_type.to_string() + "'");
      return false;
    }
    return true;
  };

  if (call.callee() == "channel.send" || call.callee() == "stream.push") {
    const bool channel_kind = call.callee() == "channel.send";
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes the handle and one message");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::task_type(Type::bool_type());
    }
    const Type handle = check_handle_argument(0, channel_kind, !channel_kind,
                                              false, false);
    const Type message =
        check_expression(const_cast<Expr&>(*call.arguments()[1]));
    const Type element = handle.message_type();
    if (message.is_valid() && element.is_valid() && message != element) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'" + call.callee() + "' sends a '" +
                             element.to_string() + "', not a '" +
                             message.to_string() + "'");
    } else if (message.is_valid() &&
               !Type::is_message_element(message)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'" + call.callee() + "' carries one-word messages, not '" +
                             message.to_string() + "'");
    }
    return Type::task_type(Type::bool_type());
  }
  if (call.callee() == "channel.receive" || call.callee() == "stream.take" ||
      call.callee() == "channel.try_receive") {
    const bool async_receive = call.callee() != "channel.try_receive";
    const bool channel_kind = call.callee() != "stream.take";
    // The immediate form reports three outcomes - a message was taken, the
    // channel is closed, or there is nothing to take yet - so it answers an
    // integer instead of folding "empty" into "closed".
    const Type result = async_receive
                            ? Type::task_type(Type::bool_type())
                            : (call.callee() == "channel.try_receive"
                                   ? Type::int_type()
                                   : Type::bool_type());
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes the handle and an output slot");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return result;
    }
    const Type handle =
        check_handle_argument(0, channel_kind, !channel_kind, false, false);
    check_out_slot(1, handle.message_type());
    return result;
  }
  if (call.callee() == "stream.ready") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'stream.ready' takes one stream handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::task_type(Type::bool_type());
    }
    check_handle_argument(0, false, true, false, false);
    return Type::task_type(Type::bool_type());
  }
  if (call.callee() == "stream.take_value") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'stream.take_value' takes one stream handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::error();
    }
    const Type handle = check_handle_argument(0, false, true, false, false);
    if (!handle.is_valid()) return Type::error();
    return handle.message_type();
  }
  if (call.callee() == "channel.try_send") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'channel.try_send' takes the handle and one message");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type handle = check_handle_argument(0, true, false, false, false);
    const Type message =
        check_expression(const_cast<Expr&>(*call.arguments()[1]));
    const Type element = handle.message_type();
    if (message.is_valid() && element.is_valid() && message != element) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'channel.try_send' sends a '" + element.to_string() +
                             "', not a '" + message.to_string() + "'");
    }
    return Type::int_type();
  }
  if (call.callee() == "channel.close" || call.callee() == "channel.release" ||
      call.callee() == "stream.close" || call.callee() == "stream.release") {
    const bool channel_kind = call.callee().rfind("channel.", 0) == 0;
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type handle = check_handle_argument(0, channel_kind, !channel_kind,
                                              false, false);
    if (handle.is_valid() && call.callee().find("release") != std::string::npos &&
        !checking_deferred_cleanup_) {
      // Releasing hands the handle away: the binding no longer owns it, and the
      // fallback cleanup the declaration registered must not run for it.
      const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
      const Symbol* owner = find_root_symbol(*call.arguments()[0], symbols_);
      if (owner != nullptr && owner->allocation_id != 0)
        symbols_.mark_allocation_moved(owner->allocation_id);
    }
    return Type::void_type();
  }
  if (call.callee() == "stream.fail") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'stream.fail' takes the stream and one error code");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    check_handle_argument(0, false, true, false, false);
    const Type code = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (code.is_valid() && !code.is_integer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'stream.fail' takes an integer error code, not '" +
                             code.to_string() + "'");
    }
    return Type::void_type();
  }
  if (call.callee() == "channel.length" || call.callee() == "stream.length" ||
      call.callee() == "stream.error" || call.callee() == "semaphore.count") {
    const std::string& name = call.callee();
    const bool channel_kind = name.rfind("channel.", 0) == 0;
    const bool stream_kind = name.rfind("stream.", 0) == 0;
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + name + "' takes one handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    check_handle_argument(0, channel_kind, stream_kind, false, !channel_kind && !stream_kind);
    return Type::int_type();
  }
  if (call.callee() == "channel.is_closed" || call.callee() == "stream.is_closed") {
    const bool channel_kind = call.callee().rfind("channel.", 0) == 0;
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::bool_type();
    }
    check_handle_argument(0, channel_kind, !channel_kind, false, false);
    return Type::bool_type();
  }

  // The coroutine-safe mutex shares the `mutex.*` spelling with the native lock
  // and is told apart by its handle type, so this dispatch has to run before the
  // native mutex operations below.
  if (call.callee() == "mutex.lock" || call.callee() == "mutex.try_lock" ||
      call.callee() == "mutex.unlock" || call.callee() == "mutex.is_locked" ||
      call.callee() == "mutex.release") {
    Type handle;
    if (!call.arguments().empty()) {
      handle = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    }
    if (handle.is_async_mutex()) {
      if (call.arguments().size() != 1) {
        diagnostics_.error(diag::kPrintArity, call.location(),
                           "'" + call.callee() + "' takes one mutex");
        for (const ExprPtr& argument : call.arguments())
          check_expression(const_cast<Expr&>(*argument));
      }
      if (call.callee() == "mutex.lock") return Type::task_type(Type::bool_type());
      if (call.callee() == "mutex.try_lock" || call.callee() == "mutex.is_locked")
        return Type::bool_type();
      if (call.callee() == "mutex.release" && !checking_deferred_cleanup_) {
        const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
        const Symbol* owner = find_root_symbol(*call.arguments()[0], symbols_);
        if (owner != nullptr && owner->allocation_id != 0)
          symbols_.mark_allocation_moved(owner->allocation_id);
      }
      return Type::void_type();
    }
  }
  if (call.callee() == "semaphore.acquire" ||
      call.callee() == "semaphore.try_acquire" ||
      call.callee() == "semaphore.release" ||
      call.callee() == "semaphore.destroy") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one semaphore");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    check_handle_argument(0, false, false, false, true);
    if (call.callee() == "semaphore.acquire") {
      return Type::task_type(Type::bool_type());
    }
    if (call.callee() == "semaphore.try_acquire") return Type::bool_type();
    if (call.callee() == "semaphore.destroy" && !checking_deferred_cleanup_) {
      const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
      const Symbol* owner = find_root_symbol(*call.arguments()[0], symbols_);
      if (owner != nullptr && owner->allocation_id != 0)
        symbols_.mark_allocation_moved(owner->allocation_id);
    }
    return Type::void_type();
  }

  // `with_timeout(duration) { ... }` is a statement, not a call, so the call form
  // only exists to report a misplaced use.
  if (call.callee() == "with_timeout") {
    diagnostics_.error(
        diag::kTypeMismatch, call.location(),
        "'with_timeout' is a block: write 'with_timeout(milliseconds) { ... }'");
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    return Type::void_type();
  }

  // `result.ok(value)` and `result.err(error)` build a Result whose T and E come
  // from where the value is going - the binding's annotation, or the enclosing
  // function's return type - so neither has to be written at the call.
  if (call.callee() == "result.ok" || call.callee() == "result.err") {
    const bool ok = call.callee() == "result.ok";
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes exactly one argument");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::error();
    }
    Expr& payload = const_cast<Expr&>(*call.arguments()[0]);
    const Type payload_type = check_expression(payload);
    if (!expected_result_type_.is_result()) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "'" + call.callee() + "' needs to know which Result it builds: declare "
          "the binding with 'Result<T, E>' or return it from a function that "
          "returns one");
      return Type::error();
    }
    register_generated_struct(expected_result_type_);
    const Type wanted = ok ? expected_result_type_.result_value_type()
                           : expected_result_type_.result_error_type();
    if (payload_type.is_valid() && wanted.is_valid() && payload_type != wanted) {
      diagnostics_.error(diag::kTypeMismatch, payload.location(),
                         "'" + call.callee() + "' for '" +
                             expected_result_type_.to_string() + "' holds a '" +
                             wanted.to_string() + "', not a '" +
                             payload_type.to_string() + "'");
      return expected_result_type_;
    }
    // The payload becomes the box's field, so the binding it may have come from
    // stops owning it here. A trivial payload moves nothing and is left alone.
    if (wanted.is_owned_string() || wanted.is_owned_pointer() ||
        wanted.is_owned_array() || wanted.is_dynamic_array() ||
        wanted.is_soa() || wanted.is_struct())
      payload.set_transfers_ownership();
    return expected_result_type_;
  }

  // `value?` propagates a failure to the enclosing function: the payload continues
  // as a plain value, and an error returns through the caller's own return path
  // after every live binding and `defer` is torn down.
  if (call.callee() == "result.propagate") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'?' takes exactly one Result");
      return Type::error();
    }
    const Type operand = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (!operand.is_result()) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "'?' propagates a 'Result', not a '" +
                             operand.to_string() + "'");
      return Type::error();
    }
    // A call produces its Result in place and a binding holds one the program
    // already resolved. Both can be propagated; anything else (a field, an
    // element) has an owner whose teardown `?` does not control.
    if (call.arguments()[0]->kind() != Expr::Kind::Call &&
        call.arguments()[0]->kind() != Expr::Kind::Name) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "'?' applies to a Result from a call or a binding; "
                         "assign this value to a binding first");
      return operand.result_value_type();
    }
    register_generated_struct(operand);
    if (!current_return_type_.is_result()) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "'?' needs an enclosing function that returns a Result; "
                         "this one returns '" + current_return_type_.to_string() +
                             "'");
      return operand.result_value_type();
    }
    if (current_return_type_.result_error_type() != operand.result_error_type()) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "'?' propagates '" + operand.result_error_type().to_string() +
              "' but the enclosing function returns errors of type '" +
              current_return_type_.result_error_type().to_string() + "'");
    }
    return operand.result_value_type();
  }

  if (call.receiver() == nullptr &&
      is_suppressed_module_qualifier(call.callee())) {
    const std::string prefix = call.callee().substr(0, call.callee().find('.'));
    if (lookup_symbol_or_capture(prefix) == nullptr) {
      diagnostics_.error(diag::kUndefinedName, call.location(),
                         "call to undeclared function '" + call.callee() +
                             "' (module '" + prefix + "' was imported under an alias)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::error();
    }
  }

  // No methods exist in this language, so a dotted callee whose head names a
  // Result binding is an operation on that value.
  if (const std::size_t dot = call.callee().rfind('.');
      dot != std::string::npos) {
    const std::string receiver = call.callee().substr(0, dot);
    const std::string member = call.callee().substr(dot + 1);
    // `Box<int>::new()` or `bank.Account.new()` reaches here as one dotted
    // name, with the class on the left of the dot rather than an instance.
    const bool enum_receiver_name = find_adt(receiver) != nullptr ||
                                    find_enum(receiver) != nullptr;
    if (!enum_receiver_name &&
        (find_class(receiver) != nullptr ||
         find_generic_struct(receiver) != nullptr))
      return check_static_call(call, receiver);
    // `receiver.method<T>(args)` parses its angle brackets before the checker
    // knows what the receiver is. When the head names a value rather than a
    // module or a type, those arguments are the method's own type arguments.
    // A module-qualified generic function call must keep them as the callee's
    // type arguments even when a local parameter shadows the module name
    // (`list.list_grow<T>(list)` inside `list_push`).
    if (call.method_type_arguments().empty() && !call.type_arguments().empty() &&
        find_generic_function(call.callee()) == nullptr) {
      const std::string root = receiver.substr(0, receiver.find('.'));
      const bool value_receiver =
          lookup_symbol_or_capture(receiver) != nullptr ||
          (receiver.find('.') != std::string::npos &&
           lookup_symbol_or_capture(root) != nullptr);
      if (value_receiver) {
        std::vector<Type> moved = call.type_arguments();
        call.set_type_arguments({});
        call.set_method_type_arguments(std::move(moved));
      }
    }
    // Chained member call on a variable or `self`, such as `self.rng.next_double()`
    // or `game.world.rng.range(0, 10)`. The parser flattens dotted callables into a
    // single callee string; reconstruct the receiver member-access chain and route
    // through receiver-based resolution so class methods, interfaces, ADTs, Result
    // operations, and callable struct fields all resolve uniformly.
    if (const std::size_t first_dot = receiver.find('.');
        first_dot != std::string::npos) {
      const std::string root_name = receiver.substr(0, first_dot);
      if (lookup_symbol_or_capture(root_name) != nullptr &&
          find_function(call.callee()) == nullptr &&
          find_generic_function(call.callee()) == nullptr) {
        ExprPtr chain = make_unique<NameExpr>(call.location(), root_name);
        std::size_t pos = first_dot + 1;
        while (pos <= receiver.size()) {
          const std::size_t next_dot = receiver.find('.', pos);
          const std::string field_name =
              next_dot == std::string::npos ? receiver.substr(pos)
                                            : receiver.substr(pos, next_dot - pos);
          chain = make_unique<MemberAccessExpr>(call.location(), std::move(chain),
                                                field_name);
          if (next_dot == std::string::npos) break;
          pos = next_dot + 1;
        }
        call.set_receiver(std::move(chain));
        call.set_callee(member);
        return check_call(call);
      }
    }
    const Symbol* symbol = lookup_symbol_or_capture(receiver);
    // `instance.method(...)` reaches here as a dotted name, because a name before
    // a dot is read as part of the call. The head is the instance, so it becomes
    // the receiver the method call needs.
    if (symbol != nullptr) {
      const Type owner = symbol->type.is_pointer() &&
                                 symbol->type.element_type().is_struct()
                             ? symbol->type.element_type()
                             : symbol->type;
      if (owner.is_struct()) {
        // A destructor is not a method a program may call. Running it here and
        // again at the end of the value's lifetime would destroy the value twice,
        // which is exactly the double-free the CDMM drop walk exists to prevent.
        if (member == "drop" &&
            find_destructor(owner.struct_name()) != nullptr) {
          diagnostics_.error(diag::kUndefinedName, call.location(),
                             "'" + owner.struct_name() +
                                 "' implements Drop: the destructor runs when the "
                                 "value's lifetime ends and cannot be called directly");
          for (const ExprPtr& argument : call.arguments())
            check_expression(const_cast<Expr&>(*argument));
          return Type::void_type();
        }
        if (interface_of(owner) != nullptr) {
          auto receiver_expr = make_unique<NameExpr>(call.location(), receiver);
          receiver_expr->set_type(symbol->type);
          call.set_receiver(std::move(receiver_expr));
          call.set_method_call(true);
          return check_interface_call(call, owner);
        }
        {
          auto receiver_expr = make_unique<NameExpr>(call.location(), receiver);
          receiver_expr->set_type(symbol->type);
          call.set_receiver(std::move(receiver_expr));
          Type impl_result;
          if (try_check_impl_method_call(call, owner, owner.struct_name(),
                                         member, impl_result))
            return impl_result;
          call.set_receiver(nullptr);
        }
        if (const GenericMethodInfo* generic_method =
                find_generic_method(owner.struct_name(), member)) {
          auto receiver_expr = make_unique<NameExpr>(call.location(), receiver);
          receiver_expr->set_type(symbol->type);
          call.set_receiver(std::move(receiver_expr));
          const FunctionDecl* concrete = nullptr;
          const std::string instance = instantiate_generic_method(
              call, *generic_method, &prechecked_arguments, &concrete);
          if (instance.empty() || concrete == nullptr) return Type::error();
          return check_method_call(call, owner, *concrete,
                                   &prechecked_arguments);
        }
        if (const ClassInfo* info = find_class(owner.struct_name())) {
          const auto method = info->methods.find(member);
          if (method != info->methods.end()) {
            auto receiver_expr = make_unique<NameExpr>(call.location(), receiver);
            receiver_expr->set_type(symbol->type);
            call.set_receiver(std::move(receiver_expr));
            return check_method_call(call, owner, *method->second);
          }
          // The receiver's type is a declared class, so a missing member is a
          // missing method rather than an unknown function.
          diagnostics_.error(diag::kUnknownField, call.location(),
                             "class '" + owner.struct_name() + "' has no method '" +
                                 member + "'");
          for (const ExprPtr& argument : call.arguments())
            check_expression(const_cast<Expr&>(*argument));
          return Type::error();
        }
      }
    }
    if (symbol != nullptr && symbol->type.is_result()) {
      const Type boxed = symbol->type;
      register_generated_struct(boxed);
      if (!call.arguments().empty()) {
        diagnostics_.error(diag::kPrintArity, call.location(),
                           "'" + member + "' takes no arguments");
      }
      if (member == "is_ok" || member == "is_err") return Type::bool_type();
      if (member == "unwrap") return boxed.result_value_type();
      if (member == "unwrap_err") return boxed.result_error_type();
      diagnostics_.error(diag::kUndefinedName, call.location(),
                         "a 'Result' answers is_ok, is_err, unwrap and unwrap_err, "
                         "not '" + member + "'");
      return Type::error();
    }
  }

  // The only way to obtain a dynamic array. It starts empty: capacity 0 is the
  // documented empty representation, so the value carries a null buffer and the
  // growth path (append) is what allocates later. The element type must have a
  // fixed layout, because its size and alignment are handed to the allocator.
  // `drop.in_place<T>(&value)` runs T's destructor on a value whose storage the
  // caller owns and frees itself. It is the teardown a generic container needs:
  // the element type is only known once the instantiation has substituted it, and
  // a type without a destructor makes this a no-op rather than an error.
  if (call.callee() == "drop.in_place") {
    if (!call.has_generic_argument()) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "'drop.in_place' takes the element type: write "
                         "'drop.in_place<T>(&value)'");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'drop.in_place' takes one argument, the address of the "
                         "value to destroy; found " +
                             std::to_string(call.arguments().size()));
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type element = resolve_aggregate_type(call.generic_argument());
    if (!element.is_valid()) {
      check_expression(const_cast<Expr&>(*call.arguments().front()));
      return Type::error();
    }
    Expr& argument = const_cast<Expr&>(*call.arguments().front());
    const Type actual = check_expression(argument);
    const Type actual_pointee =
        actual.is_pointer() ? resolve_aggregate_type(actual.element_type())
                            : Type::error();
    if (!actual.is_pointer() || actual_pointee != element) {
      diagnostics_.error(diag::kTypeMismatch, argument.location(),
                         "'drop.in_place<" + element.to_string() +
                             ">' takes the address of a value of type '" +
                             element.to_string() + "', found '" +
                             actual.to_string() + "'");
    }
    // The resolved element type travels with the call so lowering can look up the
    // destructor the instantiation produced.
    const_cast<CallExpr&>(call).set_generic_argument(element);
    return Type::void_type();
  }

  if (call.callee() == "memory.dynamic_array") {
    if (!call.has_generic_argument()) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "'memory.dynamic_array' requires an element type: write "
                         "'memory.dynamic_array<T>()'");
      return Type::error();
    }
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.dynamic_array<T>()' takes no arguments; an array "
                         "starts empty and grows through append");
    const Type element_type = resolve_aggregate_type(call.generic_argument());
    if (!element_type.is_owned_string() && element_needs_teardown(element_type)) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "dynamic arrays cannot hold '" + element_type.to_string() +
                             "' elements yet; element teardown is implemented for "
                             "owned strings only");
      return Type::error();
    }
    if (element_type.byte_size() == 0) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "dynamic array element type '" + element_type.to_string() +
                             "' has no fixed layout");
      return Type::error();
    }
    return Type::dynamic_array_type(element_type);
  }

  // Array buffers come from a dedicated allocator, so the live count is the only
  // way a program can observe whether its arrays were released.
  if (call.callee() == "memory.array_live_count") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.array_live_count' takes no arguments");
    return Type::int_type();
  }

  // Live bytes are a snapshot of the allocators, so a program can observe whether
  // a value released the object it owned.
  if (call.callee() == "memory.profiler.live_bytes") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.profiler.live_bytes' takes no arguments");
    return Type::u64_type();
  }

  // Growth. The element is stored through the array's own buffer, so this is a
  // mutation of one binding rather than a value operation: the first argument
  // names the binding whose storage receives the grown header, and the builtin
  // evaluates to the new length. A method form would have to recover the same
  // binding from a receiver value, which is exactly what the name states.
  if (call.callee() == "memory.array_append") {
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.array_append' takes an array binding and one element");
      return Type::error();
    }
    const Type array_type = call.arguments()[0]->type();
    const Type value_type = call.arguments()[1]->type();
    if (!array_type.is_dynamic_array()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'memory.array_append' needs a dynamic array to grow, found '" +
                             array_type.to_string() + "'");
      return Type::error();
    }
    if (call.arguments()[0]->kind() != Expr::Kind::Name) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'memory.array_append' writes the grown header back into a "
                         "binding, so its first argument must be a variable name");
      return Type::error();
    }
    const std::string& array_name =
        static_cast<const NameExpr&>(*call.arguments()[0]).name();
    if (const Symbol* symbol = symbols_.lookup(array_name)) {
      if (!symbol->is_mutable()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "cannot append to '" + array_name +
                               "': the binding is not mutable");
      } else if (symbol->borrowed) {
        // Growth replaces the buffer, which a borrower still points at.
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "cannot append to borrowed array '" + array_name +
                               "': growth would replace the buffer the borrower holds");
      } else if (symbols_.has_live_borrow(symbol->allocation_id)) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "cannot grow '" + array_name +
                               "' while an array view of it is live");
      }
    }
    if (value_type.is_valid() && value_type != array_type.element_type()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'memory.array_append' expects a '" +
                             array_type.element_type().to_string() +
                             "' element, found '" + value_type.to_string() + "'");
      return Type::error();
    }
    // An owned element belongs to the array once it is stored: the operand is a
    // move, so the binding that supplied it stops owning it, its cleanup stands
    // down, and a later use is a use-after-move rather than a second owner.
    if (array_type.element_type().is_owned_string()) {
      Expr& element = const_cast<Expr&>(*call.arguments()[1]);
      const Symbol* source =
          element.kind() == Expr::Kind::Name
              ? symbols_.lookup(static_cast<const NameExpr&>(element).name())
              : nullptr;
      if (source && source->type != array_type.element_type()) source = nullptr;
      if (source && source->borrowed) {
        diagnostics_.error(diag::kTypeMismatch, element.location(),
                           "borrowed text cannot be moved into an owned array element");
      } else if (source && source->moved) {
        diagnostics_.error(diag::kTypeMismatch, element.location(),
                           "value was already moved");
      } else if (!source && element.ownership() != ValueOwnership::Owned) {
        // A live name of owned-text type already owns its buffer; only a value
        // with no owner in scope has to prove it is an owned one.
        diagnostics_.error(diag::kTypeMismatch, element.location(),
                           "an owned array element requires an owned value");
      } else {
        // Ownership travels with the expression, so lowering emits a Move rather
        // than a copy and the verifier can reject a later use of the moved name.
        element.set_ownership(ValueOwnership::Owned);
        element.set_transfers_ownership();
        if (source && source->allocation_id != 0)
          symbols_.mark_allocation_moved(source->allocation_id);
      }
    }
    return Type::int_type();
  }

  if ((call.callee() == "memory.array_view" ||
       call.callee() == "memory.array_view_mut") &&
      call.has_generic_argument()) {
    const bool mutable_view = call.callee() == "memory.array_view_mut";
    const std::size_t argument_count = call.arguments().size();
    // `(source, length)` is the whole-buffer form and `(source, start, length)`
    // selects a sub-range out of it. A raw element pointer has no descriptor to
    // ask for its length, so the count is always spelled by the caller.
    if (argument_count != 3 && argument_count != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "array view constructor takes a source and a length, or "
                         "a source, a start and a length");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::error();
    }
    const bool has_start = argument_count == 3;
    const std::size_t length_index = has_start ? 2 : 1;
    const Type source_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type start_type = has_start
                                ? check_expression(
                                      const_cast<Expr&>(*call.arguments()[1]))
                                : Type::int_type();
    const Type length_type =
        check_expression(const_cast<Expr&>(*call.arguments()[length_index]));
    const Type element_type = resolve_aggregate_type(call.generic_argument());
    if (contains_array_view(element_type)) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "borrowed array views cannot be stored in owned arrays");
      return Type::error();
    }
    const bool pointer_source = source_type.is_pointer();
    if (!source_type.is_owned_array() && !source_type.is_array_view() &&
        !source_type.is_dynamic_array() && !pointer_source) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "array views require an array, an array view or a pointer "
                         "to their elements, not '" +
                             source_type.to_string() + "'");
    } else if (source_type.element_type() != element_type) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "array view element type must match its source");
    }
    if (start_type.is_valid() && !start_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch,
                         call.arguments()[has_start ? 1 : 0]->location(),
                         "array view start must be an integer");
    if (length_type.is_valid() && !length_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch,
                         call.arguments()[length_index]->location(),
                         "array view length must be an integer");
    const Symbol* source = find_root_symbol(*call.arguments()[0], symbols_);
    const bool valid_mutable_source =
        source && source->is_mutable() &&
        (source->owns_allocation || (source->borrowed && source->mutable_borrow));
    if (pointer_source) {
      // Viewing a block that was released is already a use-after-free at the
      // argument, so only the write permission needs its own rule here: a
      // pointer whose owner is immutable cannot hand out a mutable view, and a
      // pointer with no tracked owner is a borrow the caller has to keep alive.
      if (source && !source->moved && mutable_view && !valid_mutable_source) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "mutable array views require a mutable owned block");
      }
      return Type::array_view_type(element_type);
    }
    if (!source || source->allocation_id == 0 || source->moved ||
        (!source->owns_allocation && !source->borrowed)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "array views require a live tracked owner");
    } else if (mutable_view && !valid_mutable_source) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "mutable array views require a mutable owned array");
    } else if (mutable_view &&
               (symbols_.find_conflicting_borrow(
                    source->allocation_id, true, {},
                    source->borrowed ? source->name : std::string{}) ||
                active_borrow_conflicts(source->allocation_id, {}, true))) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "mutable array view conflicts with another live borrow");
    } else if (!mutable_view && source->mutable_borrow && source->borrowed) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "cannot create an immutable alias from a live mutable array view");
    } else if (!mutable_view &&
               (symbols_.find_conflicting_borrow(source->allocation_id, false,
                                                 {}, source->name) ||
                active_borrow_conflicts(source->allocation_id, {}, false))) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "array view conflicts with a live mutable borrow");
    }
    return Type::array_view_type(element_type);
  }
  // `memory.owned_soa<T>(n)` is the only way to create a container, so the
  // restrictions here are what keep the runtime safe: a struct element only, and
  // no column that owns an array or view. Managed reference columns are allowed;
  // the runtime traces them through the strided descriptor.
  if (call.callee() == "memory.owned_soa" && call.has_generic_argument()) {
    Type element = resolve_aggregate_type(call.generic_argument());
    if (!element.is_struct()) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "soa<T> requires a struct type, found " + element.to_string());
      return Type::error();
    }
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "'memory.owned_soa<T>' takes an element count");
      return Type::error();
    }
    for (const auto& field : element.struct_fields()) {
      if (contains_owned_array(field.second) || contains_array_view(field.second)) {
        diagnostics_.error(
            diag::kTypeMismatch, call.location(),
            "soa<" + element.struct_name() + "> cannot own column '" + field.first +
                "': columns cannot hold owned arrays or array views yet");
        return Type::error();
      }
    }
    if (const StructInfo* info = find_struct(element.struct_name())) {
      for (const Parameter& field : info->fields) {
        Type field_type = field.type;
        if (!info->module_name.empty()) {
          const std::string saved_module = current_module_;
          current_module_ = info->module_name;
          field_type = resolve_aggregate_type(field_type);
          current_module_ = saved_module;
        } else {
          field_type = resolve_aggregate_type(field_type);
        }
        if (field.borrowed || field.shared ||
            contains_shared_pointer(field_type) ||
            contains_borrowed_field(field_type)) {
          diagnostics_.error(
              diag::kTypeMismatch, call.location(),
              "soa<" + element.struct_name() + "> cannot own column '" + field.name +
                  "': columns cannot hold reference-counted or borrowed fields yet");
          return Type::error();
        }
      }
    }
    return Type::soa_type(element);
  }
  if ((call.callee() == "memory.owned_array" ||
       call.callee() == "memory.owned_array_aligned") &&
      call.has_generic_argument()) {
    const bool aligned = call.callee() == "memory.owned_array_aligned";
    const size_t minimum_arguments = aligned ? 2 : 1;
    const size_t maximum_arguments = minimum_arguments + 1;
    if (call.arguments().size() < minimum_arguments ||
        call.arguments().size() > maximum_arguments) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         aligned
                             ? "'memory.owned_array_aligned<T>' takes an element count, an alignment, and an optional allocator handle"
                             : "'memory.owned_array<T>' takes an element count and an optional allocator handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    } else {
      const Type count = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (count.is_valid() && !count.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "owned array element count must be an integer");
      if (aligned) {
        const Type alignment = check_expression(const_cast<Expr&>(*call.arguments()[1]));
        if (alignment.is_valid() && !alignment.is_integer())
          diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                             "owned array alignment must be an integer");
      }
      if (call.arguments().size() == maximum_arguments) {
        const size_t allocator_index = maximum_arguments - 1;
        const Type allocator = check_expression(
            const_cast<Expr&>(*call.arguments()[allocator_index]));
        if (allocator.is_valid() && !allocator.is_integer())
          diagnostics_.error(diag::kTypeMismatch,
                             call.arguments()[allocator_index]->location(),
                             "owned array allocator handle must be an integer");
      }
    }
    const Type element_type = resolve_aggregate_type(call.generic_argument());
    if (contains_array_view(element_type)) {
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "owned arrays cannot contain borrowed array views");
      return Type::error();
    }
    // `owned_array<T>` carries no intrinsic element count, so CDMM bulk release
    // frees only the backing buffer block and leaves element teardown to the
    // owning container's `Drop` implementation via `drop.in_place<T>`. Borrowed
    // references and reference-counted fields still require per-element lifetime
    // or retain/release tracking and remain rejected here.
    if (contains_borrowed_field(element_type) ||
        contains_shared_pointer(element_type)) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "owned arrays cannot contain '" + element_type.to_string() +
              "': bulk release does not run reference-counted or borrowed field destruction yet");
      return Type::error();
    }
    return Type::owned_array_type(element_type);
  }
  if (call.callee() == "array.owned_release") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'array.owned_release' takes one owned array");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Symbol* owner = find_root_symbol(*call.arguments()[0], symbols_);
    if (type.is_valid() && !type.is_owned_array())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'array.owned_release' requires an owned array");
    if (!owner || owner->cleanup_callee != "array.owned_release")
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'array.owned_release' requires an owned array binding");
    else if (symbols_.has_live_borrow(owner->allocation_id)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "cannot release an array while an array view is live");
    } else if (!checking_deferred_cleanup_) {
      const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
      symbols_.mark_allocation_moved(owner->allocation_id);
    }
    return Type::void_type();
  }
  if (call.callee() == "mutex.create") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'mutex.create' takes no arguments");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    }
    return Type::pointer_type(Type::byte_type());
  }
  if (call.callee() == "mutex.lock" || call.callee() == "mutex.unlock" ||
      call.callee() == "mutex.destroy" || call.callee() == "mutex.try_lock" ||
      call.callee() == "mutex.lock_for" || call.callee() == "mutex.is_locked") {
    const bool lock_for = call.callee() == "mutex.lock_for";
    const size_t expected_args = lock_for ? 2 : 1;
    if (call.arguments().size() != expected_args) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes " +
                             (lock_for ? "a mutex handle and a timeout"
                                       : "one mutex handle"));
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return call.callee() == "mutex.try_lock" ||
                     call.callee() == "mutex.is_locked"
                 ? Type::bool_type()
                 : Type::void_type();
    }
    const Type type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Symbol* mutex = find_root_symbol(*call.arguments()[0], symbols_);
    if (type.is_valid() && !type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "mutex operation requires a mutex handle");
    else if (call.callee() != "mutex.destroy" &&
             !has_cleanup_domain(*call.arguments()[0], symbols_,
                                 "mutex.destroy", true))
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "mutex operation requires a mutex resource or borrowed mutex handle");
    else if (call.callee() != "mutex.destroy" && !mutex)
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "mutex operations require a named owner or borrowed handle");
    if (lock_for) {
      const Type ms_t = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (ms_t.is_valid() && !ms_t.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "mutex.lock_for timeout must be an integer number of "
                           "milliseconds");
    }
    if (call.callee() == "mutex.destroy") {
      if (!mutex || mutex->cleanup_callee != "mutex.destroy") {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "mutex.destroy requires an owned mutex handle");
      } else if (mutex->borrowed) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "borrowed mutex handles cannot be destroyed");
      } else if (symbols_.has_live_borrow(mutex->allocation_id)) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "cannot destroy a mutex while a borrow is live");
      } else if (!checking_deferred_cleanup_) {
        const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
        symbols_.mark_allocation_moved(mutex->allocation_id);
      }
    }
    if (call.callee() == "mutex.try_lock" ||
        call.callee() == "mutex.lock_for" ||
        call.callee() == "mutex.is_locked")
      return Type::bool_type();
    return Type::void_type();
  }
  if (call.callee() == "socket.connect") {
    if (call.arguments().size() != 2)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'socket.connect' takes a host and port");
    if (!call.arguments().empty()) {
      const Type host = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (host.is_valid() && !host.is_string())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "socket.connect host must be a string");
    }
    if (call.arguments().size() > 1) {
      const Type port = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (port.is_valid() && !port.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "socket.connect port must be an integer");
    }
    return Type::pointer_type(Type::byte_type());
  }
  if (call.callee() == "socket.close") {
    if (call.arguments().size() != 1)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'socket.close' takes one socket handle");
    if (call.arguments().empty()) return Type::i32_type();
    const Type type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Symbol* socket = find_root_symbol(*call.arguments()[0], symbols_);
    if (type.is_valid() && !type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "socket.close requires a socket handle");
    else if (!socket || socket->cleanup_callee != "socket.close")
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "socket.close requires an owned socket resource");
    else if (socket->borrowed)
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "borrowed sockets cannot be closed");
    else if (symbols_.has_live_borrow(socket->allocation_id))
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "cannot close a socket while a borrow is live");
    else if (!checking_deferred_cleanup_) {
      const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
      symbols_.mark_allocation_moved(socket->allocation_id);
    }
    return Type::i32_type();
  }
  if (call.callee() == "socket.send") {
    if (call.arguments().size() != 2)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'socket.send' takes a socket handle and text");
    if (!call.arguments().empty()) {
      const Type handle = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (handle.is_valid() && !handle.is_pointer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "socket.send requires a socket handle");
      else if (!has_cleanup_domain(*call.arguments()[0], symbols_,
                                   "socket.close", true))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "socket.send requires a socket or borrowed socket handle");
      else if (!find_root_symbol(*call.arguments()[0], symbols_))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "socket operations require a named owner or borrowed handle");
    }
    if (call.arguments().size() > 1) {
      const Type text = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (text.is_valid() && !text.is_string())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "socket.send content must be a string");
    }
    return Type::i64_type();
  }
  if (call.callee() == "socket.receive") {
    if (call.arguments().size() != 3)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'socket.receive' takes a socket, destination, and capacity");
    if (!call.arguments().empty()) {
      const Type handle = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (handle.is_valid() && !handle.is_pointer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "socket.receive requires a socket handle");
      else if (!has_cleanup_domain(*call.arguments()[0], symbols_,
                                   "socket.close", true))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "socket.receive requires a socket or borrowed socket handle");
      else if (!find_root_symbol(*call.arguments()[0], symbols_))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "socket operations require a named owner or borrowed handle");
    }
    if (call.arguments().size() > 1) {
      const Expr& destination_expr = *call.arguments()[1];
      const Type destination = check_expression(
          const_cast<Expr&>(destination_expr));
      if (destination.is_valid() && !destination.is_pointer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "socket.receive destination must be a pointer");
      const Symbol* destination_symbol =
          find_root_symbol(destination_expr, symbols_);
      std::string destination_cleanup;
      if (destination_symbol) {
        destination_cleanup = destination_symbol->cleanup_callee;
        if (destination_symbol->borrowed && !destination_symbol->mutable_borrow)
          diagnostics_.error(diag::kTypeMismatch, destination_expr.location(),
                             "socket.receive destination requires a mutable borrow");
        else if (!destination_symbol->borrowed &&
                 !destination_symbol->is_mutable())
          diagnostics_.error(diag::kImmutableAssignment,
                             destination_expr.location(),
                             "socket.receive destination must be mutable");
      } else if (destination_expr.kind() == Expr::Kind::Call) {
        destination_cleanup = cleanup_for_owner_producer(
            static_cast<const CallExpr&>(destination_expr).callee());
      }
      if (!destination_cleanup.empty() &&
          !is_plain_memory_cleanup(destination_cleanup) &&
          destination_cleanup != "memory.secure_release")
        diagnostics_.error(diag::kTypeMismatch, destination_expr.location(),
                           "socket.receive destination cannot be an opaque resource handle");
    }
    if (call.arguments().size() > 2) {
      const Type capacity = check_expression(const_cast<Expr&>(*call.arguments()[2]));
      if (capacity.is_valid() && !capacity.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[2]->location(),
                           "socket.receive capacity must be an integer");
    }
    return Type::i64_type();
  }

  unordered_set<string> active_structs;
  unordered_set<string> active_aliases;
  function<Type(Type)> resolve_generic_type = [&](Type type) -> Type {
    // Front door for type resolution, under the same three budgets as the
    // instantiation doors. Nesting is read on the type itself, the synchronous
    // chain counts this lambda's own recursion, and the per-template counter is
    // consulted before expanding a template (it is raised only by the
    // instantiation front doors this lambda delegates to).
    if (type_nesting_depth(type) > 32) {
      if (reported_unbounded_templates_.insert("resolve_generic_type").second) {
        diagnostics_.error(
            diag::kGenericInstantiationUnbounded, call.location(),
            "a type nests more than 32 levels deep while being resolved; the "
            "instantiation does not converge");
      }
      return Type::error();
    }
    if (instantiation_depth_ > 32) {
      if (reported_unbounded_templates_.insert("resolve_generic_type").second) {
        diagnostics_.error(
            diag::kGenericInstantiationUnbounded, call.location(),
            "resolving a type recursed more than 32 synchronous levels deep; "
            "the instantiation does not converge");
      }
      return Type::error();
    }
    const string& template_name =
        type.has_type_arguments() ? type.generic_base_name() : type.struct_name();
    if (!template_name.empty()) {
      const auto count = template_instantiation_counts_.find(template_name);
      if (count != template_instantiation_counts_.end() &&
          count->second > 128) {
        if (reported_unbounded_templates_.insert("resolve_generic_type").second) {
          diagnostics_.error(
              diag::kGenericInstantiationUnbounded, call.location(),
              "template '" + template_name +
                  "' is past its instantiation budget; the instantiation does "
                  "not converge");
        }
        return Type::error();
      }
    }
    SynchronousInstantiationGuard resolve_guard(instantiation_depth_);
    if (type.has_type_arguments() || type.is_adt())
      return resolve_aggregate_type(move(type));
    if (type.is_array())
      return Type::array_type(resolve_generic_type(type.element_type()), type.array_length());
    if (type.is_dynamic_array())
      return Type::dynamic_array_type(resolve_generic_type(type.element_type()));
    if (type.is_owned_array())
      return Type::owned_array_type(resolve_generic_type(type.element_type()));
    if (type.is_pointer()) {
      const Type element = resolve_generic_type(type.element_type());
      return type.is_readonly_reference()
                 ? Type::readonly_reference_type(element)
                 : Type::pointer_type(element);
    }
    if (type.is_managed_pointer())
      return Type::managed_pointer_type(resolve_generic_type(type.element_type()));
    if (!type.is_struct() || !type.struct_fields().empty() ||
        active_structs.contains(type.struct_name())) return type;
    if (const TypeAliasInfo* alias = find_type_alias(type.struct_name())) {
      if (alias->is_generic()) {
        diagnostics_.error(diag::kTypeMismatch, call.location(),
                           "generic type alias '" + alias->name +
                               "' requires type arguments");
        return Type::error();
      }
      // `type A = A;` and `type A = B; type B = A;` name each other forever. The
      // alias being expanded stays on the stack until its target resolves, so a
      // second sighting of the same name is a cycle, not another level.
      if (!active_aliases.insert(type.struct_name()).second) {
        diagnostics_.error(diag::kTypeMismatch, call.location(),
                           "type alias '" + type.struct_name() +
                               "' refers to itself through its target");
        return Type::error();
      }
      const string saved_module = current_module_;
      if (!alias->module_name.empty()) current_module_ = alias->module_name;
      Type resolved_alias = resolve_generic_type(alias->target);
      current_module_ = saved_module;
      active_aliases.erase(type.struct_name());
      return resolved_alias;
    }
    const StructInfo* info = find_struct(type.struct_name());
    if (!info) {
      diagnostics_.error(diag::kUndefinedName, call.location(),
                         "undefined allocated type '" + type.struct_name() + "'");
      return Type::error();
    }
    active_structs.insert(type.struct_name());
    vector<pair<string, Type>> fields;
    fields.reserve(info->fields.size());
    const string saved_module = current_module_;
    if (!info->module_name.empty()) current_module_ = info->module_name;
    for (const Parameter& field : info->fields)
      fields.emplace_back(field.name, resolve_generic_type(field.type));
    current_module_ = saved_module;
    active_structs.erase(type.struct_name());
    return Type::struct_type(canonical_struct_name(*info), move(fields), {}, {}, info->repr_c);
  };

  // Builtin 'print'
  if (call.callee() == kPrintBuiltin) {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'print' takes exactly one argument, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments()) {
        check_expression(const_cast<Expr&>(*argument));
      }
      return Type::void_type();
    }
    const Type argument_type =
        check_expression(const_cast<Expr&>(*call.arguments().front()));
    if (argument_type.is_valid()) {
      if (!argument_type.is_numeric() && !argument_type.is_bool() &&
          !argument_type.is_char() && !argument_type.is_string() &&
          !argument_type.is_pointer()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments().front()->location(),
                           "'print' requires a scalar or string argument, not '" +
                               argument_type.to_string() + "'");
      }
    }
    return Type::void_type();
  }

  // Builtin 'input'
  if (call.callee() == "input") {
    if (call.arguments().size() > 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'input' takes at most one argument, but " +
                             to_string(call.arguments().size()) + " were given");
    }
    if (call.arguments().size() == 1) {
      const Type prompt_type = check_expression(const_cast<Expr&>(*call.arguments().front()));
      if (prompt_type.is_valid() && !prompt_type.is_string()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments().front()->location(),
                           "'input' prompt must be a 'string', not '" + prompt_type.to_string() + "'");
      }
    }
    return Type::owned_string_type();
  }

  // Builtin 'length'
  if (call.callee() == "length") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'length' takes exactly one argument, but " +
                             to_string(call.arguments().size()) + " were given");
      return Type::int_type();
    }
    const Type arg_type = check_expression(const_cast<Expr&>(*call.arguments().front()));
    if (arg_type.is_valid() && !arg_type.is_string() && !arg_type.is_array() &&
        !arg_type.is_dynamic_array() && !arg_type.is_owned_array()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments().front()->location(),
                         "'length' requires a string or array argument, not '" + arg_type.to_string() + "'");
    }
    return Type::int_type();
  }

  // Text building and parsing. `string` is a type keyword, so these reach the
  // checker through the qualified-call form (`string.from_int(42)`) rather than
  // through the members of a value. Every producer returns an owned buffer; the
  // parsers are total and answer 0 for text that holds no number.
  if (call.callee() == "string.from_int" || call.callee() == "string.from_float") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes exactly one value to format");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    const Type value_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (value_type.is_valid() && !value_type.is_numeric() &&
        !value_type.is_char()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' requires a numeric value, not '" +
                             value_type.to_string() + "'");
    }
    return Type::owned_string_type();
  }
  if (call.callee() == "string.to_int" || call.callee() == "string.to_float") {
    const Type parsed_type = call.callee() == "string.to_int"
                                 ? Type::int_type()
                                 : Type::f64_type();
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes exactly one string to parse");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return parsed_type;
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (text_type.is_valid() && !text_type.is_string()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' requires a string, not '" +
                             text_type.to_string() + "'");
    }
    return parsed_type;
  }
  if (call.callee() == "string.slice") {
    if (call.arguments().size() != 3) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.slice' takes a string and the start and end offsets");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type start_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    const Type end_type = check_expression(const_cast<Expr&>(*call.arguments()[2]));
    if (text_type.is_valid() && !text_type.is_string()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string.slice' requires a string, not '" +
                             text_type.to_string() + "'");
    }
    if (start_type.is_valid() && !start_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'string.slice' start offset must be an integer");
    if (end_type.is_valid() && !end_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[2]->location(),
                         "'string.slice' end offset must be an integer");
    return Type::owned_string_type();
  }

  // Text search. `find` answers a byte index and -1 for "absent"; `contains` is
  // the same walk answered as a bool, so the two always agree, including about
  // the empty needle, which is found at byte 0 of every string.
  if (call.callee() == "string.contains" || call.callee() == "string.find") {
    const Type answer = call.callee() == "string.contains" ? Type::bool_type()
                                                           : Type::int_type();
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() +
                             "' takes the text and the text to search for, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return answer;
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type needle_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (text_type.is_valid() && !text_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' requires a string to search, not '" +
                             text_type.to_string() + "'");
    if (needle_type.is_valid() && !needle_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'" + call.callee() + "' requires a string to search for, not '" +
                             needle_type.to_string() + "'");
    return answer;
  }
  // Case folding, affixes and replacement return owned buffers; the splitter
  // answers how many parts the text has and produces each part as a copy; code
  // point iteration decodes the UTF-8 scalar values.
  if (call.callee() == "text.lower" || call.callee() == "text.upper" ||
      call.callee() == "text.replace") {
    const bool is_replace = call.callee() == "text.replace";
    const size_t expected = is_replace ? 3 : 1;
    if (call.arguments().size() != expected) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes " +
                             to_string(expected) + " string argument" +
                             (expected == 1 ? "" : "s") + ", but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_string())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "'" + call.callee() + "' requires a string, not '" +
                               type.to_string() + "'");
    }
    return Type::owned_string_type();
  }
  if (call.callee() == "text.starts_with" ||
      call.callee() == "text.ends_with") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes the text and the affix, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::bool_type();
    }
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_string())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "'" + call.callee() + "' requires a string, not '" +
                               type.to_string() + "'");
    }
    return Type::bool_type();
  }
  if (call.callee() == "text.element") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'text.element' takes the list and the element index");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::string_type();
    }
    const Type list_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type index_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (list_type.is_valid() && !list_type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'text.element' requires the address of a string list");
    if (index_type.is_valid() && !index_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'text.element' index must be an integer");
    return Type::string_type();
  }
  if (call.callee() == "text.join_list") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'text.join_list' takes the list and the separator");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    const Type list_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type separator_type =
        check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (list_type.is_valid() && !list_type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'text.join_list' requires the address of a string list");
    if (separator_type.is_valid() && !separator_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'text.join_list' separator must be a string");
    return Type::owned_string_type();
  }
  if (call.callee() == "text.split_count") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.split_count' takes the text and the delimiter");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_string())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "'string.split_count' requires a string, not '" +
                               type.to_string() + "'");
    }
    return Type::int_type();
  }
  if (call.callee() == "text.split_at") {
    if (call.arguments().size() != 3) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.split_at' takes the text, the delimiter and the "
                         "part index");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type delimiter_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    const Type index_type = check_expression(const_cast<Expr&>(*call.arguments()[2]));
    if (text_type.is_valid() && !text_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string.split_at' requires a string, not '" +
                             text_type.to_string() + "'");
    if (delimiter_type.is_valid() && !delimiter_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'string.split_at' delimiter must be a string");
    if (index_type.is_valid() && !index_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[2]->location(),
                         "'string.split_at' part index must be an integer");
    return Type::owned_string_type();
  }
  if (call.callee() == "text.code_point_count") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.code_point_count' takes exactly one string");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (text_type.is_valid() && !text_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string.code_point_count' requires a string, not '" +
                             text_type.to_string() + "'");
    return Type::int_type();
  }
  if (call.callee() == "text.code_point_at") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.code_point_at' takes the text and the code point "
                         "index");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type index_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (text_type.is_valid() && !text_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string.code_point_at' requires a string, not '" +
                             text_type.to_string() + "'");
    if (index_type.is_valid() && !index_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'string.code_point_at' index must be an integer");
    return Type::int_type();
  }

  if (call.callee() == "string.trim") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string.trim' takes exactly one string, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (text_type.is_valid() && !text_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string.trim' requires a string, not '" +
                             text_type.to_string() + "'");
    return Type::owned_string_type();
  }

  // A text builder is an opaque runtime handle the language holds as `byte*`,
  // the same representation `mutex.create` uses, so it needs no new type kind.
  // Appending grows the buffer geometrically and the final build copies once,
  // which is what keeps a loop that assembles a long string linear instead of
  // quadratic in the number of pieces.
  if (call.callee() == "string_builder.new") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string_builder.new' takes no arguments, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    }
    return Type::pointer_type(Type::byte_type());
  }
  if (call.callee() == "string_builder.append") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'string_builder.append' takes a builder and the text to append");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type handle_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type piece_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (handle_type.is_valid() && !handle_type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'string_builder.append' requires a builder handle, not '" +
                             handle_type.to_string() + "'");
    if (piece_type.is_valid() && !piece_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'string_builder.append' requires a string to append, not '" +
                             piece_type.to_string() + "'");
    return Type::void_type();
  }
  if (call.callee() == "string_builder.build" || call.callee() == "string_builder.free") {
    const Type answer = call.callee() == "string_builder.build"
                            ? Type::owned_string_type()
                            : Type::void_type();
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes exactly one builder handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return answer;
    }
    const Type handle_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (handle_type.is_valid() && !handle_type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' requires a builder handle, not '" +
                             handle_type.to_string() + "'");
    return answer;
  }

  // An environment variable. The CRT owns the bytes and keeps them for the life
  // of the process, so the answer is borrowed: nothing in the language releases
  // it and a value read here stays valid wherever it is passed.
  if (call.callee() == "env.variable" ||
      (call.callee() == "env.get" && find_function("env.get") == nullptr)) {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes exactly one variable name, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::string_type();
    }
    const Type name_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (name_type.is_valid() && !name_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' requires the variable name as a string, not '" +
                             name_type.to_string() + "'");
    return Type::string_type();
  }

  // Presence probe for an environment variable: distinguishes an unset variable
  // from one explicitly set to an empty string.
  if (call.callee() == "env.has" && find_function("env.has") == nullptr) {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'env.has' takes exactly one variable name, but " +
                             to_string(call.arguments().size()) + " were given");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::bool_type();
    }
    const Type name_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (name_type.is_valid() && !name_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'env.has' requires the variable name as a string, not '" +
                             name_type.to_string() + "'");
    return Type::bool_type();
  }

  // The process arguments, as a view over the table the runtime built at startup.
  // A view rather than an array because the storage belongs to the process: the
  // caller borrows it, so reading the arguments never moves them and a program can
  // ask as often as it likes. When `import env;` is present, `env.args()` resolves
  // to `lib/std/env.nrqba` which copies `env.argument_table()` into `List<string_owned>`.
  if (call.callee() == "env.argument_table" ||
      (call.callee() == "env.args" && find_function("env.args") == nullptr)) {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes no arguments");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    }
    return Type::array_view_type(Type::string_type());
  }

  // Namespaced GC API from Phase 6.5. Statistics are a value with named
  // fields so callers can inspect individual counters without runtime casts.
  if (call.callee() == "gc.enable" || call.callee() == "gc.disable" ||
      call.callee() == "gc.collect") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes no arguments, but " +
                             to_string(call.arguments().size()) + " were given");
    }
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    return Type::void_type();
  }
  if (call.callee() == "gc.set_threshold") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'gc.set_threshold' takes exactly one integer argument");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type threshold = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (threshold.is_valid() && !threshold.is_integer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'gc.set_threshold' requires an integer byte count");
    }
    return Type::void_type();
  }
  if (call.callee() == "gc.get_statistics") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'gc.get_statistics' takes no arguments");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    }
    return Type::struct_type("GcStatistics", {
        {"allocated_bytes", Type::u64_type()},
        {"collected_bytes", Type::u64_type()},
        {"collections", Type::u64_type()},
        {"live_objects", Type::u64_type()}});
  }
  if (call.callee() == "gc.is_enabled") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'gc.is_enabled' takes no arguments");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    }
    return Type::bool_type();
  }
  if (call.callee() == "memory.secure_allocate" && call.has_generic_argument()) {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.secure_allocate<T>' takes one byte-count argument");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    } else {
      const Type size = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (size.is_valid() && !size.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "secure allocation size must be an integer");
    }
    const Type payload_type =
        resolve_aggregate_type(resolve_generic_type(call.generic_argument()));
    if (requires_deterministic_cleanup(payload_type)) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "secure allocations cannot contain '" + payload_type.to_string() +
              "': secure release frees the storage without running field destruction");
      return Type::error();
    }
    if (contains_managed_reference(payload_type)) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "secure allocations cannot contain a managed field in '" +
              payload_type.to_string() +
              "': secure release has no rooted managed-reference contract");
      return Type::error();
    }
    return Type::pointer_type(payload_type);
  }
  if ((call.callee() == "memory.mapped_read" ||
       call.callee() == "memory.mapped_write") && call.has_generic_argument()) {
    const bool write = call.callee() == "memory.mapped_write";
    const size_t expected = write ? 3 : 2;
    if (call.arguments().size() != expected)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "<T>' takes a mapping, byte offset" +
                             (write ? ", and value" : ""));
    for (size_t index = 0; index < call.arguments().size(); ++index) {
      const Type type = check_expression(const_cast<Expr&>(*call.arguments()[index]));
      if (index == 0 && type.is_valid() && !type.is_pointer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[index]->location(),
                           "mapped access requires a mapping pointer");
      if (index == 0 && type.is_valid() && type.is_pointer() &&
          !has_cleanup_domain(*call.arguments()[index], symbols_,
                              "memory.unmap_file", true))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[index]->location(),
                           "mapped access requires a mapping handle");
      else if (index == 0 && type.is_valid() && type.is_pointer() &&
               !find_root_symbol(*call.arguments()[index], symbols_))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[index]->location(),
                           "mapped access requires a named owner or borrowed handle");
      if (index == 1 && type.is_valid() && !type.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[index]->location(),
                           "mapped access offset must be an integer");
      if (write && index == 2 && type.is_valid() &&
          type != resolve_generic_type(call.generic_argument()))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[index]->location(),
                           "mapped write value must match its type argument");
    }
    return write ? Type::void_type() : resolve_generic_type(call.generic_argument());
  }

  if (call.callee() == "memory.profiler.start" ||
      call.callee() == "memory.profiler.stop") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes no arguments");
    return Type::void_type();
  }
  if (call.callee() == "memory.profiler.capture") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.profiler.capture' takes no arguments");
    // Field order matches `NrqMemoryProfile` in the runtime allocator header;
    // the generated code loads the whole report as one aggregate.
    return Type::struct_type("MemoryProfile", {
        {"current_bytes", Type::u64_type()}, {"total_bytes", Type::u64_type()},
        {"peak_bytes", Type::u64_type()}, {"allocations", Type::u64_type()},
        {"deallocations", Type::u64_type()},
        {"gc_allocated_bytes", Type::u64_type()},
        {"gc_collected_bytes", Type::u64_type()},
        {"gc_collections", Type::u64_type()},
        {"gc_live_objects", Type::u64_type()},
        {"free_bytes", Type::u64_type()},
        {"fragmentation_bytes", Type::u64_type()},
        {"largest_free_block", Type::u64_type()},
        {"largest_allocation", Type::u64_type()},
        {"allocations_le_64", Type::u64_type()},
        {"allocations_le_256", Type::u64_type()},
        {"allocations_le_1024", Type::u64_type()},
        {"allocations_le_4096", Type::u64_type()},
        {"allocations_le_65536", Type::u64_type()},
        {"allocations_gt_65536", Type::u64_type()},
        {"general_bytes", Type::u64_type()},
        {"pool_bytes", Type::u64_type()},
        {"arena_bytes", Type::u64_type()},
        {"stack_bytes", Type::u64_type()},
        {"slab_bytes", Type::u64_type()},
        {"buddy_bytes", Type::u64_type()},
        {"free_list_bytes", Type::u64_type()},
        {"tlsf_bytes", Type::u64_type()},
        {"custom_bytes", Type::u64_type()}});
  }
  if (call.callee() == "memory.used_bytes" ||
      call.callee() == "memory.total_bytes" ||
      call.callee() == "memory.device_memory_total_bytes" ||
      call.callee() == "memory.device_memory_used_bytes") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes no arguments");
    return Type::u64_type();
  }
  if (call.callee() == "memory.pin_count" ||
      call.callee() == "memory.pin_violations") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes no arguments");
    return Type::u64_type();
  }
  if (call.callee() == "memory.available_bytes") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.available_bytes' takes no arguments");
    return Type::u64_type();
  }
  if (call.callee() == "memory.runtime_version") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.runtime_version' takes no arguments");
    return Type::string_type();
  }
  if (call.callee() == "memory.cpu_count") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.cpu_count' takes no arguments");
    return Type::i32_type();
  }
  if (call.callee() == "memory.cpu_features") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.cpu_features' takes no arguments");
    return Type::u64_type();
  }
  if (call.callee() == "memory.thread_count") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.thread_count' takes no arguments");
    return Type::u32_type();
  }
  if (call.callee() == "memory.allocator_kind") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.allocator_kind' takes one allocator handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    } else {
      const Type handle = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (handle.is_valid() && !handle.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "allocator handle must be an integer");
    }
    return Type::i32_type();
  }
  if (call.callee() == "memory.start_ref_count" ||
      call.callee() == "memory.stop_ref_count") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes no arguments");
    return Type::void_type();
  }
  if (call.callee() == "memory.get_ref_count") {
    if (call.arguments().size() != 1)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.get_ref_count' takes one managed pointer");
    if (call.arguments().empty()) return Type::i64_type();
    const Type type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (type.is_valid() && !type.is_managed_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "reference diagnostics require a managed pointer");
    return Type::i64_type();
  }

  if (call.callee() == "memory.secure_zero") {
    if (call.arguments().size() != 2)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.secure_zero' takes a pointer and byte count");
    for (size_t index = 0; index < call.arguments().size(); ++index) {
      const Type type = check_expression(const_cast<Expr&>(*call.arguments()[index]));
      if (index == 0 && type.is_valid() && !type.is_pointer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[index]->location(),
                           "secure zero requires a pointer");
      if (index == 1 && type.is_valid() && !type.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[index]->location(),
                           "secure zero byte count must be an integer");
    }
    return Type::void_type();
  }
  if (call.callee() == "memory.secure_release" ||
      call.callee() == "memory.unmap_file" ||
      call.callee() == "memory.unpin") {
    if (call.arguments().size() != 1)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one pointer");
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      const bool unpin = call.callee() == "memory.unpin";
      if (type.is_valid() &&
          (unpin ? !type.is_managed_pointer()
                 : !type.is_pointer()))
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           unpin ? "memory.unpin requires a managed pointer"
                                 : "argument must be an explicitly allocated pointer");
    }
    if (!checking_deferred_cleanup_ &&
        (call.callee() == "memory.secure_release" ||
         call.callee() == "memory.unmap_file") && !call.arguments().empty()) {
      const Symbol* pointer_symbol = find_root_symbol(*call.arguments()[0], symbols_);
      if (pointer_symbol && pointer_symbol->borrowed)
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "borrowed pointers cannot be released or unmapped");
      else if (pointer_symbol &&
               symbols_.has_live_borrow(pointer_symbol->allocation_id))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "cannot release a resource while a borrow is live");
      else if (call.callee() == "memory.unmap_file" &&
               !has_cleanup_domain(*call.arguments()[0], symbols_,
                                   "memory.unmap_file"))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "memory.unmap_file requires a mapped file resource");
      else if (call.callee() == "memory.secure_release" &&
               !has_cleanup_domain(*call.arguments()[0], symbols_,
                                   "memory.secure_release") &&
               !has_cleanup_domain(*call.arguments()[0], symbols_,
                                   "memory.deallocate"))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "secure release cannot destroy a different resource type");
      else if (pointer_symbol && pointer_symbol->type.is_pointer()) {
        const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
        symbols_.mark_allocation_moved(pointer_symbol->allocation_id);
      }
    }
    return call.callee() == "memory.unmap_file" ? Type::i32_type()
                                                  : Type::void_type();
  }
  if (call.callee() == "memory.map_file") {
    if (call.arguments().size() != 2)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.map_file' takes a path and writable flag");
    if (!call.arguments().empty()) {
      const Type path = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (path.is_valid() && !path.is_string())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "mapping path must be a string");
    }
    if (call.arguments().size() > 1) {
      const Type writable = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (writable.is_valid() && !writable.is_bool())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "mapping writable flag must be bool");
    }
    return Type::pointer_type(Type::u8_type());
  }
  if (call.callee() == "memory.mapping_size") {
    if (call.arguments().size() != 1)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.mapping_size' takes one mapped pointer");
    for (const ExprPtr& argument : call.arguments()) {
      check_expression(const_cast<Expr&>(*argument));
      if (!has_cleanup_domain(*argument, symbols_, "memory.unmap_file", true))
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "memory.mapping_size requires a mapping or borrowed mapping handle");
      else if (!find_root_symbol(*argument, symbols_))
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "mapping queries require a named owner or borrowed handle");
    }
    return Type::u64_type();
  }
  if (call.callee() == "memory.pin") {
    if (call.arguments().size() != 1)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.pin' takes one managed pointer");
    if (call.arguments().empty()) return Type::pointer_type(Type::void_type());
    const Type pointer = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (pointer.is_valid() && !pointer.is_managed_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "memory.pin requires a managed pointer");
    return pointer;
  }

  // Scoped arena/pool creation. These are the tracked strategy constructors;
  // the raw `memory.arena_allocator`/`memory.pool_allocator` handles remain
  // untracked allocator resources with their existing explicit reset contract.
  if (call.callee() == "memory.arena" || call.callee() == "memory.pool") {
    if (call.arguments().size() != 1)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one capacity argument");
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_integer())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "arena/pool capacity must be an integer");
    }
    call.set_arena_id(next_arena_id_++);
    call.set_arena_kind(call.callee() == "memory.pool" ? 2 : 1);
    return Type::u64_type();
  }
  if (call.callee() == "memory.arena_reset" ||
      call.callee() == "memory.arena_destroy" ||
      call.callee() == "memory.pool_reset" ||
      call.callee() == "memory.pool_destroy") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one arena or pool handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::i32_type();
    }
    check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Symbol* handle = find_root_symbol(*call.arguments()[0], symbols_);
    const bool destroying = call.callee().find("destroy") != std::string::npos;
    const bool pool = call.callee().find("pool") != std::string::npos;
    if (!handle || handle->arena_kind != (pool ? 2 : 1)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' requires a live handled " +
                             (pool ? "pool" : "arena"));
    } else if (handle->moved) {
      diagnostics_.error(diag::kUseAfterFree, call.arguments()[0]->location(),
                         "" + std::string(pool ? "pool" : "arena") +
                             " handle is already destroyed");
    } else if (symbols_.has_live_arena_values(handle->arena_id)) {
      diagnostics_.error(
          diag::kTypeMismatch, call.arguments()[0]->location(),
          std::string(pool ? "pool" : "arena") +
              " cannot be reset or destroyed while allocated values or borrows are live");
    } else {
      symbols_.invalidate_arena(handle->arena_id);
      if (destroying) symbols_.mark_name_moved(handle->name);
    }
    return Type::i32_type();
  }
  if (call.callee() == "memory.pool_release") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.pool_release' takes one pooled pointer");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type pointer = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Symbol* source = find_root_symbol(*call.arguments()[0], symbols_);
    if (pointer.is_valid() && !pointer.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "pool release requires a pointer");
    if (!source || !source->arena_bound || source->arena_kind != 2)
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "pool release requires a value allocated from a tracked pool");
    else if (source->moved)
      diagnostics_.error(diag::kUseAfterFree, call.arguments()[0]->location(),
                         "pool slot was already released");
    else if (symbols_.has_live_borrow(source->allocation_id))
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "cannot release a pool slot while a borrow is live");
    else {
      // A pool release is a consuming operation, but the value is arena-bound,
      // not individually owned: lowering calls the allocator directly and no
      // TIR Move (whose source must be Owned/Shared) is emitted.
      symbols_.mark_allocation_moved(source->allocation_id);
    }
    return Type::void_type();
  }

  // Explicit allocator handles are represented as opaque u64 values in the
  // source language; the runtime validates each handle before using it.
  const unordered_map<string, bool> allocator_constructors = {
      {"memory.general_allocator", false}, {"memory.pool_allocator", true},
      {"memory.arena_allocator", true}, {"memory.region", true},
      {"memory.stack_allocator", true},
      {"memory.slab_allocator", true}, {"memory.buddy_allocator", true},
      {"memory.free_list_allocator", true}, {"memory.tlsf_allocator", true}};
  if (auto allocator = allocator_constructors.find(call.callee());
      allocator != allocator_constructors.end()) {
    const size_t expected = allocator->second ? 1 : 0;
    if (call.arguments().size() != expected)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes " +
                             (expected ? "one capacity argument" : "no arguments"));
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (!type.is_integer())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "allocator capacity must be an integer");
    }
    return Type::u64_type();
  }
  if (call.callee() == "memory.get_allocator") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.get_allocator' takes no arguments");
    return Type::u64_type();
  }
  if (call.callee() == "memory.set_default_allocator") {
    if (call.arguments().size() != 1)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.set_default_allocator' takes one allocator handle");
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_integer())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "allocator handle must be an integer");
    }
    return Type::u64_type();
  }
  if (call.callee() == "memory.get_default_allocator") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.get_default_allocator' takes no arguments");
    return Type::u64_type();
  }
  if (call.callee() == "memory.use_allocator" ||
      call.callee() == "memory.reset_allocator" ||
      call.callee() == "memory.destroy_allocator") {
    if (call.arguments().size() != 1)
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one allocator handle");
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (!type.is_integer())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "allocator handle must be an integer");
    }
    return call.callee() == "memory.use_allocator" ? Type::u64_type()
                                                       : Type::i32_type();
  }

  // Builtin 'nrq_memory_allocate'
  if (call.callee() == "memory.reallocate" && call.has_generic_argument()) {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.reallocate<T>' takes a pointer and a new byte count");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::pointer_type(resolve_generic_type(call.generic_argument()));
    }
    const Type pointer_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (pointer_type.is_valid() && !pointer_type.is_pointer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'memory.reallocate<T>' requires an explicitly allocated pointer");
    }
    const Symbol* source = find_root_symbol(*call.arguments()[0], symbols_);
    if (source && source->borrowed) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "borrowed pointers cannot be resized");
    } else if (source && source->shared_allocation) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "shared allocations cannot be resized");
    } else if (source && source->manual_allocation) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "manual allocations cannot be resized; release and allocate a replacement");
    } else if (source && source->owns_allocation && !source->moved) {
      const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
      symbols_.mark_allocation_moved(source->allocation_id);
    }
    const Type size_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (size_type.is_valid() && !size_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'memory.reallocate<T>' requires an integer byte count");
    const Type payload_type =
        resolve_aggregate_type(resolve_generic_type(call.generic_argument()));
    if (requires_deterministic_cleanup(payload_type)) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "reallocated storage cannot contain '" + payload_type.to_string() +
              "': resizing frees the old storage without running field destruction");
      return Type::error();
    }
    return Type::pointer_type(payload_type);
  }

  if (call.callee() == "memory.shared_allocate" && call.has_generic_argument()) {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.shared_allocate<T>' takes one byte count");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    } else {
      const Type size_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (size_type.is_valid() && !size_type.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "shared allocation size must be an integer");
    }
    const Type payload_type =
        resolve_aggregate_type(resolve_generic_type(call.generic_argument()));
    // A shared allocation's final release is the one release of that storage, so
    // the fields it holds are destroyed there. The lowering registers one teardown
    // per destructible field with the runtime, and the last release runs them
    // before it frees the block - a shared payload may therefore carry anything a
    // stack local may.
    return Type::pointer_type(payload_type);
  }
  if (call.callee() == "memory.shared_retain") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.shared_retain' takes one shared pointer");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::error();
    }
    const Type type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Symbol* source = find_root_symbol(*call.arguments()[0], symbols_);
    if (type.is_valid() && !type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "shared retain requires a pointer");
    if (!source || !source->shared_allocation)
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "shared retain requires a shared allocation");
    return type;
  }
  if (call.callee() == "memory.shared_release" || call.callee() == "memory.shared_count") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' takes one shared pointer");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return call.callee() == "memory.shared_count" ? Type::u64_type()
                                                      : Type::void_type();
    }
    const Type type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Symbol* source = find_root_symbol(*call.arguments()[0], symbols_);
    if (type.is_valid() && !type.is_pointer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "shared operation requires a pointer");
    if (!source || !source->shared_allocation)
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "operation requires a shared allocation");
    if (call.callee() == "memory.shared_release" && !checking_deferred_cleanup_ &&
        source && source->shared_allocation) {
      if (symbols_.has_live_borrow(source->allocation_id))
        diagnostics_.error(
            diag::kTypeMismatch, call.arguments()[0]->location(),
            "cannot release a shared owner while a borrow of its storage is live");
      else {
        const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
        symbols_.mark_allocation_moved(source->allocation_id);
      }
    }
    return call.callee() == "memory.shared_count" ? Type::u64_type()
                                                    : Type::void_type();
  }

    const bool manual_allocation_call = call.callee() == "memory.manual_allocate";
  const std::string allocation_spelling = manual_allocation_call
      ? "memory.manual_allocate<T>" : "memory.allocate<T>";
  if ((call.callee() == "memory.allocate" || manual_allocation_call) &&
      call.has_generic_argument()) {
    if (call.arguments().size() != 1 && call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + allocation_spelling +
                             "' takes a byte count and optional allocator handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::pointer_type(resolve_generic_type(call.generic_argument()));
    }
    const Type size_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (size_type.is_valid() && !size_type.is_integer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + allocation_spelling +
                             "' requires an integer byte count");
    }
    if (call.arguments().size() == 2) {
      const Type allocator_type = check_expression(
          const_cast<Expr&>(*call.arguments()[1]));
      if (allocator_type.is_valid() && !allocator_type.is_integer())
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "allocator handle must be an integer");
      if (const Symbol* arena = find_root_symbol(*call.arguments()[1], symbols_)) {
        if (manual_allocation_call && arena->arena_kind != 0) {
          diagnostics_.error(
              diag::kTypeMismatch, call.arguments()[1]->location(),
              "manual allocation cannot use a tracked arena or pool; "
              "arena and pool storage is released in bulk");
        } else if (arena->arena_kind != 0 && !arena->moved) {
          call.set_arena_id(arena->arena_id);
          call.set_arena_kind(arena->arena_kind);
          call.set_ownership(ValueOwnership::ArenaBound);
        } else if (arena->arena_kind != 0 && arena->moved) {
          diagnostics_.error(diag::kUseAfterFree, call.arguments()[1]->location(),
                             "allocation from a destroyed arena or pool");
        }
      }
    }
    const Type payload_type =
        resolve_aggregate_type(resolve_generic_type(call.generic_argument()));
    // A payload made only of scalars and plain pointers holds nothing a release
    // has to walk, so a bulk zone can own it whole. A `shared` or `borrow` field is
    // a lifetime the type does not show, so it never qualifies.
    const bool arena_payload = arena_eligible_payload(payload_type) &&
                               !contains_qualified_field(payload_type);
    // A manual allocation has no teardown registry: its release frees the block
    // and nothing walks the fields, so it may not carry a managed field at all.
    // An arena or a pool records a teardown per managed field and runs them
    // before it reclaims the chunk, so the fields it can describe are allowed.
    // A payload whose type can close a cycle of owning edges has no deterministic
    // release that could describe it, so the collector is the strategy the shape
    // selects and the site is accepted for it. `--inspect-cdmm` names that reason.
    const bool cyclic_payload =
        is_structurally_cyclic(payload_type, struct_field_table_);
    // Non-manual explicit allocations back generic containers (such as List<T>,
    // HashMap<K, V>, and Set<T>) whose `Drop` implementations tear down valid
    // elements via `drop.in_place<T>` before the backing block is freed.
    // Borrowed references and views still cannot escape into heap buffers, and
    // manual allocations retain their strict restriction.
    const bool explicit_owning_buffer =
        !manual_allocation_call && !contains_borrowed_field(payload_type) &&
        !contains_array_view(payload_type);
    const bool payload_has_pointer_walk =
        aggregate_owns_pointer_fields(payload_type, struct_field_table_) ||
        (!manual_allocation_call && payload_type.is_adt() &&
         adt_owns_resources(payload_type));
    if (requires_deterministic_cleanup(payload_type) &&
        (manual_allocation_call || (!arena_payload && !explicit_owning_buffer)) &&
        !cyclic_payload && !payload_has_pointer_walk) {
      // An arena-eligible payload is one bulk release can reclaim whole: its
      // fields are plain data or pointers to more of the same, with no destructor
      // and no collector root. Releasing the block alone is then the whole answer,
      // because the chunk that owns every node is what frees them together. A
      // payload with a real destructor still needs a walk this release cannot run.
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          (manual_allocation_call ? "manual allocations" : "explicit allocations") +
              std::string(" cannot contain '") + payload_type.to_string() +
              "': deallocation frees the storage without running field destruction");
      return Type::error();
    }
    // Arena and pool reset/destroy free payload storage in bulk and have no
    // root-unregistration operation. A managed field registered by lowering
    // would therefore leave a typed root pointing into freed storage. Ordinary
    // allocation, shared allocation and explicit GC containers have a defined
    // root-release path; tracked arena/pool payloads do not.
    if (call.arena_kind() != 0 && contains_managed_reference(payload_type)) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "arena or pool allocations cannot contain managed references in '" +
              payload_type.to_string() +
              "': reset and destroy do not unregister GC roots");
      return Type::error();
    }
    return Type::pointer_type(payload_type);
  }

  if (call.callee() == "array.allocate" && call.has_generic_argument()) {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'array.allocate<T>' takes exactly one element-count argument");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::managed_pointer_type(resolve_generic_type(call.generic_argument()));
    }
    const Type count_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (count_type.is_valid() && !count_type.is_integer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'array.allocate<T>' requires an integer element count");
    }
    const Type element_type =
        resolve_aggregate_type(resolve_generic_type(call.generic_argument()));
    if (contains_array_view(element_type))
      diagnostics_.error(diag::kTypeMismatch, call.location(),
                         "borrowed array views cannot be stored in GC-managed arrays");
    else if (requires_deterministic_cleanup(element_type)) {
      diagnostics_.error(
          diag::kTypeMismatch, call.location(),
          "GC-managed arrays cannot contain '" + element_type.to_string() +
              "': collector storage has no finalizer for an owned, shared, or borrowed field");
      return Type::error();
    }
    return Type::managed_pointer_type(element_type);
  }

  if (call.callee() == "memory.manual_release") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.manual_release' takes exactly one pointer argument");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type pointer_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (pointer_type.is_valid() && !pointer_type.is_pointer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'memory.manual_release' requires a manual pointer");
    }
    const Symbol* pointer_symbol = find_root_symbol(*call.arguments()[0], symbols_);
    if (!pointer_symbol || !pointer_symbol->manual_allocation) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "manual release requires a memory.manual_allocate allocation");
    } else if (pointer_symbol->moved) {
      diagnostics_.error(diag::kUseAfterFree, call.arguments()[0]->location(),
                         "manual allocation was already released");
    } else if (symbols_.has_live_borrow(pointer_symbol->allocation_id)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "cannot release a manual owner while a borrow is live");
    } else if (!checking_deferred_cleanup_) {
      const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
      symbols_.mark_allocation_moved(pointer_symbol->allocation_id);
    }
    return Type::void_type();
  }

  if (call.callee() == "memory.deallocate") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.deallocate' takes exactly one pointer argument");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type pointer_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (pointer_type.is_valid() && !pointer_type.is_pointer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'memory.deallocate' requires an explicitly allocated pointer");
    }
    const Symbol* pointer_symbol = find_root_symbol(*call.arguments()[0], symbols_);
    if (pointer_symbol && pointer_symbol->manual_allocation) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "manual allocations must be released with memory.manual_release");
    } else if (pointer_symbol && pointer_symbol->shared_allocation) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "shared allocations must be released with memory.shared_release");
    } else if (pointer_symbol && pointer_symbol->borrowed) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "borrowed pointers cannot be deallocated");
    } else if (pointer_symbol &&
               symbols_.has_live_borrow(pointer_symbol->allocation_id)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "cannot deallocate an owner while a borrow is live");
    } else if (!has_cleanup_domain(*call.arguments()[0], symbols_,
                                   "memory.deallocate")) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "owned resource requires its specialized cleanup function");
    } else if (!checking_deferred_cleanup_ && pointer_symbol && pointer_symbol->type.is_pointer()) {
      const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
      symbols_.mark_allocation_moved(pointer_symbol->allocation_id);
    }
    return Type::void_type();
  }

  // Math builtins: sqrt, sin, cos, abs, floor, ceil, round, pow, min, max
  // (and math.<name>)
  string fn_name = call.callee();
  if (fn_name.rfind("math.", 0) == 0) fn_name = fn_name.substr(5);
  // A declaration of the same name is the stronger answer. `extern int function
  // abs(int)` names a C symbol, and a program that wrote it means that one - the
  // builtin spelling is `math.abs`. Without this the declaration was unreachable:
  // the bare name matched the builtin first and the call was typed as the
  // builtin's f64 while the declared ABI stayed integer.
  const bool shadowed_by_declaration = find_function(call.callee()) != nullptr;
  const bool two_operand_math =
      fn_name == "pow" || fn_name == "min" || fn_name == "max";
  if (!shadowed_by_declaration &&
      (fn_name == "sqrt" || fn_name == "sin" || fn_name == "cos" ||
       fn_name == "abs" || fn_name == "floor" || fn_name == "ceil" ||
       fn_name == "round" || two_operand_math)) {
    const size_t arity = two_operand_math ? 2 : 1;
    if (call.arguments().size() != arity) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "math function '" + call.callee() + "' takes exactly " +
                             to_string(arity) +
                             (arity == 1 ? " argument, but " : " arguments, but ") +
                             to_string(call.arguments().size()) + " were given");
      return Type::f64_type();
    }
    Type first_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (first_type.is_valid() && !first_type.is_numeric()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "math function '" + call.callee() + "' requires a numeric argument, not '" +
                             first_type.to_string() + "'");
    }
    Type second_type = first_type;
    if (arity == 2) {
      second_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (second_type.is_valid() && !second_type.is_numeric()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "math function '" + call.callee() +
                               "' requires a numeric argument, not '" +
                               second_type.to_string() + "'");
      }
    }
    // Integer absolute value is exact and needs no float round trip, so `abs`
    // keeps its argument's integer type. `min`/`max` do the same when both
    // operands share one integer type, which is what makes them usable on
    // counters and sizes; every other case is a float operation.
    const bool keeps_integer = fn_name == "abs" || fn_name == "min" || fn_name == "max";
    if (keeps_integer && first_type.is_valid() && first_type.is_integer() &&
        (arity == 1 || (second_type.is_valid() && second_type.is_integer() &&
                        second_type.to_string() == first_type.to_string())))
      return first_type;
    return Type::f64_type();
  }

  // The fallible file operations answer with a Win32 error code and let the
  // standard module wrap each one in a `Result`. No failure panics here.
  if (call.callee() == "fs.last_error") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.last_error' takes no arguments, but " +
                             to_string(call.arguments().size()) + " were given");
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    return Type::int_type();
  }
  if (call.callee() == "fs.remove" || call.callee() == "fs.mkdir") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' expects 1 argument (path: string)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (path_type.is_valid() && !path_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' path must be a 'string', not '" +
                             path_type.to_string() + "'");
    return Type::int_type();
  }
  if (call.callee() == "fs.rename" && find_function("fs.rename") == nullptr) {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.rename' expects 2 arguments (from: string, to: string)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_string())
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "'file.rename' paths must be 'string', not '" +
                               type.to_string() + "'");
    }
    return Type::int_type();
  }
  if (call.callee() == "fs.list_count") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.list_count' expects 1 argument (path: string)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (path_type.is_valid() && !path_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'file.list_count' path must be a 'string', not '" +
                             path_type.to_string() + "'");
    return Type::int_type();
  }
  if (call.callee() == "fs.list_name") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.list_name' expects 2 arguments (path: string, index: int)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::owned_string_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type index_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (path_type.is_valid() && !path_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'file.list_name' path must be a 'string', not '" +
                             path_type.to_string() + "'");
    if (index_type.is_valid() && !index_type.is_integer())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "'file.list_name' index must be an integer");
    return Type::owned_string_type();
  }
  if (call.callee() == "fs.size" || call.callee() == "fs.modified_time") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' expects 1 argument (path: string)");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::int_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (path_type.is_valid() && !path_type.is_string())
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' path must be a 'string', not '" +
                             path_type.to_string() + "'");
    return Type::int_type();
  }

  // File I/O builtins: file.read_text, file.write_text, file.append_text, file.exists
  if (call.callee() == "file.read_text") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.read_text' expects 1 argument (path: string), but " +
                             to_string(call.arguments().size()) + " were given");
      return Type::string_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (path_type.is_valid() && !path_type.is_string()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'file.read_text' path must be a 'string', not '" + path_type.to_string() + "'");
    }
    return Type::string_type();
  }

  if (call.callee() == "file.read_text_owned") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.read_text_owned' expects 1 argument (path: string), but " +
                             to_string(call.arguments().size()) + " were given");
      return Type::owned_string_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (path_type.is_valid() && !path_type.is_string()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'file.read_text_owned' path must be a 'string', not '" +
                             path_type.to_string() + "'");
    }
    return Type::owned_string_type();
  }

  // The compiler's generated frame teardown: it walks the value's managed fields
  // and releases each one. Lowering expands the walk, so only the value's type
  // decides what is released.
  if (call.callee() == "aggregate.owned_drop") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'aggregate.owned_drop' expects 1 argument (value), but " +
                             to_string(call.arguments().size()) + " were given");
      return Type::void_type();
    }
    check_expression(const_cast<Expr&>(*call.arguments()[0]));
    return Type::void_type();
  }

  if (call.callee() == "file.free_text") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.free_text' expects 1 argument (text), but " +
                             to_string(call.arguments().size()) + " were given");
      return Type::int_type();
    }
    const Type text_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Symbol* text_symbol = find_root_symbol(*call.arguments()[0], symbols_);
    // Only an owned buffer can be handed back. A borrowed `string` is released by
    // whoever owns it - a `file.read_text` result by the C library's own buffer,
    // an owned binding by its destructor - so releasing it here would either free
    // memory this program never allocated or free the same buffer twice. The
    // runtime used to reject it at the allocator boundary; the type is what knows,
    // so the rejection belongs here.
    if (text_type.is_valid() && !text_type.is_owned_string()) {
      diagnostics_.error(
          diag::kTypeMismatch, call.arguments()[0]->location(),
          "'file.free_text' releases a buffer this program owns, so it cannot take "
          "'" + text_type.to_string() + "': borrowed text is released by its owner");
    } else if (!checking_deferred_cleanup_ && text_symbol) {
      // The buffer is gone after this call. Saying so is what turns a second
      // release - the manual one followed by the scope's own destructor, or two
      // manual ones - into a compile error instead of a double free.
      const_cast<Expr&>(*call.arguments()[0]).set_transfers_ownership();
      symbols_.mark_allocation_moved(text_symbol->allocation_id);
    }
    return Type::int_type();
  }

  if (call.callee() == "file.text_live_count") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.text_live_count' takes no arguments");
    }
    return Type::int_type();
  }

  if (call.callee() == "file.write_text" || call.callee() == "file.append_text") {
    if (call.arguments().size() != 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' expects 2 arguments (path: string, content: string), but " +
                             to_string(call.arguments().size()) + " were given");
      return Type::int_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    const Type content_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
    if (path_type.is_valid() && !path_type.is_string()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "path must be a 'string', not '" + path_type.to_string() + "'");
    }
    if (content_type.is_valid() && !content_type.is_string()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                         "content must be a 'string', not '" + content_type.to_string() + "'");
    }
    return Type::int_type();
  }

  if (call.callee() == "file.exists") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'file.exists' expects 1 argument (path: string), but " +
                             to_string(call.arguments().size()) + " were given");
      return Type::bool_type();
    }
    const Type path_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (path_type.is_valid() && !path_type.is_string()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'file.exists' path must be a 'string', not '" + path_type.to_string() + "'");
    }
    return Type::bool_type();
  }

  if (call.callee() == "file.open") {
    if (call.arguments().size() != 2)
      diagnostics_.error(diag::kPrintArity, call.location(), "'file.open' expects path and writable flag");
    if (!call.arguments().empty()) {
      const Type path = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (path.is_valid() && !path.is_string()) diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(), "file.open path must be a string");
    }
    if (call.arguments().size() > 1) {
      const Type writable = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (writable.is_valid() && !writable.is_bool()) diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(), "file.open writable flag must be bool");
    }
    return Type::pointer_type(Type::u8_type());
  }
  if (call.callee() == "file.close") {
    if (call.arguments().size() != 1) diagnostics_.error(diag::kPrintArity, call.location(), "'file.close' expects one resource handle");
    for (const ExprPtr& argument : call.arguments()) {
      const Type type = check_expression(const_cast<Expr&>(*argument));
      if (type.is_valid() && !type.is_pointer()) diagnostics_.error(diag::kTypeMismatch, argument->location(), "file.close requires a file resource handle");
      else if (!has_cleanup_domain(*argument, symbols_, "file.close"))
        diagnostics_.error(diag::kTypeMismatch, argument->location(),
                           "file.close requires an owned file resource");
    }
    if (!checking_deferred_cleanup_ && !call.arguments().empty()) {
      const Symbol* resource = find_root_symbol(*call.arguments()[0], symbols_);
      if (resource && resource->borrowed)
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "borrowed file resources cannot be closed");
      else if (resource && symbols_.has_live_borrow(resource->allocation_id))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "cannot close a file while a borrow is live");
      else if (resource && resource->type.is_pointer())
        symbols_.mark_allocation_moved(resource->allocation_id);
    }
    return Type::i32_type();
  }
  if (call.callee() == "file.write") {
    if (call.arguments().size() != 2) diagnostics_.error(diag::kPrintArity, call.location(), "'file.write' expects a resource handle and string");
    if (!call.arguments().empty()) {
      const Type handle = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (handle.is_valid() && !handle.is_pointer()) diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(), "file.write requires a file resource handle");
      else if (!has_cleanup_domain(*call.arguments()[0], symbols_, "file.close", true))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "file.write requires a file resource or borrowed file handle");
      else if (!find_root_symbol(*call.arguments()[0], symbols_))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "file operations require a named owner or borrowed handle");
    }
    if (call.arguments().size() > 1) {
      const Type text = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (text.is_valid() && !text.is_string()) diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(), "file.write content must be a string");
    }
    return Type::i32_type();
  }
  if (call.callee() == "file.read") {
    if (call.arguments().size() != 3)
      diagnostics_.error(diag::kPrintArity, call.location(), "'file.read' expects a resource, destination pointer, and capacity");
    if (!call.arguments().empty()) {
      const Type handle = check_expression(const_cast<Expr&>(*call.arguments()[0]));
      if (handle.is_valid() && !handle.is_pointer()) diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(), "file.read requires a file resource handle");
      else if (!has_cleanup_domain(*call.arguments()[0], symbols_, "file.close", true))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "file.read requires a file resource or borrowed file handle");
      else if (!find_root_symbol(*call.arguments()[0], symbols_))
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                           "file operations require a named owner or borrowed handle");
    }
    if (call.arguments().size() > 1) {
      const Type destination = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (destination.is_valid() && !destination.is_pointer()) diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(), "file.read destination must be a pointer");
    }
    if (call.arguments().size() > 2) {
      const Type capacity = check_expression(const_cast<Expr&>(*call.arguments()[2]));
      if (capacity.is_valid() && !capacity.is_integer()) diagnostics_.error(diag::kTypeMismatch, call.arguments()[2]->location(), "file.read capacity must be an integer");
    }
    return Type::i64_type();
  }

  // Time & System builtins: time.now, system.exit
  if (call.callee() == "time.cycles") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'time.cycles' takes no arguments");
    return Type::u64_type();
  }
  if (call.callee() == "time.now") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'time.now' takes no arguments");
    }
    return Type::int_type();
  }
  if (call.callee() == "time.now_us") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'time.now_us' takes no arguments");
    }
    return Type::int_type();
  }
  if (call.callee() == "time.now_ns") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'time.now_ns' takes no arguments");
    }
    return Type::int_type();
  }

  // `panic(message)` ends the program with the message on stderr. It is typed as
  // void rather than as a distinct bottom type: the call is a statement terminator
  // by intent, and a void result is what lets it sit anywhere a statement can.
  if (call.callee() == "panic") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'panic' takes exactly one message");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type message_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (message_type.is_valid() && !message_type.is_string()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'panic' message must be a string, not '" +
                             message_type.to_string() + "'");
    }
    return Type::void_type();
  }

  // `assert(condition)` and `assert(condition, message)`: a false condition ends
  // the program with the message - or with no detail beyond the failure itself.
  if (call.callee() == "assert") {
    if (call.arguments().empty() || call.arguments().size() > 2) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'assert' takes a condition and an optional message");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::void_type();
    }
    const Type condition_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (condition_type.is_valid() && !condition_type.is_bool()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'assert' condition must be a bool, not '" +
                             condition_type.to_string() + "'");
    }
    if (call.arguments().size() == 2) {
      const Type message_type = check_expression(const_cast<Expr&>(*call.arguments()[1]));
      if (message_type.is_valid() && !message_type.is_string()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[1]->location(),
                           "'assert' message must be a string, not '" +
                               message_type.to_string() + "'");
      }
    }
    return Type::void_type();
  }

  // `unreachable()` marks a control-flow path that cannot be reached, lowering
  // directly to `llvm.unreachable`.
  if (call.callee() == "unreachable") {
    if (!call.arguments().empty()) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'unreachable' takes no arguments");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
    }
    return Type::void_type();
  }

  if (call.callee() == "system.exit" ||
      (call.callee() == "env.exit" && find_function("env.exit") == nullptr)) {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + call.callee() + "' expects 1 argument (code: int), but " +
                             to_string(call.arguments().size()) + " were given");
      return Type::void_type();
    }
    const Type code_type = check_expression(const_cast<Expr&>(*call.arguments()[0]));
    if (code_type.is_valid() && !code_type.is_integer()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[0]->location(),
                         "'" + call.callee() + "' exit code must be an integer, not '" + code_type.to_string() + "'");
    }
    return Type::void_type();
  }

  // Native concurrency runtime builtins. Every handle is an opaque pointer
  // returned by its create/spawn builtin; explicit destroy/join/detach retires
  // it, and runtime shutdown reclaims anything still live at process exit.
  if (call.callee().rfind("thread.", 0) == 0 ||
      call.callee().rfind("rwlock.", 0) == 0 ||
      call.callee().rfind("condvar.", 0) == 0 ||
      call.callee().rfind("sem.", 0) == 0 ||
      call.callee().rfind("barrier.", 0) == 0 ||
      call.callee().rfind("once.", 0) == 0 ||
      call.callee().rfind("future.", 0) == 0 ||
      call.callee().rfind("cancel.", 0) == 0 ||
      call.callee().rfind("group.", 0) == 0 ||
      call.callee().rfind("atomic.", 0) == 0 ||
      call.callee() == "task.set_priority" ||
      call.callee() == "task.priority" ||
      call.callee() == "task.set_current_priority") {
    const std::string& callee = call.callee();
    const Type handle_type = Type::pointer_type(Type::byte_type());
    auto arity_ok = [&](size_t expected) -> bool {
      if (call.arguments().size() == expected) return true;
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'" + callee + "' takes " + std::to_string(expected) +
                             " argument" + (expected == 1 ? "" : "s") +
                             ", found " +
                             std::to_string(call.arguments().size()));
      for (const ExprPtr& arg : call.arguments())
        check_expression(const_cast<Expr&>(*arg));
      return false;
    };
    auto check_handle = [&](size_t index, const char* what) -> Type {
      const Type type = check_expression(const_cast<Expr&>(*call.arguments()[index]));
      if (type.is_valid() && !type.is_pointer())
        diagnostics_.error(diag::kTypeMismatch,
                           call.arguments()[index]->location(),
                           "'" + callee + "' expects " + what + ", got '" +
                               type.to_string() + "'");
      return type;
    };
    auto check_task_handle = [&](size_t index) -> Type {
      const Type type = check_expression(const_cast<Expr&>(*call.arguments()[index]));
      if (type.is_valid() && !type.is_task() && !type.is_pointer())
        diagnostics_.error(diag::kTypeMismatch,
                           call.arguments()[index]->location(),
                           "'" + callee + "' expects a 'Task<T>' handle, got '" +
                               type.to_string() + "'");
      return type;
    };
    auto check_integer = [&](size_t index, const char* what) -> Type {
      const Type type = check_expression(const_cast<Expr&>(*call.arguments()[index]));
      if (type.is_valid() && !type.is_integer())
        diagnostics_.error(diag::kTypeMismatch,
                           call.arguments()[index]->location(),
                           "'" + callee + "' expects " + what + ", got '" +
                               type.to_string() + "'");
      return type;
    };
    auto degrade_callback = [&](size_t index, const Type& expected,
                                const char* what) {
      const ExprPtr& arg = call.arguments()[index];
      const Type actual = check_expression(const_cast<Expr&>(*arg));
      if (!actual.is_valid()) return;
      if (!actual.is_function() && !actual.is_c_function_pointer()) {
        diagnostics_.error(diag::kTypeMismatch, arg->location(),
                           "'" + callee + "' " + what +
                               " must be a capture-free function or C function "
                               "pointer, got '" + actual.to_string() + "'");
        return;
      }
      try_degrade_to_c_fn_ptr(const_cast<Expr&>(*arg), expected,
                              arg->location());
    };
    auto unknown_builtin = [&]() -> Type {
      diagnostics_.error(diag::kUndefinedName, call.location(),
                         "unknown builtin '" + callee + "'");
      for (const ExprPtr& arg : call.arguments())
        check_expression(const_cast<Expr&>(*arg));
      return Type::error();
    };

    if (callee.rfind("thread.", 0) == 0) {
      if (callee == "thread.spawn") {
        if (call.arguments().empty() || call.arguments().size() > 2) {
          diagnostics_.error(diag::kPrintArity, call.location(),
                             "'thread.spawn' takes one or two arguments");
          for (const ExprPtr& arg : call.arguments())
            check_expression(const_cast<Expr&>(*arg));
          return handle_type;
        }
        const Type entry_expected = call.arguments().size() == 1
            ? Type::pointer_type(Type::function_type({}, Type::void_type()))
            : Type::pointer_type(
                  Type::function_type({Type::int_type()}, Type::void_type()));
        degrade_callback(0, entry_expected, "entry");
        if (call.arguments().size() == 2) {
          const Type arg_t =
              check_expression(const_cast<Expr&>(*call.arguments()[1]));
          if (arg_t.is_valid() && !arg_t.is_integer() && !arg_t.is_pointer())
            diagnostics_.error(diag::kTypeMismatch,
                               call.arguments()[1]->location(),
                               "'thread.spawn' argument must be an integer or "
                               "pointer, got '" + arg_t.to_string() + "'");
        }
        return handle_type;
      }
      if (callee == "thread.join" || callee == "thread.detach") {
        if (!arity_ok(1)) return Type::void_type();
        check_handle(0, "a thread handle");
        return Type::void_type();
      }
      if (callee == "thread.is_finished") {
        if (!arity_ok(1)) return Type::bool_type();
        check_handle(0, "a thread handle");
        return Type::bool_type();
      }
      if (callee == "thread.id") {
        if (!arity_ok(1)) return Type::int_type();
        check_handle(0, "a thread handle");
        return Type::int_type();
      }
      if (callee == "thread.current_id" ||
          callee == "thread.hardware_concurrency" ||
          callee == "thread.live_count") {
        if (!arity_ok(0)) return Type::int_type();
        return Type::int_type();
      }
      if (callee == "thread.sleep_ms") {
        if (!arity_ok(1)) return Type::void_type();
        check_integer(0, "an integer millisecond duration");
        return Type::void_type();
      }
      if (callee == "thread.yield") {
        if (!arity_ok(0)) return Type::void_type();
        return Type::void_type();
      }
      return unknown_builtin();
    }

    if (callee.rfind("rwlock.", 0) == 0) {
      if (callee == "rwlock.create") {
        if (!arity_ok(0)) return handle_type;
        return handle_type;
      }
      if (callee == "rwlock.read_lock" || callee == "rwlock.read_unlock" ||
          callee == "rwlock.write_lock" || callee == "rwlock.write_unlock" ||
          callee == "rwlock.destroy") {
        if (!arity_ok(1)) return Type::void_type();
        check_handle(0, "a read-write lock handle");
        return Type::void_type();
      }
      if (callee == "rwlock.try_read_lock" ||
          callee == "rwlock.try_write_lock") {
        if (!arity_ok(1)) return Type::bool_type();
        check_handle(0, "a read-write lock handle");
        return Type::bool_type();
      }
      if (callee == "rwlock.read_lock_for" ||
          callee == "rwlock.write_lock_for") {
        if (!arity_ok(2)) return Type::bool_type();
        check_handle(0, "a read-write lock handle");
        check_integer(1, "an integer millisecond timeout");
        return Type::bool_type();
      }
      return unknown_builtin();
    }

    if (callee.rfind("condvar.", 0) == 0) {
      if (callee == "condvar.create") {
        if (!arity_ok(0)) return handle_type;
        return handle_type;
      }
      if (callee == "condvar.wait") {
        if (!arity_ok(2)) return Type::void_type();
        check_handle(0, "a condition variable handle");
        check_handle(1, "a mutex handle");
        return Type::void_type();
      }
      if (callee == "condvar.wait_for") {
        if (!arity_ok(3)) return Type::bool_type();
        check_handle(0, "a condition variable handle");
        check_handle(1, "a mutex handle");
        check_integer(2, "an integer millisecond timeout");
        return Type::bool_type();
      }
      if (callee == "condvar.notify_one" ||
          callee == "condvar.notify_all" || callee == "condvar.destroy") {
        if (!arity_ok(1)) return Type::void_type();
        check_handle(0, "a condition variable handle");
        return Type::void_type();
      }
      return unknown_builtin();
    }

    if (callee.rfind("sem.", 0) == 0) {
      if (callee == "sem.create") {
        if (!arity_ok(1)) return handle_type;
        check_integer(0, "an integer permit count");
        return handle_type;
      }
      if (callee == "sem.acquire" || callee == "sem.release" ||
          callee == "sem.destroy") {
        if (!arity_ok(1)) return Type::void_type();
        check_handle(0, "a semaphore handle");
        return Type::void_type();
      }
      if (callee == "sem.try_acquire") {
        if (!arity_ok(1)) return Type::bool_type();
        check_handle(0, "a semaphore handle");
        return Type::bool_type();
      }
      if (callee == "sem.acquire_for") {
        if (!arity_ok(2)) return Type::bool_type();
        check_handle(0, "a semaphore handle");
        check_integer(1, "an integer millisecond timeout");
        return Type::bool_type();
      }
      if (callee == "sem.count") {
        if (!arity_ok(1)) return Type::int_type();
        check_handle(0, "a semaphore handle");
        return Type::int_type();
      }
      return unknown_builtin();
    }

    if (callee.rfind("barrier.", 0) == 0) {
      if (callee == "barrier.create") {
        if (!arity_ok(1)) return handle_type;
        check_integer(0, "an integer party count");
        return handle_type;
      }
      if (callee == "barrier.wait") {
        if (!arity_ok(1)) return Type::bool_type();
        check_handle(0, "a barrier handle");
        return Type::bool_type();
      }
      if (callee == "barrier.parties") {
        if (!arity_ok(1)) return Type::int_type();
        check_handle(0, "a barrier handle");
        return Type::int_type();
      }
      if (callee == "barrier.destroy") {
        if (!arity_ok(1)) return Type::void_type();
        check_handle(0, "a barrier handle");
        return Type::void_type();
      }
      return unknown_builtin();
    }

    if (callee.rfind("once.", 0) == 0) {
      if (callee == "once.create") {
        if (!arity_ok(0)) return handle_type;
        return handle_type;
      }
      if (callee == "once.enter" || callee == "once.is_done") {
        if (!arity_ok(1)) return Type::bool_type();
        check_handle(0, "a once handle");
        return Type::bool_type();
      }
      if (callee == "once.finish" || callee == "once.destroy") {
        if (!arity_ok(1)) return Type::void_type();
        check_handle(0, "a once handle");
        return Type::void_type();
      }
      return unknown_builtin();
    }

    if (callee.rfind("future.", 0) == 0) {
      if (callee == "future.create") {
        if (!arity_ok(0)) return handle_type;
        return handle_type;
      }
      if (callee == "future.complete" || callee == "future.fail") {
        if (!arity_ok(2)) return Type::bool_type();
        check_handle(0, "a future handle");
        check_integer(1, callee == "future.complete" ? "an integer result value"
                                                     : "an integer error code");
        return Type::bool_type();
      }
      if (callee == "future.cancel" || callee == "future.is_ready") {
        if (!arity_ok(1)) return Type::bool_type();
        check_handle(0, "a future handle");
        return Type::bool_type();
      }
      if (callee == "future.status" || callee == "future.error" ||
          callee == "future.get") {
        if (!arity_ok(1)) return Type::int_type();
        check_handle(0, "a future handle");
        return Type::int_type();
      }
      if (callee == "future.wait") {
        if (!arity_ok(2)) return Type::int_type();
        check_handle(0, "a future handle");
        check_integer(1, "an integer millisecond timeout");
        return Type::int_type();
      }
      if (callee == "future.then") {
        if (!arity_ok(2)) return Type::bool_type();
        check_handle(0, "a future handle");
        degrade_callback(
            1,
            Type::pointer_type(
                Type::function_type({Type::int_type()}, Type::void_type())),
            "continuation");
        return Type::bool_type();
      }
      if (callee == "future.destroy") {
        if (!arity_ok(1)) return Type::void_type();
        check_handle(0, "a future handle");
        return Type::void_type();
      }
      if (callee == "future.live_count") {
        if (!arity_ok(0)) return Type::int_type();
        return Type::int_type();
      }
      return unknown_builtin();
    }

    if (callee.rfind("cancel.", 0) == 0) {
      if (callee == "cancel.create") {
        if (!arity_ok(0)) return handle_type;
        return handle_type;
      }
      if (callee == "cancel.cancel" || callee == "cancel.is_cancelled") {
        if (!arity_ok(1)) return Type::bool_type();
        check_handle(0, "a cancellation token handle");
        return Type::bool_type();
      }
      if (callee == "cancel.wait") {
        if (!arity_ok(2)) return Type::bool_type();
        check_handle(0, "a cancellation token handle");
        check_integer(1, "an integer millisecond timeout");
        return Type::bool_type();
      }
      if (callee == "cancel.on_cancel") {
        if (!arity_ok(2)) return Type::void_type();
        check_handle(0, "a cancellation token handle");
        degrade_callback(
            1,
            Type::pointer_type(Type::function_type({}, Type::void_type())),
            "callback");
        return Type::void_type();
      }
      if (callee == "cancel.destroy") {
        if (!arity_ok(1)) return Type::void_type();
        check_handle(0, "a cancellation token handle");
        return Type::void_type();
      }
      if (callee == "cancel.live_count") {
        if (!arity_ok(0)) return Type::int_type();
        return Type::int_type();
      }
      return unknown_builtin();
    }

    if (callee.rfind("group.", 0) == 0) {
      if (callee == "group.create") {
        if (!arity_ok(0)) return handle_type;
        return handle_type;
      }
      if (callee == "group.add") {
        if (!arity_ok(2)) return Type::bool_type();
        check_handle(0, "a task group handle");
        check_task_handle(1);
        return Type::bool_type();
      }
      if (callee == "group.wait" || callee == "group.cancel" ||
          callee == "group.destroy") {
        if (!arity_ok(1)) return Type::void_type();
        check_handle(0, "a task group handle");
        return Type::void_type();
      }
      if (callee == "group.count") {
        if (!arity_ok(1)) return Type::int_type();
        check_handle(0, "a task group handle");
        return Type::int_type();
      }
      return unknown_builtin();
    }

    if (callee == "task.set_priority") {
      if (!arity_ok(2)) return Type::int_type();
      check_task_handle(0);
      check_integer(1, "an integer priority");
      return Type::int_type();
    }
    if (callee == "task.priority") {
      if (!arity_ok(1)) return Type::int_type();
      check_task_handle(0);
      return Type::int_type();
    }
    if (callee == "task.set_current_priority") {
      if (!arity_ok(1)) return Type::int_type();
      check_integer(0, "an integer priority");
      return Type::int_type();
    }

    // `atomic.*`: operations on 1, 2, 4, or 8-byte integer/char storage.
    auto check_atomic_address = [&](size_t index) -> Type {
      const Type type =
          check_expression(const_cast<Expr&>(*call.arguments()[index]));
      if (!type.is_valid()) return type;
      if (!type.is_pointer()) {
        diagnostics_.error(diag::kTypeMismatch,
                           call.arguments()[index]->location(),
                           "'" + callee + "' expects a pointer to an atomic "
                           "location, got '" + type.to_string() + "'");
        return Type::error();
      }
      const Type elem = type.element_type();
      bool eligible = false;
      if (elem.is_char()) {
        eligible = true;
      } else if (elem.is_integer() && !elem.is_bool()) {
        const int width = elem.bit_width();
        eligible = width == 8 || width == 16 || width == 32 || width == 64;
      }
      if (!eligible) {
        diagnostics_.error(diag::kTypeMismatch,
                           call.arguments()[index]->location(),
                           "'" + callee + "' requires a pointer to a 1, 2, 4, "
                           "or 8-byte integer or char location, got '" +
                               type.to_string() + "'");
        return Type::error();
      }
      return elem;
    };
    auto check_atomic_value = [&](size_t index, const char* what) {
      const Type type =
          check_expression(const_cast<Expr&>(*call.arguments()[index]));
      if (type.is_valid() && !type.is_integer() && !type.is_char())
        diagnostics_.error(diag::kTypeMismatch,
                           call.arguments()[index]->location(),
                           "'" + callee + "' expects " + what +
                               " as an integer or char, got '" +
                               type.to_string() + "'");
    };
    if (callee == "atomic.is_lock_free") {
      if (!arity_ok(1)) return Type::bool_type();
      check_integer(0, "an integer byte width");
      return Type::bool_type();
    }
    if (callee == "atomic.fence") {
      if (!arity_ok(1)) return Type::void_type();
      check_integer(0, "an integer memory ordering");
      return Type::void_type();
    }
    if (callee == "atomic.load") {
      if (!arity_ok(2)) return Type::int_type();
      const Type elem = check_atomic_address(0);
      check_integer(1, "an integer memory ordering");
      return elem.is_valid() ? elem : Type::error();
    }
    if (callee == "atomic.store") {
      if (!arity_ok(3)) return Type::void_type();
      check_atomic_address(0);
      check_atomic_value(1, "the value");
      check_integer(2, "an integer memory ordering");
      return Type::void_type();
    }
    if (callee == "atomic.exchange") {
      if (!arity_ok(3)) return Type::int_type();
      const Type elem = check_atomic_address(0);
      check_atomic_value(1, "the value");
      check_integer(2, "an integer memory ordering");
      return elem.is_valid() ? elem : Type::error();
    }
    if (callee == "atomic.compare_exchange") {
      if (!arity_ok(5)) return Type::int_type();
      const Type elem = check_atomic_address(0);
      check_atomic_value(1, "the expected value");
      check_atomic_value(2, "the desired value");
      check_integer(3, "an integer success ordering");
      check_integer(4, "an integer failure ordering");
      return elem.is_valid() ? elem : Type::error();
    }
    if (callee == "atomic.fetch_add" || callee == "atomic.fetch_sub" ||
        callee == "atomic.fetch_and" || callee == "atomic.fetch_or" ||
        callee == "atomic.fetch_xor") {
      if (!arity_ok(3)) return Type::int_type();
      const Type elem = check_atomic_address(0);
      check_atomic_value(1, "the operand");
      check_integer(2, "an integer memory ordering");
      return elem.is_valid() ? elem : Type::error();
    }
    return unknown_builtin();
  }

  // Local/captured closure variable or C function pointer call: `cb(args)`.
  if (const Symbol* var_callee = lookup_symbol_or_capture(call.callee())) {
    if (var_callee->type.is_function() || var_callee->type.is_c_function_pointer()) {
      call.set_callee_expr(make_unique<NameExpr>(call.location(), call.callee()));
      return check_indirect_call(call);
    }
  }
  // Dotted struct-field closure call or ADT method / constructor call.
  if (const size_t dot = call.callee().find('.'); dot != string::npos) {
    const string root_name = call.callee().substr(0, dot);
    const string member_name = call.callee().substr(dot + 1);
    if (member_name.find('.') == string::npos) {
      if (const Symbol* root_sym = lookup_symbol_or_capture(root_name)) {
        if (root_sym->type.is_adt()) {
          auto recv = make_unique<NameExpr>(call.location(), root_name);
          recv->set_type(root_sym->type);
          if (root_sym->shared_allocation) {
            recv->set_ownership(ValueOwnership::Shared);
          } else if (root_sym->owns_allocation) {
            recv->set_ownership(ValueOwnership::Owned);
          } else if (root_sym->borrowed) {
            recv->set_ownership(root_sym->mutable_borrow
                                    ? ValueOwnership::MutableBorrowed
                                    : ValueOwnership::Borrowed);
          }
          call.set_receiver(move(recv));
          return check_adt_method_call(call, root_sym->type);
        }
        const Type owner = root_sym->type.is_pointer() &&
                                   root_sym->type.element_type().is_struct()
                               ? root_sym->type.element_type()
                               : root_sym->type;
        if (owner.is_struct()) {
          if (const StructInfo* sinfo = find_struct(owner.struct_name())) {
            for (const Parameter& field : sinfo->fields) {
              if (field.name == member_name) {
                const Type ft = resolve_aggregate_type(field.type);
                if (ft.is_function() || ft.is_c_function_pointer()) {
                  auto member = make_unique<MemberAccessExpr>(
                      call.location(),
                      make_unique<NameExpr>(call.location(), root_name),
                      member_name);
                  call.set_callee_expr(move(member));
                  return check_indirect_call(call);
                }
              }
            }
          }
        }
      }
    }
  }

  // ADT payload-bearing variant constructor: `Option.Some(42)`,
  // `Option<int>.Some(42)`, `mod.Option<int>.Some(42)`.
  // A qualified *generic function* call (`module.name<T>(args)`) is spelled the
  // same way a generic enum's variant is, so the generic function catalog decides:
  // when the callee names one, the call belongs to it and not to an enum.
  if (const size_t last_dot = call.callee().rfind('.');
      last_dot != string::npos && find_generic_function(call.callee()) == nullptr) {
    const string prefix = call.callee().substr(0, last_dot);
    const string variant = call.callee().substr(last_dot + 1);
    if (!call.type_arguments().empty() ||
        (symbols_.lookup(prefix) == nullptr &&
         (find_adt(prefix) != nullptr || find_generic_enum(prefix) != nullptr))) {
      if (!call.type_arguments().empty() &&
          find_generic_enum(prefix) == nullptr) {
        diagnostics_.error(diag::kUndefinedName, call.location(),
                           "unknown generic enum '" + prefix + "'");
        for (const ExprPtr& arg : call.arguments())
          check_expression(const_cast<Expr&>(*arg));
        return Type::error();
      }
      return check_adt_constructor(call, prefix, variant);
    }
  }

  // User-defined function call. A generic function has no callable declaration of
  // its own: the call site names the types this call is written for, and the
  // checker monomorphizes that body for them before the ordinary argument rules
  // run against concrete parameter types.
  const FunctionSignature* resolved = find_function(call.callee());
  if (resolved == nullptr) {
    const auto generics = find_generic_functions(call.callee());
    if (!generics.empty()) {
      const std::string instance = resolve_generic_call(
          call, generics, &prechecked_arguments);
      if (instance.empty()) return Type::error();
      call.set_resolved_symbol(instance);
      resolved = find_function(instance);
      if (resolved == nullptr) return Type::error();
    }
  }
  if (resolved == nullptr) {
    diagnostics_.error(diag::kUndefinedName, call.location(),
                       "call to undeclared function '" + call.callee() + "'");
    for (const ExprPtr& argument : call.arguments()) {
      check_expression(const_cast<Expr&>(*argument));
    }
    return Type::error();
  }

  const FunctionSignature& sig = *resolved;
  if (sig.is_comptime && !checking_comptime_function_) {
    diagnostics_.error(diag::kTypeMismatch, call.location(),
                       "comptime function '" + call.callee() +
                           "' cannot be called at run time");
  }
  if (!current_module_.empty() && !sig.module_name.empty() &&
      current_module_ != sig.module_name && sig.visibility == Visibility::Private) {
    diagnostics_.error(diag::kPrivateAccessViolation, call.location(),
                       "cannot access private function '" + sig.name +
                           "' from outside module '" + sig.module_name + "'");
  }
  // Record the link-time symbol so TIR lowering does not have to repeat the
  // module-aware name resolution.
  call.set_resolved_symbol(sig.symbol);
  // A variadic declaration fixes only its prefix, so arguments past it are
  // expected rather than surplus: the callee reads them with its own types.
  const bool variadic_tail_supplied = sig.is_variadic &&
      call.arguments().size() > sig.parameter_types.size();
  if (!variadic_tail_supplied &&
      call.arguments().size() != sig.parameter_types.size()) {
    diagnostics_.error(diag::kPrintArity, call.location(),
                       "function '" + call.callee() + "' expects " +
                           to_string(sig.parameter_types.size()) +
                           " argument" + (sig.parameter_types.size() == 1 ? "" : "s") +
                           ", but " + to_string(call.arguments().size()) +
                           " were given");
  }

  // A C symbol's contract is its declaration: there is no Nirqoba body to read
  // ownership from, so its arguments follow the FFI handoff rule instead.
  if (sig.is_external) return check_external_call(call, sig);

  const size_t count = min(call.arguments().size(), sig.parameter_types.size());
  const bool arguments_prechecked =
      !call.arguments().empty() &&
      prechecked_arguments.size() == call.arguments().size();
  vector<uint64_t> ownership_transfers;
  const size_t active_borrow_base = active_call_borrows_.size();
  for (size_t i = 0; i < count; ++i) {
    const Type outer_expected = expected_value_type_;
    expected_value_type_ = sig.parameter_types[i];
    const Type arg_type =
        arguments_prechecked
            ? prechecked_arguments[i]
            : check_expression(const_cast<Expr&>(*call.arguments()[i]));
    expected_value_type_ = outer_expected;
    merge_callee_effects(sig, i, *call.arguments()[i]);
    if (contains_borrowed_field(arg_type) &&
        !aggregate_borrows_for(*call.arguments()[i]).empty()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "an aggregate holding borrowed references cannot escape through a call");
    }
    const bool borrowed_owned_text =
        sig.parameter_types[i].is_string() &&
        !sig.parameter_types[i].is_owned_string() &&
        arg_type.is_owned_string();
    // A readonly reference parameter accepts an existing readonly reference or
    // the address of a value with the same element type (`show(view)` and
    // `show(&value)`), with the same zero-copy representation.
    const bool readonly_reference_argument =
        sig.parameter_types[i].is_readonly_reference() &&
        arg_type.is_pointer() &&
        arg_type.element_type() == sig.parameter_types[i].element_type();
    if (arg_type.is_valid() && arg_type != sig.parameter_types[i] &&
        !borrowed_owned_text && !readonly_reference_argument &&
        !interface_accepts(sig.parameter_types[i], arg_type)) {
      if (sig.parameter_types[i].is_c_function_pointer() &&
          (arg_type.is_function() || arg_type.is_c_function_pointer())) {
        try_degrade_to_c_fn_ptr(const_cast<Expr&>(*call.arguments()[i]),
                                sig.parameter_types[i],
                                call.arguments()[i]->location());
      } else {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "argument " + to_string(i + 1) + " of '" + call.callee() +
                               "' must be of type '" + sig.parameter_types[i].to_string() +
                               "', not '" + arg_type.to_string() + "'");
      }
    }
    if (sig.returns_borrowed &&
        call.arguments()[i]->ownership() == ValueOwnership::ArenaBound) {
      diagnostics_.error(
          diag::kTypeMismatch, call.arguments()[i]->location(),
          "arena-bound storage cannot escape through a borrowed return");
    }
    if (sig.parameter_types[i].is_readonly_reference()) {
      // The parameter is a non-owning read-only borrow: no ownership transfer,
      // no release obligation, and mutation is already forbidden inside the
      // callee by the parameter symbol's immutable-pointee flag.
      const_cast<Expr&>(*call.arguments()[i])
          .set_ownership(ValueOwnership::Borrowed);
      if (!readonly_reference_argument && arg_type.is_valid() &&
          arg_type != sig.parameter_types[i]) {
        diagnostics_.error(
            diag::kTypeMismatch, call.arguments()[i]->location(),
            "argument " + to_string(i + 1) + " of '" + call.callee() +
                "' must be '" + sig.parameter_types[i].to_string() +
                "' or the address of a '" +
                sig.parameter_types[i].element_type().to_string() +
                "', not '" + arg_type.to_string() + "'");
      }
      continue;
    }
    if (sig.parameter_types[i].is_array_view()) {
      const Expr& argument = *call.arguments()[i];
      const Symbol* source = nullptr;
      if (argument.kind() == Expr::Kind::Call) {
        const auto& view_call = static_cast<const CallExpr&>(argument);
        if ((view_call.callee() == "memory.array_view" ||
             view_call.callee() == "memory.array_view_mut") &&
            !view_call.arguments().empty())
          source = find_root_symbol(*view_call.arguments()[0], symbols_);
      } else {
        source = find_root_symbol(argument, symbols_);
      }
      const bool expects_mutable =
          i < sig.parameter_mutable_borrow.size() &&
          sig.parameter_mutable_borrow[i];
      const bool argument_is_mutable =
          argument.ownership() == ValueOwnership::MutableBorrowed ||
          (source && source->mutable_borrow);
      if (!source || source->allocation_id == 0 || source->moved) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "array view arguments must refer to a live tracked owner");
      } else if (expects_mutable && !argument_is_mutable) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "mutable array view parameter requires an exclusive mutable view");
      } else if (std::find(ownership_transfers.begin(), ownership_transfers.end(),
                           source->allocation_id) != ownership_transfers.end()) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "cannot borrow an owner in a call that also transfers it");
      } else if (symbols_.find_conflicting_borrow(
                     source->allocation_id, expects_mutable, {},
                     source->borrowed ? source->name : std::string{}) ||
                 active_borrow_conflicts(source->allocation_id, {},
                                         expects_mutable)) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "array view argument conflicts with another live borrow");
      } else {
        active_call_borrows_.push_back(
            ActiveBorrow{source->allocation_id, {}, expects_mutable});
      }
      continue;
    }
    if (sig.parameter_types[i].is_owned_array() ||
        contains_owned_array(sig.parameter_types[i])) {
      consume_field_move(const_cast<Expr&>(*call.arguments()[i]),
                         sig.parameter_types[i]);
      const Symbol* source = call.arguments()[i]->kind() == Expr::Kind::Name
                                 ? find_root_symbol(*call.arguments()[i], symbols_) : nullptr;
      if (source && source->type != sig.parameter_types[i]) source = nullptr;
      if (source && source->borrowed) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "borrowed values cannot be transferred as owned resources");
      } else if (source &&
                 std::any_of(active_call_borrows_.begin(), active_call_borrows_.end(),
                             [&](const ActiveBorrow& borrow) {
                               return borrow.allocation_id == source->allocation_id;
                             })) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "cannot transfer an owner while another argument borrows it");
      } else if (source && std::find(ownership_transfers.begin(), ownership_transfers.end(),
                                     source->allocation_id) != ownership_transfers.end()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "the same owner cannot be transferred to multiple parameters in one call");
      } else if (!(source && source->owns_allocation && !source->moved) &&
                 call.arguments()[i]->ownership() != ValueOwnership::Owned) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "owning parameter requires an owned resource value");
      } else if (source && source->owns_allocation && !source->moved) {
        if (reject_move_after_defer(*source, call.arguments()[i]->location(),
                                    "transfer")) {
        } else if (symbols_.has_live_borrow(source->allocation_id)) {
          diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                             "cannot transfer an owner while an array view is live");
        } else {
          const_cast<Expr&>(*call.arguments()[i]).set_transfers_ownership();
          ownership_transfers.push_back(source->allocation_id);
        }
      }
      continue;
    }
    // Owned text has no pointer shape in the type system, so it needs its own
    // transfer rule: passing it to an owning parameter hands the buffer to the
    // callee, which releases it at its own scope exit. The caller's automatic
    // cleanup must therefore stand down, which is what the transfer flag tells
    // lowering.
    if (is_owned_element_type(sig.parameter_types[i])) {
      const Expr& argument = *call.arguments()[i];
      const Symbol* source = argument.kind() == Expr::Kind::Name
                                 ? find_root_symbol(argument, symbols_)
                                 : nullptr;
      if (source && source->type != sig.parameter_types[i]) source = nullptr;
      if (source && source->borrowed) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "borrowed text cannot be transferred as an owned buffer");
      } else if (source &&
                 std::find(ownership_transfers.begin(), ownership_transfers.end(),
                           source->allocation_id) != ownership_transfers.end()) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "the same buffer cannot be transferred twice in one call");
      } else if (source && source->moved) {
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "value was already moved");
      } else if (!source && argument.ownership() != ValueOwnership::Owned) {
        // A live name of owned-text type already owns its buffer; only a value
        // with no owner in scope has to prove it is an owned one.
        diagnostics_.error(diag::kTypeMismatch, argument.location(),
                           "owning parameter requires an owned value");
      } else {
        // The value being handed over is an owned one from here on: ownership
        // travels with the expression so lowering emits a Move rather than a
        // borrow, and the verifier can reject a later use of the moved name.
        const_cast<Expr&>(argument).set_ownership(ValueOwnership::Owned);
        const_cast<Expr&>(argument).set_transfers_ownership();
        if (source) ownership_transfers.push_back(source->allocation_id);
      }
      continue;
    }

    if (!sig.parameter_types[i].is_pointer() ||
        sig.parameter_types[i].is_unowned_ffi_pointer())
      continue;
    const bool direct_address_of =
        call.arguments()[i]->kind() == Expr::Kind::Unary &&
        static_cast<const UnaryExpr&>(*call.arguments()[i]).op() ==
            UnaryOp::AddressOf;
    bool borrowed_result = false;
    if (call.arguments()[i]->kind() == Expr::Kind::Call) {
      const auto& argument_call =
          static_cast<const CallExpr&>(*call.arguments()[i]);
      const FunctionSignature* argument_signature =
          find_function(argument_call.callee());
      borrowed_result = argument_signature &&
                        argument_signature->returns_borrowed;
    }
    const Symbol* source = find_borrow_origin(*call.arguments()[i]);
    if (source && !direct_address_of && !borrowed_result &&
        source->type != sig.parameter_types[i]) source = nullptr;
    if (source && direct_address_of && source->allocation_id == 0)
      symbols_.ensure_allocation_id(source->name, next_allocation_id_++);
    if (source && !source->borrow_targets.empty()) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "borrow of '" + source->name +
                             "' selects between multiple owners");
      continue;
    }
    if (source && source->borrow_conditional) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "borrow of '" + source->name +
                             "' may not be live on every branch");
      continue;
    }
    if (source && source->borrowed && !borrow_owner_is_live(*source)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "borrow of '" + borrow_owner_name(*source) +
                             "' is used after its owner's lifetime");
      continue;
    }
    const bool parameter_borrows =
        i < sig.parameter_borrowed.size() && sig.parameter_borrowed[i];
    if (!parameter_borrows &&
        call.arguments()[i]->ownership() == ValueOwnership::ArenaBound) {
      diagnostics_.error(
          diag::kTypeMismatch, call.arguments()[i]->location(),
          "arena-bound storage can only be passed to a borrowed parameter");
      continue;
    }
    const bool expects_shared = i < sig.parameter_shared.size() && sig.parameter_shared[i];
    const bool argument_is_shared =
        (source && source->shared_allocation) ||
        call.arguments()[i]->ownership() == ValueOwnership::Shared;
    if (expects_shared && !argument_is_shared) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "shared parameter requires a shared reference");
      continue;
    }
    if (!expects_shared && argument_is_shared) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "shared references can only be transferred to a shared parameter");
      continue;
    }
    const std::string expected_owned_resource =
        i < sig.parameter_resource_domains.size() &&
                !(i < sig.parameter_borrowed.size() && sig.parameter_borrowed[i])
            ? cleanup_for_borrow_domain(sig.parameter_resource_domains[i])
            : std::string{};
    std::string actual_resource = source
        ? (source->cleanup_callee.empty() && source->owns_allocation
               ? "memory.deallocate" : source->cleanup_callee)
        : call.arguments()[i]->kind() == Expr::Kind::Call
              ? cleanup_for_owner_producer(
                    static_cast<const CallExpr&>(*call.arguments()[i]).callee())
              : std::string{};
    if (actual_resource.empty() &&
        call.arguments()[i]->kind() == Expr::Kind::Call) {
      const auto& argument_call = static_cast<const CallExpr&>(*call.arguments()[i]);
      if (const FunctionSignature* argument_signature =
              find_function(argument_call.callee())) {
        actual_resource = !argument_signature->return_resource_domain.empty()
            ? cleanup_for_return_domain(argument_signature->return_resource_domain)
            : (!argument_signature->is_external && argument_signature->return_type.is_pointer())
                  ? "memory.deallocate" : std::string{};
      }
    }
    if (!expected_owned_resource.empty() &&
        actual_resource != expected_owned_resource) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "owning parameter requires a '" +
                             sig.parameter_resource_domains[i] +
                             "' resource handle");
      continue;
    }
    if (!expects_shared && expected_owned_resource.empty() &&
        !(i < sig.parameter_borrowed.size() && sig.parameter_borrowed[i]) &&
        !actual_resource.empty() && !is_plain_memory_cleanup(actual_resource)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "owned resource requires cleanup with '" +
                             actual_resource +
                             "'; use a matching owned parameter or a borrow parameter");
      continue;
    }
    if (i < sig.parameter_borrowed.size() && sig.parameter_borrowed[i]) {
      if (!source) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "borrow arguments must refer to a named pointer with a tracked lifetime");
        continue;
      }
      const uint8_t borrow_effect = i < sig.parameter_effects.size()
                                        ? sig.parameter_effects[i] : 0;
      const bool mutable_borrow =
          (i < sig.parameter_mutable_borrow.size() &&
           sig.parameter_mutable_borrow[i]) ||
          (borrow_effect & BorrowEffectWrite) != 0;
      // Borrow permission is the callee's contract, not the spelling of `&`.
      // Passing `&x` to an immutable borrow parameter narrows the borrow to
      // read-only, so two such arguments can coexist while a mutable parameter
      // still requires exclusivity.
      if (direct_address_of) {
        const_cast<Expr&>(*call.arguments()[i])
            .set_ownership(mutable_borrow ? ValueOwnership::MutableBorrowed
                                          : ValueOwnership::Borrowed);
      }
      const std::string expected_resource =
          i < sig.parameter_resource_domains.size()
              ? cleanup_for_borrow_domain(sig.parameter_resource_domains[i])
              : std::string{};
      const std::string actual_resource = source->cleanup_callee.empty() &&
                                                  source->owns_allocation
                                              ? "memory.deallocate"
                                              : source->cleanup_callee;
      if (!expected_resource.empty() && actual_resource != expected_resource) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "borrow parameter requires a '" +
                               sig.parameter_resource_domains[i] +
                               "' resource handle");
        continue;
      }
      if (expected_resource.empty() && !actual_resource.empty() &&
          is_resource_cleanup(actual_resource)) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "opaque resources require a resource-qualified borrow parameter");
        continue;
      }
      if (std::find(ownership_transfers.begin(), ownership_transfers.end(),
                    source->allocation_id) != ownership_transfers.end()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "cannot borrow an owner in a call that also transfers it");
        continue;
      }
      // A failed borrow expression (for example one already rejected while
      // creating its address) must not produce a second conflict diagnostic at
      // the argument boundary.
      if (!arg_type.is_valid()) continue;
      if (mutable_borrow && !source->is_mutable()) {
        diagnostics_.error(diag::kImmutableAssignment, call.arguments()[i]->location(),
                           "mutable borrowing requires a mutable binding");
      }
      const BorrowPathSet borrowed_paths =
          find_borrow_paths(*call.arguments()[i]);
      const string requested_display =
          borrow_display(borrow_owner_name(*source), borrowed_paths);
      const Symbol* conflict = symbols_.find_conflicting_borrow(
          source->allocation_id, mutable_borrow, borrowed_paths,
          source->borrowed ? source->name : std::string{});
      if (conflict) {
        diagnostics_.error(
            diag::kTypeMismatch, call.arguments()[i]->location(),
            mutable_borrow
                ? "mutable borrow of '" + requested_display +
                      "' conflicts with live borrow '" + borrow_display(*conflict) + "'"
                : "borrow of '" + requested_display +
                      "' conflicts with live mutable borrow '" +
                      borrow_display(*conflict) + "'");
        diagnostics_.note(diag::kTypeMismatch, conflict->location,
                          "conflicting borrow is active here");
        continue;
      }
      if (active_borrow_conflicts(source->allocation_id, borrowed_paths,
                                  mutable_borrow)) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "conflicting borrows of '" + requested_display +
                               "' in one call");
        continue;
      }
      active_call_borrows_.push_back(ActiveBorrow{
          source->allocation_id, borrowed_paths, mutable_borrow});
    } else if (source && source->borrowed) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "a borrowed pointer cannot be transferred to an owning parameter");
    } else if (source &&
               std::any_of(active_call_borrows_.begin(), active_call_borrows_.end(),
                           [&](const ActiveBorrow& borrow) {
                             return borrow.allocation_id == source->allocation_id;
                           })) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "cannot transfer an owner while another argument borrows it");
          } else if (source && source->manual_allocation && !source->borrowed) {
        diagnostics_.error(
            diag::kTypeMismatch, call.arguments()[i]->location(),
            "manual allocations cannot cross a function boundary; pass a borrow "
            "or release the allocation first");
      } else if (source && source->owns_allocation && !source->moved &&
                 std::find(ownership_transfers.begin(), ownership_transfers.end(),
                           source->allocation_id) != ownership_transfers.end()) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "the same owner cannot be transferred to multiple parameters in one call");
      } else if (!expects_shared &&
               !(source && source->owns_allocation && !source->moved) &&
               call.arguments()[i]->ownership() != ValueOwnership::Owned) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "owning parameter requires an owned pointer; use a borrow parameter for non-owning access");
    } else if (source && source->owns_allocation && !source->moved) {
      if (reject_move_after_defer(*source, call.arguments()[i]->location(),
                                  "transfer")) {
      } else if (symbols_.has_live_borrow(source->allocation_id)) {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "cannot transfer an owner while a borrow is live");
      } else {
        const_cast<Expr&>(*call.arguments()[i]).set_transfers_ownership();
        ownership_transfers.push_back(source->allocation_id);
      }
    }
  }

  for (size_t i = count; i < call.arguments().size(); ++i) {
    if (!arguments_prechecked)
      check_expression(const_cast<Expr&>(*call.arguments()[i]));
  }

  active_call_borrows_.resize(active_borrow_base);

  if (!checking_deferred_cleanup_) {
    for (uint64_t allocation_id : ownership_transfers)
      symbols_.mark_allocation_moved(allocation_id);
  }

  return sig.return_type;
}

void TypeChecker::require_type(const Expr& expr, Type expected, const char* context) {
  const Type actual = expr.type();
  if (!actual.is_valid() || !expected.is_valid()) return;
  if (actual != expected && !interface_accepts(expected, actual)) {
    diagnostics_.error(diag::kTypeMismatch, expr.location(),
                       string(context) + " requires '" + expected.to_string() +
                           "', not '" + actual.to_string() + "'");
  }
}

bool TypeChecker::block_can_fall_through(const BlockStmt& block) const {
  return block_falls_through(block);
}

namespace {

bool is_root_name(const Expr& expr, const std::string& name) {
  const Expr* cur = &expr;
  while (cur != nullptr) {
    if (cur->kind() == Expr::Kind::Name) {
      return static_cast<const NameExpr&>(*cur).name() == name;
    }
    if (cur->kind() == Expr::Kind::MemberAccess) {
      cur = &static_cast<const MemberAccessExpr&>(*cur).base();
      continue;
    }
    if (cur->kind() == Expr::Kind::Index) {
      cur = &static_cast<const IndexExpr&>(*cur).base();
      continue;
    }
    break;
  }
  return false;
}

bool expr_mutates_variable(const std::string& name, const Expr& expr);
bool block_mutates_variable(const std::string& name, const BlockStmt& block);

bool stmt_mutates_variable(const std::string& name, const Stmt& stmt) {
  switch (stmt.kind()) {
    case Stmt::Kind::Block:
      return block_mutates_variable(name, static_cast<const BlockStmt&>(stmt));
    case Stmt::Kind::VariableDeclaration: {
      const auto& decl = static_cast<const VariableDeclarationStmt&>(stmt);
      return expr_mutates_variable(name, decl.initializer());
    }
    case Stmt::Kind::Destructuring:
      return expr_mutates_variable(name, static_cast<const DestructuringStmt&>(stmt).value());
    case Stmt::Kind::Assignment: {
      const auto& assign = static_cast<const AssignmentStmt&>(stmt);
      if (is_root_name(assign.target(), name)) return true;
      return expr_mutates_variable(name, assign.target()) ||
             expr_mutates_variable(name, assign.value());
    }
    case Stmt::Kind::CompoundAssignment: {
      const auto& assign = static_cast<const CompoundAssignmentStmt&>(stmt);
      if (is_root_name(assign.target(), name)) return true;
      return expr_mutates_variable(name, assign.target()) ||
             expr_mutates_variable(name, assign.value());
    }
    case Stmt::Kind::If: {
      const auto& s = static_cast<const IfStmt&>(stmt);
      if (expr_mutates_variable(name, s.condition())) return true;
      if (block_mutates_variable(name, s.then_branch())) return true;
      if (s.has_else() && stmt_mutates_variable(name, *s.else_branch())) return true;
      return false;
    }
    case Stmt::Kind::While: {
      const auto& s = static_cast<const WhileStmt&>(stmt);
      return expr_mutates_variable(name, s.condition()) ||
             block_mutates_variable(name, s.body());
    }
    case Stmt::Kind::DoWhile: {
      const auto& s = static_cast<const DoWhileStmt&>(stmt);
      return block_mutates_variable(name, s.body()) ||
             expr_mutates_variable(name, s.condition());
    }
    case Stmt::Kind::For: {
      const auto& s = static_cast<const ForStmt&>(stmt);
      if (s.has_initializer()) {
        if (s.initializer()->kind() == Stmt::Kind::VariableDeclaration &&
            static_cast<const VariableDeclarationStmt&>(*s.initializer()).name() == name) {
          return expr_mutates_variable(
              name, static_cast<const VariableDeclarationStmt&>(*s.initializer()).initializer());
        }
        if (stmt_mutates_variable(name, *s.initializer())) return true;
      }
      if (s.has_condition() && expr_mutates_variable(name, *s.condition())) return true;
      if (block_mutates_variable(name, s.body())) return true;
      if (s.has_step() && stmt_mutates_variable(name, *s.step())) return true;
      return false;
    }
    case Stmt::Kind::ForIn: {
      const auto& s = static_cast<const ForInStmt&>(stmt);
      if (expr_mutates_variable(name, s.container())) return true;
      if (s.item_name() == name) return false;
      return block_mutates_variable(name, s.body());
    }
    case Stmt::Kind::Switch: {
      const auto& s = static_cast<const SwitchStmt&>(stmt);
      if (expr_mutates_variable(name, s.subject())) return true;
      for (const SwitchCase& arm : s.cases()) {
        if (arm.label && expr_mutates_variable(name, *arm.label)) return true;
        if (arm.body && block_mutates_variable(name, *arm.body)) return true;
      }
      return false;
    }
    case Stmt::Kind::Return: {
      const auto& s = static_cast<const ReturnStmt&>(stmt);
      return s.has_value() && expr_mutates_variable(name, *s.value());
    }
    case Stmt::Kind::Expression:
      return expr_mutates_variable(name, static_cast<const ExprStmt&>(stmt).expr());
    case Stmt::Kind::DeferredCleanup:
      return expr_mutates_variable(name, static_cast<const DeferredCleanupStmt&>(stmt).expression());
    case Stmt::Kind::Label: {
      const auto& s = static_cast<const LabelStmt&>(stmt);
      return s.body() && stmt_mutates_variable(name, *s.body());
    }
    case Stmt::Kind::TaskScope:
      return block_mutates_variable(name, static_cast<const TaskScopeStmt&>(stmt).body());
    case Stmt::Kind::Timeout: {
      const auto& s = static_cast<const TimeoutStmt&>(stmt);
      return expr_mutates_variable(name, s.duration()) ||
             block_mutates_variable(name, s.body());
    }
    default:
      return false;
  }
}

bool block_mutates_variable(const std::string& name, const BlockStmt& block) {
  for (const StmtPtr& stmt : block.statements()) {
    if (!stmt) continue;
    if (stmt->kind() == Stmt::Kind::VariableDeclaration) {
      const auto& decl = static_cast<const VariableDeclarationStmt&>(*stmt);
      if (expr_mutates_variable(name, decl.initializer())) return true;
      if (decl.name() == name) return false;  // shadowed for rest of block
      continue;
    }
    if (stmt->kind() == Stmt::Kind::Destructuring) {
      const auto& dest = static_cast<const DestructuringStmt&>(*stmt);
      if (expr_mutates_variable(name, dest.value())) return true;
      for (const auto& n : dest.names())
        if (n == name) return false;
      continue;
    }
    if (stmt_mutates_variable(name, *stmt)) return true;
  }
  return false;
}

bool expr_mutates_variable(const std::string& name, const Expr& expr) {
  switch (expr.kind()) {
    case Expr::Kind::Unary: {
      const auto& u = static_cast<const UnaryExpr&>(expr);
      if ((u.op() == UnaryOp::PreIncrement || u.op() == UnaryOp::PostIncrement ||
           u.op() == UnaryOp::PreDecrement || u.op() == UnaryOp::PostDecrement ||
           u.op() == UnaryOp::AddressOf) &&
          is_root_name(u.operand(), name)) {
        return true;
      }
      return expr_mutates_variable(name, u.operand());
    }
    case Expr::Kind::Binary: {
      const auto& b = static_cast<const BinaryExpr&>(expr);
      return expr_mutates_variable(name, b.lhs()) ||
             expr_mutates_variable(name, b.rhs());
    }
    case Expr::Kind::Call: {
      const auto& c = static_cast<const CallExpr&>(expr);
      if (c.callee_expr() && expr_mutates_variable(name, *c.callee_expr())) return true;
      if (c.receiver() && expr_mutates_variable(name, *c.receiver())) return true;
      for (const ExprPtr& arg : c.arguments())
        if (arg && expr_mutates_variable(name, *arg)) return true;
      return false;
    }
    case Expr::Kind::Conditional: {
      const auto& c = static_cast<const ConditionalExpr&>(expr);
      return expr_mutates_variable(name, c.condition()) ||
             expr_mutates_variable(name, c.then_value()) ||
             expr_mutates_variable(name, c.else_value());
    }
    case Expr::Kind::Match: {
      const auto& match = static_cast<const MatchExpr&>(expr);
      if (expr_mutates_variable(name, match.subject())) return true;
      for (const MatchArm& arm : match.arms()) {
        if (arm.label && expr_mutates_variable(name, *arm.label)) return true;
        if (arm.guard && expr_mutates_variable(name, *arm.guard)) return true;
        if (arm.body && expr_mutates_variable(name, *arm.body)) return true;
      }
      return false;
    }
    case Expr::Kind::Cast:
      return expr_mutates_variable(name, static_cast<const CastExpr&>(expr).operand());
    case Expr::Kind::Await:
      return expr_mutates_variable(name, static_cast<const AwaitExpr&>(expr).operand());
    case Expr::Kind::Launch:
      return expr_mutates_variable(name, static_cast<const LaunchExpr&>(expr).call());
    case Expr::Kind::Index: {
      const auto& idx = static_cast<const IndexExpr&>(expr);
      return expr_mutates_variable(name, idx.base()) ||
             expr_mutates_variable(name, idx.index());
    }
    case Expr::Kind::MemberAccess:
      return expr_mutates_variable(name, static_cast<const MemberAccessExpr&>(expr).base());
    case Expr::Kind::ArrayLiteral:
      for (const ExprPtr& e : static_cast<const ArrayLiteralExpr&>(expr).elements())
        if (e && expr_mutates_variable(name, *e)) return true;
      return false;
    case Expr::Kind::TupleLiteral:
      for (const ExprPtr& e : static_cast<const TupleLiteralExpr&>(expr).elements())
        if (e && expr_mutates_variable(name, *e)) return true;
      return false;
    case Expr::Kind::StructInit: {
      const auto& init = static_cast<const StructInitExpr&>(expr);
      for (const auto& f : init.field_inits())
        if (f.second && expr_mutates_variable(name, *f.second)) return true;
      for (const ExprPtr& p : init.positional_inits())
        if (p && expr_mutates_variable(name, *p)) return true;
      return false;
    }
    case Expr::Kind::Closure: {
      const auto& cl = static_cast<const ClosureExpr&>(expr);
      for (const Parameter& p : cl.parameters())
        if (p.name == name) return false;
      return cl.has_body() && block_mutates_variable(name, cl.body());
    }
    default:
      return false;
  }
}

void append_pattern_binding_names(const Pattern& pattern,
                                  std::vector<std::string>& out) {
  std::vector<const PatternBinding*> bindings;
  collect_pattern_binding_info(pattern, bindings);
  for (const PatternBinding* binding : bindings) {
    if (binding == nullptr || binding->name.empty() || binding->name == "_")
      continue;
    out.push_back(binding->name);
  }
}

class ClosureBodyRewriter {
 public:
  ClosureBodyRewriter(const std::vector<ClosureExpr::Capture>& captures,
                      const Type& env_ptr_type,
                      const std::vector<Parameter>& parameters)
      : env_ptr_type_(env_ptr_type) {
    for (const auto& cap : captures) {
      captures_.emplace(cap.name, cap);
    }
    scopes_.emplace_back();
    for (const Parameter& param : parameters) {
      scopes_.back().insert(param.name);
    }
  }

  void rewrite_block(BlockStmt& block) {
    scopes_.emplace_back();
    for (StmtPtr& stmt : block.statements()) {
      rewrite_statement(stmt);
    }
    scopes_.pop_back();
  }

  // A block whose first scope already binds names the surrounding construct
  // introduces: a match arm's payload, an `is` test's payload, a stream item.
  // Those names shadow captures even though their declarations are in another
  // statement, so the scope is seeded before the body is walked.
  void rewrite_block_with_bindings(BlockStmt& block,
                                   const std::vector<std::string>& bindings) {
    scopes_.emplace_back();
    for (const std::string& name : bindings)
      if (!name.empty() && name != "_") scopes_.back().insert(name);
    for (StmtPtr& stmt : block.statements()) {
      rewrite_statement(stmt);
    }
    scopes_.pop_back();
  }

 private:
  bool is_shadowed(const std::string& name) const {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
      if (it->count(name) != 0) return true;
    }
    return false;
  }

  ExprPtr make_capture_access(const ClosureExpr::Capture& cap,
                              const SourceLocation& loc) const {
    auto env_name = std::make_unique<NameExpr>(loc, "__env");
    env_name->set_type(env_ptr_type_);
    env_name->set_ownership(ValueOwnership::MutableBorrowed);
    auto field = std::make_unique<MemberAccessExpr>(loc, std::move(env_name), cap.field_name);
    field->set_deref_access();
    if (cap.by_cell) {
      field->set_type(Type::pointer_type(cap.type));
      auto deref = std::make_unique<UnaryExpr>(loc, UnaryOp::Dereference, std::move(field));
      deref->set_type(cap.type);
      return deref;
    }
    field->set_type(cap.type);
    return field;
  }

  void rewrite_statement(StmtPtr& stmt) {
    if (!stmt) return;
    switch (stmt->kind()) {
      case Stmt::Kind::Block:
        rewrite_block(static_cast<BlockStmt&>(*stmt));
        return;
      case Stmt::Kind::VariableDeclaration: {
        auto& decl = static_cast<VariableDeclarationStmt&>(*stmt);
        rewrite_expression(decl.initializer_ref());
        scopes_.back().insert(decl.name());
        return;
      }
      case Stmt::Kind::Destructuring: {
        auto& dest = static_cast<DestructuringStmt&>(*stmt);
        rewrite_expression(dest.value_ref());
        for (const std::string& n : dest.names()) scopes_.back().insert(n);
        return;
      }
      case Stmt::Kind::Assignment: {
        auto& assign = static_cast<AssignmentStmt&>(*stmt);
        rewrite_expression(assign.target_ref());
        rewrite_expression(assign.value_ref());
        return;
      }
      case Stmt::Kind::CompoundAssignment: {
        auto& assign = static_cast<CompoundAssignmentStmt&>(*stmt);
        rewrite_expression(assign.target_ref());
        rewrite_expression(assign.value_ref());
        return;
      }
      case Stmt::Kind::If: {
        auto& s = static_cast<IfStmt&>(*stmt);
        rewrite_expression(s.condition_ref());
        // `if (value is Variant(payload))` declares the payload only on the
        // true edge. It shadows an outer capture of the same name there.
        std::vector<std::string> then_bindings;
        if (s.condition().kind() == Expr::Kind::Is) {
          const auto& is_test = static_cast<const IsExpr&>(s.condition());
          if (is_test.pattern() != nullptr) {
            append_pattern_binding_names(*is_test.pattern(), then_bindings);
          } else {
            for (const SwitchPatternBinding& binding : is_test.bindings())
              then_bindings.push_back(binding.name);
          }
        }
        rewrite_block_with_bindings(
            const_cast<BlockStmt&>(s.then_branch()), then_bindings);
        if (s.has_else()) rewrite_statement(s.else_branch_ref());
        return;
      }
      case Stmt::Kind::While: {
        auto& s = static_cast<WhileStmt&>(*stmt);
        rewrite_expression(s.condition_ref());
        rewrite_block(const_cast<BlockStmt&>(s.body()));
        return;
      }
      case Stmt::Kind::DoWhile: {
        auto& s = static_cast<DoWhileStmt&>(*stmt);
        rewrite_block(const_cast<BlockStmt&>(s.body()));
        rewrite_expression(s.condition_ref());
        return;
      }
      case Stmt::Kind::For: {
        auto& s = static_cast<ForStmt&>(*stmt);
        scopes_.emplace_back();
        if (s.has_initializer()) rewrite_statement(s.initializer_ref());
        if (s.has_condition()) rewrite_expression(s.condition_ref());
        rewrite_block(const_cast<BlockStmt&>(s.body()));
        if (s.has_step()) rewrite_statement(s.step_ref());
        scopes_.pop_back();
        return;
      }
      case Stmt::Kind::ForIn: {
        auto& s = static_cast<ForInStmt&>(*stmt);
        rewrite_expression(s.container_ref());
        scopes_.emplace_back();
        scopes_.back().insert(s.item_name());
        rewrite_block(const_cast<BlockStmt&>(s.body()));
        scopes_.pop_back();
        return;
      }
      case Stmt::Kind::Switch: {
        auto& s = static_cast<SwitchStmt&>(*stmt);
        rewrite_expression(s.subject_ref());
        for (SwitchCase& arm : s.cases()) {
          if (arm.label) rewrite_expression(arm.label);
          scopes_.emplace_back();
          if (arm.pattern != nullptr) {
            std::vector<std::string> names;
            append_pattern_binding_names(*arm.pattern, names);
            for (const std::string& name : names) scopes_.back().insert(name);
          } else {
            for (const SwitchPatternBinding& b : arm.pattern_bindings)
              if (!b.name.empty() && b.name != "_") scopes_.back().insert(b.name);
          }
          if (arm.body) rewrite_block(*arm.body);
          scopes_.pop_back();
        }
        return;
      }
      case Stmt::Kind::Return: {
        auto& s = static_cast<ReturnStmt&>(*stmt);
        if (s.has_value()) rewrite_expression(s.value_ref());
        return;
      }
      case Stmt::Kind::Expression:
        rewrite_expression(static_cast<ExprStmt&>(*stmt).expr_ref());
        return;
      case Stmt::Kind::DeferredCleanup:
        rewrite_expression(static_cast<DeferredCleanupStmt&>(*stmt).expression_ref());
        return;
      case Stmt::Kind::Label:
        rewrite_statement(static_cast<LabelStmt&>(*stmt).body_ref());
        return;
      case Stmt::Kind::TaskScope:
        rewrite_block(*static_cast<TaskScopeStmt&>(*stmt).body_ref());
        return;
      case Stmt::Kind::Timeout: {
        auto& s = static_cast<TimeoutStmt&>(*stmt);
        rewrite_expression(s.duration_ref());
        rewrite_block(*s.body_ref());
        return;
      }
      case Stmt::Kind::StreamFor: {
        auto& s = static_cast<StreamForStmt&>(*stmt);
        scopes_.emplace_back();
        scopes_.back().insert(s.item_name());
        rewrite_block(*s.body_ref());
        scopes_.pop_back();
        return;
      }
      case Stmt::Kind::Fallback:
        rewrite_expression(static_cast<FallbackStmt&>(*stmt).value_ref());
        return;
      case Stmt::Kind::Resolve:
        rewrite_expression(static_cast<ResolveStmt&>(*stmt).value_ref());
        return;
      default:
        return;
    }
  }

  void rewrite_expression(ExprPtr& expr) {
    if (!expr) return;
    switch (expr->kind()) {
      case Expr::Kind::Name: {
        const auto& name_expr = static_cast<const NameExpr&>(*expr);
        if (!name_expr.is_function_ref() && !is_shadowed(name_expr.name())) {
          const auto found = captures_.find(name_expr.name());
          if (found != captures_.end()) {
            const SourceLocation loc = name_expr.location();
            expr = make_capture_access(found->second, loc);
          }
        }
        return;
      }
      case Expr::Kind::Unary:
        rewrite_expression(static_cast<UnaryExpr&>(*expr).operand_ref());
        return;
      case Expr::Kind::Binary: {
        auto& b = static_cast<BinaryExpr&>(*expr);
        rewrite_expression(b.lhs_ref());
        rewrite_expression(b.rhs_ref());
        // An overloaded operator was replaced by a call to its implementation
        // during checking. The operands now live in that call, so a closure
        // capture mentioned in the expression is reached through it.
        if (b.has_desugared()) rewrite_expression(b.desugared_ref());
        return;
      }
      case Expr::Kind::Call: {
        auto& c = static_cast<CallExpr&>(*expr);
        if (c.callee_expr_ref()) rewrite_expression(c.callee_expr_ref());
        if (c.receiver_ref()) rewrite_expression(c.receiver_ref());
        for (ExprPtr& arg : c.arguments_mut()) rewrite_expression(arg);
        return;
      }
      case Expr::Kind::Conditional: {
        auto& c = static_cast<ConditionalExpr&>(*expr);
        rewrite_expression(c.condition_ref());
        rewrite_expression(c.then_ref());
        rewrite_expression(c.else_ref());
        return;
      }
      case Expr::Kind::Match: {
        auto& match = static_cast<MatchExpr&>(*expr);
        rewrite_expression(match.subject_ref());
        for (MatchArm& arm : match.arms()) {
          if (arm.label) rewrite_expression(arm.label);
          // A pattern binding is visible to the arm's guard and body and
          // shadows a capture of the same name there.
          scopes_.emplace_back();
          if (arm.pattern != nullptr) {
            std::vector<std::string> names;
            append_pattern_binding_names(*arm.pattern, names);
            for (const std::string& name : names) scopes_.back().insert(name);
          } else {
            for (const MatchPatternBinding& binding : arm.pattern_bindings)
              if (!binding.name.empty() && binding.name != "_")
                scopes_.back().insert(binding.name);
          }
          if (arm.guard) rewrite_expression(arm.guard);
          if (arm.body) rewrite_expression(arm.body);
          scopes_.pop_back();
        }
        return;
      }
      case Expr::Kind::Cast:
        rewrite_expression(static_cast<CastExpr&>(*expr).operand_ref());
        return;
      case Expr::Kind::Await:
        rewrite_expression(static_cast<AwaitExpr&>(*expr).operand_ref());
        return;
      case Expr::Kind::Launch: {
        auto& l = static_cast<LaunchExpr&>(*expr);
        if (l.call_mut().callee_expr_ref())
          rewrite_expression(l.call_mut().callee_expr_ref());
        if (l.call_mut().receiver_ref())
          rewrite_expression(l.call_mut().receiver_ref());
        for (ExprPtr& arg : l.call_mut().arguments_mut()) rewrite_expression(arg);
        return;
      }
      case Expr::Kind::Attempt: {
        auto& attempt = static_cast<AttemptExpr&>(*expr);
        if (attempt.subject_ref()) rewrite_expression(attempt.subject_ref());
        if (attempt.form() == AttemptForm::Grouped)
          rewrite_block(attempt.body_ref());
        // Every error arm sees the implicit `error` binding.
        for (AttemptArm& arm : attempt.arms_mut()) {
          scopes_.emplace_back();
          scopes_.back().insert("error");
          rewrite_statement(arm.body);
          scopes_.pop_back();
        }
        return;
      }
      case Expr::Kind::Is:
        rewrite_expression(static_cast<IsExpr&>(*expr).subject_ref());
        return;
      case Expr::Kind::Index: {
        auto& idx = static_cast<IndexExpr&>(*expr);
        rewrite_expression(idx.base_ref());
        rewrite_expression(idx.index_ref());
        return;
      }
      case Expr::Kind::MemberAccess: {
        auto& mem = static_cast<MemberAccessExpr&>(*expr);
        if (!mem.is_enum_variant() && !mem.is_adt_unit_variant() &&
            !mem.folded_constant().is_valid()) {
          rewrite_expression(mem.base_ref());
        }
        return;
      }
      case Expr::Kind::ArrayLiteral:
        for (ExprPtr& el : static_cast<ArrayLiteralExpr&>(*expr).elements_mut())
          rewrite_expression(el);
        return;
      case Expr::Kind::TupleLiteral:
        for (ExprPtr& el : static_cast<TupleLiteralExpr&>(*expr).elements_mut())
          rewrite_expression(el);
        return;
      case Expr::Kind::StructInit: {
        auto& init = static_cast<StructInitExpr&>(*expr);
        for (auto& f : init.field_inits_mut()) rewrite_expression(f.second);
        for (ExprPtr& p : init.positional_inits_mut()) rewrite_expression(p);
        return;
      }
      case Expr::Kind::Closure:
        // Nested closure body has already been moved into its own FunctionDecl.
        return;
      default:
        return;
    }
  }

  std::unordered_map<std::string, ClosureExpr::Capture> captures_;
  Type env_ptr_type_;
  std::vector<std::unordered_set<std::string>> scopes_;
};

}  // namespace

const Symbol* TypeChecker::lookup_symbol_or_capture(const string& name) {
  if (const Symbol* local = symbols_.lookup(name)) return local;
  if (enclosing_frames_.empty()) return nullptr;

  for (size_t idx = enclosing_frames_.size(); idx-- > 0;) {
    const Symbol* outer = enclosing_frames_[idx].symbols.lookup(name);
    if (outer == nullptr) continue;

    bool by_cell = (outer->decl_node && outer->decl_node->is_boxed_capture()) ||
                   (outer->param_node && outer->param_node->boxed_capture);
    if (!by_cell && outer->is_mutable()) {
      if (current_function_body_ && block_mutates_variable(name, *current_function_body_))
        by_cell = true;
      for (size_t k = idx; !by_cell && k < enclosing_frames_.size(); ++k) {
        if (enclosing_frames_[k].body &&
            block_mutates_variable(name, *enclosing_frames_[k].body))
          by_cell = true;
      }
    }
    if (by_cell) {
      if (outer->decl_node) outer->decl_node->set_boxed_capture(true);
      if (outer->param_node) outer->param_node->boxed_capture = true;
    }

    // A `register` binding cannot leave its frame: a closure that outlives the
    // frame would read a register that no longer exists.
    if (outer->register_binding) {
      diagnostics_.error(diag::kTypeMismatch, outer->location,
                         "cannot capture '" + name +
                             "', which was declared with 'register'");
    }

    // A tracked working value is a non-escaping runtime handle whose TIR slot
    // holds the handle pointer, not a T value. Capturing it into a closure
    // would either copy the handle bits as a value or let a closure outlive
    // the handle; both break tracking. Reject with a direct diagnostic and
    // mirror an error symbol so the body does not lower the bad capture.
    if (outer->tracked_working) {
      diagnostics_.error(
          diag::kTypeMismatch, outer->location,
          "cannot capture tracked working value '" + name +
              "'; detach it to a plain value or pass a readonly reference "
              "to the closure instead");
      Symbol mirror{name, Type::error(), outer->binding, outer->location};
      mirror.is_captured = true;
      return symbols_.declare_in_base_scope(move(mirror));
    }

    ClosureExpr::Capture cap;
    cap.name = name;
    cap.field_name = by_cell ? ("__cell_" + name) : name;
    cap.type = outer->type;
    cap.by_cell = by_cell;
    if (!by_cell && !outer->borrowed && !outer->arena_bound &&
        !outer->manual_allocation) {
      auto type_has_destructor = [&](auto&& self, const Type& t,
                                     unordered_set<string>& active) -> bool {
        if (!t.is_valid()) return false;
        if (t.is_array()) return self(self, t.element_type(), active);
        if (t.is_tuple()) {
          for (const Type& el : t.tuple_elements())
            if (self(self, el, active)) return true;
          return false;
        }
        if (t.is_struct()) {
          if (find_destructor(t.struct_name()) != nullptr) return true;
          if (!t.struct_fields().empty() &&
              active.insert(t.struct_name()).second) {
            bool found = false;
            for (const auto& field : t.struct_fields()) {
              if (self(self, field.second, active)) {
                found = true;
                break;
              }
            }
            active.erase(t.struct_name());
            return found;
          }
        }
        return false;
      };
      unordered_set<string> drop_active;
      const bool has_drop =
          type_has_destructor(type_has_destructor, outer->type, drop_active);
      if (outer->shared_allocation || outer->type.is_shared_pointer()) {
        cap.retains_shared = true;
        cap.cleanup_callee = "memory.shared_release";
      } else if ((outer->owns_allocation && !outer->shared_allocation) ||
                 has_drop || type_has_non_shared_owned_resource(outer->type)) {
        cap.transfers_ownership = true;
        cap.cleanup_callee = !outer->cleanup_callee.empty()
                                 ? outer->cleanup_callee
                                 : cleanup_for_type(outer->type);
      } else if (type_has_shared_pointer_capture(outer->type)) {
        cap.retains_shared = true;
        cap.cleanup_callee = "aggregate.owned_drop";
      }
    }

    // The mirror is the binding the closure body sees. It must carry every
    // safety qualifier the outer symbol had, or the closure would re-check a
    // nullable pointer as non-null, a moved owner as live, or an arena-bound
    // value as ordinary storage.
    auto mirror_symbol = [&](Symbol& mirror) {
      mirror.is_captured = true;
      mirror.decl_node = outer->decl_node;
      mirror.param_node = outer->param_node;
      mirror.capture_free_c_symbol = outer->capture_free_c_symbol;
      mirror.allocation_id = outer->allocation_id;
      mirror.moved = outer->moved;
      mirror.owns_allocation = outer->owns_allocation;
      mirror.shared_allocation = outer->shared_allocation;
      mirror.manual_allocation = outer->manual_allocation;
      mirror.arena_id = outer->arena_id;
      mirror.arena_kind = outer->arena_kind;
      mirror.arena_bound = outer->arena_bound;
      mirror.cleanup_callee = outer->cleanup_callee;
      mirror.borrowed = outer->borrowed;
      mirror.mutable_borrow = outer->mutable_borrow;
      mirror.pointee_immutable = outer->pointee_immutable;
      mirror.explicit_borrow = outer->explicit_borrow;
      mirror.borrow_conditional = outer->borrow_conditional;
      mirror.borrow_conditional_absent_null =
          outer->borrow_conditional_absent_null;
      mirror.borrow_owner = outer->borrow_owner;
      mirror.borrow_paths = outer->borrow_paths;
      mirror.borrow_targets = outer->borrow_targets;
      mirror.field_borrows = outer->field_borrows;
      mirror.nullable = outer->nullable;
      mirror.definitely_null = outer->definitely_null;
      mirror.moved_fields = outer->moved_fields;
      mirror.definitely_moved_fields = outer->definitely_moved_fields;
      mirror.uninitialized_fields = outer->uninitialized_fields;
      mirror.initialized_fields = outer->initialized_fields;
      mirror.partially_initialized_fields = outer->partially_initialized_fields;
    };

    // Record the capture on every intermediate active closure from idx up to
    // the innermost closure currently being checked.
    for (size_t c = idx; c < active_closures_.size(); ++c) {
      if (active_closures_[c].captured_names.insert(name).second) {
        active_closures_[c].captures.push_back(cap);
      }
      // Also mirror into intermediate frames' base scopes so nested sibling
      // lookups find it with identical mutability and type.
      if (c + 1 < enclosing_frames_.size()) {
        Symbol mid{name, outer->type, outer->binding, outer->location};
        mirror_symbol(mid);
        enclosing_frames_[c + 1].symbols.declare_in_base_scope(move(mid));
      }
    }

    Symbol mirror{name, outer->type, outer->binding, outer->location};
    mirror_symbol(mirror);
    return symbols_.declare_in_base_scope(move(mirror));
  }
  return nullptr;
}

bool TypeChecker::try_degrade_to_c_fn_ptr(Expr& expr,
                                          const Type& expected_c_fn_type,
                                          const SourceLocation& location) {
  const Type expected_fn = expected_c_fn_type.element_type();
  const Type actual_type = expr.type();
  if (!actual_type.is_valid()) return false;

  // Already a raw C function pointer (`ptr fn(...) -> R` or `ptr function`).
  if (actual_type.is_c_function_pointer()) {
    const Type actual_fn = actual_type.element_type();
    if (!expected_fn.is_any_function() && !actual_fn.is_any_function() &&
        actual_fn != expected_fn) {
      diagnostics_.error(diag::kTypeMismatch, location,
                         "C function pointer of type '" + actual_type.to_string() +
                             "' does not match expected '" +
                             expected_c_fn_type.to_string() + "'");
      return false;
    }
    return true;
  }

  if (!actual_type.is_function()) {
    diagnostics_.error(diag::kTypeMismatch, location,
                       "expected a C function pointer '" +
                           expected_c_fn_type.to_string() + "', not '" +
                           actual_type.to_string() + "'");
    return false;
  }

  if (!expected_fn.is_any_function() && actual_type != expected_fn) {
    diagnostics_.error(diag::kTypeMismatch, location,
                       "closure of type '" + actual_type.to_string() +
                           "' does not match expected C callback signature '" +
                           expected_fn.to_string() + "'");
    return false;
  }

  if (expr.kind() == Expr::Kind::Closure) {
    auto& closure = static_cast<ClosureExpr&>(expr);
    if (!closure.captures().empty()) {
      diagnostics_.error(diag::kTypeMismatch, location,
                         "capturing closure cannot degrade to a C function pointer; "
                         "only capture-free closures can be passed to C-FFI");
      return false;
    }
    closure.set_degrade_to_c_fn_ptr(true);
    expr.set_type(expected_c_fn_type);
    return true;
  }

  if (expr.kind() == Expr::Kind::Name) {
    auto& name = static_cast<NameExpr&>(expr);
    if (name.is_function_ref()) {
      name.set_degrade_to_c_fn_ptr(true);
      expr.set_type(expected_c_fn_type);
      return true;
    }
    if (const Symbol* sym = lookup_symbol_or_capture(name.name())) {
      if (!sym->capture_free_c_symbol.empty()) {
        name.set_degrade_to_c_fn_ptr(true);
        name.set_c_fn_symbol(sym->capture_free_c_symbol);
        expr.set_type(expected_c_fn_type);
        return true;
      }
    }
    diagnostics_.error(diag::kTypeMismatch, location,
                       "capturing closure '" + name.name() +
                           "' cannot degrade to a C function pointer; "
                           "only capture-free closures can be passed to C-FFI");
    return false;
  }

  diagnostics_.error(diag::kTypeMismatch, location,
                     "only a capture-free closure or function can degrade to a C function pointer");
  return false;
}

Type TypeChecker::check_indirect_call(CallExpr& call) {
  const Type callee_type = check_expression(*call.callee_expr_ref());
  if (!callee_type.is_valid()) {
    for (const ExprPtr& arg : call.arguments())
      check_expression(const_cast<Expr&>(*arg));
    return Type::error();
  }

  Type fn_type = Type::error();
  bool is_c_ptr = false;
  if (callee_type.is_function()) {
    fn_type = callee_type;
  } else if (callee_type.is_c_function_pointer()) {
    fn_type = callee_type.element_type();
    is_c_ptr = true;
  } else {
    diagnostics_.error(diag::kTypeMismatch, call.location(),
                       "cannot call a value of non-function type '" +
                           callee_type.to_string() + "'");
    for (const ExprPtr& arg : call.arguments())
      check_expression(const_cast<Expr&>(*arg));
    return Type::error();
  }

  if (fn_type.is_any_function()) {
    diagnostics_.error(diag::kTypeMismatch, call.location(),
                       "cannot call an untyped 'ptr function' directly without a signature");
    for (const ExprPtr& arg : call.arguments())
      check_expression(const_cast<Expr&>(*arg));
    return Type::error();
  }

  call.set_indirect_call(true);
  call.set_c_function_pointer_call(is_c_ptr);

  const auto& expected_params = fn_type.function_parameters();
  if (call.arguments().size() != expected_params.size()) {
    diagnostics_.error(diag::kPrintArity, call.location(),
                       "closure expects " + to_string(expected_params.size()) +
                           " argument" + (expected_params.size() == 1 ? "" : "s") +
                           ", but " + to_string(call.arguments().size()) +
                           " were given");
  }
  const size_t count = min(call.arguments().size(), expected_params.size());
  for (size_t i = 0; i < count; ++i) {
    const Type outer_expected = expected_value_type_;
    expected_value_type_ = expected_params[i];
    const Type arg_type = check_expression(const_cast<Expr&>(*call.arguments()[i]));
    expected_value_type_ = outer_expected;
    if (arg_type.is_valid() && arg_type != expected_params[i]) {
      if (is_null_pointer_literal(*call.arguments()[i]) &&
          expected_params[i].is_pointer()) {
        call.arguments()[i]->set_type(expected_params[i]);
      } else if (is_c_ptr && expected_params[i].is_pointer() &&
                 expected_params[i].element_type().is_void() &&
                 arg_type.is_pointer() && !arg_type.is_owned_pointer() &&
                 !arg_type.is_shared_pointer()) {
        // C ABI: any raw pointer implicitly widens to `void*` (`ptr void`).
      } else if (is_c_ptr && expected_params[i].is_pointer() &&
                 ((expected_params[i].element_type().is_integer() &&
                   expected_params[i].element_type().bit_width() == 8) ||
                  expected_params[i].element_type().is_void()) &&
                 arg_type.is_string()) {
        // C ABI: null-terminated Nirqoba string passes to `const char*` / `void*`.
      } else if (expected_params[i].is_c_function_pointer() &&
          (arg_type.is_function() || arg_type.is_c_function_pointer())) {
        try_degrade_to_c_fn_ptr(const_cast<Expr&>(*call.arguments()[i]),
                                expected_params[i],
                                call.arguments()[i]->location());
      } else {
        diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                           "argument " + to_string(i + 1) + " of closure call must be of type '" +
                               expected_params[i].to_string() + "', not '" +
                               arg_type.to_string() + "'");
      }
    }
  }
  for (size_t i = count; i < call.arguments().size(); ++i) {
    check_expression(const_cast<Expr&>(*call.arguments()[i]));
  }
  return fn_type.function_return_type();
}

Type TypeChecker::check_closure(ClosureExpr& closure) {
  if (!closure.has_body()) return Type::error();

  // Resolve parameter types and optional return type before pushing a new frame.
  vector<Type> param_types;
  param_types.reserve(closure.parameters().size());
  for (Parameter& param : closure.parameters_mut()) {
    param.type = resolve_aggregate_type(param.type);
    param_types.push_back(param.type);
  }
  const bool had_return_annotation = closure.has_return_annotation();
  Type declared_return = had_return_annotation
                             ? resolve_aggregate_type(closure.return_type())
                             : Type::error();

  // Save enclosing function/closure frame onto the stack.
  EnclosingFrame saved;
  saved.symbols = move(symbols_);
  saved.body = current_function_body_;
  saved.return_type = current_return_type_;
  saved.return_shared = current_return_shared_;
  saved.return_resource_domain = move(current_return_resource_domain_);
  saved.return_borrow_parameter = move(current_return_borrow_parameter_);
  saved.return_borrow_allocation_id = current_return_borrow_allocation_id_;
  saved.return_mutable_borrow = current_return_mutable_borrow_;
  saved.inferring_closure_return = inferring_closure_return_;
  saved.loop_depth = loop_depth_;
  saved.switch_depth = switch_depth_;
  saved.function_labels = move(function_labels_);
  saved.deferred_calls = move(deferred_calls_);
  saved.tracking_function_effects = tracking_function_effects_;
  saved.parameter_effects = move(current_parameter_effects_);
  saved.parameter_indices = move(current_parameter_indices_);
  saved.nonnull_proven = move(nonnull_proven_);
  saved.is_closure = !enclosing_frames_.empty();
  enclosing_frames_.push_back(move(saved));
  active_closures_.emplace_back();

  // Enter fresh closure checking environment.
  symbols_ = SymbolTable{};
  symbols_.push_scope();
  current_function_body_ = &closure.body();
  current_return_type_ = declared_return;
  current_return_shared_ = false;
  current_return_resource_domain_.clear();
  current_return_borrow_parameter_.clear();
  current_return_borrow_allocation_id_ = 0;
  current_return_mutable_borrow_ = false;
  inferring_closure_return_ = !had_return_annotation;
  loop_depth_ = 0;
  switch_depth_ = 0;
  function_labels_.clear();
  collect_function_labels(closure.body());
  deferred_calls_.clear();
  tracking_function_effects_ = false;
  current_parameter_effects_.clear();
  current_parameter_indices_.clear();
  nonnull_proven_.clear();

  for (Parameter& param : closure.parameters_mut()) {
    Symbol sym{param.name, param.type, BindingKind::Var, param.location};
    sym.param_node = &param;
    if (!symbols_.declare(move(sym))) {
      diagnostics_.error(diag::kDuplicateName, param.location,
                         "closure parameter '" + param.name + "' is already declared");
    }
  }

  check_block(closure.body_ref());

  Type final_return = current_return_type_;
  if (!final_return.is_valid()) final_return = Type::void_type();
  closure.set_return_type(final_return);

  if (!final_return.is_void() && block_can_fall_through(closure.body())) {
    diagnostics_.error(diag::kMissingReturn, closure.location(),
                       "closure returns '" + final_return.to_string() +
                           "' but control can reach the end of its body without returning a value");
  }

  // Extract discovered captures and restore enclosing frame.
  vector<ClosureExpr::Capture> captures = move(active_closures_.back().captures);
  active_closures_.pop_back();

  EnclosingFrame restored = move(enclosing_frames_.back());
  enclosing_frames_.pop_back();
  symbols_ = move(restored.symbols);
  current_function_body_ = restored.body;
  current_return_type_ = restored.return_type;
  current_return_shared_ = restored.return_shared;
  current_return_resource_domain_ = move(restored.return_resource_domain);
  current_return_borrow_parameter_ = move(restored.return_borrow_parameter);
  current_return_borrow_allocation_id_ = restored.return_borrow_allocation_id;
  current_return_mutable_borrow_ = restored.return_mutable_borrow;
  inferring_closure_return_ = restored.inferring_closure_return;
  loop_depth_ = restored.loop_depth;
  switch_depth_ = restored.switch_depth;
  function_labels_ = move(restored.function_labels);
  deferred_calls_ = move(restored.deferred_calls);
  tracking_function_effects_ = restored.tracking_function_effects;
  current_parameter_effects_ = move(restored.parameter_effects);
  current_parameter_indices_ = move(restored.parameter_indices);
  nonnull_proven_ = move(restored.nonnull_proven);

  // Moving an owned or `Drop`-bearing binding into a closure by value consumes
  // the outer binding so subsequent uses in the enclosing frame are rejected.
  for (const ClosureExpr::Capture& cap : captures) {
    if (cap.by_cell || !cap.transfers_ownership) continue;
    if (const Symbol* outer_sym = symbols_.lookup(cap.name)) {
      if (!outer_sym->moved) {
        if (outer_sym->allocation_id != 0)
          symbols_.mark_allocation_moved(outer_sym->allocation_id);
        symbols_.mark_name_moved(cap.name);
      }
    }
  }

  // Synthesize the closure's implicit function(s) and ClosureEnv_N struct.
  const uint64_t closure_id = next_closure_id_++;
  const string prefix = current_module_.empty() ? "" : (current_module_ + "_");
  const string fn_symbol = "__nrq_closure_" + prefix + to_string(closure_id);
  closure.set_generated_symbol(fn_symbol);

  if (captures.empty()) {
    // Capture-free closure: emit a direct C-ABI function (`__nrq_closure_N_c`)
    // plus a tiny closure-ABI forwarding thunk (`__nrq_closure_N(ptr __env, ...)`).
    const string c_symbol = fn_symbol + "_c";
    closure.set_c_function_symbol(c_symbol);
    closure.set_env_struct_type(Type::error());
    closure.set_captures({});

    // Build wrapper body calling c_symbol(params...).
    auto thunk_body = make_unique<BlockStmt>(closure.location());
    vector<ExprPtr> forward_args;
    forward_args.reserve(closure.parameters().size());
    for (const Parameter& p : closure.parameters()) {
      auto arg = make_unique<NameExpr>(p.location, p.name);
      arg->set_type(p.type);
      forward_args.push_back(move(arg));
    }
    auto forward_call = make_unique<CallExpr>(closure.location(), c_symbol,
                                              move(forward_args));
    forward_call->set_resolved_symbol(c_symbol);
    forward_call->set_type(final_return);
    if (final_return.is_void()) {
      thunk_body->statements().push_back(
          make_unique<ExprStmt>(closure.location(), move(forward_call)));
    } else {
      thunk_body->statements().push_back(
          make_unique<ReturnStmt>(closure.location(), move(forward_call)));
    }

    // 1. Direct C-ABI function owning the closure body.
    // Pointer parameters of a closure are non-owning (neither C-FFI callbacks
    // nor indirect closure calls transfer Nirqoba owned-pointer cleanup).
    vector<Parameter> c_params = closure.parameters();
    for (Parameter& p : c_params) {
      if (p.type.is_pointer() && !p.type.is_c_function_pointer()) {
        p.borrowed = true;
        p.mutable_borrow = true;
      }
    }
    auto c_decl = make_unique<FunctionDecl>(
        final_return, c_symbol, move(c_params), closure.take_body(),
        closure.location(), Visibility::Private);
    pending_closure_functions_.push_back(
        PendingClosureFunction{current_program_, move(c_decl)});

    // 2. Closure-ABI thunk taking leading `ptr void __env`.
    vector<Parameter> thunk_params;
    thunk_params.reserve(closure.parameters().size() + 1);
    Parameter env_param;
    env_param.name = "__env";
    env_param.type = Type::pointer_type(Type::void_type());
    env_param.location = closure.location();
    env_param.borrowed = true;
    env_param.mutable_borrow = true;
    thunk_params.push_back(move(env_param));
    for (Parameter p : closure.parameters()) {
      if (p.type.is_pointer() && !p.type.is_c_function_pointer()) {
        p.borrowed = true;
        p.mutable_borrow = true;
      }
      thunk_params.push_back(move(p));
    }
    auto thunk_decl = make_unique<FunctionDecl>(
        final_return, fn_symbol, move(thunk_params), move(thunk_body),
        closure.location(), Visibility::Private);
    pending_closure_functions_.push_back(
        PendingClosureFunction{current_program_, move(thunk_decl)});
  } else {
    // Capturing closure: synthesize `ClosureEnv_N` and rewrite body references.
    const string env_name = "ClosureEnv_" + prefix + to_string(closure_id);
    vector<pair<string, Type>> env_fields;
    env_fields.reserve(captures.size());
    for (const auto& cap : captures) {
      env_fields.emplace_back(cap.field_name,
                              cap.by_cell ? Type::pointer_type(cap.type) : cap.type);
    }
    const Type env_struct = Type::struct_type(env_name, move(env_fields));
    register_generated_struct(env_struct);
    const Type env_ptr_type = Type::pointer_type(env_struct);
    closure.set_env_struct_type(env_struct);

    ClosureBodyRewriter rewriter(captures, env_ptr_type, closure.parameters());
    rewriter.rewrite_block(closure.body_ref());

    vector<Parameter> impl_params;
    impl_params.reserve(closure.parameters().size() + 1);
    Parameter env_param;
    env_param.name = "__env";
    env_param.type = env_ptr_type;
    env_param.location = closure.location();
    env_param.borrowed = true;
    env_param.mutable_borrow = true;
    impl_params.push_back(move(env_param));
    for (Parameter p : closure.parameters()) {
      if (p.type.is_pointer() && !p.type.is_c_function_pointer()) {
        p.borrowed = true;
        p.mutable_borrow = true;
      }
      impl_params.push_back(move(p));
    }

    auto impl_decl = make_unique<FunctionDecl>(
        final_return, fn_symbol, move(impl_params), closure.take_body(),
        closure.location(), Visibility::Private);
    pending_closure_functions_.push_back(
        PendingClosureFunction{current_program_, move(impl_decl)});
    closure.set_captures(move(captures));
  }

  return Type::function_type(move(param_types), final_return);
}

std::string TypeChecker::ensure_function_ref_thunk(const FunctionSignature& sig,
                                                   const SourceLocation& location) {
  string thunk_sym = "__nrq_fn_thunk_" + sig.symbol;
  if (!generated_fn_thunks_.insert(thunk_sym).second) return thunk_sym;

  vector<Parameter> params;
  params.reserve(sig.parameter_types.size() + 1);
  Parameter env_param;
  env_param.name = "__env";
  env_param.type = Type::pointer_type(Type::void_type());
  env_param.location = location;
  env_param.borrowed = true;
  env_param.mutable_borrow = true;
  params.push_back(move(env_param));

  vector<ExprPtr> call_args;
  call_args.reserve(sig.parameter_types.size());
  for (size_t i = 0; i < sig.parameter_types.size(); ++i) {
    const string pname = "__arg" + to_string(i);
    Parameter p;
    p.name = pname;
    p.type = sig.parameter_types[i];
    p.location = location;
    if (i < sig.parameter_borrowed.size()) p.borrowed = sig.parameter_borrowed[i];
    if (i < sig.parameter_mutable_borrow.size())
      p.mutable_borrow = sig.parameter_mutable_borrow[i];
    if (p.type.is_pointer() && !p.type.is_c_function_pointer() && !p.borrowed) {
      p.borrowed = true;
      p.mutable_borrow = true;
    }
    params.push_back(move(p));

    auto arg = make_unique<NameExpr>(location, pname);
    arg->set_type(sig.parameter_types[i]);
    call_args.push_back(move(arg));
  }

  auto forward = make_unique<CallExpr>(location, sig.symbol, move(call_args));
  forward->set_resolved_symbol(sig.symbol);
  forward->set_type(sig.return_type);

  auto body = make_unique<BlockStmt>(location);
  if (sig.return_type.is_void()) {
    body->statements().push_back(make_unique<ExprStmt>(location, move(forward)));
  } else {
    body->statements().push_back(make_unique<ReturnStmt>(location, move(forward)));
  }

  pending_closure_functions_.push_back(PendingClosureFunction{
      current_program_, make_unique<FunctionDecl>(
                           sig.return_type, thunk_sym, move(params),
                           move(body), location, Visibility::Private)});
  return thunk_sym;
}

}  // namespace nirq
