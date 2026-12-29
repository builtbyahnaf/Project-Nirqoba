// Compile-time evaluation: comptime function execution, constant folding of
// aggregate values, type introspection and static assertions.
//
// The evaluator is a small, deterministic interpreter over the checked AST. It
// has no access to the host file system, process environment, clock or random
// sources, and every loop iteration and call spends a bounded budget so a
// non-terminating program is reported instead of hanging the compiler.

#include "nirqoba/Sema/TypeChecker.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "nirqoba/Lowering/DataLayout.h"
#include "nirqoba/Platform/TargetPlatform.h"

namespace nirq {

namespace {

// Evaluation budgets. Chosen to let ordinary compile-time construction,
// tables and loops finish comfortably while stopping a runaway interpreter in
// a fraction of a second.
constexpr long long kMaxSteps = 200000;
constexpr long long kMaxNodes = 100000;
constexpr int kMaxCallDepth = 64;
constexpr std::size_t kMaxElements = 1024;

bool is_introspection_builtin(const std::string& name) {
  return name == "sizeof" || name == "alignof" || name == "type_name" ||
         name == "is_integer_type" || name == "is_float_type" ||
         name == "is_bool_type" || name == "is_pointer_type" ||
         name == "is_array_type" || name == "is_struct_type" ||
         name == "is_enum_type" || name == "is_unsigned_type";
}

// A type whose storage size and alignment are fixed properties of the
// declaration. Direct uses of `sizeof`/`alignof` reject container handles
// (views, SoA, dynamic arrays) the same way the runtime allocator helpers do:
// they have no source-level byte size to hand out as an allocation size.
// Stored inside another aggregate their header still occupies its known bytes,
// so the aggregate keeps a fixed layout. Strings and pointers are 8-byte
// values and stay measurable.
bool has_fixed_layout(const Type& type, bool nested = false, int depth = 0) {
  if (depth > 64 || !type.is_valid()) return false;
  if (type.is_array_view() || type.is_soa() || type.is_dynamic_array())
    return nested;
  if (type.is_string() || type.is_pointer() || type.is_managed_pointer())
    return true;
  if (type.is_array()) {
    if (type.array_length() > 1000000) return false;
    return has_fixed_layout(type.element_type(), true, depth + 1);
  }
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements()) {
      if (!has_fixed_layout(element, true, depth + 1)) return false;
    }
    return true;
  }
  if (type.is_struct()) {
    for (const auto& field : type.struct_fields()) {
      if (!has_fixed_layout(field.second, true, depth + 1)) return false;
    }
    return true;
  }
  if (type.is_adt()) {
    for (const AdtVariant& variant : type.adt_variants()) {
      for (const Type& payload : variant.payload_types) {
        if (!has_fixed_layout(payload, true, depth + 1)) return false;
      }
    }
    return true;
  }
  return type.byte_size() != 0 || type.is_function() || type.is_task() ||
         type.is_channel() || type.is_stream() || type.is_owned_array();
}

// Computes the value of one type-introspection builtin for an already
// resolved type. Shared by Sema (which validates the written type) and the
// evaluator (which folds the same expression inside a comptime initializer).
bool compute_introspection(const std::string& callee, const Type& measured,
                           FoldedConstant& out, std::string& error) {
  if (callee == "type_name") {
    out = FoldedConstant{};
    out.kind = FoldedConstant::Kind::String;
    out.string_value = measured.to_string();
    return true;
  }
  if (callee == "sizeof" || callee == "alignof") {
    if (!measured.is_valid() || measured.is_void() ||
        !has_fixed_layout(measured)) {
      error = "'" + callee +
              "' needs a type with a fixed layout, found " +
              measured.to_string();
      return false;
    }
    const uint64_t value =
        callee == "sizeof" ? nirq::type_size(measured)
                           : nirq::type_alignment(measured);
    out = FoldedConstant{};
    out.kind = FoldedConstant::Kind::Int;
    out.int_value = static_cast<long long>(value);
    return true;
  }
  bool result = false;
  if (callee == "is_integer_type") {
    result = measured.is_integer() && !measured.is_enum();
  } else if (callee == "is_float_type") {
    result = measured.is_float();
  } else if (callee == "is_bool_type") {
    result = measured.is_bool();
  } else if (callee == "is_pointer_type") {
    result = measured.is_pointer() || measured.is_managed_pointer();
  } else if (callee == "is_array_type") {
    result = measured.is_array();
  } else if (callee == "is_struct_type") {
    result = measured.is_struct();
  } else if (callee == "is_enum_type") {
    result = measured.is_enum() || measured.is_adt();
  } else if (callee == "is_unsigned_type") {
    result = measured.is_unsigned_integer();
  } else {
    error = "unknown compile-time builtin '" + callee + "'";
    return false;
  }
  out = FoldedConstant{};
  out.kind = FoldedConstant::Kind::Bool;
  out.bool_value = result;
  return true;
}

}  // namespace

// ---------------------------------------------------------------------------
// TypeChecker::ComptimeEvaluator
// ---------------------------------------------------------------------------

class TypeChecker::ComptimeEvaluator {
 public:
  explicit ComptimeEvaluator(TypeChecker& checker) : checker_(checker) {}

  bool evaluate_expression(const Expr& expr, const Type& expected,
                           FoldedConstant& out) {
    Value value;
    if (!eval_expr(expr, expected, value)) return false;
    if (!assignable(expected, value.type)) {
      error_ = "expected a value of type '" + expected.to_string() +
               "', found '" + value.type.to_string() + "'";
      return false;
    }
    out = value.constant;
    return true;
  }

  const std::string& error() const { return error_; }

 private:
  struct Value {
    Type type;
    FoldedConstant constant;
  };

  struct Local {
    Value value;
    bool assignable = false;
  };

  struct Flow {
    enum class Kind { Normal, Break, Continue, Return };
    Kind kind = Kind::Normal;
    Value value;
  };

  TypeChecker& checker_;
  std::string error_;
  long long steps_ = 0;
  long long nodes_ = 0;
  int call_depth_ = 0;
  int loop_depth_ = 0;
  // A cell points at a local's constant while the right-hand side is still
  // being evaluated, and that evaluation may enter a nested comptime call.
  // A deque never relocates its scopes on push, so those pointers keep
  // addressing the caller's frame across the call.
  std::deque<std::unordered_map<std::string, Local>> scopes_;
  std::vector<Type> return_types_;
  // Concrete clones of generic comptime templates. A clone is keyed by the
  // template and its concrete type/value arguments, so repeated calls share one
  // lowered body. Clones live for the evaluator's lifetime (one constant or
  // assertion evaluation).
  std::unordered_map<std::string, std::unique_ptr<FunctionDecl>>
      generic_call_cache_;

  bool charge_node() {
    if (++nodes_ > kMaxNodes) {
      error_ = "compile-time evaluation exceeded the expression limit (" +
               std::to_string(kMaxNodes) + ")";
      return false;
    }
    return charge_step();
  }

  bool charge_step() {
    if (++steps_ > kMaxSteps) {
      error_ = "compile-time evaluation exceeded the step limit (" +
               std::to_string(kMaxSteps) + ")";
      return false;
    }
    return true;
  }

  bool fail(std::string message) {
    if (error_.empty()) error_ = std::move(message);
    return false;
  }

  // -- type classification helpers -----------------------------------------

  bool assignable(const Type& target, const Type& value) const {
    if (!target.is_valid()) return true;
    if (!value.is_valid()) return false;
    return target == value;
  }

  bool is_scalar(const Type& type) const {
    return type.is_integer() || type.is_float() || type.is_bool() ||
           type.is_char() || type.is_string();
  }

  static uint64_t int_width_mask(int width) {
    return width >= 64 ? ~uint64_t{0} : ((uint64_t{1} << width) - 1);
  }

  // Wraps an integer result to the declared type's width and signedness. This
  // matches the runtime's LLVM wrapping arithmetic so compile-time folding and
  // runtime execution produce the same value for every integer type.
  static long long normalize_int_value(long long value, const Type& type) {
    if (!type.is_integer() || type.is_enum()) return value;
    const int width = type.bit_width();
    if (width <= 0 || width >= 64) return value;
    const uint64_t mask = int_width_mask(width);
    uint64_t bits = static_cast<uint64_t>(value) & mask;
    if (type.is_signed_integer()) {
      const uint64_t sign = uint64_t{1} << (width - 1);
      if ((bits & sign) != 0) bits |= ~mask;
    }
    return static_cast<long long>(bits);
  }

  Value make_int(long long value, const Type& type,
                 FoldedConstant::Kind kind = FoldedConstant::Kind::Int) {
    Value out;
    out.type = type.is_valid() ? type : Type::int_type();
    if (out.type.is_integer() && !out.type.is_enum())
      value = normalize_int_value(value, out.type);
    out.constant.kind = kind;
    out.constant.int_value = value;
    return out;
  }

  // -- local environment ----------------------------------------------------

