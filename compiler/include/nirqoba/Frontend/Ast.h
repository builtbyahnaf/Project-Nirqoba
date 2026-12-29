// Abstract Syntax Tree for Nirqoba Phase 1, 2, 3 & 4.
#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nirqoba/Common/CallingConvention.h"
#include "nirqoba/Common/Type.h"
#include "nirqoba/Diagnostics/SourceLocation.h"
#include "nirqoba/NVE/VerificationIR.h"

namespace nirq {

// ----------------------------------------------------------------- expressions

class Expr {
 public:
  enum class Kind {
    IntegerLiteral,
    FloatLiteral,
    CharLiteral,
    StringLiteral,
    BoolLiteral,
    ArrayLiteral,
    TupleLiteral,
    Index,
    MemberAccess,
    StructInit,
    Name,
    Call,
    Unary,
    Binary,
    Cast,
    Conditional,
    Await,
    Propagate,
    Launch,
    Closure,
    Is,
    Attempt,
    Match,
    Readonly,
    // `old(expression)` snapshots the verification analysis state at the
    // enclosing contract entry point. It is only legal inside `ensure` and
    // object-state `invariant` clauses.
    Old,
    // `result` names the return value inside an `ensure` postcondition. It is
    // a distinct node so an ordinary identifier named `result` keeps its usual
    // meaning everywhere else.
    Result
  };

  Expr(Kind kind, SourceLocation location) : kind_(kind), location_(std::move(location)) {}
  virtual ~Expr() = default;

  Kind kind() const { return kind_; }
  const SourceLocation& location() const { return location_; }

  Type type() const { return type_; }
  void set_type(Type type) { type_ = type; }
  ValueOwnership ownership() const { return ownership_; }
  void set_ownership(ValueOwnership ownership) { ownership_ = ownership; }
  bool transfers_ownership() const { return transfers_ownership_; }
  void set_transfers_ownership(bool transfer = true) { transfers_ownership_ = transfer; }
  // Non-zero when this expression denotes an arena/pool handle or a value whose
  // storage belongs to a tracked arena. The id is assigned by Sema and travels
  // with the expression into TIR so arena lifetime checks do not depend on the
  // spelling of a call.
  int arena_id() const { return arena_id_; }
  void set_arena_id(int id) { arena_id_ = id; }
  // 0 = not an arena handle, 1 = arena, 2 = pool.
  int arena_kind() const { return arena_kind_; }
  void set_arena_kind(int kind) { arena_kind_ = kind; }

 private:
  Kind kind_;
  SourceLocation location_;
  Type type_;
  ValueOwnership ownership_ = ValueOwnership::Trivial;
  bool transfers_ownership_ = false;
  int arena_id_ = 0;
  int arena_kind_ = 0;
};

using ExprPtr = std::unique_ptr<Expr>;

// Compile-time value folded by Sema for module-level `const` references so
// lowering inlines the literal directly at each use site with no global storage.
struct FoldedConstant {
  enum class Kind {
    None,
    Int,
    Float,
    Bool,
    Char,
    String,
    Array,
    Tuple,
    Struct,
    EnumVariant
  };
  Kind kind = Kind::None;
  long long int_value = 0;
  double float_value = 0.0;
  bool bool_value = false;
  uint32_t char_value = 0;
  std::string string_value;
  // Aggregate payloads. Arrays and tuples keep their elements in order; a
  // struct keeps one entry per declared field in declaration order; an
  // enum/ADT variant keeps its constructor payloads in order (empty for a
  // unit variant) and names the variant and its tag.
  std::vector<FoldedConstant> elements;
  std::string type_name;
  std::string variant_name;
  int variant_tag = -1;

  bool is_valid() const { return kind != Kind::None; }
  bool is_aggregate() const {
    return kind == Kind::Array || kind == Kind::Tuple ||
           kind == Kind::Struct || kind == Kind::EnumVariant;
  }
};

// One binding introduced by a pattern, whether it is a top-level arm binding,
// a payload binding, a struct field binding, or a name inside destructuring.
// Sema fills `type` (inferred or checked against an explicit annotation) and
// the cleanup callee a consuming arm uses for the value it takes ownership of.
struct PatternBinding {
  Type type;
  bool has_explicit_type = false;
  // `Point { x }` binds the field instead of resolving `x` as a constant or
  // variant name, so the shorthand keeps its binding-only meaning.
  bool shorthand = false;
  // Matching through a reference or stored-element view introduces a
  // non-owning binding, including when the subject's type only has a user
  // destructor and is not otherwise resource-owning.
  bool borrowed = false;
  std::string name;
  SourceLocation location;
  std::string cleanup_callee;
};

struct Pattern;

// One field of a struct pattern: `Point { x: a, y, .. }`.
struct PatternField {
  std::string name;
  SourceLocation location;
  std::unique_ptr<Pattern> pattern;
  int field_index = -1;
};

enum class PatternKind {
  Wildcard,
  Binding,
  Literal,
  Range,
  Variant,
  Struct,
  Tuple,
  Array,
  Or,
  Rest,
};

enum class PatternLiteralKind {
  None,
  Integer,
  Float,
  Char,
  Bool,
  String,
  EnumVariant,
  AdtUnitVariant,
};

// The recursive pattern tree shared by `switch`, `match`, `is`, and
// destructuring declarations. Keeping one representation means nested
// destructuring, exhaustiveness, ownership moves, and lowering all walk the
// same shape instead of each construct growing its own flat pattern fields.
struct Pattern {
  explicit Pattern(PatternKind pattern_kind, SourceLocation source_location)
      : kind(pattern_kind), location(std::move(source_location)) {}

  PatternKind kind;
  SourceLocation location;

  // Binding (`name`, `Type name`, `name @ subpattern`).
  PatternBinding binding;
  std::unique_ptr<Pattern> subpattern;

  // Literal or constant label. `literal_expr` keeps the source expression so
  // Sema can fold named constants and resolve enum/ADT unit variants through
  // the ordinary expression checker. The resolved fields below are what the
  // coverage engine and lowering actually consume.
  ExprPtr literal_expr;
  PatternLiteralKind literal_kind = PatternLiteralKind::None;
  long long int_value = 0;
  double float_value = 0.0;
  bool bool_value = false;
  std::string string_value;
  std::string enum_type_name;
  std::string enum_variant_name;
  int resolved_adt_tag = -1;
  long long resolved_enum_value = 0;
  std::string label_key;
  Type resolved_type;

  // Variant (`[Enum<args>.]Variant(p1, p2, ...)`), tuple, array, and OR
  // patterns all hold their children in `elements`.
  std::string pattern_enum_name;
  std::vector<Type> pattern_type_args;
  std::string pattern_variant_name;
  bool has_parens = false;
  std::vector<std::unique_ptr<Pattern>> elements;

  // Struct pattern.
  std::string struct_name;
  std::vector<PatternField> fields;
  bool has_rest = false;
  std::size_t rest_index = 0;

  // Range (`lo..=hi`, `lo..hi`).
  std::unique_ptr<Pattern> range_lower;
  std::unique_ptr<Pattern> range_upper;
  bool range_inclusive = false;
  long long range_low = 0;
  long long range_high = 0;

  // Populated when Sema resolves a nested pattern position or a binding.
  int resolved_field_index = -1;

  bool is_wildcard() const { return kind == PatternKind::Wildcard; }
  bool is_rest() const { return kind == PatternKind::Rest; }
};

using PatternPtr = std::unique_ptr<Pattern>;

class IntegerLiteralExpr : public Expr {
 public:
  IntegerLiteralExpr(SourceLocation location, long long value, std::string suffix = "",
                     bool null_pointer = false, bool exceeds_signed_range = false)
      : Expr(Kind::IntegerLiteral, std::move(location)), value_(value),
        suffix_(std::move(suffix)), null_pointer_(null_pointer),
        exceeds_signed_range_(exceeds_signed_range) {}
  long long value() const { return value_; }
  const std::string& suffix() const { return suffix_; }
  // `nullptr` has no intrinsic type: the declaration or assignment that consumes
  // it supplies the pointer type, so the literal only carries the marker.
  bool is_null_pointer() const { return null_pointer_; }
  // The source value was above INT64_MAX (but within UINT64_MAX).
  bool exceeds_signed_range() const { return exceeds_signed_range_; }

 private:
  long long value_;
  std::string suffix_;
  bool null_pointer_ = false;
  bool exceeds_signed_range_ = false;
};

class FloatLiteralExpr : public Expr {
 public:
  FloatLiteralExpr(SourceLocation location, double value, std::string suffix = "")
      : Expr(Kind::FloatLiteral, std::move(location)), value_(value), suffix_(std::move(suffix)) {}
  double value() const { return value_; }
  const std::string& suffix() const { return suffix_; }

 private:
  double value_;
  std::string suffix_;
};

class CharLiteralExpr : public Expr {
 public:
  CharLiteralExpr(SourceLocation location, uint32_t value)
      : Expr(Kind::CharLiteral, std::move(location)), value_(value) {}
  uint32_t value() const { return value_; }

 private:
  uint32_t value_;
};

class StringLiteralExpr : public Expr {
 public:
  StringLiteralExpr(SourceLocation location, std::string value)
      : Expr(Kind::StringLiteral, std::move(location)), value_(std::move(value)) {}
  const std::string& value() const { return value_; }

 private:
  std::string value_;
};

class BoolLiteralExpr : public Expr {
 public:
  BoolLiteralExpr(SourceLocation location, bool value)
      : Expr(Kind::BoolLiteral, std::move(location)), value_(value) {}
  bool value() const { return value_; }

 private:
  bool value_;
};

class ArrayLiteralExpr : public Expr {
 public:
  ArrayLiteralExpr(SourceLocation location, std::vector<ExprPtr> elements)
      : Expr(Kind::ArrayLiteral, std::move(location)), elements_(std::move(elements)) {}
  const std::vector<ExprPtr>& elements() const { return elements_; }
  std::vector<ExprPtr>& elements_mut() { return elements_; }

 private:
  std::vector<ExprPtr> elements_;
};

class TupleLiteralExpr : public Expr {
 public:
  TupleLiteralExpr(SourceLocation location, std::vector<ExprPtr> elements)
      : Expr(Kind::TupleLiteral, std::move(location)), elements_(std::move(elements)) {}
  const std::vector<ExprPtr>& elements() const { return elements_; }
  std::vector<ExprPtr>& elements_mut() { return elements_; }

 private:
  std::vector<ExprPtr> elements_;
};

class IndexExpr : public Expr {
 public:
  IndexExpr(SourceLocation location, ExprPtr base, ExprPtr index)
      : Expr(Kind::Index, std::move(location)), base_(std::move(base)), index_(std::move(index)) {}
  const Expr& base() const { return *base_; }
  const Expr& index() const { return *index_; }
  ExprPtr& base_ref() { return base_; }
  ExprPtr& index_ref() { return index_; }

 private:
  ExprPtr base_;
  ExprPtr index_;
};

class MemberAccessExpr : public Expr {
 public:
  MemberAccessExpr(SourceLocation location, ExprPtr base, std::string member, int tuple_index = -1)
      : Expr(Kind::MemberAccess, std::move(location)), base_(std::move(base)),
        member_(std::move(member)), tuple_index_(tuple_index) {}
  const Expr& base() const { return *base_; }
  const std::string& member() const { return member_; }
  bool is_tuple_access() const { return tuple_index_ >= 0; }
  int tuple_index() const { return tuple_index_; }

  // `Color.Red` names an enumerator. The base is a type name rather than a value,
  // so the checker resolves the variant to its integer here and lowering emits a
  // constant instead of looking for a field on a type.
  bool is_enum_variant() const { return enum_variant_; }
  void set_enum_variant(std::string enum_name, std::string variant, long long value) {
    enum_variant_ = true;
    enum_type_name_ = std::move(enum_name);
    enum_variant_name_ = std::move(variant);
    enum_value_ = value;
  }
  const std::string& enum_type_name() const { return enum_type_name_; }
  const std::string& enum_variant_name() const { return enum_variant_name_; }
  long long enum_value() const { return enum_value_; }

  void set_type_arguments(std::vector<Type> type_args) {
    type_arguments_ = std::move(type_args);
  }
  const std::vector<Type>& type_arguments() const { return type_arguments_; }

  bool is_adt_unit_variant() const { return adt_unit_variant_; }
  void set_adt_unit_variant(Type adt_type, int tag) {
    adt_unit_variant_ = true;
    adt_type_ = std::move(adt_type);
    adt_variant_tag_ = tag;
  }
  const Type& adt_type() const { return adt_type_; }
  int adt_variant_tag() const { return adt_variant_tag_; }

  // Set when the access was written on a pointer to an aggregate, so the lowering
  // emits the one dereference the source did not spell.
  bool is_deref_access() const { return deref_access_; }
  void set_deref_access(bool deref = true) { deref_access_ = deref; }

  const FoldedConstant& folded_constant() const { return folded_constant_; }
  void set_folded_constant(FoldedConstant value) { folded_constant_ = std::move(value); }

  ExprPtr& base_ref() { return base_; }

 private:
  ExprPtr base_;
  std::string member_;
  int tuple_index_;
  bool enum_variant_ = false;
  std::string enum_type_name_;
  std::string enum_variant_name_;
  long long enum_value_ = 0;
  std::vector<Type> type_arguments_;
  bool adt_unit_variant_ = false;
  Type adt_type_;
  int adt_variant_tag_ = -1;
  bool deref_access_ = false;
  FoldedConstant folded_constant_;
};

class StructInitExpr : public Expr {
 public:
  StructInitExpr(SourceLocation location, std::string struct_name,
                 std::vector<std::pair<std::string, ExprPtr>> field_inits)
      : Expr(Kind::StructInit, std::move(location)), struct_name_(std::move(struct_name)),
        field_inits_(std::move(field_inits)), is_positional_(false) {}

  StructInitExpr(SourceLocation location, std::string struct_name,
                 std::vector<ExprPtr> positional_inits)
      : Expr(Kind::StructInit, std::move(location)), struct_name_(std::move(struct_name)),
        positional_inits_(std::move(positional_inits)), is_positional_(true) {}

  // `uninit`: zero-initialized aggregate whose fields are assigned individually.
  explicit StructInitExpr(SourceLocation location, std::string struct_name)
      : Expr(Kind::StructInit, std::move(location)), struct_name_(std::move(struct_name)),
        is_positional_(false), is_uninitialized_(true) {}

  const std::string& struct_name() const { return struct_name_; }
  void set_struct_name(std::string name) { struct_name_ = std::move(name); }
  void set_type_arguments(std::vector<Type> type_args) {
    type_arguments_ = std::move(type_args);
  }
  const std::vector<Type>& type_arguments() const { return type_arguments_; }
  bool is_positional() const { return is_positional_; }
  bool is_uninitialized() const { return is_uninitialized_; }
  const std::vector<std::pair<std::string, ExprPtr>>& field_inits() const { return field_inits_; }
  const std::vector<ExprPtr>& positional_inits() const { return positional_inits_; }
  std::vector<std::pair<std::string, ExprPtr>>& field_inits_mut() { return field_inits_; }
  std::vector<ExprPtr>& positional_inits_mut() { return positional_inits_; }

 private:
  std::string struct_name_;
  std::vector<Type> type_arguments_;
  std::vector<std::pair<std::string, ExprPtr>> field_inits_;
  std::vector<ExprPtr> positional_inits_;
  bool is_positional_;
  bool is_uninitialized_ = false;
};

class NameExpr : public Expr {
 public:
  NameExpr(SourceLocation location, std::string name)
      : Expr(Kind::Name, std::move(location)), name_(std::move(name)) {}
  const std::string& name() const { return name_; }
  const FoldedConstant& folded_constant() const { return folded_constant_; }
  void set_folded_constant(FoldedConstant value) { folded_constant_ = std::move(value); }
  // When a name refers to a top-level function used as a first-class value,
  // Sema records its resolved link symbol here.
  const std::string& function_ref_symbol() const { return function_ref_symbol_; }
  void set_function_ref_symbol(std::string symbol) { function_ref_symbol_ = std::move(symbol); }
  bool is_function_ref() const { return !function_ref_symbol_.empty(); }
  // When a capture-free closure binding or named function degrades to a raw
  // C function pointer at an FFI or `ptr fn` boundary.
  bool degrades_to_c_fn_ptr() const { return degrade_to_c_fn_ptr_; }
  void set_degrade_to_c_fn_ptr(bool degrade = true) { degrade_to_c_fn_ptr_ = degrade; }
  const std::string& c_fn_symbol() const { return c_fn_symbol_; }
  void set_c_fn_symbol(std::string symbol) { c_fn_symbol_ = std::move(symbol); }

 private:
  std::string name_;
  FoldedConstant folded_constant_;
  std::string function_ref_symbol_;
  bool degrade_to_c_fn_ptr_ = false;
  std::string c_fn_symbol_;
};

enum class ReadonlyDeclarationKind { None, ReadonlyReference, TrackedWorking };

class CallExpr : public Expr {
 public:
  CallExpr(SourceLocation location, std::string callee, std::vector<ExprPtr> arguments)
      : Expr(Kind::Call, std::move(location)), callee_(std::move(callee)),
        arguments_(std::move(arguments)) {}
  CallExpr(SourceLocation location, std::string callee, std::vector<ExprPtr> arguments,
           Type generic_argument)
      : Expr(Kind::Call, std::move(location)), callee_(std::move(callee)),
        arguments_(std::move(arguments)), generic_argument_(generic_argument) {}
  // A call written after a value - `divide(10, 2).unwrap()` - keeps that value as
  // its receiver, so the operation reads the expression's result directly instead
  // of requiring a binding to name it.
  CallExpr(SourceLocation location, ExprPtr receiver, std::string member,
           std::vector<ExprPtr> arguments)
      : Expr(Kind::Call, std::move(location)), callee_(std::move(member)),
        arguments_(std::move(arguments)), receiver_(std::move(receiver)) {}
  // An indirect call through a value expression: `make_adder(5)(10)` or `cb(x)`.
  CallExpr(SourceLocation location, ExprPtr callee_expr, std::vector<ExprPtr> arguments)
      : Expr(Kind::Call, std::move(location)),
        arguments_(std::move(arguments)),
        callee_expr_(std::move(callee_expr)),
        indirect_call_(true) {}
  const Expr* receiver() const { return receiver_.get(); }
  ExprPtr& receiver_ref() { return receiver_; }
  const Expr* callee_expr() const { return callee_expr_.get(); }
  ExprPtr& callee_expr_ref() { return callee_expr_; }
  void set_callee_expr(ExprPtr expr) {
    callee_expr_ = std::move(expr);
    indirect_call_ = callee_expr_ != nullptr;
  }
  bool is_indirect_call() const { return indirect_call_; }
  void set_indirect_call(bool indirect = true) { indirect_call_ = indirect; }
  bool is_c_function_pointer_call() const { return c_fn_ptr_call_; }
  void set_c_function_pointer_call(bool c_call = true) { c_fn_ptr_call_ = c_call; }
  const std::string& callee() const { return callee_; }
  void set_callee(std::string callee) { callee_ = std::move(callee); }
  const std::vector<ExprPtr>& arguments() const { return arguments_; }
  std::vector<ExprPtr>& arguments_mut() { return arguments_; }
  bool has_generic_argument() const { return generic_argument_.is_valid(); }
  Type generic_argument() const { return generic_argument_; }
  // The checker rewrites the written type into the one it resolved, so lowering
  // measures a complete struct - the one whose fields the program declared -
  // rather than the bare name it was spelled with.
  void set_generic_argument(Type type) { generic_argument_ = type; }

  // Fully-qualified symbol semantic analysis resolved this call to, for
  // example `geometry.calculate_area` or `main`. Empty for builtins and for
  // calls that failed to resolve (a diagnostic has already been emitted).
  // TIR lowering uses this instead of the spelling written at the call site.
  void set_resolved_symbol(std::string symbol) { resolved_symbol_ = std::move(symbol); }
  const std::string& resolved_symbol() const { return resolved_symbol_; }
  bool has_resolved_symbol() const { return !resolved_symbol_.empty(); }

  // Set when this call resolves to an `extern` declaration. The declared
  // parameter types are the C ABI the call site has to be lowered to, which is
  // not the types of the arguments: an owned aggregate handed to a pointer
  // parameter becomes the buffer pointer alone.
  void set_external_abi(std::vector<Type> parameter_types,
                        std::vector<bool> out_parameters = {}) {
    external_call_ = true;
    external_parameter_types_ = std::move(parameter_types);
    external_out_parameters_ = std::move(out_parameters);
  }
  // The call names a variadic C symbol, so the declaration's type ends in `...`
  // and every argument past the fixed prefix travels as its own promoted type.
  void set_external_variadic(bool variadic = true) { external_variadic_ = variadic; }
  void set_external_fixed_parameter_count(size_t count) {
    external_fixed_parameter_count_ = count;
  }
  size_t external_fixed_parameter_count() const {
    return external_fixed_parameter_count_;
  }
  // The declaration the call resolved to names C with `...`, so the emitted
  // declaration and the call site both carry a variadic function type.
  void set_variadic(bool variadic = true) { external_variadic_ = variadic; }
  bool is_external_variadic() const { return external_variadic_; }
  bool is_variadic() const { return external_variadic_; }
  void set_external_calling_convention(CallingConvention cc) {
    external_calling_convention_ = cc;
  }
  CallingConvention external_calling_convention() const {
    return external_calling_convention_;
  }
  // Set when the call names a class method: the receiver is the instance and
  // becomes the first argument of the flattened function.
  void set_method_call(bool method = true) { method_call_ = method; }
  // A dotted callee names its receiver inside the name (`p.sum()`); the checker
  // splits it and installs the receiver the lowering takes the address of.
  void set_receiver(ExprPtr receiver) { receiver_ = std::move(receiver); }
  bool is_method_call() const { return method_call_; }
  bool is_external_call() const { return external_call_; }
  const std::vector<Type>& external_parameter_types() const {
    return external_parameter_types_;
  }
  // An `out` parameter receives the address of the caller's binding, so the ABI
  // type recorded for it is a pointer and the argument is not a value.
  bool is_external_out_parameter(size_t index) const {
    return index < external_out_parameters_.size() && external_out_parameters_[index];
  }

  void set_type_arguments(std::vector<Type> type_args) {
    type_arguments_ = std::move(type_args);
  }
  const std::vector<Type>& type_arguments() const { return type_arguments_; }
  // A generic method may name its own type arguments separately from the type
  // arguments of a generic class it is called on: `Box<int>.map<double>(...)`.
  void set_method_type_arguments(std::vector<Type> type_args) {
    method_type_arguments_ = std::move(type_args);
  }
  const std::vector<Type>& method_type_arguments() const {
    return method_type_arguments_;
  }
  // A generic declaration may also take compile-time integer parameters. A
  // call site writes their values in the same angle-bracket list as the type
  // arguments; `generic_argument_order_` records which entries are values
  // (`true`) and which are types (`false`). Empty order means "all types".
  void set_value_arguments(std::vector<ExprPtr> value_args) {
    value_arguments_ = std::move(value_args);
  }
  const std::vector<ExprPtr>& value_arguments() const { return value_arguments_; }
  std::vector<ExprPtr>& value_arguments_mut() { return value_arguments_; }
  void set_generic_argument_order(std::vector<bool> order) {
    generic_argument_order_ = std::move(order);
  }
  const std::vector<bool>& generic_argument_order() const {
    return generic_argument_order_;
  }

  bool is_adt_constructor() const { return adt_constructor_; }
  void set_adt_constructor(Type adt_type, int tag) {
    adt_constructor_ = true;
    adt_type_ = std::move(adt_type);
    adt_variant_tag_ = tag;
  }
  const Type& adt_type() const { return adt_type_; }
  int adt_variant_tag() const { return adt_variant_tag_; }

  bool is_adt_builtin_method() const { return !adt_builtin_method_.empty(); }
  void set_adt_builtin_method(std::string method) {
    adt_builtin_method_ = std::move(method);
  }
  const std::string& adt_builtin_method() const { return adt_builtin_method_; }

  // Set on a method call whose receiver is a tracked readonly working value.
  // The method names (`hasChanges`, `updated`, `update`, `refresh`, `commit`,
  // `detach`) resolve to compiler/runtime operations rather than user methods.
  bool is_readonly_call() const { return !readonly_method_.empty(); }
  void set_readonly_method(std::string method) {
    readonly_method_ = std::move(method);
  }
  const std::string& readonly_method() const { return readonly_method_; }

  // Set when Sema folds a compile-time builtin call (platform queries) into a
  // literal, so lowering emits the constant instead of a run-time call.
  const FoldedConstant& folded_constant() const { return folded_constant_; }
  void set_folded_constant(FoldedConstant value) {
    folded_constant_ = std::move(value);
  }

  // Parser-desugared calls (for example `capability.use runtime(...)`) are
  // written in a surface syntax that does not carry a module qualifier, so
  // redundant-qualification warnings must not fire on the synthetic callee.
  bool is_synthesized() const { return synthesized_; }
  void set_synthesized(bool synthesized = true) { synthesized_ = synthesized; }

 private:
  std::string callee_;
  std::vector<ExprPtr> arguments_;
  ExprPtr receiver_{};
  ExprPtr callee_expr_{};
  Type generic_argument_;
  std::vector<Type> type_arguments_;
  std::vector<Type> method_type_arguments_;
  std::vector<ExprPtr> value_arguments_;
  std::vector<bool> generic_argument_order_;
  bool adt_constructor_ = false;
  Type adt_type_;
  int adt_variant_tag_ = -1;
  std::string adt_builtin_method_;
  std::string resolved_symbol_;
  bool method_call_ = false;
  bool indirect_call_ = false;
  bool c_fn_ptr_call_ = false;
  bool external_call_ = false;
  bool external_variadic_ = false;
  bool synthesized_ = false;
  std::string readonly_method_;
  CallingConvention external_calling_convention_ = CallingConvention::Default;
  size_t external_fixed_parameter_count_ = 0;
  std::vector<Type> external_parameter_types_;
  std::vector<bool> external_out_parameters_;
  FoldedConstant folded_constant_;
};

// AddressOf and Dereference implement §8.2/§8.3 of the pointer specification:
// `&x` yields the address of an existing storage location and `*p` names the
// object stored at an address. They are unary expressions rather than new
// statement kinds so `*p = v` reuses the ordinary assignment path.
// PreIncrement/PreDecrement yield the value after the update; the postfix forms
// yield the value before it. All four write through the operand's storage.
enum class UnaryOp {
  Negate,
  Plus,
  LogicalNot,
  BitwiseNot,
  AddressOf,
  Dereference,
  PreIncrement,
  PreDecrement,
  PostIncrement,
  PostDecrement
};
enum class BinaryOp {
  Add,
  Subtract,
  Multiply,
  Divide,
  Remainder,
  Exponentiate,
  BitwiseAnd,
  BitwiseOr,
  BitwiseXor,
  ShiftLeft,
  ShiftRight,
  Equal,
  NotEqual,
  Less,
  LessEqual,
  Greater,
  GreaterEqual,
  LogicalAnd,
  LogicalOr
};

std::string_view unary_op_spelling(UnaryOp op);
std::string_view binary_op_spelling(BinaryOp op);

class UnaryExpr : public Expr {
 public:
  UnaryExpr(SourceLocation location, UnaryOp op, ExprPtr operand)
      : Expr(Kind::Unary, std::move(location)), op_(op), operand_(std::move(operand)) {}
  UnaryOp op() const { return op_; }
  const Expr& operand() const { return *operand_; }
  ExprPtr& operand_ref() { return operand_; }

 private:
  UnaryOp op_;
  ExprPtr operand_;
};

// `readonly source`: names a trackable source binding for the source-aware
// readonly system. An initializer of this form on a value declaration creates a
// tracked working value; on a `readonly T&` declaration it binds the readonly
// reference. The operand must name a local variable in both cases.
class ReadonlyExpr : public Expr {
 public:
  ReadonlyExpr(SourceLocation location, ExprPtr operand)
      : Expr(Kind::Readonly, std::move(location)), operand_(std::move(operand)) {}
  const Expr& operand() const { return *operand_; }
  ExprPtr& operand_ref() { return operand_; }