  Local* lookup_local_mut(const std::string& name) {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
      auto found = it->find(name);
      if (found != it->end()) return &found->second;
    }
    return nullptr;
  }

  bool declare_local(const std::string& name, const Value& value,
                     bool assignable_flag) {
    if (scopes_.empty()) {
      error_ = "internal: no compile-time scope";
      return false;
    }
    auto& scope = scopes_.back();
    if (scope.find(name) != scope.end()) {
      error_ = "compile-time variable '" + name + "' is already declared";
      return false;
    }
    Local local;
    local.value = value;
    local.assignable = assignable_flag;
    scope.emplace(name, std::move(local));
    return true;
  }

  // -- constant catalog access ---------------------------------------------

  bool lookup_const(const ConstInfo* info, Value& out) {
    if (info == nullptr) return fail("unknown compile-time constant");
    const std::string key = info->module_name.empty()
                                ? info->name
                                : info->module_name + "." + info->name;
    if (!checker_.ensure_const_evaluated(key)) {
      return fail("constant '" + info->name +
                  "' could not be evaluated at compile time");
    }
    const auto stored = checker_.consts_.find(key);
    if (stored == checker_.consts_.end() ||
        !stored->second.value.is_valid()) {
      return fail("constant '" + info->name + "' has no compile-time value");
    }
    out.type = stored->second.type;
    out.constant = stored->second.value;
    return true;
  }

  // -- structural equality --------------------------------------------------

  bool deep_equal(const FoldedConstant& lhs, const FoldedConstant& rhs) const {
    if (lhs.kind != rhs.kind) return false;
    switch (lhs.kind) {
      case FoldedConstant::Kind::None:
        return true;
      case FoldedConstant::Kind::Int:
        return lhs.int_value == rhs.int_value;
      case FoldedConstant::Kind::Float:
        return lhs.float_value == rhs.float_value;
      case FoldedConstant::Kind::Bool:
        return lhs.bool_value == rhs.bool_value;
      case FoldedConstant::Kind::Char:
        return lhs.char_value == rhs.char_value;
      case FoldedConstant::Kind::String:
        return lhs.string_value == rhs.string_value;
      case FoldedConstant::Kind::EnumVariant:
        if (lhs.variant_tag != rhs.variant_tag ||
            lhs.variant_name != rhs.variant_name ||
            lhs.elements.size() != rhs.elements.size())
          return false;
        for (std::size_t i = 0; i < lhs.elements.size(); ++i) {
          if (!deep_equal(lhs.elements[i], rhs.elements[i])) return false;
        }
        return true;
      case FoldedConstant::Kind::Array:
      case FoldedConstant::Kind::Tuple:
      case FoldedConstant::Kind::Struct: {
        if (lhs.kind == FoldedConstant::Kind::Struct &&
            lhs.type_name != rhs.type_name)
          return false;
        if (lhs.elements.size() != rhs.elements.size()) return false;
        for (std::size_t i = 0; i < lhs.elements.size(); ++i) {
          if (!deep_equal(lhs.elements[i], rhs.elements[i])) return false;
        }
        return true;
      }
    }
    return false;
  }

  // -- binary/unary scalar evaluation --------------------------------------

  bool apply_binary(BinaryOp op, const Value& left, const Value& right,
                    const Type& expected, Value& out) {
    // Logical operators expect bool operands.
    if (op == BinaryOp::LogicalAnd || op == BinaryOp::LogicalOr) {
      if (left.constant.kind != FoldedConstant::Kind::Bool ||
          right.constant.kind != FoldedConstant::Kind::Bool)
        return fail("logical operators require boolean compile-time operands");
      out = Value{};
      out.type = Type::bool_type();
      out.constant.kind = FoldedConstant::Kind::Bool;
      out.constant.bool_value = op == BinaryOp::LogicalAnd
                                    ? (left.constant.bool_value &&
                                       right.constant.bool_value)
                                    : (left.constant.bool_value ||
                                       right.constant.bool_value);
      return true;
    }

    // Equality over scalars and aggregates.
    if (op == BinaryOp::Equal || op == BinaryOp::NotEqual) {
      bool equal = deep_equal(left.constant, right.constant);
      if (left.constant.kind == FoldedConstant::Kind::Char &&
          right.constant.kind == FoldedConstant::Kind::Char)
        equal = left.constant.char_value == right.constant.char_value;
      out = Value{};
      out.type = Type::bool_type();
      out.constant.kind = FoldedConstant::Kind::Bool;
      out.constant.bool_value = op == BinaryOp::Equal ? equal : !equal;
      return true;
    }

    const bool ordering = op == BinaryOp::Less || op == BinaryOp::LessEqual ||
                          op == BinaryOp::Greater ||
                          op == BinaryOp::GreaterEqual;

    if (left.constant.kind == FoldedConstant::Kind::String &&
        right.constant.kind == FoldedConstant::Kind::String) {
      if (op == BinaryOp::Add) {
        out = Value{};
        out.type = Type::string_type();
        out.constant.kind = FoldedConstant::Kind::String;
        out.constant.string_value =
            left.constant.string_value + right.constant.string_value;
        return true;
      }
      if (ordering) {
        const int cmp = left.constant.string_value.compare(
            right.constant.string_value);
        out = Value{};
        out.type = Type::bool_type();
        out.constant.kind = FoldedConstant::Kind::Bool;
        switch (op) {
          case BinaryOp::Less: out.constant.bool_value = cmp < 0; break;
          case BinaryOp::LessEqual: out.constant.bool_value = cmp <= 0; break;
          case BinaryOp::Greater: out.constant.bool_value = cmp > 0; break;
          default: out.constant.bool_value = cmp >= 0; break;
        }
        return true;
      }
      return fail("operator is not supported on strings at compile time");
    }

    if ((left.constant.kind == FoldedConstant::Kind::Char ||
         left.constant.kind == FoldedConstant::Kind::Int) &&
        (right.constant.kind == FoldedConstant::Kind::Char ||
         right.constant.kind == FoldedConstant::Kind::Int)) {
      const long long lhs = left.constant.kind == FoldedConstant::Kind::Char
                                ? static_cast<long long>(
                                      left.constant.char_value)
                                : left.constant.int_value;
      const long long rhs = right.constant.kind == FoldedConstant::Kind::Char
                                ? static_cast<long long>(
                                      right.constant.char_value)
                                : right.constant.int_value;
      if (ordering) {
        const bool use_unsigned =
            left.type.is_unsigned_integer() ||
            right.type.is_unsigned_integer() ||
            (left.type.is_integer() && left.type.is_unsigned_integer());
        const uint64_t ul = static_cast<uint64_t>(lhs);
        const uint64_t ur = static_cast<uint64_t>(rhs);
        auto less = [&]() {
          return use_unsigned ? ul < ur : lhs < rhs;
        };
        auto equal = [&]() {
          return use_unsigned ? ul == ur : lhs == rhs;
        };
        out = Value{};
        out.type = Type::bool_type();
        out.constant.kind = FoldedConstant::Kind::Bool;
        switch (op) {
          case BinaryOp::Less: out.constant.bool_value = less(); break;
          case BinaryOp::LessEqual:
            out.constant.bool_value = less() || equal();
            break;
          case BinaryOp::Greater: out.constant.bool_value = !less() && !equal();
            break;
          default: out.constant.bool_value = !less(); break;
        }
        return true;
      }
      if (left.constant.kind == FoldedConstant::Kind::Char &&
          right.constant.kind == FoldedConstant::Kind::Char &&
          op == BinaryOp::Add) {
        // Text-facing code rarely adds characters; refuse rather than pick a
        // surprising numeric meaning.
        return fail("arithmetic on 'char' is not supported at compile time");
      }
      const Type result_type =
          left.constant.kind == FoldedConstant::Kind::Char &&
                  right.constant.kind == FoldedConstant::Kind::Char
              ? Type::char_type()
              : (left.type.is_integer() ? left.type
                                        : (expected.is_integer()
                                               ? expected
                                               : Type::int_type()));
      const int width =
          result_type.is_integer() && !result_type.is_enum()
              ? result_type.bit_width()
              : 64;
      const bool unsigned_result = result_type.is_unsigned_integer();
      const uint64_t mask = int_width_mask(width);
      const uint64_t ul = static_cast<uint64_t>(lhs);
      const uint64_t ur = static_cast<uint64_t>(rhs);
      uint64_t result_bits = 0;
      switch (op) {
        case BinaryOp::Add: result_bits = ul + ur; break;
        case BinaryOp::Subtract: result_bits = ul - ur; break;
        case BinaryOp::Multiply: result_bits = ul * ur; break;
        case BinaryOp::Divide:
        case BinaryOp::Remainder: {
          if (unsigned_result) {
            const uint64_t dl = ul & mask;
            const uint64_t dr = ur & mask;
            if (dr == 0)
              return fail(op == BinaryOp::Divide
                              ? "division by zero in compile-time expression"
                              : "remainder by zero in compile-time expression");
            result_bits = op == BinaryOp::Divide ? dl / dr : dl % dr;
          } else {
            if (rhs == 0)
              return fail(op == BinaryOp::Divide
                              ? "division by zero in compile-time expression"
                              : "remainder by zero in compile-time expression");
            const long long min_value =
                width >= 64 ? std::numeric_limits<long long>::min()
                            : -(1LL << (width - 1));
            if (lhs == min_value && rhs == -1) {
              if (op == BinaryOp::Divide)
                return fail("overflow in compile-time division");
              result_bits = 0;
            } else {
              result_bits = static_cast<uint64_t>(
                  op == BinaryOp::Divide ? lhs / rhs : lhs % rhs);
            }
          }
          break;
        }
        case BinaryOp::BitwiseAnd: result_bits = ul & ur; break;
        case BinaryOp::BitwiseOr: result_bits = ul | ur; break;
        case BinaryOp::BitwiseXor: result_bits = ul ^ ur; break;
        case BinaryOp::ShiftLeft:
        case BinaryOp::ShiftRight: {
          const Type shift_type =
              left.type.is_integer() && !left.type.is_enum() ? left.type
                                                             : result_type;
          const int shift_width = shift_type.bit_width();
          if (rhs < 0 ||
              static_cast<uint64_t>(rhs) >=
                  static_cast<uint64_t>(shift_width))
            return fail("shift amount is out of range at compile time");
          const unsigned count = static_cast<unsigned>(rhs);
          if (op == BinaryOp::ShiftLeft) {
            result_bits = ul << count;
          } else if (shift_type.is_signed_integer()) {
            uint64_t shifted = ul >> count;
            if (shift_width >= 64 && count > 0 && ((ul >> 63) & 1) != 0)
              shifted |= ~uint64_t{0} << (64 - count);
            result_bits = shifted;
          } else {
            result_bits = ul >> count;
          }
          break;
        }
        case BinaryOp::Exponentiate: {
          if (!right.type.is_unsigned_integer() && rhs < 0)
            return fail("negative exponent is not an integer compile-time result");
          uint64_t base = ul;
          uint64_t exp = ur;
          uint64_t acc = 1;
          while (exp > 0) {
            if (!charge_step()) return false;
            if ((exp & 1) != 0) acc *= base;
            exp >>= 1;
            if (exp > 0) base *= base;
          }
          result_bits = acc;
          break;
        }
        default:
          return fail("operator is not supported on integers at compile time");
      }
      out = make_int(static_cast<long long>(result_bits), result_type);
      return true;
    }

    if (left.constant.kind == FoldedConstant::Kind::Float &&
        right.constant.kind == FoldedConstant::Kind::Float) {
      const double lhs = left.constant.float_value;
      const double rhs = right.constant.float_value;
      if (ordering) {
        out = Value{};
        out.type = Type::bool_type();
        out.constant.kind = FoldedConstant::Kind::Bool;
        switch (op) {
          case BinaryOp::Less: out.constant.bool_value = lhs < rhs; break;
          case BinaryOp::LessEqual: out.constant.bool_value = lhs <= rhs; break;
          case BinaryOp::Greater: out.constant.bool_value = lhs > rhs; break;
          default: out.constant.bool_value = lhs >= rhs; break;
        }
        return true;
      }
      double result = 0.0;
      switch (op) {
        case BinaryOp::Add: result = lhs + rhs; break;
        case BinaryOp::Subtract: result = lhs - rhs; break;
        case BinaryOp::Multiply: result = lhs * rhs; break;
        case BinaryOp::Divide:
          if (rhs == 0.0)
            return fail("division by zero in compile-time expression");
          result = lhs / rhs;
          break;
        case BinaryOp::Exponentiate: result = std::pow(lhs, rhs); break;
        default:
          return fail("operator is not supported on floats at compile time");
      }
      out = Value{};
      out.type = left.type.is_float() ? left.type : Type::f64_type();
      out.constant.kind = FoldedConstant::Kind::Float;
      out.constant.float_value = result;
      return true;
    }

    if (left.constant.kind == FoldedConstant::Kind::Bool &&
        right.constant.kind == FoldedConstant::Kind::Bool) {
      // Only equality and logical operators make sense on bools; ordering is
      // rejected for clarity.
      return fail("operator is not supported on booleans at compile time");
    }

    return fail("compile-time operands have incompatible types '" +
                left.type.to_string() + "' and '" + right.type.to_string() +
                "'");
  }

  // -- pattern matching -----------------------------------------------------

  Type pattern_binding_type(const PatternBinding& binding,
                            const Type& fallback) {
    if (binding.type.is_valid()) {
      const Type resolved = checker_.resolve_aggregate_type(binding.type);
      if (resolved.is_valid()) return resolved;
    }
    return fallback;
  }

  bool bind_pattern_value(const Pattern& pattern, const Value& subject,
                          std::unordered_map<std::string, Value>& bindings) {
    const std::string& name = pattern.binding.name;
    if (name.empty() || name == "_") return true;
    Value bound = subject;
    const Type declared = pattern_binding_type(pattern.binding, subject.type);
    if (declared.is_valid()) {
      if (!assignable(declared, subject.type) && subject.type.is_valid() &&
          !declared.is_readonly_reference())
        return false;
      bound.type = declared;
    }
    bindings[name] = bound;
    return true;
  }

  bool literal_matches(const Pattern& pattern, const Value& subject) {
    const FoldedConstant& value = subject.constant;
    switch (pattern.literal_kind) {
      case PatternLiteralKind::Integer:
        return value.kind == FoldedConstant::Kind::Int &&
               value.int_value == pattern.int_value;
      case PatternLiteralKind::Float:
        return value.kind == FoldedConstant::Kind::Float &&
               value.float_value == pattern.float_value;
      case PatternLiteralKind::Char:
        if (value.kind == FoldedConstant::Kind::Char)
          return static_cast<long long>(value.char_value) == pattern.int_value;
        return value.kind == FoldedConstant::Kind::Int &&
               value.int_value == pattern.int_value;
      case PatternLiteralKind::Bool:
        return value.kind == FoldedConstant::Kind::Bool &&
               value.bool_value == pattern.bool_value;
      case PatternLiteralKind::String:
        return value.kind == FoldedConstant::Kind::String &&
               value.string_value == pattern.string_value;
      case PatternLiteralKind::EnumVariant:
        if (value.kind == FoldedConstant::Kind::Int)
          return value.int_value == pattern.resolved_enum_value;
        return value.kind == FoldedConstant::Kind::EnumVariant &&
               value.variant_name == pattern.enum_variant_name;
      case PatternLiteralKind::AdtUnitVariant:
        return value.kind == FoldedConstant::Kind::EnumVariant &&
               (pattern.resolved_adt_tag < 0 ||
                value.variant_tag == pattern.resolved_adt_tag);
      case PatternLiteralKind::None: {
        // Before semantic analysis fills the literal fields (a comptime call
        // folded ahead of body checking), fall back to the source expression.
        if (!pattern.literal_expr) return true;
        Value label;
        if (!eval_expr(*pattern.literal_expr, subject.type, label)) {
          error_.clear();
          return false;
        }
        return deep_equal(label.constant, value);
      }
    }
    return true;
  }

  bool read_range_endpoint(const Pattern* endpoint, long long& value) {
    if (endpoint == nullptr) return false;
    if (endpoint->kind == PatternKind::Literal) {
      if (endpoint->literal_kind == PatternLiteralKind::Integer ||
          endpoint->literal_kind == PatternLiteralKind::Char) {
        value = endpoint->int_value;
        return true;
      }
      if (endpoint->literal_kind == PatternLiteralKind::None &&
          endpoint->literal_expr) {
        Value folded;
        if (eval_expr(*endpoint->literal_expr, Type::int_type(), folded)) {
          if (folded.constant.kind == FoldedConstant::Kind::Int) {
            value = folded.constant.int_value;
            return true;
          }
          if (folded.constant.kind == FoldedConstant::Kind::Char) {
            value = static_cast<long long>(folded.constant.char_value);
            return true;
          }
        }
        error_.clear();
      }
      return false;
    }
    if (endpoint->kind == PatternKind::Binding &&
        !endpoint->binding.name.empty()) {
      if (const ConstInfo* info = checker_.find_const(endpoint->binding.name)) {
        if (info->value.kind == FoldedConstant::Kind::Int) {
          value = info->value.int_value;
          return true;
        }
        if (info->value.kind == FoldedConstant::Kind::Char) {
          value = static_cast<long long>(info->value.char_value);
          return true;
        }
      }
    }
    return false;
  }

  bool resolve_enum_pattern_value(const Pattern& pattern,
                                  const Type& subject_type,
                                  long long& value) {
    if (pattern.resolved_enum_value != 0) {
      value = pattern.resolved_enum_value;
      return true;
    }
    std::string enum_name = pattern.enum_type_name;
    if (enum_name.empty()) enum_name = pattern.pattern_enum_name;
    if (enum_name.empty() && subject_type.is_enum())
      enum_name = subject_type.enum_name();
    const std::string variant_name =
        !pattern.enum_variant_name.empty() ? pattern.enum_variant_name
                                           : pattern.pattern_variant_name;
    if (const EnumInfo* info = checker_.find_enum(enum_name)) {
      for (const auto& variant : info->variants) {
        if (variant.first == variant_name) {
          value = variant.second;
          return true;
        }
      }
    }
    value = pattern.resolved_enum_value;
    return false;
  }

  bool match_pattern(const Pattern& pattern, const Value& subject,
                     std::unordered_map<std::string, Value>& bindings) {
    if (!charge_step()) return false;
    switch (pattern.kind) {
      case PatternKind::Wildcard:
      case PatternKind::Rest:
        return true;
      case PatternKind::Binding: {
        if (pattern.subpattern &&
            !match_pattern(*pattern.subpattern, subject, bindings))
          return false;
        return bind_pattern_value(pattern, subject, bindings);
      }
      case PatternKind::Literal:
        return literal_matches(pattern, subject);
      case PatternKind::Range: {
        long long value = 0;
        if (subject.constant.kind == FoldedConstant::Kind::Int) {
          value = subject.constant.int_value;
        } else if (subject.constant.kind == FoldedConstant::Kind::Char) {
          value = static_cast<long long>(subject.constant.char_value);
        } else {
          return false;
        }
        long long low = pattern.range_low;
        long long high = pattern.range_high;
        long long endpoint_value = 0;
        if (pattern.range_lower &&
            read_range_endpoint(pattern.range_lower.get(), endpoint_value))
          low = endpoint_value;
        if (pattern.range_upper &&
            read_range_endpoint(pattern.range_upper.get(), endpoint_value))
          high = endpoint_value;
        if (value < low) return false;
        return pattern.range_inclusive ? value <= high : value < high;
      }
      case PatternKind::Or: {
        for (const auto& alternative : pattern.elements) {
          if (!alternative) return true;
          std::unordered_map<std::string, Value> alternative_bindings;
          if (match_pattern(*alternative, subject, alternative_bindings)) {
            for (auto& entry : alternative_bindings)
              bindings[entry.first] = std::move(entry.second);
            return true;
          }
        }
        return false;
      }
      case PatternKind::Variant: {
        if (subject.constant.kind == FoldedConstant::Kind::Int) {
          long long enum_value = 0;
          resolve_enum_pattern_value(pattern, subject.type, enum_value);
          return subject.constant.int_value == enum_value;
        }
        if (subject.constant.kind != FoldedConstant::Kind::EnumVariant)
          return false;
        const FoldedConstant& value = subject.constant;
        const bool tag_matches =
            pattern.resolved_adt_tag >= 0
                ? value.variant_tag == pattern.resolved_adt_tag
                : value.variant_name == pattern.pattern_variant_name;
        if (!tag_matches) return false;
        std::vector<Type> payload_types;
        if (subject.type.is_adt()) {
          for (const AdtVariant& variant : subject.type.adt_variants()) {
            const bool same = pattern.resolved_adt_tag >= 0
                                  ? variant.tag == pattern.resolved_adt_tag
                                  : variant.name == pattern.pattern_variant_name;
            if (!same) continue;
            payload_types = variant.payload_types;
            break;
          }
        }
        std::size_t payload_index = 0;
        for (const auto& element : pattern.elements) {
          if (!element) {
            ++payload_index;
            continue;
          }
          if (element->kind == PatternKind::Rest) {
            const std::size_t remaining = pattern.elements.size() - payload_index - 1;
            if (value.elements.size() < payload_index + remaining) return false;
            payload_index = value.elements.size() - remaining;
            continue;
          }
          const std::size_t index =
              element->resolved_field_index >= 0
                  ? static_cast<std::size_t>(element->resolved_field_index)
                  : payload_index;
          if (index >= value.elements.size()) return false;
          Value payload;
          payload.constant = value.elements[index];
          if (index < payload_types.size())
            payload.type = checker_.resolve_aggregate_type(payload_types[index]);
          if (!match_pattern(*element, payload, bindings)) return false;
          ++payload_index;
        }
        return true;
      }
      case PatternKind::Struct: {
        if (subject.constant.kind != FoldedConstant::Kind::Struct)
          return false;
        if (!pattern.struct_name.empty() && subject.type.is_struct() &&
            !subject.type.struct_name().empty() &&
            pattern.struct_name != subject.type.struct_name() &&
            pattern.struct_name != subject.constant.type_name)
          return false;
        const auto& subject_fields = subject.type.is_struct()
                                         ? subject.type.struct_fields()
                                         : std::vector<std::pair<std::string, Type>>{};
        for (const PatternField& field : pattern.fields) {
          std::size_t index = field.field_index >= 0
                                  ? static_cast<std::size_t>(field.field_index)
                                  : subject_fields.size();
          if (index == subject_fields.size()) {
            for (std::size_t i = 0; i < subject_fields.size(); ++i) {
              if (subject_fields[i].first == field.name) {
                index = i;
                break;
              }
            }
          }
          if (index >= subject.constant.elements.size()) return false;
          Value field_value;
          field_value.constant = subject.constant.elements[index];
          if (index < subject_fields.size())
            field_value.type =
                checker_.resolve_aggregate_type(subject_fields[index].second);
          if (field.pattern &&
              !match_pattern(*field.pattern, field_value, bindings))
            return false;
        }
        return true;
      }
      case PatternKind::Tuple: {
        if (subject.constant.kind != FoldedConstant::Kind::Tuple) return false;
        const auto& tuple_types = subject.type.is_tuple()
                                      ? subject.type.tuple_elements()
                                      : std::vector<Type>{};
        if (pattern.elements.size() != subject.constant.elements.size())
          return false;
        for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
          if (!pattern.elements[i]) continue;
          Value element;
          element.constant = subject.constant.elements[i];
          if (i < tuple_types.size())
            element.type = checker_.resolve_aggregate_type(tuple_types[i]);
          if (!match_pattern(*pattern.elements[i], element, bindings))
            return false;
        }
        return true;
      }
      case PatternKind::Array: {
        if (subject.constant.kind != FoldedConstant::Kind::Array) return false;
        const Type element_type =
            subject.type.is_array()
                ? checker_.resolve_aggregate_type(subject.type.element_type())
                : Type{};
        const std::size_t length = subject.constant.elements.size();
        std::size_t rest_position = pattern.elements.size();
        for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
          if (pattern.elements[i] &&
              pattern.elements[i]->kind == PatternKind::Rest) {
            rest_position = i;
            break;
          }
        }
        if (rest_position == pattern.elements.size()) {
          if (pattern.elements.size() != length) return false;
          for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
            if (!pattern.elements[i]) continue;
            Value element;
            element.type = element_type;
            element.constant = subject.constant.elements[i];
            if (!match_pattern(*pattern.elements[i], element, bindings))
              return false;
          }
          return true;
        }
        const std::size_t fixed = pattern.elements.size() - 1;
        if (length < fixed) return false;
        for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
          if (i == rest_position) continue;
          const std::size_t target =
              i < rest_position
                  ? i
                  : length - (pattern.elements.size() - rest_position - 1) +
                        (i - rest_position - 1);
          Value element;
          element.type = element_type;
          element.constant = subject.constant.elements[target];
          if (!match_pattern(*pattern.elements[i], element, bindings))
            return false;
        }
        return true;
      }
    }
    return false;
  }

  bool eval_is_test(const IsExpr& test, bool& matched,
                    std::unordered_map<std::string, Value>& bindings) {
    Value subject;
    if (!eval_expr(test.subject(), Type{}, subject)) return false;
    bindings.clear();
    if (test.pattern() != nullptr) {
      matched = match_pattern(*test.pattern(), subject, bindings);
      return true;
    }
    if (subject.constant.kind == FoldedConstant::Kind::EnumVariant) {
      matched = test.resolved_tag() >= 0
                    ? subject.constant.variant_tag == test.resolved_tag()
                    : subject.constant.variant_name == test.variant_name();
    } else if (subject.constant.kind == FoldedConstant::Kind::Int) {
      matched = test.resolved_tag() >= 0
                    ? subject.constant.int_value == test.resolved_tag()
                    : false;
    } else {
      matched = false;
    }
    if (matched) {
      const auto& names = test.bindings();
      for (std::size_t i = 0; i < names.size(); ++i) {
        const SwitchPatternBinding& binding = names[i];
        if (binding.name.empty() || binding.name == "_") continue;
        if (i >= subject.constant.elements.size()) continue;
        Value payload;
        payload.constant = subject.constant.elements[i];
        bindings[binding.name] = payload;
      }
    }
    return true;
  }

  bool declare_pattern_bindings(
      const std::unordered_map<std::string, Value>& bindings,
      bool assignable_flag) {
    for (const auto& entry : bindings) {
      if (!declare_local(entry.first, entry.second, assignable_flag))
        return false;
    }
    return true;
  }

  // -- expression evaluation ------------------------------------------------

  bool eval_expr(const Expr& expr, const Type& expected, Value& out) {
    if (!charge_node()) return false;
    switch (expr.kind()) {
      case Expr::Kind::IntegerLiteral: {
        const auto& lit = static_cast<const IntegerLiteralExpr&>(expr);
        if (lit.is_null_pointer())
          return fail("'nullptr' is not a compile-time constant value");
        Type type = Type::int_type();
        const std::string& suffix = lit.suffix();
        if (suffix == "i8" || suffix == "int8") type = Type::i8_type();
        else if (suffix == "i16" || suffix == "int16") type = Type::i16_type();
        else if (suffix == "i32" || suffix == "int32") type = Type::i32_type();
        else if (suffix == "i64" || suffix == "int64") type = Type::i64_type();
        else if (suffix == "u8" || suffix == "uint8") type = Type::u8_type();
        else if (suffix == "u16" || suffix == "uint16") type = Type::u16_type();
        else if (suffix == "u32" || suffix == "uint32") type = Type::u32_type();
        else if (suffix == "u64" || suffix == "uint64" || suffix == "uint")
          type = Type::u64_type();
        else if (expected.is_integer())
          type = expected;
        out = make_int(lit.value(), type);
        return true;
      }
      case Expr::Kind::FloatLiteral: {
        const auto& lit = static_cast<const FloatLiteralExpr&>(expr);
        Type type = expected.is_float() ? expected : Type::f64_type();
        if (!lit.suffix().empty()) {
          type = lit.suffix() == "f32" ? Type::f32_type() : Type::f64_type();
        }
        out = Value{};
        out.type = type;
        out.constant.kind = FoldedConstant::Kind::Float;
        out.constant.float_value = lit.value();
        return true;
      }
      case Expr::Kind::BoolLiteral: {
        out = Value{};
        out.type = Type::bool_type();
        out.constant.kind = FoldedConstant::Kind::Bool;
        out.constant.bool_value =
            static_cast<const BoolLiteralExpr&>(expr).value();
        return true;
      }
      case Expr::Kind::CharLiteral: {
        out = Value{};
        out.type = Type::char_type();
        out.constant.kind = FoldedConstant::Kind::Char;
        out.constant.char_value =
            static_cast<const CharLiteralExpr&>(expr).value();
        return true;
      }
      case Expr::Kind::StringLiteral: {
        out = Value{};
        out.type = Type::string_type();
        out.constant.kind = FoldedConstant::Kind::String;
        out.constant.string_value =
            static_cast<const StringLiteralExpr&>(expr).value();
        return true;
      }
      case Expr::Kind::Name: {
        const auto& name = static_cast<const NameExpr&>(expr);
        if (Local* local = lookup_local_mut(name.name())) {
          out = local->value;
          return true;
        }
        if (const ConstInfo* info = checker_.find_const(name.name()))
          return lookup_const(info, out);
        return fail("unknown name '" + name.name() +
                    "' in compile-time expression");
      }
      case Expr::Kind::ArrayLiteral: {
        const auto& literal = static_cast<const ArrayLiteralExpr&>(expr);
        if (literal.elements().size() > kMaxElements)
          return fail("compile-time array exceeds the element limit (" +
                      std::to_string(kMaxElements) + ")");
        Type array_type = expected.is_array() ? expected : Type{};
        Type element_type =
            array_type.is_array() ? array_type.element_type() : Type{};
        FoldedConstant folded;
        folded.kind = FoldedConstant::Kind::Array;
        folded.type_name = array_type.is_array() ? array_type.to_string() : "";
        for (const ExprPtr& element : literal.elements()) {
          Value value;
          if (!eval_expr(*element, element_type, value)) return false;
          if (!element_type.is_valid()) {
            element_type = value.type;
          } else if (!assignable(element_type, value.type)) {
            return fail("array element has type '" + value.type.to_string() +
                        "', expected '" + element_type.to_string() + "'");
          }
          folded.elements.push_back(value.constant);
        }
        if (array_type.is_array()) {
          if (folded.elements.size() != array_type.array_length())
            return fail("array literal has " +
                        std::to_string(folded.elements.size()) +
                        " elements but its type requires " +
                        std::to_string(array_type.array_length()));
        } else {
          if (!element_type.is_valid())
            return fail("cannot infer the element type of an empty array");
          array_type = Type::array_type(element_type, folded.elements.size());
        }
        out = Value{};
        out.type = array_type;
        out.constant = std::move(folded);
        return true;
      }
      case Expr::Kind::TupleLiteral: {
        const auto& literal = static_cast<const TupleLiteralExpr&>(expr);
        if (literal.elements().size() > kMaxElements)
          return fail("compile-time tuple exceeds the element limit (" +
                      std::to_string(kMaxElements) + ")");
        const Type tuple_type =
            expected.is_tuple() ? expected : Type{};
        if (tuple_type.is_tuple() &&
            tuple_type.tuple_elements().size() != literal.elements().size())
          return fail("tuple literal has " +
                      std::to_string(literal.elements().size()) +
                      " elements but its type requires " +
                      std::to_string(tuple_type.tuple_elements().size()));
        FoldedConstant folded;
        folded.kind = FoldedConstant::Kind::Tuple;
        std::vector<Type> element_types;
        for (std::size_t i = 0; i < literal.elements().size(); ++i) {
          Type element_expected =
              tuple_type.is_tuple() ? tuple_type.tuple_elements()[i] : Type{};
          Value value;
          if (!eval_expr(*literal.elements()[i], element_expected, value))
            return false;
          if (element_expected.is_valid() &&
              !assignable(element_expected, value.type))
            return fail("tuple element has type '" + value.type.to_string() +
                        "', expected '" + element_expected.to_string() + "'");
          element_types.push_back(value.type);
          folded.elements.push_back(value.constant);
        }
        out = Value{};
        out.type = tuple_type.is_tuple()
                       ? tuple_type
                       : Type::tuple_type(std::move(element_types));
        out.constant = std::move(folded);
        return true;
      }
      case Expr::Kind::Index: {
        const auto& index = static_cast<const IndexExpr&>(expr);
        Value base;
        if (!eval_expr(index.base(), Type{}, base)) return false;
        Value idx;
        if (!eval_expr(index.index(), Type::int_type(), idx)) return false;
        if (idx.constant.kind != FoldedConstant::Kind::Int)
          return fail("compile-time index must be an integer");
        const long long position = idx.constant.int_value;
        if (base.constant.kind == FoldedConstant::Kind::Array ||
            base.constant.kind == FoldedConstant::Kind::Tuple) {
          if (position < 0 ||
              static_cast<std::size_t>(position) >=
                  base.constant.elements.size())
            return fail("compile-time index " + std::to_string(position) +
                        " is out of range");
          out = Value{};
          out.constant =
              base.constant.elements[static_cast<std::size_t>(position)];
          if (base.type.is_array())
            out.type = base.type.element_type();
          else if (base.type.is_tuple())
            out.type =
                base.type.tuple_elements()[static_cast<std::size_t>(position)];
          return true;
        }
        if (base.constant.kind == FoldedConstant::Kind::String) {
          if (position < 0 ||
              static_cast<std::size_t>(position) >=
                  base.constant.string_value.size())
            return fail("compile-time string index " + std::to_string(position) +
                        " is out of range");
          out = Value{};
          out.type = Type::char_type();
          out.constant.kind = FoldedConstant::Kind::Char;
          out.constant.char_value = static_cast<unsigned char>(
              base.constant.string_value[static_cast<std::size_t>(position)]);
          return true;
        }
        return fail("indexing is only supported on arrays, tuples and "
                    "strings at compile time");
      }
      case Expr::Kind::MemberAccess: {
        const auto& mem = static_cast<const MemberAccessExpr&>(expr);
        if (mem.base().kind() == Expr::Kind::Name) {
          const std::string& base_name =
              static_cast<const NameExpr&>(mem.base()).name();
          if (const EnumInfo* info = checker_.find_enum(base_name)) {
            for (const auto& variant : info->variants) {
              if (variant.first != mem.member()) continue;
              out = make_int(variant.second, Type::enum_type(info->name));
              return true;
            }
            return fail("enum '" + info->name + "' has no enumerator '" +
                        mem.member() + "'");
          }
          Type adt_type;
          if (resolve_adt_type(base_name, mem.type_arguments(), Type{},
                               adt_type)) {
            for (const AdtVariant& variant : adt_type.adt_variants()) {
              if (variant.name != mem.member()) continue;
              if (variant.has_payload())
                return fail("variant '" + mem.member() +
                            "' requires arguments");
              out = Value{};
              out.type = adt_type;
              out.constant.kind = FoldedConstant::Kind::EnumVariant;
              out.constant.type_name = adt_type.adt_name();
              out.constant.variant_name = variant.name;
              out.constant.variant_tag = variant.tag;
              return true;
            }
            return fail("enum '" + adt_type.adt_name() +
                        "' has no variant '" + mem.member() + "'");
          }
          if (const ConstInfo* info =
                  checker_.find_const(base_name + "." + mem.member()))
            return lookup_const(info, out);
        }

        Value base;
        if (!eval_expr(mem.base(), Type{}, base)) return false;
        if (mem.is_tuple_access()) {
          return extract_index(base, mem.tuple_index(), out);
        }
        if (base.constant.kind == FoldedConstant::Kind::Tuple &&
            !mem.member().empty() &&
            std::all_of(mem.member().begin(), mem.member().end(),
                        [](char c) { return c >= '0' && c <= '9'; })) {
          return extract_index(base,
                               std::stoi(mem.member()), out);
        }
        if (base.constant.kind == FoldedConstant::Kind::Struct) {
          for (std::size_t i = 0; i < base.type.struct_fields().size(); ++i) {
            if (base.type.struct_fields()[i].first != mem.member()) continue;
            if (i >= base.constant.elements.size())
              return fail("compile-time struct value is incomplete");
            out = Value{};
            out.type = base.type.struct_fields()[i].second;
            out.constant = base.constant.elements[i];
            return true;
          }
          return fail("struct '" + base.type.struct_name() +
                      "' has no field '" + mem.member() + "'");
        }
        if (mem.member() == "length" &&
            (base.constant.kind == FoldedConstant::Kind::Array ||
             base.constant.kind == FoldedConstant::Kind::String)) {
          long long length = 0;
          if (base.constant.kind == FoldedConstant::Kind::Array)
            length = static_cast<long long>(base.constant.elements.size());
          else
            length = static_cast<long long>(base.constant.string_value.size());
          out = make_int(length, Type::int_type());
          return true;
        }
        return fail("member access '." + mem.member() +
                    "' is not supported on this compile-time value");
      }
      case Expr::Kind::Unary: {
        const auto& unary = static_cast<const UnaryExpr&>(expr);
        Value operand;
        if (!eval_expr(unary.operand(), expected, operand)) return false;
        switch (unary.op()) {
          case UnaryOp::Plus:
            if (operand.constant.kind != FoldedConstant::Kind::Int &&
                operand.constant.kind != FoldedConstant::Kind::Float)
              return fail("unary '+' requires a numeric compile-time operand");
            out = operand;
            return true;
          case UnaryOp::Negate:
            if (operand.constant.kind == FoldedConstant::Kind::Int) {
              out = operand;
              const uint64_t bits = static_cast<uint64_t>(
                  operand.constant.int_value);
              out.constant.int_value = normalize_int_value(
                  static_cast<long long>(uint64_t{0} - bits), operand.type);
              return true;
            }
            if (operand.constant.kind == FoldedConstant::Kind::Float) {
              out = operand;
              out.constant.float_value = -operand.constant.float_value;
              return true;
            }
            return fail("unary '-' requires a numeric compile-time operand");
          case UnaryOp::LogicalNot:
            if (operand.constant.kind != FoldedConstant::Kind::Bool)
              return fail("'!' requires a boolean compile-time operand");
            out = operand;
            out.constant.bool_value = !operand.constant.bool_value;
            return true;
          case UnaryOp::BitwiseNot:
            if (operand.constant.kind != FoldedConstant::Kind::Int)
              return fail("'~' requires an integer compile-time operand");
            out = operand;
            out.constant.int_value = normalize_int_value(
                ~operand.constant.int_value, operand.type);
            return true;
          default:
            return fail("this unary operator is not supported at compile time");
        }
      }
      case Expr::Kind::Binary: {
        const auto& binary = static_cast<const BinaryExpr&>(expr);
        if (binary.op() == BinaryOp::LogicalAnd ||
            binary.op() == BinaryOp::LogicalOr) {
          Value left;
          if (!eval_expr(binary.lhs(), Type::bool_type(), left)) return false;
          if (left.constant.kind != FoldedConstant::Kind::Bool)
            return fail("logical operators require boolean operands");
          const bool short_circuit =
              binary.op() == BinaryOp::LogicalAnd ? !left.constant.bool_value
                                                  : left.constant.bool_value;
          if (short_circuit) {
            out = Value{};
            out.type = Type::bool_type();
            out.constant.kind = FoldedConstant::Kind::Bool;
            out.constant.bool_value = left.constant.bool_value;
            return true;
          }
          Value right;
          if (!eval_expr(binary.rhs(), Type::bool_type(), right)) return false;
          return apply_binary(binary.op(), left, right, expected, out);
        }
        const bool ordering =
            binary.op() == BinaryOp::Equal || binary.op() == BinaryOp::NotEqual ||
            binary.op() == BinaryOp::Less || binary.op() == BinaryOp::LessEqual ||
            binary.op() == BinaryOp::Greater ||
            binary.op() == BinaryOp::GreaterEqual;
        Type left_expected;
        if (!ordering && (expected.is_integer() || expected.is_float() ||
                          expected.is_string()))
          left_expected = expected;
        Value left;
        if (!eval_expr(binary.lhs(), left_expected, left)) return false;
        Type right_expected;
        if (binary.op() == BinaryOp::ShiftLeft ||
            binary.op() == BinaryOp::ShiftRight) {
          right_expected = Type::int_type();
        } else if (!ordering && left_expected.is_valid()) {
          right_expected = left_expected;
        } else if (left.constant.kind == FoldedConstant::Kind::Int ||
                   left.constant.kind == FoldedConstant::Kind::Float ||
                   left.constant.kind == FoldedConstant::Kind::String ||
                   left.constant.kind == FoldedConstant::Kind::Char) {
          right_expected = left.type;
        }
        Value right;
        if (!eval_expr(binary.rhs(), right_expected, right)) return false;
        return apply_binary(binary.op(), left, right, expected, out);
      }
      case Expr::Kind::Conditional: {
        const auto& conditional = static_cast<const ConditionalExpr&>(expr);
        Value condition;
        if (!eval_expr(conditional.condition(), Type::bool_type(), condition))
          return false;
        if (condition.constant.kind != FoldedConstant::Kind::Bool)
          return fail("conditional condition must be a boolean");
        return eval_expr(condition.constant.bool_value
                             ? conditional.then_value()
                             : conditional.else_value(),
                         expected, out);
      }
      case Expr::Kind::Cast: {
        const auto& cast = static_cast<const CastExpr&>(expr);
        Value operand;
        if (!eval_expr(cast.operand(), Type{}, operand)) return false;
        const Type target =
            checker_.resolve_aggregate_type(cast.target_type());
        return convert_value(operand, target, out);
      }
      case Expr::Kind::StructInit:
        return eval_struct_init(static_cast<const StructInitExpr&>(expr),
                                expected, out);
      case Expr::Kind::Call:
        return eval_call(static_cast<const CallExpr&>(expr), expected, out);
      case Expr::Kind::Match: {
        const auto& match = static_cast<const MatchExpr&>(expr);
        Value subject;
        if (!eval_expr(match.subject(), Type{}, subject)) return false;
        for (const MatchArm& arm : match.arms()) {
          std::unordered_map<std::string, Value> bindings;
          const bool matched =
              arm.pattern ? match_pattern(*arm.pattern, subject, bindings)
                          : true;
          if (!matched) continue;
          scopes_.emplace_back();
          if (!declare_pattern_bindings(bindings, false)) {
            scopes_.pop_back();
            return false;
          }
          if (arm.guard) {
            bool guard_ok = false;
            if (!eval_condition(*arm.guard, guard_ok)) {
              scopes_.pop_back();
              return false;
            }
            if (!guard_ok) {
              scopes_.pop_back();
              continue;
            }
          }
          Value result;
          const bool ok = arm.body && eval_expr(*arm.body, expected, result);
          scopes_.pop_back();
          if (!ok) {
            if (!arm.body) fail("a 'match' arm has no body");
            return false;
          }
          out = std::move(result);
          return true;
        }
        return fail("'match' at compile time found no arm that matches the "
                    "subject");
      }
      case Expr::Kind::Propagate:
        return fail("'propagate' is a run-time early return and cannot be "
                    "evaluated at compile time");
      case Expr::Kind::Is: {
        bool matched = false;
        std::unordered_map<std::string, Value> bindings;
        if (!eval_is_test(static_cast<const IsExpr&>(expr), matched, bindings))
          return false;
        out = Value{};
        out.type = Type::bool_type();
        out.constant.kind = FoldedConstant::Kind::Bool;
        out.constant.bool_value = matched;
        return true;
      }
      default:
        return fail("this expression is not supported in compile-time "
                    "evaluation");
    }
  }

  bool extract_index(const Value& base, int index, Value& out) {
    if (base.constant.kind != FoldedConstant::Kind::Tuple &&
        base.constant.kind != FoldedConstant::Kind::Array)
      return fail("tuple/array element access requires a tuple or array");
    if (index < 0 ||
        static_cast<std::size_t>(index) >= base.constant.elements.size())
      return fail("compile-time element index " + std::to_string(index) +
                  " is out of range");
    out = Value{};
    out.constant = base.constant.elements[static_cast<std::size_t>(index)];
    if (base.type.is_tuple() &&
        static_cast<std::size_t>(index) < base.type.tuple_elements().size())
      out.type = base.type.tuple_elements()[static_cast<std::size_t>(index)];
    else if (base.type.is_array())
      out.type = base.type.element_type();
    return true;
  }

  bool convert_value(const Value& operand, const Type& target, Value& out) {
    if (!target.is_valid()) return fail("invalid cast target type");
    if (target == operand.type) {
      out = operand;
      return true;
    }
    if (target.is_bool()) {
      if (operand.constant.kind == FoldedConstant::Kind::Int)
        return set_bool(operand.constant.int_value != 0, out);
      if (operand.constant.kind == FoldedConstant::Kind::Bool) {
        out = operand;
        out.type = target;
        return true;
      }
      return fail("cannot cast this compile-time value to bool");
    }
    if (target.is_float()) {
      double value = 0.0;
      if (operand.constant.kind == FoldedConstant::Kind::Int)
        value = static_cast<double>(operand.constant.int_value);
      else if (operand.constant.kind == FoldedConstant::Kind::Float)
        value = operand.constant.float_value;
      else if (operand.constant.kind == FoldedConstant::Kind::Char)
        value = static_cast<double>(operand.constant.char_value);
      else
        return fail("cannot cast this compile-time value to a float");
      out = Value{};
      out.type = target;
      out.constant.kind = FoldedConstant::Kind::Float;
      out.constant.float_value = value;
      return true;
    }
    if (target.is_integer()) {
      long long value = 0;
      if (operand.constant.kind == FoldedConstant::Kind::Int ||
          operand.constant.kind == FoldedConstant::Kind::Char) {
        value = operand.constant.kind == FoldedConstant::Kind::Char
                    ? static_cast<long long>(operand.constant.char_value)
                    : operand.constant.int_value;
      } else if (operand.constant.kind == FoldedConstant::Kind::Bool) {
        value = operand.constant.bool_value ? 1 : 0;
      } else if (operand.constant.kind == FoldedConstant::Kind::Float) {
        const double raw = operand.constant.float_value;
        if (!std::isfinite(raw))
          return fail("cannot convert a non-finite float to an integer at "
                      "compile time");
        const double truncated = std::trunc(raw);
        const int width = target.bit_width();
        if (target.is_unsigned_integer()) {
          const double limit = std::ldexp(1.0, width >= 64 ? 64 : width);
          if (truncated < 0.0 || truncated >= limit)
            return fail("float value is out of range for compile-time cast to '" +
                        target.to_string() + "'");
          value = static_cast<long long>(
              static_cast<uint64_t>(truncated) & int_width_mask(width));
        } else {
          const double limit =
              std::ldexp(1.0, width >= 64 ? 63 : width - 1);
          if (truncated < -limit || truncated >= limit)
            return fail("float value is out of range for compile-time cast to '" +
                        target.to_string() + "'");
          value = static_cast<long long>(truncated);
        }
      } else {
        return fail("cannot cast this compile-time value to an integer");
      }
      value = normalize_int_value(value, target);
      out = Value{};
      out.type = target;
      out.constant.kind = FoldedConstant::Kind::Int;
      out.constant.int_value = value;
      return true;
    }
    if (target.is_char()) {
      long long value = 0;
      if (operand.constant.kind == FoldedConstant::Kind::Int ||
          operand.constant.kind == FoldedConstant::Kind::Char)
        value = operand.constant.kind == FoldedConstant::Kind::Char
                    ? static_cast<long long>(operand.constant.char_value)
                    : operand.constant.int_value;
      else
        return fail("cannot cast this compile-time value to char");
      out = Value{};
      out.type = target;
      out.constant.kind = FoldedConstant::Kind::Char;
      out.constant.char_value =
          static_cast<uint32_t>(value & 0xFFFFFFFFLL);
      return true;
    }
    return fail("cast from '" + operand.type.to_string() + "' to '" +
                target.to_string() + "' is not supported at compile time");
  }

  bool set_bool(bool value, Value& out) {
    out = Value{};
    out.type = Type::bool_type();
    out.constant.kind = FoldedConstant::Kind::Bool;
    out.constant.bool_value = value;
    return true;
  }

  bool resolve_adt_type(const std::string& base,
                        const std::vector<Type>& type_arguments,
                        const Type& expected, Type& out) {
    if (!type_arguments.empty()) {
      const Type resolved = checker_.resolve_aggregate_type(
          Type::generic_type(base, type_arguments));
      if (resolved.is_adt()) {
        out = resolved;
        return true;
      }
    }
    if (const AdtInfo* info = checker_.find_adt(base)) {
      out = Type::adt_type(info->name, info->variants,
                           info->generic_base_name, info->type_arguments);
      return true;
    }
    if (const GenericEnumInfo* generic = checker_.find_generic_enum(base)) {
      if (expected.is_adt() &&
          (expected.generic_base_name() == generic->name ||
           expected.generic_base_name() == base)) {
        out = expected;
        return true;
      }
    }
    return false;
  }

  bool eval_struct_init(const StructInitExpr& init, const Type& expected,
                        Value& out) {
    if (init.is_uninitialized())
      return fail("an uninitialized struct is not a compile-time constant");
    Type struct_type = expected.is_struct() ? expected : Type{};
    if (!struct_type.is_struct()) {
      if (!init.type_arguments().empty()) {
        const GenericStructInfo* generic =
            checker_.find_generic_struct(init.struct_name());
        if (generic == nullptr)
          return fail("unknown generic struct '" + init.struct_name() + "'");
        std::unordered_set<std::string> active;
        struct_type = checker_.instantiate_generic_struct(
            *generic, init.type_arguments(), init.location(), active, false);
      } else {
        struct_type = checker_.resolve_aggregate_type(
            Type::struct_type(init.struct_name()));
      }
    }
    if (!struct_type.is_struct())
      return fail("unknown struct '" + init.struct_name() +
                  "' in compile-time expression");
    const auto& fields = struct_type.struct_fields();
    if (fields.size() > kMaxElements)
      return fail("compile-time struct exceeds the field limit");
    FoldedConstant folded;
    folded.kind = FoldedConstant::Kind::Struct;
    folded.type_name = struct_type.struct_name();
    folded.elements.resize(fields.size());
    std::vector<bool> initialized(fields.size(), false);
    auto assign_field = [&](std::size_t position, const Expr& expression) {
      if (position >= fields.size()) {
        return fail("struct '" + struct_type.struct_name() +
                    "' has no field at position " +
                    std::to_string(position));
      }
      if (initialized[position])
        return fail("field '" + fields[position].first +
                    "' is initialized more than once");
      Value value;
      if (!eval_expr(expression, fields[position].second, value))
        return false;
      if (!assignable(fields[position].second, value.type))
        return fail("field '" + fields[position].first + "' has type '" +
                    value.type.to_string() + "', expected '" +
                    fields[position].second.to_string() + "'");
      folded.elements[position] = value.constant;
      initialized[position] = true;
      return true;
    };
    if (init.is_positional()) {
      if (init.positional_inits().size() != fields.size())
        return fail("positional struct initializer has " +
                    std::to_string(init.positional_inits().size()) +
                    " values for a struct with " +
                    std::to_string(fields.size()) + " fields");
      for (std::size_t i = 0; i < fields.size(); ++i) {
        if (!assign_field(i, *init.positional_inits()[i])) return false;
      }
    } else {
      for (const auto& entry : init.field_inits()) {
        std::size_t position = fields.size();
        for (std::size_t i = 0; i < fields.size(); ++i) {
          if (fields[i].first == entry.first) {
            position = i;
            break;
          }
        }
        if (position == fields.size())
          return fail("struct '" + struct_type.struct_name() +
                      "' has no field '" + entry.first + "'");
        if (!assign_field(position, *entry.second)) return false;
      }
      for (std::size_t i = 0; i < fields.size(); ++i) {
        if (!initialized[i])
          return fail("field '" + fields[i].first +
                      "' is missing from compile-time struct initializer");
      }
    }
    out = Value{};
    out.type = struct_type;
    out.constant = std::move(folded);
    return true;
  }

  bool eval_call(const CallExpr& call, const Type& expected, Value& out) {
    if (call.is_indirect_call() || call.receiver() != nullptr)
      return fail("indirect and method calls are not supported in "
                  "compile-time evaluation");
    const std::string& callee = call.callee();

    if (is_platform_builtin_name(callee)) {
      std::string argument;
      if (is_platform_builtin_with_argument(callee)) {
        if (call.arguments().size() != 1)
          return fail("'" + callee + "' takes one string literal argument");
        const Expr& argument_expr = *call.arguments()[0];
        if (argument_expr.kind() != Expr::Kind::StringLiteral)
          return fail("'" + callee +
                      "' requires a string literal capability name");
        argument =
            static_cast<const StringLiteralExpr&>(argument_expr).value();
        if (!is_known_capability(argument))
          return fail("unknown capability '" + argument + "'");
      } else if (!call.arguments().empty()) {
        return fail("'" + callee + "' takes no arguments");
      }
      PlatformBuiltinValue computed;
      std::string error;
      if (!compute_platform_builtin(callee, argument,
                                    checker_.target_platform(), computed,
                                    error))
        return fail(error);
      out = Value{};
      switch (computed.kind) {
        case PlatformBuiltinValue::Kind::Int:
          out.type = Type::int_type();
          out.constant.kind = FoldedConstant::Kind::Int;
          out.constant.int_value = computed.int_value;
          break;
        case PlatformBuiltinValue::Kind::Bool:
          out.type = Type::bool_type();
          out.constant.kind = FoldedConstant::Kind::Bool;
          out.constant.bool_value = computed.bool_value;
          break;
        case PlatformBuiltinValue::Kind::String:
          out.type = Type::string_type();
          out.constant.kind = FoldedConstant::Kind::String;
          out.constant.string_value = std::move(computed.string_value);
          break;
      }
      return true;
    }

    if (is_introspection_builtin(callee)) {
      if (!call.has_generic_argument())
        return fail("'" + callee + "' requires a type argument");
      const Type measured =
          checker_.resolve_aggregate_type(call.generic_argument());
      if (!measured.is_valid() || !checker_.introspection_type_known(measured))
        return fail("'" + callee + "' was given a type it cannot resolve");
      FoldedConstant folded;
      if (!compute_introspection(callee, measured, folded, error_))
        return false;
      out = Value{};
      out.constant = std::move(folded);
      if (callee == "type_name")
        out.type = Type::string_type();
      else if (callee.rfind("is_", 0) == 0)
        out.type = Type::bool_type();
      else
        out.type = Type::int_type();
      return true;
    }

    if (callee == "static_assert") {
      if (call.arguments().empty())
        return fail("'static_assert' requires a condition");
      Value condition;
      if (!eval_expr(*call.arguments()[0], Type::bool_type(), condition))
        return false;
      if (condition.constant.kind != FoldedConstant::Kind::Bool)
        return fail("'static_assert' condition must be a boolean");
      std::string message = "static assertion failed";
      if (call.arguments().size() > 1) {
        Value text;
        if (!eval_expr(*call.arguments()[1], Type::string_type(), text))
          return false;
        if (text.constant.kind != FoldedConstant::Kind::String)
          return fail("'static_assert' message must be a string");
        message = text.constant.string_value;
      }
      if (!condition.constant.bool_value) return fail(message);
      out = Value{};
      out.type = Type::void_type();
      return true;
    }

    // Enum and ADT constructors, spelled `Type.Variant(...)`. A module-qualified
    // generic function call (`module.name<T>(...)`) has the same shape, so the
    // generic function catalog decides first, exactly as the checker does.
    const std::size_t dot = callee.rfind('.');
    if (dot != std::string::npos && dot > 0 &&
        checker_.find_generic_function(callee) == nullptr) {
      const std::string base = callee.substr(0, dot);
      const std::string variant_name = callee.substr(dot + 1);
      if (const EnumInfo* info = checker_.find_enum(base)) {
        if (!call.arguments().empty())
          return fail("enumerator '" + callee + "' takes no arguments");
        for (const auto& variant : info->variants) {
          if (variant.first != variant_name) continue;
          out = make_int(variant.second, Type::enum_type(info->name));
          return true;
        }
        return fail("enum '" + info->name + "' has no enumerator '" +
                    variant_name + "'");
      }
      Type adt_type;
      if (resolve_adt_type(base, call.type_arguments(), expected, adt_type)) {
        for (const AdtVariant& variant : adt_type.adt_variants()) {
          if (variant.name != variant_name) continue;
          if (call.arguments().size() != variant.payload_types.size())
            return fail("variant '" + callee + "' takes " +
                        std::to_string(variant.payload_types.size()) +
                        " payload values, found " +
                        std::to_string(call.arguments().size()));
          FoldedConstant folded;
          folded.kind = FoldedConstant::Kind::EnumVariant;
          folded.type_name = adt_type.adt_name();
          folded.variant_name = variant.name;
          folded.variant_tag = variant.tag;
          if (folded.elements.size() + variant.payload_types.size() >
              kMaxElements)
            return fail("compile-time variant payload exceeds the element limit");
          for (std::size_t i = 0; i < call.arguments().size(); ++i) {
            Value payload;
            if (!eval_expr(*call.arguments()[i], variant.payload_types[i],
                           payload))
              return false;
            if (!assignable(variant.payload_types[i], payload.type))
              return fail("payload " + std::to_string(i) + " of '" + callee +
                          "' has type '" + payload.type.to_string() +
                          "', expected '" +
                          variant.payload_types[i].to_string() + "'");
            folded.elements.push_back(payload.constant);
          }
          out = Value{};
          out.type = adt_type;
          out.constant = std::move(folded);
          return true;
        }
        return fail("enum '" + adt_type.adt_name() + "' has no variant '" +
                    variant_name + "'");
      }
    }

    // A user-declared comptime function.
    const FunctionSignature* signature = checker_.find_function(callee);
    if (signature == nullptr) {
      if (const auto* generic = checker_.find_generic_function(callee)) {
        if (generic->declaration == nullptr ||
            !generic->declaration->is_comptime())
          return fail("runtime function '" + callee +
                      "' cannot be called at compile time");
        return eval_generic_comptime_call(call, *generic, expected, out);
      }
      return fail("function '" + callee +
                  "' is not available during compile-time evaluation");
    }
    if (!signature->is_comptime)
      return fail("runtime function '" + callee +
                  "' cannot be called at compile time");
    if (signature->declaration == nullptr)
      return fail("comptime function '" + callee + "' has no body");
    const FunctionDecl& function = *signature->declaration;
    if (call.arguments().size() != function.parameters().size())
      return fail("comptime function '" + callee + "' expects " +
                  std::to_string(function.parameters().size()) +
                  " arguments, found " +
                  std::to_string(call.arguments().size()));
    std::vector<Value> arguments;
    arguments.reserve(function.parameters().size());
    for (std::size_t i = 0; i < function.parameters().size(); ++i) {
      const Type parameter_type =
          checker_.resolve_aggregate_type(function.parameters()[i].type);
      if (!checker_.comptime_type_supported(parameter_type))
        return fail("parameter type '" + parameter_type.to_string() +
                    "' of comptime function '" + callee +
                    "' is not supported at compile time");
      Value argument;
      if (!eval_expr(*call.arguments()[i], parameter_type, argument))
        return false;
      if (!assignable(parameter_type, argument.type))
        return fail("argument " + std::to_string(i) + " of '" + callee +
                    "' has type '" + argument.type.to_string() +
                    "', expected '" + parameter_type.to_string() + "'");
      argument.type = parameter_type;
      arguments.push_back(std::move(argument));
    }
    return call_comptime_function(function, arguments, out);
  }

  // -- statements -----------------------------------------------------------

  bool exec_block(const BlockStmt& block, Flow& flow) {
    scopes_.emplace_back();
    const bool ok = exec_statements(block.statements(), flow);
    scopes_.pop_back();
    return ok;
  }

  bool exec_statements(const std::vector<StmtPtr>& statements, Flow& flow) {
    for (const StmtPtr& statement : statements) {
      if (!statement) continue;
      if (!exec_statement(*statement, flow)) return false;
      if (flow.kind != Flow::Kind::Normal) return true;
    }
    return true;
  }

  bool eval_condition(const Expr& expression, bool& result) {
    Value condition;
    if (!eval_expr(expression, Type::bool_type(), condition)) return false;
    if (condition.constant.kind != FoldedConstant::Kind::Bool)
      return fail("condition must be a boolean at compile time");
    result = condition.constant.bool_value;
    return true;
  }

  bool exec_statement(const Stmt& statement, Flow& flow) {
    if (!charge_node()) return false;
    switch (statement.kind()) {
      case Stmt::Kind::Block:
        return exec_block(static_cast<const BlockStmt&>(statement), flow);
      case Stmt::Kind::VariableDeclaration: {
        const auto& decl =
            static_cast<const VariableDeclarationStmt&>(statement);
        if (decl.is_sealed()) {
          return fail("'seal' is not supported in compile-time functions");
        }
        Type annotated;
        if (decl.has_annotation())
          annotated = checker_.resolve_aggregate_type(decl.annotation());
        Value value;
        if (!eval_expr(decl.initializer(), annotated, value)) return false;
        if (annotated.is_valid()) {
          if (!assignable(annotated, value.type))
            return fail("variable '" + decl.name() + "' is annotated '" +
                        annotated.to_string() + "' but initialized with '" +
                        value.type.to_string() + "'");
          value.type = annotated;
        }
        if (!checker_.comptime_type_supported(value.type))
          return fail("compile-time variable '" + decl.name() + "' has "
                      "unsupported type '" + value.type.to_string() + "'");
        return declare_local(decl.name(), value,
                             decl.binding() == BindingKind::Var);
      }
      case Stmt::Kind::Seal:
        return fail("'seal' is not supported in compile-time functions");
      case Stmt::Kind::Assignment: {
        const auto& assignment =
            static_cast<const AssignmentStmt&>(statement);
        return assign_target(assignment.target(), assignment.value(), flow);
      }
      case Stmt::Kind::CompoundAssignment: {
        const auto& assignment =
            static_cast<const CompoundAssignmentStmt&>(statement);
        Cell target;
        if (!resolve_cell(assignment.target(), true, target)) return false;
        Value rhs;
        if (!eval_expr(assignment.value(), target.type, rhs)) return false;
        Value left{target.type, *target.constant};
        Value result;
        if (!apply_binary(assignment.op(), left, rhs, target.type, result))
          return false;
        if (!assignable(target.type, result.type))
          return fail("compound assignment result has type '" +
                      result.type.to_string() + "', expected '" +
                      target.type.to_string() + "'");
        result.type = target.type;
        *target.constant = result.constant;
        return true;
      }
      case Stmt::Kind::Verify: {
        const auto& verify = static_cast<const VerifyStmt&>(statement);
        if (verify.is_standalone_reject())
          return fail(
              "'reject' blocks are not supported in compile-time functions");
        return fail(
            "'verify' blocks are not supported in compile-time functions");
      }
      case Stmt::Kind::Expression: {
        const auto& expr = static_cast<const ExprStmt&>(statement);
        Value ignored;
        return eval_expr(expr.expr(), Type{}, ignored);
      }
      case Stmt::Kind::If: {
        const auto& branch = static_cast<const IfStmt&>(statement);
        if (branch.condition().kind() == Expr::Kind::Is) {
          bool matched = false;
          std::unordered_map<std::string, Value> bindings;
          if (!eval_is_test(static_cast<const IsExpr&>(branch.condition()),
                            matched, bindings))
            return false;
          if (matched) {
            scopes_.emplace_back();
            if (!declare_pattern_bindings(bindings, false)) {
              scopes_.pop_back();
              return false;
            }
            const bool ok = exec_block(branch.then_branch(), flow);
            scopes_.pop_back();
            return ok;
          }
          if (branch.has_else()) {
            if (branch.else_branch()->kind() == Stmt::Kind::Block)
              return exec_block(
                  static_cast<const BlockStmt&>(*branch.else_branch()), flow);
            return exec_statement(*branch.else_branch(), flow);
          }
          return true;
        }
        bool condition = false;
        if (!eval_condition(branch.condition(), condition)) return false;
        if (condition) return exec_block(branch.then_branch(), flow);
        if (branch.has_else()) {
          if (branch.else_branch()->kind() == Stmt::Kind::Block)
            return exec_block(
                static_cast<const BlockStmt&>(*branch.else_branch()), flow);
          return exec_statement(*branch.else_branch(), flow);
        }
        return true;
      }
      case Stmt::Kind::While: {
        const auto& loop = static_cast<const WhileStmt&>(statement);
        ++loop_depth_;
        while (true) {
          if (!charge_step()) {
            --loop_depth_;
            return false;
          }
          bool condition = false;
          if (!eval_condition(loop.condition(), condition)) {
            --loop_depth_;
            return false;
          }
          if (!condition) break;
          Flow body_flow;
          if (!exec_block(loop.body(), body_flow)) {
            --loop_depth_;
            return false;
          }
          if (body_flow.kind == Flow::Kind::Break) break;
          if (body_flow.kind == Flow::Kind::Return) {
            flow = std::move(body_flow);
            break;
          }
          // Continue and Normal both start the next iteration.
        }
        --loop_depth_;
        return true;
      }
      case Stmt::Kind::For: {
        const auto& loop = static_cast<const ForStmt&>(statement);
        scopes_.emplace_back();
        ++loop_depth_;
        Flow ignored;
        if (loop.has_initializer() &&
            !exec_statement(*loop.initializer(), ignored)) {
          --loop_depth_;
          scopes_.pop_back();
          return false;
        }
        if (ignored.kind != Flow::Kind::Normal) {
          flow = std::move(ignored);
          --loop_depth_;
          scopes_.pop_back();
          return true;
        }
        bool ok = true;
        while (true) {
          if (!charge_step()) {
            ok = false;
            break;
          }
          if (loop.has_condition()) {
            bool condition = false;
            if (!eval_condition(*loop.condition(), condition)) {
              ok = false;
              break;
            }
            if (!condition) break;
          }
          Flow body_flow;
          if (!exec_block(loop.body(), body_flow)) {
            ok = false;
            break;
          }
          if (body_flow.kind == Flow::Kind::Break) break;
          if (body_flow.kind == Flow::Kind::Return) {
            flow = std::move(body_flow);
            break;
          }
          if (loop.has_step()) {
            Flow step_flow;
            if (!exec_statement(*loop.step(), step_flow)) {
              ok = false;
              break;
            }
            if (step_flow.kind == Flow::Kind::Return) {
              flow = std::move(step_flow);
              break;
            }
            if (step_flow.kind == Flow::Kind::Break) break;
          }
        }
        --loop_depth_;
        scopes_.pop_back();
        return ok;
      }
      case Stmt::Kind::ForIn: {
        const auto& loop = static_cast<const ForInStmt&>(statement);
        Value container;
        if (!eval_expr(loop.container(), Type{}, container)) return false;
        Type element_type;
        std::vector<FoldedConstant> elements;
        if (container.constant.kind == FoldedConstant::Kind::Array ||
            container.constant.kind == FoldedConstant::Kind::Tuple) {
          elements = container.constant.elements;
          if (container.type.is_array())
            element_type = container.type.element_type();
          else if (container.type.is_tuple() &&
                   !container.type.tuple_elements().empty())
            element_type = container.type.tuple_elements().front();
        } else if (container.constant.kind == FoldedConstant::Kind::String) {
          element_type = Type::char_type();
          for (unsigned char c : container.constant.string_value) {
            if (!charge_step()) return false;
            FoldedConstant ch;
            ch.kind = FoldedConstant::Kind::Char;
            ch.char_value = c;
            elements.push_back(ch);
          }
        } else {
          return fail("for-in at compile time requires an array, tuple or "
                      "string");
        }
        ++loop_depth_;
        bool ok = true;
        for (const FoldedConstant& element : elements) {
          if (!charge_step()) {
            ok = false;
            break;
          }
          scopes_.emplace_back();
          Value item;
          item.type = element_type;
          item.constant = element;
          Flow body_flow;
          if (!declare_local(loop.item_name(), item, false) ||
              !exec_block(loop.body(), body_flow)) {
            scopes_.pop_back();
            ok = false;
            break;
          }
          scopes_.pop_back();
          if (body_flow.kind == Flow::Kind::Break) break;
          if (body_flow.kind == Flow::Kind::Return) {
            flow = std::move(body_flow);
            break;
          }
        }
        --loop_depth_;
        return ok;
      }
      case Stmt::Kind::Destructuring: {
        const auto& dest = static_cast<const DestructuringStmt&>(statement);
        Value value;
        if (!eval_expr(dest.value(), Type{}, value)) return false;
        if (dest.pattern_ptr() != nullptr) {
          std::unordered_map<std::string, Value> bindings;
          if (!match_pattern(*dest.pattern_ptr(), value, bindings))
            return fail("destructuring pattern does not match the "
                        "compile-time value");
          return declare_pattern_bindings(
              bindings, dest.binding() == BindingKind::Var);
        }
        if (dest.names().size() > value.constant.elements.size())
          return fail("destructuring has more names than the compile-time "
                      "value has elements");
        for (std::size_t i = 0; i < dest.names().size(); ++i) {
          Value element;
          element.constant = value.constant.elements[i];
          if (value.type.is_tuple() && i < value.type.tuple_elements().size())
            element.type =
                checker_.resolve_aggregate_type(value.type.tuple_elements()[i]);
          else if (value.type.is_array())
            element.type =
                checker_.resolve_aggregate_type(value.type.element_type());
          if (!declare_local(dest.names()[i], element,
                             dest.binding() == BindingKind::Var))
            return false;
        }
        return true;
      }
      case Stmt::Kind::Match: {
        const auto& match = static_cast<const MatchStmt&>(statement);
        Value subject;
        if (!eval_expr(match.subject(), Type{}, subject)) return false;
        for (const MatchStmtArm& arm : match.arms()) {
          std::unordered_map<std::string, Value> bindings;
          const bool matched =
              arm.pattern ? match_pattern(*arm.pattern, subject, bindings)
                          : true;
          if (!matched) continue;
          scopes_.emplace_back();
          if (!declare_pattern_bindings(bindings, false)) {
            scopes_.pop_back();
            return false;
          }
          if (arm.guard) {
            bool guard_ok = false;
            if (!eval_condition(*arm.guard, guard_ok)) {
              scopes_.pop_back();
              return false;
            }
            if (!guard_ok) {
              scopes_.pop_back();
              continue;
            }
          }
          bool ok = true;
          if (arm.body) ok = exec_block(*arm.body, flow);
          scopes_.pop_back();
          return ok;
        }
        return fail("'match' statement at compile time found no arm that "
                    "matches the subject");
      }
      case Stmt::Kind::Switch: {
        const auto& sw = static_cast<const SwitchStmt&>(statement);
        Value subject;
        if (!eval_expr(sw.subject(), Type{}, subject)) return false;
        for (const SwitchCase& arm : sw.cases()) {
          std::unordered_map<std::string, Value> bindings;
          bool matched = false;
          if (arm.pattern) {
            matched = match_pattern(*arm.pattern, subject, bindings);
          } else if (arm.is_default || !arm.label) {
            matched = true;
          } else {
            Value label;
            if (!eval_expr(*arm.label, Type{}, label)) return false;
            matched = deep_equal(label.constant, subject.constant);
          }
          if (!matched) continue;
          scopes_.emplace_back();
          if (!declare_pattern_bindings(bindings, false)) {
            scopes_.pop_back();
            return false;
          }
          if (arm.guard) {
            bool guard_ok = false;
            if (!eval_condition(*arm.guard, guard_ok)) {
              scopes_.pop_back();
              return false;
            }
            if (!guard_ok) {
              scopes_.pop_back();
              continue;
            }
          }
          bool ok = true;
          if (arm.body) ok = exec_block(*arm.body, flow);
          scopes_.pop_back();
          return ok;
        }
        return true;
      }
      case Stmt::Kind::Break: {
        if (loop_depth_ == 0) return fail("'break' outside a loop");
        flow.kind = Flow::Kind::Break;
        return true;
      }
      case Stmt::Kind::Continue: {
        if (loop_depth_ == 0) return fail("'continue' outside a loop");
        flow.kind = Flow::Kind::Continue;
        return true;
      }
      case Stmt::Kind::Return: {
        const auto& ret = static_cast<const ReturnStmt&>(statement);
        if (return_types_.empty())
          return fail("'return' outside a compile-time function");
        const Type return_type = return_types_.back();
        Value value;
        if (ret.has_value()) {
          if (!eval_expr(*ret.value(), return_type, value)) return false;
          if (return_type.is_valid() &&
              !assignable(return_type, value.type))
            return fail("returned value has type '" +
                        value.type.to_string() + "', expected '" +
                        return_type.to_string() + "'");
          if (return_type.is_valid()) value.type = return_type;
        } else {
          if (!return_type.is_void())
            return fail("compile-time function must return a value");
          value.type = Type::void_type();
        }
        flow.kind = Flow::Kind::Return;
        flow.value = std::move(value);
        return true;
      }
      default:
        return fail("this statement is not supported in compile-time "
                    "evaluation");
    }
  }

  struct Cell {
    FoldedConstant* constant = nullptr;
    Type type;
  };

  // Resolves an assignable lvalue to the constant slot behind it.
  bool resolve_cell(const Expr& target, bool require_assignable, Cell& cell) {
    if (target.kind() == Expr::Kind::Name) {
      const auto& name = static_cast<const NameExpr&>(target);
      Local* local = lookup_local_mut(name.name());
      if (local == nullptr)
        return fail("cannot assign to '" + name.name() +
                    "' at compile time: it is not a local variable");
      if (require_assignable && !local->assignable)
        return fail("compile-time variable '" + name.name() +
                    "' is immutable");
      cell.constant = &local->value.constant;
      cell.type = local->value.type;
      return true;
    }
    if (target.kind() == Expr::Kind::Index) {
      const auto& index = static_cast<const IndexExpr&>(target);
      Cell base;
      if (!resolve_cell(index.base(), require_assignable, base))
        return false;
      Value position;
      if (!eval_expr(index.index(), Type::int_type(), position)) return false;
      if (position.constant.kind != FoldedConstant::Kind::Int)
        return fail("compile-time index must be an integer");
      const long long at = position.constant.int_value;
      if (base.constant == nullptr ||
          (base.constant->kind != FoldedConstant::Kind::Array &&
           base.constant->kind != FoldedConstant::Kind::Tuple))
        return fail("indexed assignment requires an array or tuple");
      if (at < 0 ||
          static_cast<std::size_t>(at) >= base.constant->elements.size())
        return fail("compile-time index " + std::to_string(at) +
                    " is out of range");
      cell.constant = &base.constant->elements[static_cast<std::size_t>(at)];
      if (base.type.is_array())
        cell.type = base.type.element_type();
      else if (base.type.is_tuple() &&
               static_cast<std::size_t>(at) < base.type.tuple_elements().size())
        cell.type = base.type.tuple_elements()[static_cast<std::size_t>(at)];
      return true;
    }
    if (target.kind() == Expr::Kind::MemberAccess) {
      const auto& mem = static_cast<const MemberAccessExpr&>(target);
      Cell base;
      if (!resolve_cell(mem.base(), require_assignable, base)) return false;
      if (base.constant == nullptr ||
          base.constant->kind != FoldedConstant::Kind::Struct)
        return fail("member assignment requires a struct value");
      const std::size_t count = base.type.struct_fields().size();
      for (std::size_t i = 0; i < count; ++i) {
        if (base.type.struct_fields()[i].first != mem.member()) continue;
        if (i >= base.constant->elements.size())
          return fail("compile-time struct value is incomplete");
        cell.constant = &base.constant->elements[i];
        cell.type = base.type.struct_fields()[i].second;
        return true;
      }
      return fail("struct '" + base.type.struct_name() +
                  "' has no field '" + mem.member() + "'");
    }
    return fail("this assignment target is not supported at compile time");
  }

  bool assign_target(const Expr& target_expr, const Expr& value_expr,
                     Flow& flow) {
    (void)flow;
    Cell cell;
    if (!resolve_cell(target_expr, true, cell)) return false;
    Value value;
    if (!eval_expr(value_expr, cell.type, value)) return false;
    if (!assignable(cell.type, value.type))
      return fail("assigned value has type '" + value.type.to_string() +
                  "', expected '" + cell.type.to_string() + "'");
    *cell.constant = value.constant;
    return true;
  }

  // -- comptime function calls ---------------------------------------------

  bool call_comptime_function(const FunctionDecl& function,
                              const std::vector<Value>& arguments,
                              Value& out) {
    if (!function.has_body())
      return fail("comptime function '" + function.name() +
                  "' has no body");
    if (call_depth_ + 1 > kMaxCallDepth)
      return fail("compile-time recursion depth limit (" +
                  std::to_string(kMaxCallDepth) +
                  ") exceeded while calling '" + function.name() + "'");
    const Type return_type =
        checker_.resolve_aggregate_type(function.return_type());
    if (!checker_.comptime_type_supported(return_type) &&
        !return_type.is_void())
      return fail("return type '" + return_type.to_string() +
                  "' of comptime function '" + function.name() +
                  "' is not supported at compile time");

    ++call_depth_;
    scopes_.emplace_back();
    return_types_.push_back(return_type);
    auto cleanup = [&]() {
      return_types_.pop_back();
      scopes_.pop_back();
      --call_depth_;
    };

    for (std::size_t i = 0; i < function.parameters().size(); ++i) {
      const Parameter& parameter = function.parameters()[i];
      Value bound;
      bound.type = checker_.resolve_aggregate_type(parameter.type);
      if (i >= arguments.size() ||
          !assignable(bound.type, arguments[i].type)) {
        cleanup();
        return fail("argument type mismatch calling '" + function.name() +
                    "'");
      }
      bound.constant = arguments[i].constant;
      if (!declare_local(parameter.name, bound, false)) {
        cleanup();
        return false;
      }
    }

    Flow flow;
    const bool ok = exec_statements(function.body().statements(), flow);
    if (!ok) {
      cleanup();
      return false;
    }
    if (flow.kind == Flow::Kind::Return) {
      out = flow.value;
      cleanup();
      return true;
    }
    if (return_type.is_void()) {
      out = Value{};
      out.type = Type::void_type();
      cleanup();
      return true;
    }
    cleanup();
    return fail("comptime function '" + function.name() +
                "' finished without returning a value");
  }

  struct InferenceConflict {
    std::string parameter;
    Type first;
    Type second;
  };

  bool unify_generic_pattern(
      const Type& pattern, const Type& actual,
      const std::unordered_set<std::string>& parameters,
      std::unordered_map<std::string, Type>& inferred,
      InferenceConflict* conflict) {
    if (!pattern.is_valid() || !actual.is_valid()) return false;
    if (pattern.is_struct() && !pattern.has_type_arguments() &&
        pattern.struct_fields().empty() &&
        parameters.count(pattern.struct_name()) != 0) {
      const std::string& name = pattern.struct_name();
      auto found = inferred.find(name);
      if (found == inferred.end()) {
        inferred.emplace(name, actual);
        return true;
      }
      if (found->second == actual) return true;
      if (conflict != nullptr && conflict->parameter.empty()) {
        conflict->parameter = name;
        conflict->first = found->second;
        conflict->second = actual;
      }
      return false;
    }
    if (pattern.has_type_arguments()) {
      if (actual.generic_base_name() != pattern.generic_base_name() ||
          actual.type_arguments().size() != pattern.type_arguments().size())
        return false;
      for (std::size_t i = 0; i < pattern.type_arguments().size(); ++i) {
        if (!unify_generic_pattern(pattern.type_arguments()[i],
                                   actual.type_arguments()[i], parameters,
                                   inferred, conflict))
          return false;
      }
      return true;
    }
    if (pattern.is_readonly_reference()) {
      if (!actual.is_pointer() || actual.is_c_function_pointer()) return false;
      return unify_generic_pattern(pattern.element_type(), actual.element_type(),
                                   parameters, inferred, conflict);
    }
    if (pattern.is_owned_pointer()) {
      if (!actual.is_owned_pointer() ||
          pattern.resource_domain() != actual.resource_domain())
        return false;
      return unify_generic_pattern(pattern.element_type(), actual.element_type(),
                                   parameters, inferred, conflict);
    }
    if (pattern.is_shared_pointer()) {
      if (!actual.is_shared_pointer()) return false;
      return unify_generic_pattern(pattern.element_type(), actual.element_type(),
                                   parameters, inferred, conflict);
    }
    if (pattern.is_pointer()) {
      if (!actual.is_pointer() || actual.is_owned_pointer() ||
          actual.is_shared_pointer() || actual.is_readonly_reference())
        return false;
      if (pattern.is_c_function_pointer() || actual.is_c_function_pointer())
        return pattern == actual;
      return unify_generic_pattern(pattern.element_type(), actual.element_type(),
                                   parameters, inferred, conflict);
    }
    if (pattern.is_managed_pointer()) {
      if (!actual.is_managed_pointer()) return false;
      return unify_generic_pattern(pattern.element_type(), actual.element_type(),
                                   parameters, inferred, conflict);
    }
    if (pattern.is_array()) {
      if (!actual.is_array()) return false;
      if (pattern.is_symbolic_array())
        return unify_generic_pattern(pattern.element_type(),
                                     actual.element_type(), parameters,
                                     inferred, conflict);
      if (pattern.array_length() != actual.array_length()) return false;
      return unify_generic_pattern(pattern.element_type(), actual.element_type(),
                                   parameters, inferred, conflict);
    }
    if (pattern.is_dynamic_array()) {
      if (!actual.is_dynamic_array()) return false;
      return unify_generic_pattern(pattern.element_type(), actual.element_type(),
                                   parameters, inferred, conflict);
    }
    if (pattern.is_owned_array()) {
      if (!actual.is_owned_array()) return false;
      return unify_generic_pattern(pattern.element_type(), actual.element_type(),
                                   parameters, inferred, conflict);
    }
    if (pattern.is_array_view()) {
      if (!actual.is_array_view()) return false;
      return unify_generic_pattern(pattern.element_type(), actual.element_type(),
                                   parameters, inferred, conflict);
    }
    if (pattern.is_tuple()) {
      if (!actual.is_tuple() ||
          pattern.tuple_elements().size() != actual.tuple_elements().size())
        return false;
      for (std::size_t i = 0; i < pattern.tuple_elements().size(); ++i) {
        if (!unify_generic_pattern(pattern.tuple_elements()[i],
                                   actual.tuple_elements()[i], parameters,
                                   inferred, conflict))
          return false;
      }
      return true;
    }
    return pattern == actual;
  }

  bool eval_generic_comptime_call(const CallExpr& call,
                                  const TypeChecker::GenericFunctionInfo& info,
                                  const Type& expected, Value& out) {
    if (info.declaration == nullptr || !info.declaration->has_body())
      return fail("comptime function '" + call.callee() + "' has no body");
    const FunctionDecl& declaration = *info.declaration;
    std::vector<bool> declared_order = info.generic_parameter_order;
    if (declared_order.empty())
      declared_order.assign(info.type_parameters.size(), false);
    std::vector<std::string> declared_names;
    declared_names.reserve(declared_order.size());
    std::size_t type_name_index = 0;
    std::size_t value_name_index = 0;
    for (const bool is_value : declared_order) {
      if (is_value) {
        declared_names.push_back(value_name_index < info.value_parameters.size()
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

    TypeSubstitution type_substitution;
    ValueSubstitution value_substitution;
    std::vector<long long> value_values;
    std::vector<Value> preevaluated_arguments;
    bool has_preevaluated_arguments = false;

    const bool explicit_arguments = !call.generic_argument_order().empty() ||
                                    !call.type_arguments().empty() ||
                                    !call.value_arguments().empty();
    if (explicit_arguments) {
      std::vector<bool> provided_order = call.generic_argument_order();
      if (provided_order.empty()) {
        provided_order.assign(call.type_arguments().size(), false);
        provided_order.insert(provided_order.end(),
                              call.value_arguments().size(), true);
      }
      std::size_t provided_types = 0;
      std::size_t provided_values = 0;
      for (const bool is_value : provided_order)
        (is_value ? provided_values : provided_types)++;
      if (provided_order.size() !=
              call.type_arguments().size() + call.value_arguments().size() ||
          provided_types != call.type_arguments().size() ||
          provided_values != call.value_arguments().size())
        return fail("generic comptime function '" + call.callee() +
                    "' has a malformed generic argument list");
      if (provided_order.size() != declared_order.size())
        return fail("generic comptime function '" + call.callee() +
                    "' expects " + std::to_string(declared_order.size()) +
                    " generic argument" +
                    (declared_order.size() == 1 ? "" : "s") + ", found " +
                    std::to_string(provided_order.size()));
      for (std::size_t i = 0; i < declared_order.size(); ++i) {
        if (provided_order[i] == declared_order[i]) continue;
        return fail(
            "generic argument " + std::to_string(i + 1) + " of '" +
            call.callee() + "' for parameter '" + declared_names[i] +
            "' must be a " +
            (declared_order[i] ? "compile-time value" : "type") + ", but a " +
            (provided_order[i] ? "compile-time value" : "type") + " was given");
      }
      std::vector<Type> type_arguments;
      type_arguments.reserve(call.type_arguments().size());
      for (const Type& written : call.type_arguments()) {
        const Type resolved = checker_.resolve_aggregate_type(written);
        if (!resolved.is_valid())
          return fail("a type argument of generic comptime function '" +
                      call.callee() + "' could not be resolved");
        if (resolved.is_void() || resolved.is_function() ||
            resolved.is_c_function_pointer())
          return fail("'" + resolved.to_string() +
                      "' cannot be a type argument: an instance has to be able "
                      "to store and return a value of it");
        type_arguments.push_back(resolved);
      }
      if (type_arguments.size() != info.type_parameters.size())
        return fail("generic comptime function '" + call.callee() +
                    "' received the wrong number of type arguments");
      for (std::size_t i = 0; i < info.type_parameters.size(); ++i)
        type_substitution.emplace(info.type_parameters[i], type_arguments[i]);
      value_values.reserve(call.value_arguments().size());
      for (std::size_t i = 0; i < call.value_arguments().size(); ++i) {
        const std::string parameter_name =
            i < info.value_parameters.size() ? info.value_parameters[i].name
                                             : "?";
        Value value;
        if (!eval_expr(*call.value_arguments()[i], Type::int_type(), value))
          return false;
        if (value.constant.kind != FoldedConstant::Kind::Int)
          return fail("compile-time value argument for '" + parameter_name +
                      "' of '" + call.callee() + "' must be an integer");
        if (value.constant.int_value < 0)
          return fail("compile-time value argument for '" + parameter_name +
                      "' of '" + call.callee() +
                      "' must be non-negative, found " +
                      std::to_string(value.constant.int_value));
        value_values.push_back(value.constant.int_value);
      }
      for (std::size_t i = 0; i < info.value_parameters.size(); ++i)
        value_substitution.emplace(info.value_parameters[i].name,
                                   value_values[i]);
    } else {
      const bool needs_values =
          std::find(declared_order.begin(), declared_order.end(), true) !=
          declared_order.end();
      if (needs_values)
        return fail("generic comptime function '" + call.callee() +
                    "' takes compile-time value parameters; name every generic "
                    "argument at the call site, for example '" +
                    call.callee() + "<...>(...)'");
      if (call.arguments().size() != declaration.parameters().size())
        return fail("comptime function '" + call.callee() + "' expects " +
                    std::to_string(declaration.parameters().size()) +
                    " arguments, found " +
                    std::to_string(call.arguments().size()));
      // Evaluate once without a destination type to learn the argument types,
      // then deduce the type arguments. The values are reused below when their
      // types already match the concrete parameter types.
      preevaluated_arguments.reserve(call.arguments().size());
      for (const ExprPtr& argument : call.arguments()) {
        Value value;
        if (!eval_expr(*argument, Type{}, value)) return false;
        preevaluated_arguments.push_back(std::move(value));
      }
      has_preevaluated_arguments = true;
      const std::unordered_set<std::string> parameter_set(
          info.type_parameters.begin(), info.type_parameters.end());
      std::unordered_map<std::string, Type> inferred;
      for (std::size_t i = 0; i < declaration.parameters().size(); ++i) {
        InferenceConflict conflict;
        if (!unify_generic_pattern(declaration.parameters()[i].type,
                                   preevaluated_arguments[i].type,
                                   parameter_set, inferred, &conflict)) {
          if (!conflict.parameter.empty())
            return fail("cannot infer type argument for '" +
                        conflict.parameter + "' in call to '" + call.callee() +
                        "': it would have to be both '" +
                        conflict.first.to_string() + "' and '" +
                        conflict.second.to_string() + "'");
          return fail("cannot infer the type arguments of '" + call.callee() +
                      "' from argument " + std::to_string(i + 1) +
                      " of type '" + preevaluated_arguments[i].type.to_string() +
                      "'");
        }
      }
      bool unresolved = false;
      for (const std::string& parameter : info.type_parameters)
        if (inferred.count(parameter) == 0) unresolved = true;
      if (unresolved && expected.is_valid() && !expected.is_void()) {
        const Type& returned = declaration.return_type();
        if (returned.is_valid() && !returned.is_void()) {
          InferenceConflict conflict;
          if (!unify_generic_pattern(returned, expected, parameter_set, inferred,
                                     &conflict) &&
              !conflict.parameter.empty())
            return fail("cannot infer type argument for '" +
                        conflict.parameter + "' in call to '" + call.callee() +
                        "': the arguments require '" +
                        conflict.first.to_string() +
                        "' but the expected result requires '" +
                        conflict.second.to_string() + "'");
        }
      }
      std::string missing;
      std::size_t missing_count = 0;
      for (const std::string& parameter : info.type_parameters) {
        if (inferred.count(parameter) != 0) continue;
        if (!missing.empty()) missing += ", ";
        missing += "'" + parameter + "'";
        ++missing_count;
      }
      if (missing_count != 0)
        return fail("cannot infer type argument" +
                    std::string(missing_count == 1 ? "" : "s") + " " +
                    missing + " for '" + call.callee() + "': " +
                    (missing_count == 1 ? "it does not" : "they do not") +
                    " appear in the argument types; name the types this call "
                    "is written for: '" + call.callee() + "<...>(...)'");
      for (const std::string& parameter : info.type_parameters) {
        const Type inferred_type = inferred[parameter];
        if (inferred_type.is_void() || inferred_type.is_function() ||
            inferred_type.is_c_function_pointer())
          return fail("'" + inferred_type.to_string() +
                      "' cannot be a type argument: an instance has to be able "
                      "to store and return a value of it");
        type_substitution.emplace(parameter, inferred_type);
      }
    }

    if (call.arguments().size() != declaration.parameters().size())
      return fail("comptime function '" + call.callee() + "' expects " +
                  std::to_string(declaration.parameters().size()) +
                  " arguments, found " +
                  std::to_string(call.arguments().size()));

    const std::string caller_module = checker_.current_module_;
    const std::string caller_checked = checker_.checked_module_;
    const auto restore_module = [&]() {
      checker_.current_module_ = caller_module;
      checker_.checked_module_ = caller_checked;
    };
    std::vector<Type> type_arguments;
    type_arguments.reserve(info.type_parameters.size());
    for (const std::string& parameter : info.type_parameters) {
      const auto found = type_substitution.find(parameter);
      if (found == type_substitution.end()) {
        restore_module();
        return fail("generic comptime function '" + call.callee() +
                    "' is missing a type argument for '" + parameter + "'");
      }
      type_arguments.push_back(found->second);
    }
    checker_.current_module_ = info.module_name;
    checker_.checked_module_ = info.module_name;
    if (!checker_.verify_declared_bounds("generic function", info.name,
                                         info.type_parameters, info.bounds,
                                         type_arguments, call.location())) {
      restore_module();
      return fail("type arguments to generic comptime function '" +
                  call.callee() + "' do not satisfy its 'where' constraints");
    }

    std::string key = info.symbol + "<";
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
                    : std::string("N")) +
               " = " + std::to_string(value_values[key_value_index]);
        ++key_value_index;
      } else {
        key += type_arguments[key_type_index++].to_string();
      }
    }
    key += ">";

    const FunctionDecl* instance = nullptr;
    const auto cached = generic_call_cache_.find(key);
    if (cached != generic_call_cache_.end()) {
      instance = cached->second.get();
    } else {
      if (generic_call_cache_.size() >= 1024) {
        restore_module();
        return fail("compile-time evaluation created too many generic "
                    "instances while calling '" + call.callee() + "'");
      }
      auto clone = instantiate_generic_function(
          declaration, info.name, type_substitution, value_substitution);
      instance = clone.get();
      generic_call_cache_.emplace(key, std::move(clone));
    }

    std::vector<Type> parameter_types;
    parameter_types.reserve(instance->parameters().size());
    for (const Parameter& parameter : instance->parameters()) {
      const Type parameter_type =
          checker_.resolve_aggregate_type(parameter.type);
      if (!checker_.comptime_type_supported(parameter_type)) {
        restore_module();
        return fail("parameter type '" + parameter_type.to_string() +
                    "' of comptime function '" + call.callee() +
                    "' is not supported at compile time");
      }
      parameter_types.push_back(parameter_type);
    }
    restore_module();

    std::vector<Value> arguments;
    arguments.reserve(parameter_types.size());
    for (std::size_t i = 0; i < parameter_types.size(); ++i) {
      const Type& parameter_type = parameter_types[i];
      if (has_preevaluated_arguments &&
          assignable(parameter_type, preevaluated_arguments[i].type)) {
        Value reused = preevaluated_arguments[i];
        reused.type = parameter_type;
        arguments.push_back(std::move(reused));
        continue;
      }
      Value argument;
      if (!eval_expr(*call.arguments()[i], parameter_type, argument))
        return false;
      if (!assignable(parameter_type, argument.type))
        return fail("argument " + std::to_string(i) + " of '" +
                    call.callee() + "' has type '" +
                    argument.type.to_string() + "', expected '" +
                    parameter_type.to_string() + "'");
      argument.type = parameter_type;
      arguments.push_back(std::move(argument));
    }

    checker_.current_module_ = info.module_name;
    checker_.checked_module_ = info.module_name;
    const bool ok = call_comptime_function(*instance, arguments, out);
    restore_module();
    return ok;
  }
};

// ---------------------------------------------------------------------------
// TypeChecker glue
// ---------------------------------------------------------------------------

namespace {

bool comptime_aggregate_type_supported(const Type& type, int depth = 0) {
  if (depth > 64 || !type.is_valid()) return false;
  if (type.is_integer() || type.is_float() || type.is_bool() ||
      type.is_char() || (type.is_string() && !type.is_owned_string()))
    return true;
  if (type.is_array()) {
    if (type.array_length() > kMaxElements) return false;
    return comptime_aggregate_type_supported(type.element_type(), depth + 1);
  }
  if (type.is_tuple()) {
    if (type.tuple_elements().size() > kMaxElements) return false;
    for (const Type& element : type.tuple_elements()) {
      if (!comptime_aggregate_type_supported(element, depth + 1)) return false;
    }
    return true;
  }
  if (type.is_struct()) {
    if (type.struct_fields().size() > kMaxElements) return false;
    for (const auto& field : type.struct_fields()) {
      if (!comptime_aggregate_type_supported(field.second, depth + 1))
        return false;
    }
    return true;
  }
  if (type.is_enum()) return true;
  if (type.is_adt()) {
    for (const AdtVariant& variant : type.adt_variants()) {
      if (variant.payload_types.size() > kMaxElements) return false;
      for (const Type& payload : variant.payload_types) {
        if (!comptime_aggregate_type_supported(payload, depth + 1))
          return false;
      }
    }
    return true;
  }
  return false;
}

}  // namespace