 private:
  ExprPtr operand_;
};

// `old(expression)` in a postcondition or object invariant. The verifier
// captures the abstract analysis state at entry, so no runtime object is
// copied and no ownership transfer occurs. Sema restricts the operand to a
// trackable state path (scalar bindings, fields, and constant array elements).
class OldExpr : public Expr {
 public:
  OldExpr(SourceLocation location, ExprPtr operand)
      : Expr(Kind::Old, std::move(location)), operand_(std::move(operand)) {}
  const Expr& operand() const { return *operand_; }
  ExprPtr& operand_ref() { return operand_; }

 private:
  ExprPtr operand_;
};

// `result` in an `ensure` postcondition: the value returned on the current
// successful return path. Its type is the enclosing function's return type.
class ResultExpr : public Expr {
 public:
  explicit ResultExpr(SourceLocation location)
      : Expr(Kind::Result, std::move(location)) {}
};

class BinaryExpr : public Expr {
 public:
  BinaryExpr(SourceLocation location, BinaryOp op, ExprPtr lhs, ExprPtr rhs)
      : Expr(Kind::Binary, std::move(location)), op_(op), lhs_(std::move(lhs)),
        rhs_(std::move(rhs)) {}
  BinaryOp op() const { return op_; }
  // `a + b` on a type that implements `Add` becomes `a.add(b)` while the tree is
  // checked. The operands have moved into that call, so a reader that arrives
  // afterwards - a rewrite, a borrow query - sees an inert placeholder instead of
  // a dangling node.
  static const Expr& placeholder() {
    static const NameExpr empty{SourceLocation{}, std::string{}};
    return empty;
  }
  const Expr& lhs() const { return lhs_ ? *lhs_ : placeholder(); }
  const Expr& rhs() const { return rhs_ ? *rhs_ : placeholder(); }
  ExprPtr& lhs_ref() { return lhs_; }
  ExprPtr& rhs_ref() { return rhs_; }
  bool has_desugared() const { return desugared_ != nullptr; }
  const Expr& desugared() const { return *desugared_; }
  ExprPtr& desugared_ref() { return desugared_; }
  void set_desugared(ExprPtr call) { desugared_ = std::move(call); }

 private:
  BinaryOp op_;
  ExprPtr lhs_;
  ExprPtr rhs_;
  ExprPtr desugared_;
};

// `cond ? a : b` evaluates the condition and then exactly one branch, which is
// what makes it safe to put an allocation or a side effect on either side.
class ConditionalExpr : public Expr {
 public:
  ConditionalExpr(SourceLocation location, ExprPtr condition, ExprPtr then_value,
                  ExprPtr else_value)
      : Expr(Kind::Conditional, std::move(location)), condition_(std::move(condition)),
        then_value_(std::move(then_value)), else_value_(std::move(else_value)) {}
  const Expr& condition() const { return *condition_; }
  const Expr& then_value() const { return *then_value_; }
  const Expr& else_value() const { return *else_value_; }
  ExprPtr& condition_ref() { return condition_; }
  ExprPtr& then_ref() { return then_value_; }
  ExprPtr& else_ref() { return else_value_; }

 private:
  ExprPtr condition_;
  ExprPtr then_value_;
  ExprPtr else_value_;
};

// `await <expr>` suspends the `async` function it appears in. The parser keeps it
// as a node: the coroutine transform turns each one into a state store, a return
// and the label control resumes at. An `await` that survives the transform is one
// no suspension point could be built for, which Sema reports.
class AwaitExpr : public Expr {
 public:
  AwaitExpr(SourceLocation location, ExprPtr operand)
      : Expr(Kind::Await, std::move(location)), operand_(std::move(operand)) {}
  const Expr& operand() const { return *operand_; }
  ExprPtr& operand_ref() { return operand_; }

 private:
  ExprPtr operand_;
};

// `propagate value`: the explicit early-return spelling for a Result error or an
// Option absence. The operand is consumed; on the failure path the enclosing
// function returns through the same cleanup path a `return` statement uses.
// When the operand's error type differs from the function's error type, Sema
// resolves the unique `Into<T>` conversion and records its link symbol here so
// TIR can call it on the projected error payload.
class PropagateExpr : public Expr {
 public:
  PropagateExpr(SourceLocation location, ExprPtr operand)
      : Expr(Kind::Propagate, std::move(location)), operand_(std::move(operand)) {}
  const Expr& operand() const { return *operand_; }
  ExprPtr& operand_ref() { return operand_; }
  const std::string& conversion_symbol() const { return conversion_symbol_; }
  void set_conversion_symbol(std::string symbol) {
    conversion_symbol_ = std::move(symbol);
  }
  bool has_conversion_symbol() const { return !conversion_symbol_.empty(); }

 private:
  ExprPtr operand_;
  std::string conversion_symbol_;
};

// `launch fn(args...)` / `launch_io fn(args...)` spawns an `async` function on
// the coroutine task scheduler and returns a typed `Task<T>` handle.
class LaunchExpr : public Expr {
 public:
  LaunchExpr(SourceLocation location, std::unique_ptr<CallExpr> call,
             bool io_pool = false)
      : Expr(Kind::Launch, std::move(location)),
        call_(std::move(call)),
        io_pool_(io_pool) {}
  const CallExpr& call() const { return *call_; }
  CallExpr& call_mut() { return *call_; }
  bool is_io_pool() const { return io_pool_; }
  const std::string& step_symbol() const { return step_symbol_; }
  void set_step_symbol(std::string symbol) { step_symbol_ = std::move(symbol); }
  // The generated function that releases the machine's hoisted owning bindings
  // when the task frame is destroyed. Empty when the machine owns none.
  const std::string& drop_symbol() const { return drop_symbol_; }
  void set_drop_symbol(std::string symbol) { drop_symbol_ = std::move(symbol); }
  Type frame_type() const { return frame_type_; }
  void set_frame_type(Type type) { frame_type_ = std::move(type); }

 private:
  std::unique_ptr<CallExpr> call_;
  bool io_pool_ = false;
  std::string step_symbol_;
  std::string drop_symbol_;
  Type frame_type_;
};

class CastExpr : public Expr {
 public:
  CastExpr(SourceLocation location, ExprPtr operand, Type target_type)
      : Expr(Kind::Cast, std::move(location)), operand_(std::move(operand)), target_type_(target_type) {}
  const Expr& operand() const { return *operand_; }
  ExprPtr& operand_ref() { return operand_; }
  Type target_type() const { return target_type_; }
  void set_target_type(Type type) { target_type_ = std::move(type); }

 private:
  ExprPtr operand_;
  Type target_type_;
};

// ----------------------------------------------------------------- statements

class Stmt {
 public:
  enum class Kind {
    Block,
    VariableDeclaration,
    Seal,
    Assignment,
    CompoundAssignment,
    Destructuring,
    If,
    While,
    For,
    ForIn,
    Break,
    Continue,
    Switch,
    Match,
    DoWhile,
    Goto,
    Label,
    Return,
    Fallback,
    Resolve,
    DeferredCleanup,
    TaskScope,
    StreamFor,
    Timeout,
    Expression,
    Verify
  };

  Stmt(Kind kind, SourceLocation location) : kind_(kind), location_(std::move(location)) {}
  virtual ~Stmt() = default;

  Kind kind() const { return kind_; }
  const SourceLocation& location() const { return location_; }

 private:
  Kind kind_;
  SourceLocation location_;
};

using StmtPtr = std::unique_ptr<Stmt>;

// One clause inside a strict static `verify { ... }` scope.
//
//   require   - precondition / inline proof fact at the clause point
//   assert    - local correctness obligation at the clause point
//   ensure    - function postcondition, checked on every successful return
//               path; may use `result` and `old(...)`
//   invariant - scoped, loop, or object-state invariant depending on the
//               context Sema records in `scope`
//   reject    - static prohibition: the boolean forbidden-state predicate
//               must be proven false (written as `reject P;` inside `verify`
//               or as `forbid P;` inside a standalone `reject { ... }`)
//
// `source_text` is the exact original source slice of the condition; lowering
// never evaluates it at runtime, it only carries the obligation for integrity.
enum class VerifyClauseKind { Require, Assert, Ensure, Invariant, Reject };

// Enforcement mode of a verification block. Static is the original NVE
// semantics: every clause must be proven at compile time. Runtime and hybrid
// lower unresolved clauses to deterministic runtime guards; hybrid still
// eliminates guards whenever static analysis proves the clause.
enum class VerifyMode { Static, Runtime, Hybrid };
const char* verify_mode_spelling(VerifyMode mode);

// The contract context Sema assigns to a clause. `Ensure` is always
// `FunctionScope`; `Invariant` becomes `ScopedBlock` in a nested block,
// `Loop` when written directly in a loop body, and `ObjectState` at the top
// level of a method that has a `self` receiver.
enum class VerifyClauseScope {
  FunctionScope,
  ScopedBlock,
  Loop,
  ObjectState,
  CallSite
};

struct VerifyClause {
  VerifyClauseKind kind = VerifyClauseKind::Assert;
  VerifyClauseScope scope = VerifyClauseScope::FunctionScope;
  VerifyMode mode = VerifyMode::Static;
  ExprPtr condition;
  SourceLocation location;
  SourceLocation condition_location;
  std::string source_text;
};

class VerifyStmt : public Stmt {
 public:
  VerifyStmt(SourceLocation location, std::vector<VerifyClause> clauses)
      : Stmt(Kind::Verify, std::move(location)), clauses_(std::move(clauses)) {}
  const std::vector<VerifyClause>& clauses() const { return clauses_; }
  std::vector<VerifyClause>& clauses() { return clauses_; }

  // True when the statement was written as a standalone `reject { forbid ...; }`
  // block rather than inside `verify { reject ...; }`. This affects only debug
  // printing; obligation identity comes from the clause kind and source span.
  bool is_standalone_reject() const { return standalone_reject_; }
  void set_standalone_reject(bool value) { standalone_reject_ = value; }

  VerifyMode mode() const { return mode_; }
  void set_mode(VerifyMode mode) { mode_ = mode; }

 private:
  std::vector<VerifyClause> clauses_;
  bool standalone_reject_ = false;
  VerifyMode mode_ = VerifyMode::Static;
};

class BlockStmt : public Stmt {
 public:
  explicit BlockStmt(SourceLocation location) : Stmt(Kind::Block, std::move(location)) {}
  std::vector<StmtPtr>& statements() { return statements_; }
  const std::vector<StmtPtr>& statements() const { return statements_; }

 private:
  std::vector<StmtPtr> statements_;
};

enum class BindingKind { Let, Var, Const };
std::string_view binding_kind_spelling(BindingKind kind);

class VariableDeclarationStmt : public Stmt {
 public:
  VariableDeclarationStmt(SourceLocation location, BindingKind binding, std::string name,
                          bool has_annotation, Type annotation, ExprPtr initializer,
                          bool nullable = false)
      : Stmt(Kind::VariableDeclaration, std::move(location)), binding_(binding),
        name_(std::move(name)), has_annotation_(has_annotation), annotation_(annotation),
        initializer_(std::move(initializer)), nullable_(nullable) {}
  bool is_nullable() const { return nullable_; }
  BindingKind binding() const { return binding_; }
  const std::string& name() const { return name_; }
  bool has_annotation() const { return has_annotation_; }
  Type annotation() const { return annotation_; }
  // Semantic analysis replaces the parsed annotation with the resolved type
  // (a struct annotation carries its field layout once the catalog is built),
  // so lowering sees a sized aggregate instead of an opaque struct name.
  void set_annotation(Type annotation) {
    annotation_ = annotation;
    has_annotation_ = true;
  }
  const Expr& initializer() const { return *initializer_; }
  ExprPtr& initializer_ref() { return initializer_; }
  const std::string& cleanup_callee() const { return cleanup_callee_; }
  void set_cleanup_callee(std::string callee) { cleanup_callee_ = std::move(callee); }
  bool is_boxed_capture() const { return boxed_capture_; }
  void set_boxed_capture(bool boxed = true) { boxed_capture_ = boxed; }
  // Declared with `register`: the binding lives in a register. Sema refuses to
  // take its address or capture it, which is what lets lowering keep it a pure
  // SSA value with no stack slot and no CDMM tracking.
  bool is_register() const { return register_; }
  void set_register(bool is_register = true) { register_ = is_register; }
  const SourceLocation& register_location() const { return register_location_; }
  void set_register_location(SourceLocation location) {
    register_location_ = std::move(location);
  }
  // Source-aware readonly declaration kind and the local variable it borrows
  // from or tracks. Lowering reads these to keep readonly borrows as zero-cost
  // addresses and to route tracked working values through the tracking runtime.
  ReadonlyDeclarationKind readonly_kind() const { return readonly_kind_; }
  const std::string& readonly_source_name() const {
    return readonly_source_name_;
  }
  void set_readonly_binding(ReadonlyDeclarationKind kind, std::string source_name) {
    readonly_kind_ = kind;
    readonly_source_name_ = std::move(source_name);
  }
  // True when the binding only views an element owned by a stored container
  // (a `list_get` copy or a field/element of one). It installs no cleanup.
  bool is_stored_element_view() const { return stored_element_view_; }
  void set_stored_element_view(bool view = true) { stored_element_view_ = view; }
  // `seal T name = value;` / `seal name = value;`: the binding enters permanent
  // sealed state after its complete initializer is stored. Sema and TIR carry
  // the marker; lowering adds no runtime representation.
  bool is_sealed() const { return sealed_; }
  void set_sealed(bool sealed = true) { sealed_ = sealed; }