bool TypeChecker::comptime_type_supported(const Type& type) const {
  return comptime_aggregate_type_supported(type);
}

bool TypeChecker::introspection_type_known(const Type& type) const {
  if (!type.is_valid()) return false;
  // A nominal struct with no fields and no type arguments is either a declared
  // empty struct or the placeholder left behind by an undeclared name.
  if (type.is_struct()) {
    for (const auto& field : type.struct_fields()) {
      if (!introspection_type_known(field.second)) return false;
    }
    if (type.has_type_arguments() || !type.struct_fields().empty()) return true;
    return find_struct(type.struct_name()) != nullptr;
  }
  if (type.is_array() || type.is_dynamic_array() || type.is_array_view() ||
      type.is_soa() || type.is_owned_array() || type.is_owned_pointer() ||
      type.is_shared_pointer() || type.is_managed_pointer() ||
      type.is_pointer() || type.is_task() || type.is_channel() ||
      type.is_stream())
    return introspection_type_known(type.element_type());
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements()) {
      if (!introspection_type_known(element)) return false;
    }
    return true;
  }
  if (type.is_function()) {
    if (type.is_any_function()) return true;
    for (const Type& parameter : type.function_parameters()) {
      if (!introspection_type_known(parameter)) return false;
    }
    return introspection_type_known(type.function_return_type());
  }
  if (type.is_adt()) {
    for (const AdtVariant& variant : type.adt_variants()) {
      for (const Type& payload : variant.payload_types) {
        if (!introspection_type_known(payload)) return false;
      }
    }
    return true;
  }
  return true;
}