 private:
  BindingKind binding_;
  std::string name_;
  bool has_annotation_;
  Type annotation_;
  ExprPtr initializer_;
  std::string cleanup_callee_;
  bool nullable_ = false;
  bool boxed_capture_ = false;
  bool register_ = false;
  SourceLocation register_location_;
  ReadonlyDeclarationKind readonly_kind_ = ReadonlyDeclarationKind::None;
  std::string readonly_source_name_;
  bool stored_element_view_ = false;
  bool sealed_ = false;
};

// `seal name;`: explicit transition of an already fully initialized mutable
// local binding into permanent sealed state. No runtime action is emitted.
class SealStmt : public Stmt {
 public:
  SealStmt(SourceLocation location, std::string name)
      : Stmt(Kind::Seal, std::move(location)), name_(std::move(name)) {}
  const std::string& name() const { return name_; }

 private:
  std::string name_;
};

class DestructuringStmt : public Stmt {
 public:
  DestructuringStmt(SourceLocation location, BindingKind binding, std::vector<std::string> names,
                    ExprPtr value)
      : Stmt(Kind::Destructuring, std::move(location)), binding_(binding),
        names_(std::move(names)), value_(std::move(value)) {}
  DestructuringStmt(SourceLocation location, BindingKind binding,
                    std::unique_ptr<Pattern> pattern, ExprPtr value)
      : Stmt(Kind::Destructuring, std::move(location)), binding_(binding),
        pattern_(std::move(pattern)), value_(std::move(value)) {}
  BindingKind binding() const { return binding_; }
  const std::vector<std::string>& names() const { return names_; }
  const Pattern& pattern() const { return *pattern_; }
  const Pattern* pattern_ptr() const { return pattern_.get(); }
  PatternPtr& pattern_ref() { return pattern_; }
  const Expr& value() const { return *value_; }
  ExprPtr& value_ref() { return value_; }

 private:
  BindingKind binding_;
  std::vector<std::string> names_;
  PatternPtr pattern_;
  ExprPtr value_;
};

class AssignmentStmt : public Stmt {
 public:
  AssignmentStmt(SourceLocation location, ExprPtr target, ExprPtr value)
      : Stmt(Kind::Assignment, std::move(location)), target_(std::move(target)),
        value_(std::move(value)) {}

  AssignmentStmt(SourceLocation location, std::string name, ExprPtr value, SourceLocation name_location)
      : Stmt(Kind::Assignment, std::move(location)),
        target_(std::make_unique<NameExpr>(name_location, std::move(name))),
        value_(std::move(value)) {}

  const Expr& target() const { return *target_; }
  Expr& target() { return *target_; }
  const Expr& value() const { return *value_; }
  Expr& value() { return *value_; }
  ExprPtr& target_ref() { return target_; }
  ExprPtr& value_ref() { return value_; }
  const std::string& cleanup_callee() const { return cleanup_callee_; }
  void set_cleanup_callee(std::string callee) { cleanup_callee_ = std::move(callee); }

  bool is_simple_name() const { return target_ != nullptr && target_->kind() == Expr::Kind::Name; }
  const std::string& name() const {
    return static_cast<const NameExpr&>(*target_).name();
  }
  const SourceLocation& name_location() const {
    return target_->location();
  }

  // Sema's definite-assignment answer about the destination: true when the field
  // this statement writes already held a live value, so releasing the old value is
  // this statement's job. A field of a partially initialized aggregate is not, and
  // neither is one the symbol table never saw written.
  bool destination_holds_live_value() const {
    return destination_holds_live_value_;
  }
  void set_destination_holds_live_value(bool live) {
    destination_holds_live_value_ = live;
  }

  // True when the destination lives in shared storage. Such storage is released
  // once, by whichever owner takes the count to zero, so the fields are destroyed
  // there instead of at the end of this frame.
  bool destination_is_shared_storage() const {
    return destination_is_shared_storage_;
  }
  void set_destination_is_shared_storage(bool shared) {
    destination_is_shared_storage_ = shared;
  }

  // True when this statement replaces the binding with a view of a stored
  // element: the destination stops owning its previous value.
  bool stored_element_view() const { return stored_element_view_; }
  void set_stored_element_view(bool view = true) { stored_element_view_ = view; }

  // True when an owned value replaces a binding that held a stored-element
  // view, so lowering must install the destination's cleanup again.
  bool restores_owned_cleanup() const { return restores_owned_cleanup_; }
  void set_restores_owned_cleanup(bool restores = true) {
    restores_owned_cleanup_ = restores;
  }

 private:
  ExprPtr target_;
  ExprPtr value_;
  std::string cleanup_callee_;
  bool destination_holds_live_value_ = false;
  bool destination_is_shared_storage_ = false;
  bool stored_element_view_ = false;
  bool restores_owned_cleanup_ = false;
};

class CompoundAssignmentStmt : public Stmt {
 public:
  CompoundAssignmentStmt(SourceLocation location, BinaryOp op, ExprPtr target, ExprPtr value)
      : Stmt(Kind::CompoundAssignment, std::move(location)), op_(op),
        target_(std::move(target)), value_(std::move(value)) {}

  CompoundAssignmentStmt(SourceLocation location, BinaryOp op, std::string name, ExprPtr value, SourceLocation name_location)
      : Stmt(Kind::CompoundAssignment, std::move(location)), op_(op),
        target_(std::make_unique<NameExpr>(name_location, std::move(name))),
        value_(std::move(value)) {}

  BinaryOp op() const { return op_; }
  const Expr& target() const { return *target_; }
  Expr& target() { return *target_; }
  const Expr& value() const { return *value_; }
  Expr& value() { return *value_; }
  ExprPtr& target_ref() { return target_; }
  ExprPtr& value_ref() { return value_; }

  bool is_simple_name() const { return target_ != nullptr && target_->kind() == Expr::Kind::Name; }
  const std::string& name() const {
    return static_cast<const NameExpr&>(*target_).name();
  }
  const SourceLocation& name_location() const {
    return target_->location();
  }

 private:
  BinaryOp op_;
  ExprPtr target_;
  ExprPtr value_;
};

class IfStmt : public Stmt {
 public:
  IfStmt(SourceLocation location, ExprPtr condition, std::unique_ptr<BlockStmt> then_branch, StmtPtr else_branch)
      : Stmt(Kind::If, std::move(location)), condition_(std::move(condition)),
        then_branch_(std::move(then_branch)), else_branch_(std::move(else_branch)) {}
  const Expr& condition() const { return *condition_; }
  const BlockStmt& then_branch() const { return *then_branch_; }
  bool has_else() const { return else_branch_ != nullptr; }
  const Stmt* else_branch() const { return else_branch_.get(); }
  ExprPtr& condition_ref() { return condition_; }
  std::unique_ptr<BlockStmt>& then_branch_ref() { return then_branch_; }
  StmtPtr& else_branch_ref() { return else_branch_; }

 private:
  ExprPtr condition_;
  std::unique_ptr<BlockStmt> then_branch_;
  StmtPtr else_branch_;
};

class WhileStmt : public Stmt {
 public:
  WhileStmt(SourceLocation location, ExprPtr condition, std::unique_ptr<BlockStmt> body)
      : Stmt(Kind::While, std::move(location)), condition_(std::move(condition)), body_(std::move(body)) {}
  const Expr& condition() const { return *condition_; }
  const BlockStmt& body() const { return *body_; }
  ExprPtr& condition_ref() { return condition_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }

 private:
  ExprPtr condition_;
  std::unique_ptr<BlockStmt> body_;
};

class ForStmt : public Stmt {
 public:
  ForStmt(SourceLocation location, StmtPtr initializer, ExprPtr condition, StmtPtr step, std::unique_ptr<BlockStmt> body)
      : Stmt(Kind::For, std::move(location)), initializer_(std::move(initializer)),
        condition_(std::move(condition)), step_(std::move(step)), body_(std::move(body)) {}
  bool has_initializer() const { return initializer_ != nullptr; }
  const Stmt* initializer() const { return initializer_.get(); }
  bool has_condition() const { return condition_ != nullptr; }
  const Expr* condition() const { return condition_.get(); }
  bool has_step() const { return step_ != nullptr; }
  const Stmt* step() const { return step_.get(); }
  const BlockStmt& body() const { return *body_; }
  StmtPtr& initializer_ref() { return initializer_; }
  ExprPtr& condition_ref() { return condition_; }
  StmtPtr& step_ref() { return step_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }

 private:
  StmtPtr initializer_;
  ExprPtr condition_;
  StmtPtr step_;
  std::unique_ptr<BlockStmt> body_;
};

class ForInStmt : public Stmt {
 public:
  ForInStmt(SourceLocation location, std::string item_name,
            SourceLocation item_location, ExprPtr container,
            std::unique_ptr<BlockStmt> body)
      : Stmt(Kind::ForIn, std::move(location)),
        item_name_(std::move(item_name)),
        item_location_(std::move(item_location)),
        container_(std::move(container)),
        body_(std::move(body)) {}

  const std::string& item_name() const { return item_name_; }
  const SourceLocation& item_location() const { return item_location_; }
  const Expr& container() const { return *container_; }
  ExprPtr& container_ref() { return container_; }
  const BlockStmt& body() const { return *body_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }
  Type element_type() const { return element_type_; }
  void set_element_type(Type type) { element_type_ = type; }

 private:
  std::string item_name_;
  SourceLocation item_location_;
  ExprPtr container_;
  std::unique_ptr<BlockStmt> body_;
  Type element_type_;
};

// One binding captured by a `case Enum.Variant(Type name):` arm.
struct SwitchPatternBinding {
  Type type;
  bool has_explicit_type = false;
  std::string name;
  SourceLocation location;
  std::string cleanup_callee;
};

// One `case value: { ... }` or `default: { ... }` arm. The body is a block, so an
// arm has its own scope and its own cleanups, and control always leaves it: no
// arm falls through into the next one.
struct SwitchCase {
  // Canonical recursive pattern, or null for `default`.
  PatternPtr pattern;
  // True for a `default:` arm, so an arm with a wildcard or binding pattern is
  // never mistaken for one.
  bool is_default = false;
  // Optional `case Pattern if condition:` guard. A guarded arm never
  // contributes to exhaustiveness.
  ExprPtr guard;

  // Legacy flattened representation, retained until all consumers migrate.
  // Null for `default` (or ADT destructuring patterns).
  ExprPtr label;
  bool is_adt_pattern = false;
  std::string pattern_enum_name;
  std::vector<Type> pattern_type_args;
  std::string pattern_variant_name;
  SourceLocation pattern_location;
  std::vector<SwitchPatternBinding> pattern_bindings;
  int resolved_adt_tag = -1;
  std::unique_ptr<BlockStmt> body;
};

class SwitchStmt : public Stmt {
 public:
  SwitchStmt(SourceLocation location, ExprPtr subject, std::vector<SwitchCase> cases)
      : Stmt(Kind::Switch, std::move(location)), subject_(std::move(subject)),
        cases_(std::move(cases)) {}
  const Expr& subject() const { return *subject_; }
  Expr& subject() { return *subject_; }
  ExprPtr& subject_ref() { return subject_; }
  const std::vector<SwitchCase>& cases() const { return cases_; }
  std::vector<SwitchCase>& cases() { return cases_; }
  bool consumes_adt_subject() const { return consumes_adt_subject_; }
  void set_consumes_adt_subject(bool consumes = true) {
    consumes_adt_subject_ = consumes;
  }
  // Set by Sema when every reachable value is covered, either by a `default`
  // arm or by a complete set of patterns over a finite subject type. Control
  // cannot leave the switch without entering an arm.
  bool exhaustive() const { return exhaustive_; }
  void set_exhaustive(bool exhaustive = true) { exhaustive_ = exhaustive; }

 private:
  ExprPtr subject_;
  std::vector<SwitchCase> cases_;
  bool consumes_adt_subject_ = false;
  bool exhaustive_ = false;
};

class DoWhileStmt : public Stmt {
 public:
  DoWhileStmt(SourceLocation location, std::unique_ptr<BlockStmt> body, ExprPtr condition)
      : Stmt(Kind::DoWhile, std::move(location)), body_(std::move(body)),
        condition_(std::move(condition)) {}
  const BlockStmt& body() const { return *body_; }
  const Expr& condition() const { return *condition_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }
  ExprPtr& condition_ref() { return condition_; }

 private:
  std::unique_ptr<BlockStmt> body_;
  ExprPtr condition_;
};

class GotoStmt : public Stmt {
 public:
  GotoStmt(SourceLocation location, std::string label)
      : Stmt(Kind::Goto, std::move(location)), label_(std::move(label)) {}
  const std::string& label() const { return label_; }

 private:
  std::string label_;
};

// `label:` names the statement that follows it. Labels are function-scoped and
// exist only as `goto` targets; the statement they wrap runs where it stands.
class LabelStmt : public Stmt {
 public:
  LabelStmt(SourceLocation location, std::string name, StmtPtr body)
      : Stmt(Kind::Label, std::move(location)), name_(std::move(name)),
        body_(std::move(body)) {}
  const std::string& name() const { return name_; }
  const Stmt* body() const { return body_.get(); }
  StmtPtr& body_ref() { return body_; }

 private:
  std::string name_;
  StmtPtr body_;
};

class BreakStmt : public Stmt {
 public:
  explicit BreakStmt(SourceLocation location) : Stmt(Kind::Break, std::move(location)) {}
};

class ContinueStmt : public Stmt {
 public:
  explicit ContinueStmt(SourceLocation location) : Stmt(Kind::Continue, std::move(location)) {}
};

class ReturnStmt : public Stmt {
 public:
  ReturnStmt(SourceLocation location, ExprPtr value)
      : Stmt(Kind::Return, std::move(location)), value_(std::move(value)) {}
  bool has_value() const { return value_ != nullptr; }
  const Expr* value() const { return value_.get(); }
  ExprPtr& value_ref() { return value_; }

  // Set when Sema accepted a local aggregate value where the function declares a
  // managed pointer. The binding is promoted to heap storage at this return
  // instead of being moved onto the caller's frame.
  const std::string& implicit_promotion_name() const {
    return implicit_promotion_name_;
  }
  bool implicit_promotion_shared() const { return implicit_promotion_shared_; }
  void set_implicit_promotion(std::string name, bool shared) {
    implicit_promotion_name_ = std::move(name);
    implicit_promotion_shared_ = shared;
  }

  // Set on the return a coroutine performs when it suspends: the step ends but
  // the machine's hoisted state stays alive for the next step, so the lexical
  // cleanups of this step must not run. They do run on the machine's real exits.
  bool suspends_machine() const { return suspends_machine_; }
  void set_suspends_machine(bool value) { suspends_machine_ = value; }

 private:
  ExprPtr value_;
  std::string implicit_promotion_name_;
  bool implicit_promotion_shared_ = false;
  bool suspends_machine_ = false;
};

// Schedules a call expression to run in reverse order when its lexical block
// exits, including return, break, and continue exits.
class DeferredCleanupStmt : public Stmt {
 public:
  DeferredCleanupStmt(SourceLocation location, ExprPtr expression)
      : Stmt(Kind::DeferredCleanup, std::move(location)), expression_(std::move(expression)) {}
  const Expr& expression() const { return *expression_; }
  ExprPtr& expression_ref() { return expression_; }

 private:
  ExprPtr expression_;
};

// `task_scope { ... }` defines a structured concurrency scope: every child task
// launched within it must finish before the scope exits, and child failure
// cancels all siblings and propagates the error upward.
class TaskScopeStmt : public Stmt {
 public:
  TaskScopeStmt(SourceLocation location, std::unique_ptr<BlockStmt> body)
      : Stmt(Kind::TaskScope, std::move(location)), body_(std::move(body)) {}
  const BlockStmt& body() const { return *body_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }

 private:
  std::unique_ptr<BlockStmt> body_;
};

// `await for item in stream { ... }`. The stream operand is a name so the
// expansion can mention it twice without evaluating it twice.
class StreamForStmt : public Stmt {
 public:
  StreamForStmt(SourceLocation location, std::string item_name,
                SourceLocation item_location, std::string stream_name,
                std::unique_ptr<BlockStmt> body)
      : Stmt(Kind::StreamFor, std::move(location)),
        item_name_(std::move(item_name)),
        item_location_(std::move(item_location)),
        stream_name_(std::move(stream_name)),
        body_(std::move(body)) {}

  const std::string& item_name() const { return item_name_; }
  const SourceLocation& item_location() const { return item_location_; }
  const std::string& stream_name() const { return stream_name_; }
  const BlockStmt& body() const { return *body_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }

 private:
  std::string item_name_;
  SourceLocation item_location_;
  std::string stream_name_;
  std::unique_ptr<BlockStmt> body_;
};

// `with_timeout(milliseconds) { ... }`. Expiry cancels the enclosing task
// scope, so the region unwinds exactly like a cancelled coroutine.
class TimeoutStmt : public Stmt {
 public:
  TimeoutStmt(SourceLocation location, ExprPtr duration,
              std::unique_ptr<BlockStmt> body)
      : Stmt(Kind::Timeout, std::move(location)),
        duration_(std::move(duration)),
        body_(std::move(body)) {}

  const Expr& duration() const { return *duration_; }
  ExprPtr& duration_ref() { return duration_; }
  const BlockStmt& body() const { return *body_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }

 private:
  ExprPtr duration_;
  std::unique_ptr<BlockStmt> body_;
};

class ExprStmt : public Stmt {
 public:
  ExprStmt(SourceLocation location, ExprPtr expr)
      : Stmt(Kind::Expression, std::move(location)), expr_(std::move(expr)) {}
  const Expr& expr() const { return *expr_; }
  ExprPtr& expr_ref() { return expr_; }

 private:
  ExprPtr expr_;
};

// ---------------------------------------------------------------- declarations

// One constraint of a generic declaration's `where` clause: the type parameter
// named on the left must be instantiated with a type that implements the trait
// or interface named on the right. The parser records the constraint verbatim;
// Sema is what knows whether an `impl` exists, so the check happens at the call
// site, before the declaration is monomorphized.
struct TypeBound {
  std::string type_parameter;
  std::string trait_name;
  SourceLocation location;
  // True when this bound was joined to the preceding one by `+`: `T: A + B`
  // records one TypeBound per trait, and only the first starts a new clause.
  // A comma-separated repetition (`T: A, T: B`) keeps this false and is still
  // rejected as a duplicate constraint.
  bool continued = false;
  // `T: Into<int>`: positional arguments for a generic interface bound.
  std::vector<Type> interface_arguments;
  // `T: Iterator<Item = int>`: associated-type equality constraints. The type
  // written on the right is resolved at the call site and compared with the
  // implementation's binding.
  std::vector<std::pair<std::string, Type>> associated_bindings;
};

// One `type Item;` declaration inside an interface body.
struct AssociatedTypeDecl {
  std::string name;
  SourceLocation location;
};

// One `type Item = int;` binding inside an impl block.
struct AssociatedTypeBinding {
  std::string name;
  Type type;
  SourceLocation location;
};

// One superinterface named in an interface's composition list. Generic
// arguments are optional; an empty list names the bare interface.
struct InterfaceRequirement {
  std::string name;
  std::vector<Type> arguments;
  SourceLocation location;
};

enum class Visibility { Public, Private };

inline std::string_view visibility_spelling(Visibility v) {
  return v == Visibility::Private ? "private" : "public";
}

class ModuleDecl {
 public:
  ModuleDecl(std::string name, SourceLocation location)
      : name_(std::move(name)), location_(std::move(location)) {}

  const std::string& name() const { return name_; }
  const SourceLocation& location() const { return location_; }

 private:
  std::string name_;
  SourceLocation location_;
};

class ImportDecl {
 public:
  ImportDecl(std::string module_name, std::string item_name, std::string alias,
             SourceLocation location, bool is_path_import = false,
             std::string dotted_path = "")
      : module_name_(std::move(module_name)), item_name_(std::move(item_name)),
        alias_(std::move(alias)), location_(std::move(location)),
        is_path_import_(is_path_import),
        dotted_path_(dotted_path.empty() ? module_name_ : std::move(dotted_path)) {}

  // The first segment of the written import path. For a legacy selective
  // import (`import module.item;`) this is the module; for a dotted package
  // import it is the package root.
  const std::string& module_name() const { return module_name_; }
  // The portion after the first dot for the legacy selective-import spelling.
  const std::string& item_name() const { return item_name_; }
  // The complete written path, e.g. `nirqoba_graphics.render`. The resolver
  // promotes this to a whole-module import when an exact mapping exists for
  // the full dotted name.
  const std::string& dotted_path() const { return dotted_path_; }
  const std::string& alias() const { return alias_; }
  const std::string& resolved_module() const { return resolved_module_; }
  const SourceLocation& location() const { return location_; }

  bool is_selective() const { return !item_name_.empty() && !resolved_as_module_; }
  bool is_aliased() const { return !alias_.empty(); }
  bool is_path_import() const { return is_path_import_; }
  // A string-literal path import may contain dots in a filename; only
  // identifier dotted paths participate in package-submodule resolution.
  bool is_dotted() const {
    return !is_path_import_ && dotted_path_.find('.') != std::string::npos;
  }
  bool resolved_as_module() const { return resolved_as_module_; }
  bool has_resolved_module() const { return !resolved_module_.empty(); }
  void set_resolved_module(std::string name) { resolved_module_ = std::move(name); }
  // The resolver found an exact module mapping for the full dotted path, so
  // the import names a module rather than a symbol inside its first segment.
  void mark_module_import() { resolved_as_module_ = true; }

 private:
  std::string module_name_;
  std::string item_name_;
  std::string alias_;
  std::string resolved_module_;
  SourceLocation location_;
  bool is_path_import_ = false;
  bool resolved_as_module_ = false;
  std::string dotted_path_;
};

// One compile-time integer parameter of a generic function, written
// `const N: int` inside the declaration's `<...>` parameter list. The value is
// supplied at each call site and substituted into the instantiated body.
struct GenericValueParameter {
  std::string name;
  SourceLocation location;
};

struct Parameter {
  std::string name;
  Type type;
  SourceLocation location;
  bool borrowed = false;
  bool mutable_borrow = false;
  bool shared = false;
  std::string resource_domain;
  // `out`: the callee writes through this parameter instead of reading it. Only
  // an `extern` parameter uses it, where it is the address of the caller's own
  // storage.
  bool out = false;
  // Set by Sema when a mutable parameter is captured by a closure and needs
  // a shared cell so mutations stay visible across the closure and its frame.
  bool boxed_capture = false;
  // A struct or class member's own visibility. Members default to private, so
  // a declaration only shares its state and operations when it says so.
  Visibility visibility = Visibility::Private;
};

class StructDecl {
 public:
  StructDecl(std::string name, std::vector<Parameter> fields, SourceLocation location,
             Visibility visibility = Visibility::Public,
             std::vector<std::string> type_parameters = {},
             bool repr_c = false,
             std::vector<TypeBound> bounds = {})
      : name_(std::move(name)), fields_(std::move(fields)), location_(std::move(location)),
        visibility_(visibility), type_parameters_(std::move(type_parameters)),
        repr_c_(repr_c), bounds_(std::move(bounds)) {}

  const std::string& name() const { return name_; }
  const std::vector<Parameter>& fields() const { return fields_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }
  bool is_public() const { return visibility_ == Visibility::Public; }
  const std::vector<std::string>& type_parameters() const { return type_parameters_; }
  // `@repr(C)`: the declaration asked for the C ABI's field order instead of the
  // language's own, which is what lets the value cross an `extern` boundary.
  bool is_repr_c() const { return repr_c_; }
  const std::vector<TypeBound>& bounds() const { return bounds_; }

 private:
  std::string name_;
  std::vector<Parameter> fields_;
  SourceLocation location_;
  Visibility visibility_;
  std::vector<std::string> type_parameters_;
  bool repr_c_ = false;
  std::vector<TypeBound> bounds_;
};

// NVE Phase 8.4 resource guarantee annotations.
struct ResourceBudgetAnnotation {
  std::string kind;  // "alloc", "heap", "stack", "exec", or "recursion"
  std::uint64_t limit = 0;
  bool has_limit = true;
  SourceLocation location;
};

struct DeadlineAnnotation {
  std::uint64_t budget_ms = 0;
  SourceLocation location;
};

struct LockOrderAnnotation {
  std::vector<std::string> locks;
  SourceLocation location;
};

// NVE Phase 11 liveness obligation annotation: @liveness("property").
struct LivenessAnnotation {
  std::string property;
  SourceLocation location;
};

class FunctionDecl {
 public:
  FunctionDecl(Type return_type, std::string name, std::vector<Parameter> parameters,
               std::unique_ptr<BlockStmt> body, SourceLocation location,
               Visibility visibility = Visibility::Public, bool returns_shared = false,
               std::string return_resource_domain = {},
               std::string return_borrow_parameter = {},
               bool returns_mutable_borrow = false,
               bool is_external = false,
               std::vector<std::string> type_parameters = {},
               std::vector<TypeBound> bounds = {},
               bool variadic = false,
               CallingConvention calling_convention = CallingConvention::Default,
               std::vector<GenericValueParameter> value_parameters = {},
               std::vector<bool> generic_parameter_order = {})
      : return_type_(return_type), name_(std::move(name)),
        parameters_(std::move(parameters)), body_(std::move(body)),
        location_(std::move(location)), visibility_(visibility),
        returns_shared_(returns_shared),
        return_resource_domain_(std::move(return_resource_domain)),
        return_borrow_parameter_(std::move(return_borrow_parameter)),
        returns_mutable_borrow_(returns_mutable_borrow),
        is_external_(is_external),
        variadic_(variadic),
        calling_convention_(calling_convention),
        type_parameters_(std::move(type_parameters)),
        bounds_(std::move(bounds)),
        value_parameters_(std::move(value_parameters)),
        generic_parameter_order_(std::move(generic_parameter_order)) {}

  Type return_type() const { return return_type_; }
  void set_return_type(Type type) { return_type_ = type; }
  const std::string& name() const { return name_; }
  const std::vector<Parameter>& parameters() const { return parameters_; }
  // Mutable access for the resolved parameter types (see
  // VariableDeclarationStmt::set_annotation).
  std::vector<Parameter>& parameters() { return parameters_; }
  // A method is flattened into an ordinary function, so both its symbol and its
  // first parameter are set once, when the class body is parsed.
  void set_name(std::string name) { name_ = std::move(name); }
  const BlockStmt& body() const { return *body_; }
  // The coroutine transform rewrites an `async` body in place, so it needs the
  // block it is replacing rather than a view of it.
  BlockStmt& body_ref() { return *body_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }
  bool is_public() const { return visibility_ == Visibility::Public; }
  bool returns_shared() const { return returns_shared_; }
  const std::string& return_resource_domain() const { return return_resource_domain_; }
  const std::string& return_borrow_parameter() const {
    return return_borrow_parameter_;
  }
  bool returns_mutable_borrow() const { return returns_mutable_borrow_; }
  // An `extern` declaration names a symbol defined in the C object the program
  // is linked against. It has no body: the declaration stops at the parameter
  // list, so there is nothing for sema to check and nothing for lowering to
  // emit. Its parameters describe a C ABI, not a Nirqoba scope.
  bool is_external() const { return is_external_; }
  bool has_body() const { return body_ != nullptr; }
  // `extern int function printf(ptr byte format, ...);`: the declaration fixes a
  // prefix of the arguments and leaves the rest to C's variadic tail.
  bool is_variadic() const { return variadic_; }
  CallingConvention calling_convention() const { return calling_convention_; }
  void set_calling_convention(CallingConvention cc) { calling_convention_ = cc; }
  // `static function new() -> Box`: a method of the type itself. There is no
  // instance to receive, so the declaration has no implicit `self` parameter and
  // a call names the class rather than a value.
  bool is_static() const { return is_static_; }
  void set_static(bool is_static) { is_static_ = is_static; }