void TypeChecker::declare_consts_in_module(Program& program,
                                           bool register_bare) {
  for (const auto& decl_ptr : program.consts()) {
    ConstDecl* decl = decl_ptr.get();
    const Type resolved = resolve_aggregate_type(decl->type());
    decl->set_type(resolved);
    const std::string primary =
        current_module_.empty() ? decl->name()
                                : current_module_ + "." + decl->name();
    ConstInfo info;
    info.name = decl->name();
    info.type = resolved;
    info.location = decl->location();
    info.module_name = current_module_;
    info.visibility = decl->visibility();

    if (!consts_.emplace(primary, info).second) {
      diagnostics_.error(diag::kDuplicateName, decl->location(),
                         "constant '" + decl->name() + "' is already defined");
      continue;
    }
    PendingConstInfo pending;
    pending.decl = decl;
    pending.module_name = current_module_;
    pending.keys.push_back(primary);
    pending_const_alias_[primary] = primary;
    if (register_bare && primary != decl->name()) {
      if (consts_.emplace(decl->name(), info).second) {
        pending.keys.push_back(decl->name());
        pending_const_alias_[decl->name()] = primary;
      }
    }
    if (!comptime_aggregate_type_supported(resolved)) {
      pending.state = PendingConstInfo::State::Failed;
      diagnostics_.error(
          diag::kTypeMismatch, decl->location(),
          "module-level 'const' '" + decl->name() +
              "' has a type that cannot be constructed at compile time: '" +
              resolved.to_string() + "'");
    }
    pending_consts_.emplace(primary, std::move(pending));
  }
}

bool TypeChecker::ensure_const_evaluated(const std::string& qualified_key) {
  std::string primary = qualified_key;
  const auto alias = pending_const_alias_.find(qualified_key);
  if (alias != pending_const_alias_.end()) primary = alias->second;
  const auto it = pending_consts_.find(primary);
  if (it == pending_consts_.end()) return false;
  PendingConstInfo& pending = it->second;
  if (pending.state == PendingConstInfo::State::Done) return true;
  if (pending.state == PendingConstInfo::State::Failed) return false;
  if (pending.state == PendingConstInfo::State::Evaluating) {
    pending.state = PendingConstInfo::State::Failed;
    diagnostics_.error(
        diag::kTypeMismatch, pending.decl->location(),
        "cyclic compile-time constant definition involving '" +
            pending.decl->name() + "'");
    return false;
  }
  pending.state = PendingConstInfo::State::Evaluating;

  const std::string saved_module = current_module_;
  const std::string saved_checked = checked_module_;
  current_module_ = pending.module_name;
  checked_module_ = pending.module_name;

  ComptimeEvaluator evaluator(*this);
  FoldedConstant value;
  const Type expected = pending.decl->type();
  const bool ok =
      evaluator.evaluate_expression(pending.decl->value(), expected, value);

  current_module_ = saved_module;
  checked_module_ = saved_checked;

  if (!ok) {
    pending.state = PendingConstInfo::State::Failed;
    std::string message =
        "module-level 'const' '" + pending.decl->name() +
        "' must be initialized with a compile-time constant of type '" +
        expected.to_string() + "'";
    if (!evaluator.error().empty())
      message += ": " + evaluator.error();
    diagnostics_.error(diag::kTypeMismatch,
                       pending.decl->value().location(), message);
    return false;
  }

  pending.state = PendingConstInfo::State::Done;
  for (const std::string& key : pending.keys) {
    auto stored = consts_.find(key);
    if (stored != consts_.end()) stored->second.value = value;
  }
  return true;
}