  // A generic function names type variables in its signature. It is a template,
  // not a function: it is never checked or lowered on its own, only through the
  // concrete instances its call sites ask for.
  bool is_generic() const {
    return !type_parameters_.empty() || !value_parameters_.empty();
  }
  const std::vector<std::string>& type_parameters() const { return type_parameters_; }
  const std::vector<GenericValueParameter>& value_parameters() const {
    return value_parameters_;
  }
  // One entry per entry in the declaration's `<...>` list: `true` for a value
  // parameter, `false` for a type parameter. Empty means every parameter is a
  // type, which keeps the original type-only generic spelling implicit.
  const std::vector<bool>& generic_parameter_order() const {
    return generic_parameter_order_;
  }
  const std::vector<TypeBound>& bounds() const { return bounds_; }
  // A monomorphized instance records the template it came from and the concrete
  // type arguments it was written for, so a TIR dump or a diagnostic can name the
  // instance by its origin rather than by its mangled symbol alone.
  const std::string& generic_base_name() const { return generic_base_name_; }
  const std::vector<Type>& instance_type_arguments() const {
    return instance_type_arguments_;
  }
  bool is_monomorphized_instance() const { return !generic_base_name_.empty(); }
  void set_monomorphization(std::string base_name, std::vector<Type> type_arguments) {
    generic_base_name_ = std::move(base_name);
    instance_type_arguments_ = std::move(type_arguments);
  }
  // The link symbol an instance was registered under. An instance is emitted where
  // its caller lives, but its name belongs to the module that declared the
  // template, so lowering cannot derive the symbol from the emitting module.
  const std::string& link_symbol() const { return link_symbol_; }
  void set_link_symbol(std::string symbol) { link_symbol_ = std::move(symbol); }
  bool has_link_symbol() const { return !link_symbol_.empty(); }
  // An `async` function is lowered into a state machine: the declaration records
  // the keyword, and the parser's coroutine transform rewrites the body.
  bool is_async() const { return is_async_; }
  void set_async(bool async = true) { is_async_ = async; }
  // A `comptime` function runs only during compilation: it is checked like an
  // ordinary function, but lowering skips it and runtime calls are rejected.
  bool is_comptime() const { return is_comptime_; }
  void set_comptime(bool comptime = true) { is_comptime_ = comptime; }
  // The method a `Drop` implementation provides is the type's destructor. The
  // parser marks it from the impl header it was written under, and Sema keeps the
  // marking only once the signature has been checked, so lowering can rely on it
  // without repeating the interface-name lookup.
  bool is_destructor() const { return is_destructor_; }
  void mark_destructor(bool destructor = true) { is_destructor_ = destructor; }

  // NVE Phase 8.3 capability requirements: the capability names this function
  // declares it needs from its callers. A requirement never grants authority.
  const std::vector<std::string>& requires_capabilities() const {
    return requires_capabilities_;
  }
  bool has_requires_annotation() const { return has_requires_annotation_; }
  const SourceLocation& requires_location() const { return requires_location_; }
  void add_requires_capabilities(const std::vector<std::string>& names,
                                 const SourceLocation& location) {
    has_requires_annotation_ = true;
    if (!requires_location_.is_valid()) requires_location_ = location;
    for (const std::string& name : names) {
      if (std::find(requires_capabilities_.begin(), requires_capabilities_.end(),
                    name) == requires_capabilities_.end()) {
        requires_capabilities_.push_back(name);
      }
    }
  }
  void set_requires_capabilities(std::vector<std::string> names,
                                 const SourceLocation& location) {
    requires_capabilities_ = std::move(names);
    requires_location_ = location;
    has_requires_annotation_ = true;
  }
  void copy_requires_from(const FunctionDecl& other) {
    if (!other.has_requires_annotation_) return;
    has_requires_annotation_ = true;
    requires_location_ = other.requires_location_;
    requires_capabilities_ = other.requires_capabilities_;
  }
  // Generated closures/thunks inherit the enclosing function's exemption.
  bool capability_exempt() const { return capability_exempt_; }
  void set_capability_exempt(bool exempt = true) { capability_exempt_ = exempt; }

  // NVE Phase 8.4 resource guarantee annotations.
  const std::vector<ResourceBudgetAnnotation>& resource_budgets() const {
    return resource_budgets_;
  }
  void add_resource_budget(ResourceBudgetAnnotation budget) {
    resource_budgets_.push_back(std::move(budget));
  }
  const DeadlineAnnotation& deadline_annotation() const {
    return deadline_annotation_;
  }
  bool has_deadline_annotation() const { return has_deadline_annotation_; }
  void set_deadline_annotation(DeadlineAnnotation deadline) {
    deadline_annotation_ = std::move(deadline);
    has_deadline_annotation_ = true;
  }
  const std::vector<LockOrderAnnotation>& lock_orders() const {
    return lock_orders_;
  }
  bool has_lock_order_annotation() const { return !lock_orders_.empty(); }
  void add_lock_order(LockOrderAnnotation order) {
    lock_orders_.push_back(std::move(order));
  }
  bool has_resource_annotation() const {
    return !resource_budgets_.empty() || has_deadline_annotation_ ||
           !lock_orders_.empty();
  }
  // NVE Phase 11 advanced guarantee annotations.
  bool has_concurrency_annotation() const {
    return has_concurrency_annotation_;
  }
  const SourceLocation& concurrency_location() const {
    return concurrency_location_;
  }
  void set_concurrency_annotation(const SourceLocation& location) {
    has_concurrency_annotation_ = true;
    concurrency_location_ = location;
  }
  bool has_terminates_annotation() const {
    return has_terminates_annotation_;
  }
  const SourceLocation& terminates_location() const {
    return terminates_location_;
  }
  void set_terminates_annotation(const SourceLocation& location) {
    has_terminates_annotation_ = true;
    terminates_location_ = location;
  }
  const std::vector<LivenessAnnotation>& liveness_annotations() const {
    return liveness_annotations_;
  }
  bool has_liveness_annotation() const { return !liveness_annotations_.empty(); }
  void add_liveness_annotation(LivenessAnnotation annotation) {
    liveness_annotations_.push_back(std::move(annotation));
  }
  bool has_constant_time_annotation() const {
    return has_constant_time_annotation_;
  }
  const SourceLocation& constant_time_location() const {
    return constant_time_location_;
  }
  void set_constant_time_annotation(const SourceLocation& location) {
    has_constant_time_annotation_ = true;
    constant_time_location_ = location;
  }
  bool has_advanced_annotation() const {
    return has_concurrency_annotation_ || has_terminates_annotation_ ||
           !liveness_annotations_.empty() ||
           has_constant_time_annotation_;
  }
  void copy_advanced_annotations_from(const FunctionDecl& other) {
    if (!other.has_advanced_annotation()) return;
    if (other.has_concurrency_annotation_) {
      has_concurrency_annotation_ = true;
      concurrency_location_ = other.concurrency_location_;
    }
    if (other.has_terminates_annotation_) {
      has_terminates_annotation_ = true;
      terminates_location_ = other.terminates_location_;
    }
    for (const LivenessAnnotation& annotation : other.liveness_annotations_) {
      liveness_annotations_.push_back(annotation);
    }
    if (other.has_constant_time_annotation_) {
      has_constant_time_annotation_ = true;
      constant_time_location_ = other.constant_time_location_;
    }
  }
  void copy_resource_annotations_from(const FunctionDecl& other) {
    if (other.has_resource_annotation()) {
      resource_budgets_ = other.resource_budgets_;
      deadline_annotation_ = other.deadline_annotation_;
      has_deadline_annotation_ = other.has_deadline_annotation_;
      lock_orders_ = other.lock_orders_;
    }
    copy_advanced_annotations_from(other);
  }

 private:
  bool is_static_ = false;
  Type return_type_;
  std::string name_;
  std::vector<Parameter> parameters_;
  std::unique_ptr<BlockStmt> body_;
  SourceLocation location_;
  Visibility visibility_;
  bool returns_shared_ = false;
  std::string return_resource_domain_;
  std::string return_borrow_parameter_;
  bool returns_mutable_borrow_ = false;
  bool is_external_ = false;
  bool variadic_ = false;
  CallingConvention calling_convention_ = CallingConvention::Default;
  bool is_async_ = false;
  bool is_comptime_ = false;
  bool is_destructor_ = false;
  std::vector<std::string> type_parameters_;
  std::vector<TypeBound> bounds_;
  std::vector<GenericValueParameter> value_parameters_;
  std::vector<bool> generic_parameter_order_;
  std::string generic_base_name_;
  std::vector<Type> instance_type_arguments_;
  std::string link_symbol_;
  std::vector<std::string> requires_capabilities_;
  bool has_requires_annotation_ = false;
  SourceLocation requires_location_;
  bool capability_exempt_ = false;
  std::vector<ResourceBudgetAnnotation> resource_budgets_;
  DeadlineAnnotation deadline_annotation_;
  bool has_deadline_annotation_ = false;
  std::vector<LockOrderAnnotation> lock_orders_;
  bool has_concurrency_annotation_ = false;
  SourceLocation concurrency_location_;
  bool has_terminates_annotation_ = false;
  SourceLocation terminates_location_;
  std::vector<LivenessAnnotation> liveness_annotations_;
  bool has_constant_time_annotation_ = false;
  SourceLocation constant_time_location_;
};

// One enumerator of an `enum`: a name and either an explicit integer value
// (`= expr`), zero or more ADT payload types (`(T1, T2)`), or a plain unit tag.
struct Enumerator {
  std::string name;
  ExprPtr value;
  std::vector<Type> payload_types;
  bool has_payload = false;
  SourceLocation location;
};

class EnumDecl {
 public:
  EnumDecl(std::string name, std::vector<Enumerator> enumerators, SourceLocation location,
           Visibility visibility = Visibility::Public,
           std::vector<std::string> type_parameters = {},
           std::vector<TypeBound> bounds = {})
      : name_(std::move(name)), enumerators_(std::move(enumerators)),
        location_(std::move(location)), visibility_(visibility),
        type_parameters_(std::move(type_parameters)),
        bounds_(std::move(bounds)) {}

  const std::string& name() const { return name_; }
  const std::vector<Enumerator>& enumerators() const { return enumerators_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }
  const std::vector<std::string>& type_parameters() const { return type_parameters_; }
  const std::vector<TypeBound>& bounds() const { return bounds_; }
  bool has_payload_variants() const {
    for (const Enumerator& enumerator : enumerators_) {
      if (enumerator.has_payload) return true;
    }
    return false;
  }

 private:
  std::string name_;
  std::vector<Enumerator> enumerators_;
  SourceLocation location_;
  Visibility visibility_;
  std::vector<std::string> type_parameters_;
  std::vector<TypeBound> bounds_;
};

// Module-level `const Type NAME = <literal>;` declaration. Folded during Sema
// and inlined at use sites with no global memory allocation or GC rooting.
class ConstDecl {
 public:
  ConstDecl(Type type, std::string name, ExprPtr value, SourceLocation location,
            Visibility visibility = Visibility::Public)
      : type_(type), name_(std::move(name)), value_(std::move(value)),
        location_(std::move(location)), visibility_(visibility) {}

  Type type() const { return type_; }
  void set_type(Type type) { type_ = type; }
  const std::string& name() const { return name_; }
  const Expr& value() const { return *value_; }
  Expr& value_ref() { return *value_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }
  bool is_public() const { return visibility_ == Visibility::Public; }

 private:
  Type type_;
  std::string name_;
  ExprPtr value_;
  SourceLocation location_;
  Visibility visibility_;
};

// A class body mixes fields, which are the same type-and-name pair a struct field
// is, with methods, which are ordinary function declarations.
class ClassDecl {
 public:
  ClassDecl(std::string name, std::vector<Parameter> fields,
            std::vector<std::unique_ptr<FunctionDecl>> methods, SourceLocation location,
            Visibility visibility = Visibility::Public,
            std::vector<std::string> type_parameters = {},
            std::vector<TypeBound> bounds = {})
      : name_(std::move(name)), fields_(std::move(fields)), methods_(std::move(methods)),
        location_(std::move(location)), visibility_(visibility),
        type_parameters_(std::move(type_parameters)), bounds_(std::move(bounds)) {}

  const std::string& name() const { return name_; }
  // `class Box<T>` is a template: each distinct `Box<S>` is one struct the
  // program can lay out and monomorphize on its own.
  const std::vector<std::string>& type_parameters() const { return type_parameters_; }
  bool is_generic() const { return !type_parameters_.empty(); }
  const std::vector<TypeBound>& bounds() const { return bounds_; }
  const std::vector<Parameter>& fields() const { return fields_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }
  // Methods leave the class body when it is parsed: each becomes an ordinary
  // function, and the class keeps only the data its instances carry.
  std::vector<std::unique_ptr<FunctionDecl>> take_methods() {
    return std::move(methods_);
  }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }

 private:
  std::string name_;
  std::vector<Parameter> fields_;
  std::vector<std::unique_ptr<FunctionDecl>> methods_;
  SourceLocation location_;
  Visibility visibility_;
  std::vector<std::string> type_parameters_;
  std::vector<TypeBound> bounds_;
};

// Traits and interfaces both declare method signatures and no state, so their
// members are function declarations with no body - the shape an `extern`
// declaration already has.
class TraitDecl {
 public:
  TraitDecl(std::string name, std::vector<std::unique_ptr<FunctionDecl>> methods,
            SourceLocation location, Visibility visibility = Visibility::Public)
      : name_(std::move(name)), methods_(std::move(methods)),
        location_(std::move(location)), visibility_(visibility) {}

  const std::string& name() const { return name_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }

 private:
  std::string name_;
  std::vector<std::unique_ptr<FunctionDecl>> methods_;
  SourceLocation location_;
  Visibility visibility_;
};

class InterfaceDecl {
 public:
  InterfaceDecl(std::string name, std::vector<std::unique_ptr<FunctionDecl>> methods,
                SourceLocation location, Visibility visibility = Visibility::Public,
                std::vector<std::string> type_parameters = {},
                std::vector<AssociatedTypeDecl> associated_types = {},
                std::vector<InterfaceRequirement> superinterfaces = {})
      : name_(std::move(name)), methods_(std::move(methods)),
        location_(std::move(location)), visibility_(visibility),
        type_parameters_(std::move(type_parameters)),
        associated_types_(std::move(associated_types)),
        superinterfaces_(std::move(superinterfaces)) {}

  const std::string& name() const { return name_; }
  // `interface Into<T>` is a template: `impl Into<int> for Meters` supplies the
  // argument, and each distinct set of them names a distinct interface.
  const std::vector<std::string>& type_parameters() const { return type_parameters_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }
  const std::vector<AssociatedTypeDecl>& associated_types() const {
    return associated_types_;
  }
  const std::vector<InterfaceRequirement>& superinterfaces() const {
    return superinterfaces_;
  }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }

 private:
  std::string name_;
  std::vector<std::unique_ptr<FunctionDecl>> methods_;
  SourceLocation location_;
  Visibility visibility_;
  std::vector<std::string> type_parameters_;
  std::vector<AssociatedTypeDecl> associated_types_;
  std::vector<InterfaceRequirement> superinterfaces_;
};

// `impl Shape for Circle { f64 function area() { ... } }`: the methods one type
// provides for one interface. The parser moves the bodies out as ordinary
// functions, the way a class method becomes one, so Sema and lowering see a
// method as a function whose first parameter is the receiver.
class ImplDecl {
 public:
  ImplDecl(std::string interface_name, std::string target_name,
           std::vector<std::unique_ptr<FunctionDecl>> methods,
           SourceLocation location, Visibility visibility = Visibility::Public,
           std::vector<std::string> type_parameters = {},
           std::vector<Type> target_arguments = {},
           std::vector<Type> interface_arguments = {},
           std::vector<TypeBound> bounds = {},
           std::vector<AssociatedTypeBinding> associated_bindings = {})
      : interface_name_(std::move(interface_name)),
        target_name_(std::move(target_name)),
        methods_(std::move(methods)),
        location_(std::move(location)),
        visibility_(visibility),
        type_parameters_(std::move(type_parameters)),
        bounds_(std::move(bounds)),
        target_arguments_(std::move(target_arguments)),
        interface_arguments_(std::move(interface_arguments)),
        associated_bindings_(std::move(associated_bindings)) {}

  const std::string& interface_name() const { return interface_name_; }
  // The arguments `impl Into<int> for ...` supplies, empty for a plain interface.
  const std::vector<Type>& interface_arguments() const { return interface_arguments_; }
  // `type Item = int;` bindings written in the impl body.
  const std::vector<AssociatedTypeBinding>& associated_bindings() const {
    return associated_bindings_;
  }
  std::string interface_base_name() const {
    const std::size_t lt = interface_name_.find('<');
    return lt == std::string::npos ? interface_name_ : interface_name_.substr(0, lt);
  }
  const std::string& target_name() const { return target_name_; }
  // `impl<T> Interface for Type<T>` introduces type parameters of its own. The
  // block is then a template: it has no receiver the program could lay out, so
  // its methods are cloned once per concrete target instead of being emitted.
  bool is_generic() const { return !type_parameters_.empty(); }
  const std::vector<std::string>& type_parameters() const { return type_parameters_; }
  const std::vector<TypeBound>& bounds() const { return bounds_; }
  const std::vector<Type>& target_arguments() const { return target_arguments_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }
  std::vector<std::unique_ptr<FunctionDecl>>& methods() { return methods_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }

 private:
  std::string interface_name_;
  std::string target_name_;
  std::vector<Type> interface_arguments_;
  std::vector<AssociatedTypeBinding> associated_bindings_;
  std::vector<std::unique_ptr<FunctionDecl>> methods_;
  SourceLocation location_;
  Visibility visibility_;
  std::vector<std::string> type_parameters_;
  std::vector<TypeBound> bounds_;
  std::vector<Type> target_arguments_;
};

// `static_assert(condition, "message");` written at module scope. The
// condition is evaluated during compilation; the declaration itself produces
// no run-time code.
struct StaticAssertDecl {
  ExprPtr condition;
  std::string message;
  bool has_message = false;
  SourceLocation location;
};

class Program {
 public:
  const ModuleDecl* module_decl() const { return module_.get(); }
  void set_module(std::unique_ptr<ModuleDecl> mod) { module_ = std::move(mod); }
  const std::string& module_name() const {
    static const std::string empty;
    return module_ ? module_->name() : empty;
  }

  std::vector<std::unique_ptr<ImportDecl>>& imports() { return imports_; }
  const std::vector<std::unique_ptr<ImportDecl>>& imports() const { return imports_; }

  struct TypeAliasDecl {
    std::string name;
    Type target;
    SourceLocation location;
    Visibility visibility = Visibility::Public;
    // `type Pair<T> = ...`: the parameters are substituted into the target at
    // every instantiation. Empty for a plain alias.
    std::vector<std::string> type_parameters;
  };
  std::vector<TypeAliasDecl>& type_aliases() { return type_aliases_; }
  const std::vector<TypeAliasDecl>& type_aliases() const { return type_aliases_; }

  std::vector<std::unique_ptr<StructDecl>>& structs() { return structs_; }
  const std::vector<std::unique_ptr<StructDecl>>& structs() const { return structs_; }

  std::vector<std::unique_ptr<FunctionDecl>>& functions() { return functions_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& functions() const { return functions_; }

  std::vector<std::unique_ptr<EnumDecl>>& enums() { return enums_; }
  const std::vector<std::unique_ptr<EnumDecl>>& enums() const { return enums_; }

  std::vector<std::unique_ptr<ConstDecl>>& consts() { return consts_; }
  const std::vector<std::unique_ptr<ConstDecl>>& consts() const { return consts_; }

  std::vector<StaticAssertDecl>& static_asserts() { return static_asserts_; }
  const std::vector<StaticAssertDecl>& static_asserts() const {
    return static_asserts_;
  }

  // One declaration the parser dropped because its `@cfg(...)` predicate was
  // false for the target. Sema reads these records to explain why a name that
  // exists in the source has no active implementation for this target.
  struct ExcludedDecl {
    std::string kind;
    // For a member the name is qualified with its owner (`PlatformFile.fd`,
    // `Color.Orange`); a top-level declaration keeps its plain name.
    std::string name;
    std::string predicate;
    SourceLocation location;
  };
  std::vector<ExcludedDecl>& excluded_decls() { return excluded_decls_; }
  const std::vector<ExcludedDecl>& excluded_decls() const {
    return excluded_decls_;
  }

  std::vector<std::unique_ptr<ClassDecl>>& classes() { return classes_; }
  const std::vector<std::unique_ptr<ClassDecl>>& classes() const { return classes_; }

  std::vector<std::unique_ptr<TraitDecl>>& traits() { return traits_; }
  const std::vector<std::unique_ptr<TraitDecl>>& traits() const { return traits_; }

  // The method each class declared, as the ordinary function it became. Sema
  // answers `instance.method(...)` from this instead of scanning symbol names.
  struct MethodLink {
    std::string class_name;
    std::string method_name;
    FunctionDecl* declaration = nullptr;
  };
  std::vector<MethodLink>& methods() { return methods_; }
  const std::vector<MethodLink>& methods() const { return methods_; }

  // Records each desugared `async` function so `launch fn(...)` can resolve
  // the generated coroutine frame type, step adapter symbol, and logical result.
  struct AsyncLink {
    std::string function_name;
    std::string machine_name;
    std::string step_function_name;
    std::string drop_function_name;
    Type result_type;
  };
  std::vector<AsyncLink>& async_links() { return async_links_; }
  const std::vector<AsyncLink>& async_links() const { return async_links_; }

  // The method each `impl` provided, as the ordinary function it became.
  struct ImplMethodLink {
    std::string interface_name;
    std::string target_name;
    std::string method_name;
    FunctionDecl* declaration = nullptr;
  };
  std::vector<ImplMethodLink>& impl_methods() { return impl_methods_; }
  const std::vector<ImplMethodLink>& impl_methods() const { return impl_methods_; }

  std::vector<std::unique_ptr<ImplDecl>>& impls() { return impls_; }
  const std::vector<std::unique_ptr<ImplDecl>>& impls() const { return impls_; }

  std::vector<std::unique_ptr<InterfaceDecl>>& interfaces() { return interfaces_; }
  const std::vector<std::unique_ptr<InterfaceDecl>>& interfaces() const {
    return interfaces_;
  }

  // NVE verification obligations proved (or rejected) by the static engine.
  // One record per function that contains at least one `verify` clause.
  std::vector<nve::FunctionVerification>& verifications() { return verifications_; }
  const std::vector<nve::FunctionVerification>& verifications() const {
    return verifications_;
  }
  nve::FunctionVerification& verification_for_or_create(
      const std::string& symbol, const std::string& name) {
    for (nve::FunctionVerification& entry : verifications_) {
      if (entry.function_symbol == symbol) {
        if (entry.function_name.empty()) entry.function_name = name;
        return entry;
      }
    }
    verifications_.push_back(nve::FunctionVerification{symbol, name, {}});
    return verifications_.back();
  }
  const nve::FunctionVerification* verification_for(
      const std::string& symbol) const {
    for (const nve::FunctionVerification& entry : verifications_) {
      if (entry.function_symbol == symbol) return &entry;
    }
    return nullptr;
  }

 private:
  std::unique_ptr<ModuleDecl> module_;
  std::vector<std::unique_ptr<ImportDecl>> imports_;
  std::vector<TypeAliasDecl> type_aliases_;
  std::vector<std::unique_ptr<StructDecl>> structs_;
  std::vector<std::unique_ptr<FunctionDecl>> functions_;
  std::vector<std::unique_ptr<EnumDecl>> enums_;
  std::vector<std::unique_ptr<ConstDecl>> consts_;
  std::vector<StaticAssertDecl> static_asserts_;
  std::vector<std::unique_ptr<ClassDecl>> classes_;
  std::vector<std::unique_ptr<TraitDecl>> traits_;
  std::vector<std::unique_ptr<InterfaceDecl>> interfaces_;
  std::vector<std::unique_ptr<ImplDecl>> impls_;
  std::vector<ImplMethodLink> impl_methods_;
  std::vector<MethodLink> methods_;
  std::vector<AsyncLink> async_links_;
  std::vector<ExcludedDecl> excluded_decls_;
  std::vector<nve::FunctionVerification> verifications_;

 public:
  // NVE Phase 8.3: the module's declared authority ceiling. Empty when the
  // module carries no @capability annotation.
  const std::vector<std::string>& capability_ceiling() const {
    return capability_ceiling_;
  }
  bool has_capability_annotation() const { return has_capability_annotation_; }
  const SourceLocation& capability_location() const {
    return capability_location_;
  }
  void add_capability_ceiling(const std::vector<std::string>& names,
                              const SourceLocation& location) {
    has_capability_annotation_ = true;
    capability_location_ = location;
    for (const std::string& name : names) {
      if (std::find(capability_ceiling_.begin(), capability_ceiling_.end(),
                    name) == capability_ceiling_.end()) {
        capability_ceiling_.push_back(name);
      }
    }
  }

  // True when any checked call resolves to the capability token API
  // (capability.acquire/use/attenuate/revoke). Importing the module alone does
  // not activate capability checking.
  bool uses_capability_token_api() const { return uses_capability_token_api_; }
  void set_uses_capability_token_api() { uses_capability_token_api_ = true; }
  bool uses_resource_api() const { return uses_resource_api_; }
  void set_uses_resource_api() { uses_resource_api_ = true; }

  // NVE Phase 8.4 resource guarantee annotations.
  const std::vector<ResourceBudgetAnnotation>& resource_budgets() const {
    return resource_budgets_;
  }
  void add_resource_budget(ResourceBudgetAnnotation budget) {
    resource_budgets_.push_back(std::move(budget));
  }
  const DeadlineAnnotation& deadline_annotation() const {
    return deadline_annotation_;
  }
  bool has_deadline_annotation() const { return has_deadline_annotation_; }
  void set_deadline_annotation(DeadlineAnnotation deadline) {
    deadline_annotation_ = std::move(deadline);
    has_deadline_annotation_ = true;
  }
  const std::vector<LockOrderAnnotation>& lock_orders() const {
    return lock_orders_;
  }
  bool has_lock_order_annotation() const { return !lock_orders_.empty(); }
  void add_lock_order(LockOrderAnnotation order) {
    lock_orders_.push_back(std::move(order));
  }
  bool has_resource_annotation() const {
    return !resource_budgets_.empty() || has_deadline_annotation_ ||
           !lock_orders_.empty();
  }
  // NVE Phase 11 module-level advanced guarantee annotations.
  bool has_concurrency_annotation() const {
    return has_concurrency_annotation_;
  }
  const SourceLocation& concurrency_location() const {
    return concurrency_location_;
  }
  void set_concurrency_annotation(const SourceLocation& location) {
    has_concurrency_annotation_ = true;
    concurrency_location_ = location;
  }
  bool has_terminates_annotation() const {
    return has_terminates_annotation_;
  }
  const SourceLocation& terminates_location() const {
    return terminates_location_;
  }
  void set_terminates_annotation(const SourceLocation& location) {
    has_terminates_annotation_ = true;
    terminates_location_ = location;
  }
  bool has_constant_time_annotation() const {
    return has_constant_time_annotation_;
  }
  const SourceLocation& constant_time_location() const {
    return constant_time_location_;
  }
  void set_constant_time_annotation(const SourceLocation& location) {
    has_constant_time_annotation_ = true;
    constant_time_location_ = location;
  }
  bool has_liveness_annotation() const { return !liveness_annotations_.empty(); }
  const std::vector<LivenessAnnotation>& liveness_annotations() const {
    return liveness_annotations_;
  }
  void add_liveness_annotation(LivenessAnnotation annotation) {
    liveness_annotations_.push_back(std::move(annotation));
  }
  bool has_advanced_annotation() const {
    return has_concurrency_annotation_ || has_terminates_annotation_ ||
           !liveness_annotations_.empty() ||
           has_constant_time_annotation_;
  }

 private:
  std::vector<std::string> capability_ceiling_;
  bool has_capability_annotation_ = false;
  SourceLocation capability_location_;
  bool uses_capability_token_api_ = false;
  bool uses_resource_api_ = false;
  std::vector<ResourceBudgetAnnotation> resource_budgets_;
  DeadlineAnnotation deadline_annotation_;
  bool has_deadline_annotation_ = false;
  std::vector<LockOrderAnnotation> lock_orders_;
  bool has_concurrency_annotation_ = false;
  SourceLocation concurrency_location_;
  bool has_terminates_annotation_ = false;
  SourceLocation terminates_location_;
  std::vector<LivenessAnnotation> liveness_annotations_;
  bool has_constant_time_annotation_ = false;
  SourceLocation constant_time_location_;
};

// An anonymous function written where a value is expected:
// `fn (a: int, b: int) -> int { ... }`. The node carries only what the source
// wrote; the implicit function it becomes, and the environment that function
// closes over, are semantic-analysis results, so the AST stays a faithful record
// of the program.
class ClosureExpr : public Expr {
 public:
  struct Capture {
    std::string name;
    std::string field_name;
    Type type;
    // True when the captured outer binding is a mutable `var` stored in a
    // CDMM-allocated cell pointer (`ptr T`) so mutations are shared.
    bool by_cell = false;
    // True when capturing by value transfers ownership of an owned resource,
    // owned allocation, or `Drop`-bearing value into the closure environment.
    bool transfers_ownership = false;
    // True when capturing by value retains a shared handle (or aggregate
    // containing shared handles) rather than moving ownership.
    bool retains_shared = false;
    // Release callee for owned/shared captures when tearing down `ClosureEnv`.
    std::string cleanup_callee;
    // True when the capture refers to storage whose lifetime is bounded by the
    // defining activation (a borrow, an arena/pool allocation or a manual
    // allocation). Such a capture is valid only while the defining frame is
    // live, so the closure cannot escape that frame.
    bool non_escaping_reference = false;
    // Human-readable description of the non-escaping capture kind for
    // diagnostics (for example "borrowed reference 'p'").
    std::string non_escaping_reason;
  };