void TypeChecker::evaluate_pending_consts() {
  std::vector<std::string> keys;
  keys.reserve(pending_consts_.size());
  for (const auto& entry : pending_consts_) keys.push_back(entry.first);
  std::sort(keys.begin(), keys.end());
  for (const std::string& key : keys) ensure_const_evaluated(key);
}

void TypeChecker::evaluate_static_asserts(Program& program) {
  for (const StaticAssertDecl& assertion : program.static_asserts()) {
    if (!assertion.condition) continue;
    ComptimeEvaluator evaluator(*this);
    FoldedConstant value;
    if (!evaluator.evaluate_expression(*assertion.condition,
                                       Type::bool_type(), value)) {
      std::string message =
          "static_assert condition is not a compile-time boolean";
      if (!evaluator.error().empty())
        message += ": " + evaluator.error();
      diagnostics_.error(diag::kTypeMismatch, assertion.location, message);
      continue;
    }
    if (!value.bool_value) {
      std::string message = "static_assert failed";
      if (assertion.has_message) message += ": " + assertion.message;
      diagnostics_.error(diag::kTypeMismatch, assertion.location, message);
    }
  }
}

bool TypeChecker::eval_comptime_expression(const Expr& expr,
                                           const Type& expected,
                                           FoldedConstant& out,
                                           std::string& error) {
  ComptimeEvaluator evaluator(*this);
  const bool ok = evaluator.evaluate_expression(expr, expected, out);
  error = evaluator.error();
  return ok;
}

void TypeChecker::check_static_assert_call(CallExpr& call) {
  call.set_type(Type::void_type());
  if (call.arguments().empty()) {
    diagnostics_.error(diag::kPrintArity, call.location(),
                       "'static_assert' requires a condition");
    return;
  }
  if (call.arguments().size() > 2) {
    diagnostics_.error(diag::kPrintArity, call.location(),
                       "'static_assert' takes a condition and an optional "
                       "message string");
    return;
  }
  if (checking_comptime_function_)
    return;  // evaluated when the comptime function actually runs
  ComptimeEvaluator evaluator(*this);
  FoldedConstant condition;
  if (!evaluator.evaluate_expression(*call.arguments()[0], Type::bool_type(),
                                     condition)) {
    std::string message =
        "'static_assert' condition is not a compile-time boolean";
    if (!evaluator.error().empty()) message += ": " + evaluator.error();
    diagnostics_.error(diag::kTypeMismatch, call.location(), message);
    return;
  }
  std::string text = "static assertion failed";
  if (call.arguments().size() == 2) {
    FoldedConstant message_value;
    if (!evaluator.evaluate_expression(*call.arguments()[1],
                                       Type::string_type(), message_value) ||
        message_value.kind != FoldedConstant::Kind::String) {
      diagnostics_.error(diag::kTypeMismatch,
                         call.arguments()[1]->location(),
                         "'static_assert' message must be a compile-time "
                         "string");
      return;
    }
    text = message_value.string_value;
  }
  if (!condition.bool_value)
    diagnostics_.error(diag::kTypeMismatch, call.location(), text);
}

bool TypeChecker::check_comptime_introspection(CallExpr& call) {
  const std::string& callee = call.callee();
  if (!call.has_generic_argument()) {
    diagnostics_.error(diag::kTypeMismatch, call.location(),
                       "'" + callee + "' takes a type: write '" + callee +
                           "(T)'");
    return false;
  }
  const Type measured = resolve_aggregate_type(call.generic_argument());
  if (!measured.is_valid() || !introspection_type_known(measured)) {
    diagnostics_.error(diag::kTypeMismatch, call.location(),
                       "'" + callee + "' was given a type it cannot resolve");
    return false;
  }
  FoldedConstant value;
  std::string error;
  if (!compute_introspection(callee, measured, value, error)) {
    diagnostics_.error(diag::kTypeMismatch, call.location(), error);
    return false;
  }
  call.set_generic_argument(measured);
  return true;
}

bool TypeChecker::check_platform_builtin(CallExpr& call) {
  const std::string& callee = call.callee();
  std::string argument;
  if (is_platform_builtin_with_argument(callee)) {
    if (call.arguments().size() != 1) {
      diagnostics_.error(
          diag::kPrintArity, call.location(),
          "'" + callee + "' takes one string literal naming a capability, for "
          "example " + callee + "(\"filesystem\")");
      for (const ExprPtr& arg : call.arguments())
        check_expression(const_cast<Expr&>(*arg));
      return false;
    }
    const Expr& argument_expr = *call.arguments()[0];
    if (argument_expr.kind() != Expr::Kind::StringLiteral) {
      diagnostics_.error(
          diag::kTypeMismatch, argument_expr.location(),
          "'" + callee +
              "' requires a string literal capability name at compile time");
      return false;
    }
    argument = static_cast<const StringLiteralExpr&>(argument_expr).value();
    if (!is_known_capability(argument)) {
      const std::string message = "unknown capability '" + argument +
                                  "'; known capabilities: " +
                                  capability_catalog_text();
      diagnostics_.error(diag::kUnknownCapability, argument_expr.location(),
                         message);
      return false;
    }
  } else if (!call.arguments().empty()) {
    diagnostics_.error(diag::kPrintArity, call.location(),
                       "'" + callee + "' takes no arguments");
    for (const ExprPtr& arg : call.arguments())
      check_expression(const_cast<Expr&>(*arg));
    return false;
  }
  PlatformBuiltinValue value;
  std::string error;
  if (!compute_platform_builtin(callee, argument, target_platform_, value,
                                error)) {
    diagnostics_.error(diag::kUnknownCapability, call.location(), error);
    return false;
  }
  FoldedConstant folded;
  switch (value.kind) {
    case PlatformBuiltinValue::Kind::Int:
      folded.kind = FoldedConstant::Kind::Int;
      folded.int_value = value.int_value;
      break;
    case PlatformBuiltinValue::Kind::Bool:
      folded.kind = FoldedConstant::Kind::Bool;
      folded.bool_value = value.bool_value;
      break;
    case PlatformBuiltinValue::Kind::String:
      folded.kind = FoldedConstant::Kind::String;
      folded.string_value = std::move(value.string_value);
      break;
  }
  call.set_folded_constant(std::move(folded));
  return true;
}

}  // namespace nirq