  ClosureExpr(SourceLocation location, std::vector<Parameter> parameters,
              Type return_type, std::unique_ptr<BlockStmt> body)
      : Expr(Kind::Closure, std::move(location)),
        parameters_(std::move(parameters)),
        return_type_(return_type),
        body_(std::move(body)) {}

  const std::vector<Parameter>& parameters() const { return parameters_; }
  std::vector<Parameter>& parameters_mut() { return parameters_; }
  // Invalid when the source left the return type out: `fn (a: int) { ... }`.
  Type return_type() const { return return_type_; }
  void set_return_type(Type type) { return_type_ = type; }
  bool has_return_annotation() const { return return_type_.is_valid(); }
  const BlockStmt& body() const { return *body_; }
  BlockStmt& body_ref() { return *body_; }
  std::unique_ptr<BlockStmt> take_body() { return std::move(body_); }
  bool has_body() const { return body_ != nullptr; }

  const std::string& generated_symbol() const { return generated_symbol_; }
  void set_generated_symbol(std::string symbol) { generated_symbol_ = std::move(symbol); }
  const std::string& c_function_symbol() const { return c_function_symbol_; }
  void set_c_function_symbol(std::string symbol) { c_function_symbol_ = std::move(symbol); }
  Type env_struct_type() const { return env_struct_type_; }
  void set_env_struct_type(Type type) { env_struct_type_ = type; }
  const std::vector<Capture>& captures() const { return captures_; }
  void set_captures(std::vector<Capture> captures) { captures_ = std::move(captures); }
  bool degrades_to_c_fn_ptr() const { return degrade_to_c_fn_ptr_; }
  void set_degrade_to_c_fn_ptr(bool degrade = true) { degrade_to_c_fn_ptr_ = degrade; }

 private:
  std::vector<Parameter> parameters_;
  Type return_type_;
  std::unique_ptr<BlockStmt> body_;
  std::string generated_symbol_;
  std::string c_function_symbol_;
  Type env_struct_type_;
  std::vector<Capture> captures_;
  bool degrade_to_c_fn_ptr_ = false;
};

// One payload binding a `match` arm names: `Circle(r)` binds the payload to `r`
// for the duration of that arm alone. The same shape `switch` uses, so the two
// forms share their checking and their projection in lowering.
struct MatchPatternBinding {
  Type type;
  bool has_explicit_type = false;
  std::string name;
  SourceLocation location;
  std::string cleanup_callee;
};

// One `pattern [if condition] => expression` arm. A guarded arm runs only when
// its condition holds, and it does not count as covering the pattern it names:
// the arm after it is still reachable.
struct MatchArm {
  // Canonical recursive pattern for this arm.
  PatternPtr pattern;

  // Legacy flattened representation, retained until all consumers migrate.
  // `_ => ...`: the arm no other pattern matched.
  bool is_wildcard = false;
  // A variant pattern, either `Type.Variant(bindings)` or a unit variant named
  // without parentheses.
  bool is_variant_pattern = false;
  std::string pattern_enum_name;
  std::vector<Type> pattern_type_args;
  std::string pattern_variant_name;
  SourceLocation pattern_location;
  std::vector<MatchPatternBinding> pattern_bindings;
  int resolved_adt_tag = -1;
  // The number an enum variant pattern selects. Enum values are plain integers,
  // so this is the constant the arm compares the subject against.
  long long resolved_enum_value = 0;
  // `Color.Red`, `-1`, `"text"`: a constant label, checked like a `case` label.
  ExprPtr label;
  // The key the checker gives the label, so exhaustiveness compares what the
  // arms actually select rather than what they are spelled as.
  std::string label_key;
  ExprPtr guard;
  ExprPtr body;
};

// `match subject { pattern => value, ... }`: dispatch as an expression. Exactly
// one arm's body evaluates, and its value is the value of the expression.
class MatchExpr : public Expr {
 public:
  MatchExpr(SourceLocation location, ExprPtr subject, std::vector<MatchArm> arms)
      : Expr(Kind::Match, std::move(location)), subject_(std::move(subject)),
        arms_(std::move(arms)) {}

  const Expr& subject() const { return *subject_; }
  Expr& subject() { return *subject_; }
  ExprPtr& subject_ref() { return subject_; }
  const std::vector<MatchArm>& arms() const { return arms_; }
  std::vector<MatchArm>& arms() { return arms_; }
  bool has_arms() const { return !arms_.empty(); }
  // True when the subject is moved into the match rather than read through it:
  // an owning ADT whose payload an arm binds, or one that has no binding to read
  // through at all. Lowering suppresses the binding's own cleanup and lets the
  // selected arm own the payload.
  bool consumes_adt_subject() const { return consumes_adt_subject_; }
  void set_consumes_adt_subject(bool consumes = true) {
    consumes_adt_subject_ = consumes;
  }

 private:
  ExprPtr subject_;
  std::vector<MatchArm> arms_;
  bool consumes_adt_subject_ = false;
};

// One `pattern [if condition] => { ... }` arm of a `match` statement. Unlike an
// expression arm, the body is a block with its own scope and cleanups, and the
// match statement produces no value.
struct MatchStmtArm {
  PatternPtr pattern;
  SourceLocation pattern_location;
  ExprPtr guard;
  std::unique_ptr<BlockStmt> body;
};

// `match subject { pattern [if condition] => { ... } ... }`: statement-form
// dispatch. Each arm is a block, exactly one arm runs, and the patterns must be
// exhaustive so control cannot skip the statement without entering an arm.
class MatchStmt : public Stmt {
 public:
  MatchStmt(SourceLocation location, ExprPtr subject,
            std::vector<MatchStmtArm> arms)
      : Stmt(Kind::Match, std::move(location)), subject_(std::move(subject)),
        arms_(std::move(arms)) {}

  const Expr& subject() const { return *subject_; }
  Expr& subject() { return *subject_; }
  ExprPtr& subject_ref() { return subject_; }
  const std::vector<MatchStmtArm>& arms() const { return arms_; }
  std::vector<MatchStmtArm>& arms() { return arms_; }
  bool consumes_adt_subject() const { return consumes_adt_subject_; }
  void set_consumes_adt_subject(bool consumes = true) {
    consumes_adt_subject_ = consumes;
  }
  bool exhaustive() const { return exhaustive_; }
  void set_exhaustive(bool exhaustive = true) { exhaustive_ = exhaustive; }

 private:
  ExprPtr subject_;
  std::vector<MatchStmtArm> arms_;
  bool consumes_adt_subject_ = false;
  bool exhaustive_ = false;
};

// `subject is Type.Variant([T] name, ...)`: the ADT test. The expression itself is
// a boolean; the bindings it names hold a payload that exists only where the test
// was true, so the checker declares them in the `if` true branch instead of at the
// expression, and lowering projects them on that edge alone.
class IsExpr : public Expr {
 public:
  IsExpr(SourceLocation location, ExprPtr subject, std::string adt_name,
         std::string variant_name, std::vector<SwitchPatternBinding> bindings)
      : Expr(Kind::Is, std::move(location)),
        subject_(std::move(subject)),
        adt_name_(std::move(adt_name)),
        variant_name_(std::move(variant_name)),
        bindings_(std::move(bindings)) {}
  IsExpr(SourceLocation location, ExprPtr subject, PatternPtr pattern)
      : Expr(Kind::Is, std::move(location)),
        subject_(std::move(subject)),
        pattern_(std::move(pattern)) {
    // Keep the legacy flat names populated for consumers that have not moved
    // to the Pattern tree yet.
    if (pattern_ && pattern_->kind == PatternKind::Variant) {
      adt_name_ = pattern_->pattern_enum_name;
      variant_name_ = pattern_->pattern_variant_name;
    }
  }

  const Expr& subject() const { return *subject_; }
  ExprPtr& subject_ref() { return subject_; }
  const Pattern* pattern() const { return pattern_.get(); }
  PatternPtr& pattern_ref() { return pattern_; }
  const std::string& adt_name() const { return adt_name_; }
  const std::string& variant_name() const { return variant_name_; }
  const std::vector<SwitchPatternBinding>& bindings() const { return bindings_; }
  std::vector<SwitchPatternBinding>& bindings_mut() { return bindings_; }
  // Discriminator of the tested variant, filled in by semantic analysis.
  int resolved_tag() const { return resolved_tag_; }
  void set_resolved_tag(int tag) { resolved_tag_ = tag; }

 private:
  ExprPtr subject_;
  PatternPtr pattern_;
  std::string adt_name_;
  std::string variant_name_;
  std::vector<SwitchPatternBinding> bindings_;
  int resolved_tag_ = -1;
};

// One `error_type A OR B: ...` arm of a `fetch_error` block. The body is either a
// single statement or a block, and either way it has to leave control: by
// `fallback`, by `return`, or by panicking.
struct AttemptArm {
  std::vector<std::string> variants;
  bool is_default = false;
  std::unique_ptr<Stmt> body;
  SourceLocation location;
  // Discriminators this arm routes, resolved against the error type's variants.
  std::vector<int> resolved_tags;
};

// Which shape an `attempt` expression takes. The inline form resolves one Result
// where it is written; the grouped form is a scope whose `attempt <expr>`
// statements bubble to its handler; the bubble form is one of those statements,
// legal only inside a group.
enum class AttemptForm { Inline, Grouped, Bubble };

// `attempt <expr> fetch_error { ... }`, `attempt { ... } fetch_error { ... }`, or a
// bare `attempt <expr>` inside a group. Every form produces a value or bubbles an
// error to the nearest handler.
class AttemptExpr : public Expr {
 public:
  // `attempt <expr> fetch_error { ... }`: the inline form.
  AttemptExpr(SourceLocation location, ExprPtr subject, std::vector<AttemptArm> arms)
      : Expr(Kind::Attempt, std::move(location)),
        form_(AttemptForm::Inline),
        subject_(std::move(subject)),
        arms_(std::move(arms)) {}

  // `attempt { ... } fetch_error { ... }`: the grouped form.
  AttemptExpr(SourceLocation location, std::unique_ptr<BlockStmt> body,
              std::vector<AttemptArm> arms)
      : Expr(Kind::Attempt, std::move(location)),
        form_(AttemptForm::Grouped),
        body_(std::move(body)),
        arms_(std::move(arms)) {}

  // `attempt <expr>` with no handler: unwraps on success, bubbles on failure.
  AttemptExpr(SourceLocation location, ExprPtr subject)
      : Expr(Kind::Attempt, std::move(location)),
        form_(AttemptForm::Bubble),
        subject_(std::move(subject)) {}

  AttemptForm form() const { return form_; }
  const Expr& subject() const { return *subject_; }
  ExprPtr& subject_ref() { return subject_; }
  const BlockStmt& body() const { return *body_; }
  BlockStmt& body_ref() { return *body_; }
  const std::vector<AttemptArm>& arms() const { return arms_; }
  std::vector<AttemptArm>& arms_mut() { return arms_; }
  // Type of the implicit `error` binding inside every arm.
  Type error_type() const { return error_type_; }
  void set_error_type(Type type) { error_type_ = type; }
  int ok_tag() const { return ok_tag_; }
  void set_ok_tag(int tag) { ok_tag_ = tag; }

 private:
  AttemptForm form_;
  ExprPtr subject_;
  std::unique_ptr<BlockStmt> body_;
  std::vector<AttemptArm> arms_;
  Type error_type_;
  int ok_tag_ = -1;
};

// `resolve <expr>;`: yields the value of an enclosing grouped `attempt`. It ends the
// path it is on, the way `return` ends a function, so it is the last statement of a
// `fetch_error` arm that recovers and the ordinary way a group produces a value.
class ResolveStmt : public Stmt {
 public:
  ResolveStmt(SourceLocation location, ExprPtr value)
      : Stmt(Kind::Resolve, std::move(location)), value_(std::move(value)) {}
  const Expr& value() const { return *value_; }
  ExprPtr& value_ref() { return value_; }

 private:
  ExprPtr value_;
};

// `fallback <expr>;`: the value the enclosing `attempt` produces when its arm is
// taken. Legal only inside a `fetch_error` block, because only there is there an
// assignment to resolve.
class FallbackStmt : public Stmt {
 public:
  FallbackStmt(SourceLocation location, ExprPtr value)
      : Stmt(Kind::Fallback, std::move(location)), value_(std::move(value)) {}
  const Expr& value() const { return *value_; }
  ExprPtr& value_ref() { return value_; }

 private:
  ExprPtr value_;
};

}  // namespace nirq
