// Name resolution and type checking for Nirqoba Phase 1, 2, 3, 4 & 5.
#pragma once

#include <algorithm>
#include <string>
#include <tuple>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/NVE/CapabilityRuntime.h"
#include "nirqoba/NVE/FfiTrust.h"
#include "nirqoba/NVE/Policy.h"
#include "nirqoba/Platform/TargetPlatform.h"
#include "nirqoba/Sema/GenericInstantiation.h"
#include "nirqoba/Sema/SymbolTable.h"

namespace nirq {

struct ModuleUnit;

// Compact per-parameter effect bits inferred for a function body. Effects are
// intentionally independent of any caller allocation: they describe what the
// callee may do to a borrowed parameter and are merged through nested calls.
enum BorrowEffectFlag : uint8_t {
  BorrowEffectRead = 1u << 0,
  BorrowEffectWrite = 1u << 1,
  BorrowEffectEscape = 1u << 2,
  BorrowEffectAlias = 1u << 3,
};

struct FunctionSignature {
  std::string name;
  Type return_type;
  std::vector<Type> parameter_types;
  SourceLocation location;
  std::string module_name;
  Visibility visibility = Visibility::Public;
  // Link-time symbol. Functions of the root module keep their bare name so
  // the entry point is emitted as `main`; every other module's functions are
  // qualified as `module.name` to keep modules link-compatible without a
  // separate name-mangling table.
  std::string symbol;
  std::vector<bool> parameter_borrowed;
  std::vector<bool> parameter_mutable_borrow;
  std::vector<bool> parameter_shared;
  // `out` parameters: the callee writes through the address of the caller's
  // storage, so the ABI is a pointer and the caller keeps ownership.
  std::vector<bool> parameter_out;
  std::vector<std::string> parameter_resource_domains;
  std::vector<std::string> parameter_names;
  bool returns_shared = false;
  bool returns_borrowed = false;
  // A by-value call to the list element readers copies an element the list
  // still owns, so the result is a view rather than a fresh owner.
  bool returns_stored_element_copy = false;
  std::string return_resource_domain;
  std::string return_borrow_parameter;
  // Resolved once when the signature is built; callers reuse this compact
  // effect summary instead of searching the parameter-name vector per call.
  int return_borrow_parameter_index = -1;
  bool returns_mutable_borrow = false;
  // One compact effect byte per parameter. Declared effects are available
  // before the body is checked; `effects_known` records that inferred nested
  // effects have replaced the conservative declaration-only summary.
  std::vector<uint8_t> parameter_effects;
  bool effects_known = false;
  // An `extern` declaration: the symbol is a C function, so there is no body to
  // read ownership from and the argument rules are the declared ABI's.
  bool is_external = false;
  // The declaration ends in `...`: the parameters above are the fixed prefix and
  // the call site supplies the rest, each with the type it was written with.
  bool is_variadic = false;
  CallingConvention calling_convention = CallingConvention::Default;
  // `comptime` functions are compile-time only: they are never lowered and a
  // runtime call is rejected. The declaration pointer lets the evaluator bind
  // arguments and run their bodies.
  bool is_comptime = false;
  const FunctionDecl* declaration = nullptr;
};

struct TypeAliasInfo {
  std::string name;
  Type target;
  SourceLocation location;
  std::string module_name;
  Visibility visibility = Visibility::Public;
  // Empty for a plain alias; one entry per type parameter for `type Name<T>`.
  std::vector<std::string> type_parameters;
  bool is_generic() const { return !type_parameters.empty(); }
};

// Lightweight catalog entry for a registered struct type.
struct StructInfo {
  std::string name;
  std::vector<Parameter> fields;  // ordered field list from StructDecl
  SourceLocation location;
  std::string module_name;
  Visibility visibility = Visibility::Public;
  // `@repr(C)`: the declaration's fields are stored in declaration order.
  bool repr_c = false;
};

// A C-style enum: variants numbered from zero, each one an integer constant.
struct EnumInfo {
  std::string name;
  std::vector<std::pair<std::string, long long>> variants;
  SourceLocation location;
  std::string module_name;
  Visibility visibility = Visibility::Public;
};

struct GenericStructInfo {
  std::string name;
  std::vector<std::string> type_parameters;
  std::vector<TypeBound> bounds;
  std::vector<Parameter> fields;
  SourceLocation location;
  std::string module_name;
  Visibility visibility = Visibility::Public;
  bool repr_c = false;
  // A generic class is a template too: its methods are written against its type
  // variables and stay in the declaration until an instantiation clones them.
  std::vector<const FunctionDecl*> methods;
  Program* program = nullptr;
  bool is_class = false;
};

struct GenericEnumVariant {
  std::string name;
  std::vector<Type> payload_types;
  bool has_payload = false;
  bool has_explicit_value = false;
  SourceLocation location;
};

struct GenericEnumInfo {
  std::string name;
  std::vector<std::string> type_parameters;
  std::vector<TypeBound> bounds;
  std::vector<GenericEnumVariant> variants;
  SourceLocation location;
  std::string module_name;
  Visibility visibility = Visibility::Public;
};

// `impl<T> Interface for Container<T>`: a block whose methods are templates. It
// has no receiver the program could lay out, so nothing is emitted when the block
// is read; each concrete `Container<S>` the program asks for gets its own clone of
// every method, checked against the concrete target.
struct GenericImplInfo {
  // The interface the block implements. For a plain interface this is its name;
  // for a template (`impl<T> Into<T> for Box<T>`) it is the template's base and
  // `interface_arguments` holds the arguments written at the block, substituted
  // for each concrete target.
  std::string interface_name;
  bool interface_is_template = false;
  std::vector<Type> interface_arguments;
  std::string target_name;
  bool target_is_enum = false;
  std::vector<std::string> type_parameters;
  std::vector<TypeBound> bounds;
  std::vector<const FunctionDecl*> methods;
  std::vector<AssociatedTypeBinding> associated_bindings;
  SourceLocation location;
  // The unit whose `impl` block declared the template: the clones are emitted
  // there, and the module name is what their symbols resolve against.
  Program* program = nullptr;
  std::string module_name;
};

// A method that declares its own type parameters (`function map<U>(...)`) is a
// template too: every call site names the types the method is written for and
// the checker produces one ordinary method per distinct set of them. The entry
// remembers the concrete owner it was reached through, so a generic class or a
// generic `impl` can reuse its already-specialized receiver.
struct GenericMethodInfo {
  const FunctionDecl* declaration = nullptr;
  // The member name written at the call site (`map`, not `Box_map`).
  std::string name;
  // Canonical owner type name: `Box<int>` for an instance of a generic class,
  // `Counter` or `m.Counter` for an ordinary class.
  std::string owner_canonical;
  // The unit the owner is visible from.
  std::string owner_module;
  // Base name the specialized clones are mangled from.
  std::string symbol_base;
  // Concrete type arguments that already appear in the mangled owner name.
  std::vector<Type> symbol_owner_arguments;
  // Owner type parameters already bound by the enclosing class/impl instance.
  TypeSubstitution owner_substitution;
  std::vector<std::string> owner_type_parameters;
  std::string module_name;
  Visibility visibility = Visibility::Public;
  SourceLocation location;
  std::vector<std::string> type_parameters;
  std::vector<TypeBound> bounds;
  // True when the source declaration already carries the implicit `self`
  // parameter (flattened class methods and `impl` methods).
  bool template_has_self = false;
  bool is_static = false;
  bool owner_is_enum = false;
  // True for generic class / generic impl instances, whose receiver type has
  // to be rewritten to the concrete aggregate.
  bool has_concrete_owner = false;
  Program* program = nullptr;
};

// One cloned method waiting for its body to be checked, which happens once the
// struct catalog is complete: the receiver `ptr Container<S>` has to resolve
// without re-entering struct instantiation.
struct PendingGenericImplMethod {
  std::unique_ptr<FunctionDecl> declaration;
  std::string interface_name;
  std::string receiver;
  std::string symbol;
  std::string instance_name;
  std::string module_name;
  Program* program = nullptr;
  bool is_destructor = false;
};

// One synthesized closure function waiting to be appended to the program it was
// written in. The program is captured when the closure is built, so a closure
// discovered while a generic clone from another module is checked still lands in
// its own module rather than the one that happened to trigger the instantiation.
struct PendingClosureFunction {
  Program* program = nullptr;
  std::unique_ptr<FunctionDecl> declaration;
};

// One checked generic instance waiting to be appended to the program whose call
// site built it. The home program is captured when the instance is checked, so
// an instance built while a clone from another module is checked still lands in
// the module that asked for it.
struct PendingGenericFunction {
  Program* program = nullptr;
  std::unique_ptr<FunctionDecl> declaration;
};

struct AdtInfo {
  std::string name;
  std::vector<AdtVariant> variants;
  SourceLocation location;
  std::string module_name;
  Visibility visibility = Visibility::Public;
  std::string generic_base_name;
  std::vector<Type> type_arguments;
};

// A module-level compile-time constant folded during semantic analysis.
struct ConstInfo {
  std::string name;
  Type type;
  FoldedConstant value;
  SourceLocation location;
  std::string module_name;
  Visibility visibility = Visibility::Public;
};

// The methods a class declared, keyed by the name written at the call site. Each
// entry points at the flattened function the method became.
struct ClassInfo {
  std::string name;
  std::unordered_map<std::string, const FunctionDecl*> methods;
  // The unit that declared the class: its private members are visible to the
  // code in that unit and to nothing else.
  std::string module_name;
};

// Catalog entry for a desugared `async` function so `launch` expressions can
// resolve its frame type, step adapter symbol, and logical result type.
struct AsyncInfo {
  std::string function_name;
  std::string machine_name;
  std::string step_function_name;
  std::string drop_function_name;
  Type result_type;
  std::string module_name;
};

class TypeChecker {
 public:
  explicit TypeChecker(DiagnosticEngine& diagnostics) : diagnostics_(diagnostics) {}

  // Sets the target the platform builtins resolve against while checking.
  void set_target_platform(TargetPlatform platform) {
    target_platform_ = std::move(platform);
  }
  const TargetPlatform& target_platform() const { return target_platform_; }

  // Compiler-only NVE reporting policy (advisory vs enforce). It controls only
  // how provenance findings are reported and never overrides explicit source
  // verification clauses or adds runtime guards.
  void set_nve_policy(nve::NvePolicy policy) { nve_policy_ = policy; }
  const nve::NvePolicy& nve_policy() const { return nve_policy_; }
  void set_capability_runtime_policy(nve::CapabilityRuntimePolicy policy) {
    capability_runtime_policy_ = policy;
  }
  const nve::CapabilityRuntimePolicy& capability_runtime_policy() const {
    return capability_runtime_policy_;
  }
  void set_nve_trust_policy(nve::ffi::TrustPolicy policy) {
    nve_trust_policy_ = std::move(policy);
  }
  const nve::ffi::TrustPolicy& nve_trust_policy() const {
    return nve_trust_policy_;
  }

  bool check(Program& program);
  bool check_modules(const std::vector<std::unique_ptr<ModuleUnit>>& modules);
  // Runs the NVE static verification engine over the checked programs when
  // semantic analysis produced no errors. The engine records obligations in
  // each Program's verification table and reports failed obligations itself.
  void run_static_verification(std::vector<Program*> programs);
  // Reports the Phase 10 structural primitives the parser accepts but Sema and
  // lowering do not implement yet. Both entry points call it, so a declaration is
  // never silently dropped by the one that is not in use.
  void report_unimplemented_declarations(const Program& program);
  void check_do_while(DoWhileStmt& statement);
  void check_label(LabelStmt& statement);
  void check_goto(GotoStmt& statement);
  // Every label in the function body, collected before the first statement is
  // checked, so a `goto` may branch forward to a label it has not reached yet.
  void collect_function_labels(const Stmt& statement);
  // Rejects a forward `goto` that would skip a declaration in its own block.
  void check_jump_initializations(const BlockStmt& block);
  // Numbers an enum's variants and catalogs the type, so a declared `Color` is an
  // enum wherever a type is resolved and `Color.Red` is its value.
  void register_enums(Program& program, bool register_bare);
  // Folds module-level `const` declarations so references inline their literals.
  void register_consts(Program& program, bool register_bare);
  // Registers a class's fields as its instances' shape and links its methods to
  // the ordinary functions they were flattened into.
  void register_classes(Program& program, bool register_bare);
  // A generic class's fields are one template struct, and its methods are
  // cloned per instantiation; nothing is emitted for the template itself.
  void register_generic_class(const ClassDecl& decl, Program& program,
                              bool register_bare);
  void register_async_links(Program& program, bool register_bare);
  // Catalogs every interface (and trait) signature set, then validates each
  // `impl` against it: every method present, matching, and nothing extra.
  void register_interfaces(Program& program);
  void check_impls(Program& program);
  const EnumInfo* find_enum(const std::string& name) const;
  const AdtInfo* find_adt(const std::string& name) const;
  const GenericStructInfo* find_generic_struct(const std::string& name) const;
  const GenericEnumInfo* find_generic_enum(const std::string& name) const;
  const ConstInfo* find_const(const std::string& name) const;
  const ClassInfo* find_class(const std::string& name) const;
  std::string canonical_struct_name(const StructInfo& info) const;
  const AsyncInfo* find_async_function(const std::string& name) const;
  // An `interface` (or `trait`) declaration: a set of method signatures a type
  // may promise to provide. The order is the vtable's order.
  struct InterfaceInfo {
    std::string name;
    // Flattened method order: superinterface methods first (so a subinterface
    // vtable is a prefix-compatible extension of its supers), then own methods.
    std::vector<const FunctionDecl*> methods;
    std::unordered_map<std::string, size_t> method_index;
    SourceLocation location;
    // `interface Into<T>` is a template, registered in `interface_templates_`.
    // An `impl Into<int> for ...` block instantiates it; the ordinary methods
    // are checked against the clones the instantiation built.
    std::vector<std::string> type_parameters;
    std::vector<std::shared_ptr<FunctionDecl>> clones;
    // The language's own operator traits: `Add`, `Sub` and `Eq`. Their method is
    // found by name on the implementation instead of being compared against a
    // declared signature, because the receiver's type is the type doing the
    // implementing and cannot be written in a declaration.
    bool operator_trait = false;
    // Interface composition. `superinterfaces` holds resolved interface names in
    // declaration order; `method_origin` names the interface that originally
    // declared each flattened method; `method_has_default` marks methods that
    // provide a default body.
    std::vector<std::string> superinterfaces;
    std::unordered_map<std::string, std::string> method_origin;
    std::unordered_map<std::string, bool> method_has_default;
    // Associated types flattened from supers plus this interface's own list, in
    // declaration order, and the interface that declared each one.
    std::vector<std::string> associated_types;
    std::unordered_map<std::string, std::string> associated_origin;
  };
  // One type's implementation of one interface.
  struct ImplInfo {
    std::string interface_name;
    std::string target_name;
    std::unordered_map<std::string, const FunctionDecl*> methods;
    // `type Item = int;`: resolved binding values for every associated type the
    // interface (including inherited ones) declares.
    std::unordered_map<std::string, Type> associated_bindings;
  };
  const InterfaceInfo* find_interface(const std::string& name) const;
  // `Into<int>` is a distinct interface from `Into<double>`, materialized from
  // the template the first time a type or an impl names it.
  const InterfaceInfo* instantiate_interface(const Type& type);
  std::unordered_map<std::string, InterfaceInfo> interface_templates_;
  // A generic function declaration. It is a template, not a callable: every call
  // site names the type arguments it is written for, and Sema produces one
  // ordinary function per distinct set of them.
  struct GenericFunctionInfo {
    std::string name;
    std::string symbol;  // module-qualified link name of the template
    std::vector<std::string> type_parameters;
    // Compile-time value parameters (`const N: int`). A value parameter is part
    // of the template's identity: every distinct value set is its own instance.
    std::vector<GenericValueParameter> value_parameters;
    // One entry per declared parameter: true for a value parameter, false for a
    // type parameter. Empty means every parameter is a type (legacy spelling).
    std::vector<bool> generic_parameter_order;
    std::vector<TypeBound> bounds;
    const FunctionDecl* declaration = nullptr;
    std::string module_name;
    Visibility visibility = Visibility::Public;
    SourceLocation location;
    // Position of this declaration among same-named generic overloads in its
    // module. The first overload keeps the ordinary template symbol so existing
    // mangled names stay stable; later overloads carry a suffix that keeps their
    // monomorphized symbols distinct.
    std::size_t overload_index = 0;
  };
  const GenericFunctionInfo* find_generic_function(const std::string& name) const;
  // Every generic declaration visible under `name` in declaration order. The
  // first entry is the same template find_generic_function returns; an overload
  // set has more than one entry.
  std::vector<const GenericFunctionInfo*> find_generic_functions(
      const std::string& name) const;
  // True when `type_name` has an `impl` for `interface_name`. A bound is a promise
  // the call site has to keep, so the answer is read from the same catalog the
  // dispatch tables are built from.
  bool implements_interface(const std::string& interface_name,
                            const std::string& type_name) const;
  // True when `candidate` is `base` or composes it transitively.
  bool interface_extends(const std::string& candidate,
                         const std::string& base) const;
  const ImplInfo* find_impl_info(const std::string& interface_name,
                                 const std::string& target_name) const;
  // Resolves `T::Item` / `Container::Item` using the concrete owner's impl
  // bindings (and the active override map while an impl is being validated).
  Type resolve_associated_type(const Type& type,
                               std::unordered_set<std::string>& active,
                               const SourceLocation& location, bool report);
  // Resolves `Self::Item` / `<Interface>::Item` in an interface method
  // signature against one implementation's associated-type bindings.
  Type resolve_interface_member_type(const Type& type,
                                     const InterfaceInfo& iface,
                                     const ImplInfo& impl);
  // Resolves a method call inside a monomorphized body against the interfaces
  // promised by that body's `where` bounds before falling back to the plain
  // impl table. Returns true when a bound supplied the method (or reported an
  // ambiguity between equally specific bounds).
  bool try_check_bound_method_call(CallExpr& call, const Type& receiver_type,
                                   const std::string& target,
                                   const std::string& method_name,
                                   Type& result);
  // Adds `T::Item -> concrete` substitutions derived from `where` bounds with
  // associated-type equality constraints (`where T: Iterator<Item = int>`).
  void add_bound_projection_substitutions(
      const std::vector<std::string>& type_parameters,
      const std::vector<TypeBound>& bounds,
      const std::vector<Type>& type_arguments,
      TypeSubstitution& substitution);
  // Remembers the interfaces promised by `where` bounds for a monomorphized
  // function body, so a method call on a concrete type argument prefers the
  // method supplied through its bound rather than an unrelated impl.
  void record_bound_interfaces(const FunctionDecl& declaration,
                               const std::vector<std::string>& type_parameters,
                               const std::vector<TypeBound>& bounds,
                               const std::vector<Type>& type_arguments);
  std::vector<std::string> bound_interfaces_for_current(
      const std::string& target) const;
  // The value an interface is at run time: `{ data_ptr, vtable_ptr }`.
  static Type interface_object_type(const std::string& name);
  const InterfaceInfo* interface_of(const Type& type) const;
  // True when a value of `actual` may stand where `expected` is wanted, either
  // because both are the same interface or because `actual` implements it.
  bool interface_accepts(const Type& expected, const Type& actual) const;
  // `s.area()` on an interface value: the signature comes from the interface, and
  // the call becomes a table lookup at run time.
  Type check_interface_call(CallExpr& call, const Type& receiver_type);
  // `instance.method(args)` is `Class_method(&instance, args)`: the receiver is
  // the implicit `self` argument, so the written arguments line up after it.
  // `Box.new()` and `Box::new()`: the callee names a class, not a value, so
  // the method must be `static` and receives no instance argument.
  Type check_static_call(CallExpr& call, const std::string& type_name);
  Type check_method_call(CallExpr& call, const Type& receiver_type,
                         const FunctionDecl& method,
                         const std::vector<Type>* prechecked_arguments = nullptr);
  // Selects the impl that provides `method_name` for `target` with the expected
  // destination type before the type's plain method table is consulted. Returns
  // true when the call was handled (selected or reported ambiguous); returns
  // false when no impl matches the destination type and ordinary method lookup
  // should continue.
  bool try_check_impl_method_call(CallExpr& call, const Type& receiver_type,
                                  const std::string& target,
                                  const std::string& method_name,
                                  Type& result);

  // The declared fields of every struct this checker registered, keyed by name,
  // and the struct types whose owning edges can close a cycle. One walk produces
  // both, so a later stage asks the checker instead of rebuilding the catalog
  // from the types it happens to see.
  const StructFieldTable& struct_field_table() const {
    return struct_field_table_;
  }
  const std::unordered_set<std::string>& cyclic_structs() const {
    return cyclic_structs_;
  }

 private:
  struct DeferredCleanup {
    const CallExpr* call = nullptr;
    uint64_t allocation_id = 0;
    bool transfers_owner = false;
  };
  struct ActiveBorrow {
    uint64_t allocation_id = 0;
    BorrowPathSet paths;
    bool mutable_borrow = false;
  };
  // Fills `struct_field_table_` from the registered structs and decides, per
  // struct, whether its field graph can close a cycle of owning edges.
  void analyze_struct_types();
  // Adds a compiler-created box - `@Nullable T` on a scalar, or a `Result<T, E>` -
  // to the struct catalog, once per boxed type.
  void register_generated_struct(const Type& boxed);
  // Catalogs a generic declaration under its module-qualified name and, for the
  // entry module, under its bare name. Validates the declaration's own bounds.
  void register_generic_function(const FunctionDecl& function,
                                 const std::string& module_name,
                                 bool register_bare);
  // Monomorphizes the instance one call site asks for and registers its
  // signature, returning the instance's link symbol (empty when the call cannot
  // be instantiated; a diagnostic has then been emitted).
  std::string instantiate_generic_call(
      CallExpr& call, const GenericFunctionInfo& info,
      std::vector<Type>* prechecked_arguments = nullptr,
      bool arguments_prechecked = false);
  // Chooses one template from an overload set, reports ambiguity or the reason
  // no overload applies, and monomorphizes the selected template. A single
  // candidate is delegated to instantiate_generic_call unchanged so existing
  // focused diagnostics are preserved.
  std::string resolve_generic_call(
      CallExpr& call, const std::vector<const GenericFunctionInfo*>& candidates,
      std::vector<Type>* prechecked_arguments);
  // Checks whether one candidate of an overload set applies to already-checked
  // argument types. Pure with respect to diagnostics: it fills the deduced type
  // and value arguments and returns false when the candidate does not match.
  // `generic_ok` is true when the generic argument list/deduction itself works,
  // `signature_ok` when all run-time argument types match, and `bounds_ok` when
  // the deduced type arguments satisfy the declaration's `where` clause.
  bool evaluate_generic_candidate(
      const CallExpr& call, const GenericFunctionInfo& info,
      const std::vector<Type>& argument_types, const Type& expected_result,
      std::vector<Type>& type_arguments,
      std::vector<long long>& value_arguments, bool& generic_ok,
      bool& signature_ok, bool& bounds_ok, std::string& failure);
  // Validates a declaration's `where` clause once, where it is written: each
  // constrained name has to be one of the declaration's type parameters, each
  // listed trait has to exist, and a parameter starts only one clause (`+`
  // joins traits into that clause). Reports diagnostics and returns false when
  // the clause is malformed.
  bool validate_declared_bounds(const std::string& owner_name,
                                const std::vector<std::string>& type_parameters,
                                const std::vector<TypeBound>& bounds,
                                const SourceLocation& location);
  // Checks concrete type arguments against `where` bounds. With `report` false
  // it only answers whether they hold, which is how a conditional generic impl
  // decides whether a concrete target implements its interface.
  bool verify_declared_bounds(const std::string& owner_label,
                              const std::string& owner_name,
                              const std::vector<std::string>& type_parameters,
                              const std::vector<TypeBound>& bounds,
                              const std::vector<Type>& type_arguments,
                              const SourceLocation& location,
                              bool report = true);
  // Checks each `where` bound against the concrete type the call names.
  bool verify_generic_bounds(const GenericFunctionInfo& info,
                             const std::vector<Type>& type_arguments,
                             const SourceLocation& location);

  // Catalogs one generic method template. Registration happens before the
  // interface catalog may exist, so bound validation waits for
  // `validate_generic_method_bounds` unless the catalog is already ready.
  std::string canonical_type_name(const std::string& name,
                                  const std::string& module_name) const;
  void register_generic_method_template(const GenericMethodInfo& info);
  const GenericMethodInfo* find_generic_method(const std::string& owner_name,
                                               const std::string& member) const;
  void validate_generic_method_template(const std::string& key,
                                        const GenericMethodInfo& info);
  void validate_generic_method_bounds();
  // Monomorphizes the generic method one call site asks for. The concrete
  // declaration is returned through `concrete_declaration` so the caller can
  // run the ordinary method rules (arity, argument types, borrows) against it.
  std::string instantiate_generic_method(
      CallExpr& call, const GenericMethodInfo& info,
      std::vector<Type>* prechecked_arguments = nullptr,
      const FunctionDecl** concrete_declaration = nullptr);
  // Assembles the call-facing signature of a declaration. Used for monomorphized
  // instances, whose signature has to exist before their body is checked so that
  // a recursive generic call resolves to the instance it is part of.
  FunctionSignature make_signature(const FunctionDecl& function,
                                   const std::string& symbol,
                                   const std::string& module_name) const;
  // Moves every instance produced while a program was checked into that program,
  // where lowering finds it beside the functions that were written out.
  void flush_pending_generics(Program* fallback);
  // Appends every synthesized closure to the program it was written in, then
  // clears the queue. `fallback` is used only for a closure built with no active
  // program, which no current pass does.
  void flush_pending_closures(Program* fallback);
  // Drains closures, generic instances and generic impl clones to a fixed point.
  // Checking one generated body can queue another, so one flush is not enough;
  // the pass count is bounded so a template that keeps asking for a new
  // specialization of itself fails cleanly instead of looping forever.
  void flush_generic_worklist(Program* fallback);

  void check_function(FunctionDecl& function);
  void check_statement(Stmt& statement);
  // Placement of the block currently being checked, used to validate contract
  // clauses and assign each clause its semantic scope.
  enum class VerifyBlockRole { Ordinary, FunctionBody, LoopBody };
  void check_block(BlockStmt& block,
                   VerifyBlockRole role = VerifyBlockRole::Ordinary);
  void check_variable_declaration(VariableDeclarationStmt& declaration);
  void check_seal_statement(SealStmt& statement);
  // Sealed-state helpers shared by declaration, mutation, call, return, FFI,
  // closure and aggregate boundaries.
  const Symbol* sealed_expr_root(const Expr& expr) const;
  const Symbol* sealed_value_root(const Expr& expr) const;
  const Symbol* sealed_address_root(const Expr& expr) const;
  bool is_sealed_address_expr(const Expr& expr) const;
  bool contains_unvalidated_sealed_address(const Expr& expr) const;
  const Symbol* expr_root_symbol(const Expr& expr) const;
  struct SecureSourceFacts {
    bool secure = false;
    bool released = false;
    const Symbol* released_symbol = nullptr;
  };
  SecureSourceFacts secure_source_facts(const Expr& expr) const;
  const Symbol* immutable_root_symbol_of_expr(const Expr& expr) const;
  bool is_immutable_borrow_symbol(const Symbol* symbol) const;
  bool expr_is_immutable_borrow(const Expr& expr) const;
  bool expr_originates_from_sealed_borrow(const Expr& expr) const;
  bool immutable_borrow_extraction_violation(const Expr& expr);
  bool sealed_type_recursive(const Type& raw, bool allow_owned_pointer,
                             std::unordered_set<std::string>& active);
  bool sealable_type(const Type& raw, bool allow_owned_pointer = false);
  bool sealed_value_copyable(const Type& raw);
  bool pointer_like_field_type(const Type& raw);
  std::string mutation_target_path(const Expr& expr) const;
  bool check_sealed_value_escape(const Expr& expr, const Type& expected_type,
                                 const std::string& context);
  // Source-aware readonly: `readonly T&` borrows and `T w = readonly src`
  // creates a tracked working value. Returns false when the declaration is not
  // a supported readonly form (a diagnostic has then been emitted).
  Type check_readonly_expression(ReadonlyExpr& expression);
  Type check_readonly_working_call(CallExpr& call, Symbol* receiver);
  bool checking_readonly_initializer_ = false;
  void check_destructuring(DestructuringStmt& statement);
  // Shared recursive pattern checker: one route for `switch`, `match`, `is`,
  // and destructuring so nested patterns, bindings, ownership, and diagnostics
  // agree across every construct that consumes a Pattern tree.
  struct PatternCheckContext {
    std::string construct;
    bool consuming = false;
    // A pattern over a `readonly T&` borrows its bindings instead of owning
    // them: every binding is non-consuming and installs no cleanup.
    bool borrow_bindings = false;
    bool irrefutable_only = false;
    BindingKind binding_kind = BindingKind::Let;
    std::vector<Symbol>* bindings = nullptr;
    std::unordered_set<std::string> names;
    bool had_error = false;
  };
  void check_pattern(Pattern& pattern, const Type& expected,
                     PatternCheckContext& context);
  // Declares every binding under a pattern as Error so a rejected pattern does
  // not cascade into undeclared-name diagnostics in the arm or initializer.
  void declare_pattern_bindings_as_error(Pattern& pattern,
                                         PatternCheckContext& context);
  void add_pattern_binding(Pattern& pattern, const Type& type,
                           PatternCheckContext& context,
                           bool take_ownership = true);
  void check_pattern_literal(Pattern& pattern, const Type& expected,
                             PatternCheckContext& context);
  void check_pattern_variant(Pattern& pattern, const Type& expected,
                             PatternCheckContext& context);
  void check_pattern_struct(Pattern& pattern, const Type& expected,
                            PatternCheckContext& context);
  void check_pattern_range(Pattern& pattern, const Type& expected,
                           PatternCheckContext& context);
  // Maranget-style usefulness over the recursive Pattern tree. `previous`
  // holds the unguarded patterns that come before the queried one.
  bool coverage_useful(
      const std::vector<std::vector<const Pattern*>>& matrix,
      const std::vector<const Pattern*>& query,
      const std::vector<Type>& columns);
  bool pattern_is_useful(const Pattern& pattern,
                         const std::vector<const Pattern*>& previous,
                         const Type& subject_type);
  bool patterns_are_exhaustive(const std::vector<const Pattern*>& patterns,
                               const Type& subject_type);
  void check_assignment(AssignmentStmt& assignment);
  void check_compound_assignment(CompoundAssignmentStmt& assignment);
  void check_if(IfStmt& statement);
  void check_verify(VerifyStmt& statement);
  void check_while(WhileStmt& statement);
  void check_for(ForStmt& statement);
  void check_for_in(ForInStmt& statement);
  void check_task_scope(TaskScopeStmt& statement);
  void check_stream_for(StreamForStmt& statement);
  void check_timeout(TimeoutStmt& statement);
  void check_switch(SwitchStmt& statement);
  void check_match_statement(MatchStmt& match);
  // `match subject { pattern [if guard] => value, ... }`. Every arm produces the
  // same type, the payload a pattern binds lives only in that arm's guard and
  // body, and an enum or ADT subject must cover every variant it can hold.
  Type check_match(MatchExpr& match);
  void check_break(BreakStmt& statement);
  void check_continue(ContinueStmt& statement);
  void check_return(ReturnStmt& statement);
  // Recognises `return <local aggregate>` where the declared type is a managed
  // pointer, and marks the binding for promotion. Runs before the ordinary
  // expression check, whose answers describe a stack binding and would abort on
  // exactly the shapes promotion exists for.
  bool promote_returned_local(ReturnStmt& statement);
  void check_deferred_cleanup(DeferredCleanupStmt& statement);
  bool has_pending_deferred_release(uint64_t allocation_id) const;
  bool reject_move_after_defer(const Symbol& source,
                               const SourceLocation& location,
                               const char* action);

  Type check_expression(Expr& expr);
  Type check_closure(ClosureExpr& closure);
  // Returns a description when `expr` is a closure (or a binding holding one)
  // that captures storage bounded by the defining activation, and empty when
  // the value may safely escape its defining frame.
  std::string closure_escape_reason(const Expr& expr) const;
  // `attempt <expr> fetch_error { ... }`, `attempt { ... } fetch_error { ... }`,
  // and the bare `attempt <expr>` that bubbles. Checks the Result subject, the
  // error variants each arm names, exhaustiveness, and that every arm leaves
  // control.
  Type check_attempt(AttemptExpr& attempt);
  // `propagate expr`: explicit early return for Result errors and Option
  // absence. Resolves an `Into<T>` error conversion when the source and target
  // error types differ and records its link symbol on the expression.
  Type check_propagate(PropagateExpr& expr);
  std::string find_propagate_conversion(const Type& source_error,
                                        const Type& target_error,
                                        const SourceLocation& location,
                                        bool& ambiguous);
  Type check_grouped_attempt(AttemptExpr& attempt);
  // The arm list every attempt form shares: variant resolution, exhaustiveness,
  // the implicit `error` binding, and terminality.
  // `require_termination` is true for the inline form, where an arm must produce the
  // assigned value, and false for a grouped block, where an arm may simply return to
  // the statement after the block.
  void check_attempt_arms(std::vector<AttemptArm>& arms, const Type& error_type,
                          const Type& value_type, const SourceLocation& location,
                          bool require_termination);
  Type check_indirect_call(CallExpr& call);
  const Symbol* lookup_symbol_or_capture(const std::string& name);
  bool try_degrade_to_c_fn_ptr(Expr& expr, const Type& expected_c_fn_type,
                               const SourceLocation& location);
  Type check_launch(LaunchExpr& expr);
  Type check_call(CallExpr& call);
  Type check_external_call(CallExpr& call, const FunctionSignature& signature);
  Type check_array_literal(ArrayLiteralExpr& expr);
  Type check_tuple_literal(TupleLiteralExpr& expr);
  Type check_index_expr(IndexExpr& expr);
  Type check_member_access(MemberAccessExpr& expr);
  Type check_struct_init(StructInitExpr& expr);

  void require_type(const Expr& expr, Type expected, const char* context);
  bool block_can_fall_through(const BlockStmt& block) const;
  SymbolTable loop_exit_state_after_defer() const;
  bool field_path(const Expr& expression, std::string& root,
                  std::string& path) const;
  // Resolves the struct type at a dotted field path (leading dot allowed).
  Type type_at_field_path(const Type& type, const std::string& path);
  // Records a field assignment and propagates completion to enclosing aggregates
  // once every child of an aggregate is initialized.
  void mark_field_initialized(const std::string& root, const std::string& path);
  const Symbol* find_borrow_origin(const Expr& expression) const;
  BorrowPathSet find_borrow_paths(const Expr& expression) const;
  // A borrow's originating binding must still exist and refer to the same
  // allocation; borrowed parameters are their own origin inside a function.
  bool borrow_owner_is_live(const Symbol& borrow) const;
  std::string borrow_owner_name(const Symbol& origin) const;
  bool active_borrow_conflicts(uint64_t allocation_id,
                               const BorrowPathSet& paths,
                               bool requested_mutable) const;
  bool has_live_mutable_access(uint64_t allocation_id,
                               const BorrowPathSet& paths) const;
  void consume_field_move(Expr& expression, const Type& value_type);
  // True when the expression denotes a shallow copy of a container-owned
  // element (`list_get`/`list_get_checked`, or a binding/field derived from one).
  bool is_stored_element_view(const Expr& expression) const;
  // True when the type owns storage that must be destroyed or released:
  // owning pointers/text/arrays/containers, user-`Drop` structs, and
  // aggregates containing any of those. Raw pointer and scalar views do not.
  bool type_requires_owned_storage(const Type& type) const;
  bool type_requires_owned_storage(
      const Type& type, std::unordered_set<std::string>& active) const;
  // Method and static-method calls pass owned arguments with the same transfer
  // contract as free function calls: owned text, owned arrays and owning pointer
  // parameters move their value to the callee and stand the caller's cleanup
  // down. `parameter_offset` skips the implicit receiver for instance methods.
  void transfer_method_arguments(CallExpr& call,
                                 const std::vector<Parameter>& parameters,
                                 const std::vector<Type>& parameter_types,
                                 const std::vector<Type>& argument_types,
                                 size_t parameter_offset);
  // Rejects a write through an explicitly immutable borrowed pointer or field.
  // Raw pointers produced by `&` are not explicit borrows, but the storage
  // they address still belongs to the binding the address was taken from.
  // This reports a write through a pointer whose pointee was declared
  // immutable, which is the pointer form of assigning to a `let`.
  bool write_through_immutable_borrow(const Expr& target,
                                      std::string& subject,
                                      bool& is_field) const;
  bool write_through_immutable_pointer(const Expr& target,
                                       std::string& subject) const;
  // True when this expression is a direct projection of a borrowed aggregate
  // field. Such a pointer must stay inside its aggregate contract, because a
  // raw copy would carry no owner/lifetime metadata.
  bool borrowed_field_pointer(const Expr& expression,
                              bool& mutable_borrow) const;
  // Records a read/write/escape/alias of a current borrowed parameter.
  void record_parameter_use(const Expr& expression, uint8_t effect);
  // Merges the callee's summary for one argument into the current function's
  // parameter summary. Unknown/external callees contribute all effects.
  void merge_callee_effects(const FunctionSignature& signature, size_t index,
                            const Expr& argument);
  void publish_function_effects(const FunctionDecl& function);
  // True when a struct type contains a borrowed field at any nesting depth.
  bool contains_borrowed_field(const Type& type) const;
  bool contains_borrowed_field(const Type& type,
                               std::unordered_set<std::string>& active) const;
  // True when a value owns or borrows something whose release cannot be left to
  // the collector or to a bulk-storage free. Such values are only supported in
  // lexical aggregates whose generated destruction walks their fields.
  bool requires_deterministic_cleanup(const Type& type) const;
  bool requires_deterministic_cleanup(
      const Type& type, std::unordered_set<std::string>& active) const;
  // True when a type contains a managed reference that must stay reachable by
  // the collector. Secure storage has no rooted allocation contract, so such
  // payloads cannot be released there.
  bool contains_managed_reference(const Type& type) const;
  // True when destroying a value of this type releases storage: owned text, an
  // owned or dynamic buffer, a counted or managed reference, or a struct that
  // carries one. Passing such a value across the FFI boundary hands that release
  // to the C side, so Sema must not also keep the caller's teardown.
  bool type_owns_release(const Type& type) const;
  bool type_owns_release(const Type& type,
                         std::unordered_set<std::string>& active) const;
  // True when any field of this aggregate was declared `shared` or `borrow`. Such
  // a field carries a lifetime the type alone does not show, so an allocation
  // whose payload holds one cannot be bulk-released.
  bool contains_qualified_field(const Type& type) const;
  bool contains_managed_reference(
      const Type& type, std::unordered_set<std::string>& active) const;
  const std::vector<BorrowTarget>& aggregate_borrows_for(const Expr& expr) const;
  void validate_aggregate_borrow_lifetime(const std::vector<BorrowTarget>& borrows,
                                          size_t target_depth,
                                          const SourceLocation& location);

  // Struct catalog lookup helpers. `name` may be module-qualified; a bare name
  // first resolves against the module currently being checked, then against the
  // root module's catalog.
  const StructInfo* find_struct(const std::string& name) const;
  const TypeAliasInfo* find_type_alias(const std::string& name) const;
  Type instantiate_generic_struct(const GenericStructInfo& info,
                                  const std::vector<Type>& type_args,
                                  const SourceLocation& location,
                                  std::unordered_set<std::string>& active,
                                  bool behind_pointer);
  // The bounded-monomorphization front door. Every generic instantiation and
  // every type resolution that can reach one calls this before doing any work:
  // a type argument nested more than 32 levels, a synchronous chain more than 32
  // steps deep, or a template already past its instantiation budget is rejected
  // with a diagnostic instead of being allowed to grow forever. `charge` spends
  // one unit of the template's budget as part of the admission, which the struct
  // and enum doors use for requests made from inside another instantiation: those
  // are re-resolutions of a field tree, and a recursion can repeat them forever
  // without ever naming a new spelling.
  bool admit_instantiation(const std::string& template_key,
                           const std::vector<Type>& type_args,
                           const SourceLocation& location, bool charge);
  // Charges one concrete instance against the template's monotonic budget. Called
  // only when an instance is about to be created, never per call site.
  bool reserve_generic_instance(const std::string& template_key,
                                const SourceLocation& location);
  // Catalogs a generic `impl` block as a template and, once the program has asked
  // for concrete targets, clones its methods for each of them.
  void register_generic_impl(const ImplDecl& impl, Program& program);
  void instantiate_generic_impls(const std::string& base,
                                 const std::string& canonical,
                                 const std::vector<Type>& type_args);
  void flush_generic_impl_instances();
  Type instantiate_generic_enum(const GenericEnumInfo& info,
                                const std::vector<Type>& type_args,
                                const SourceLocation& location,
                                std::unordered_set<std::string>& active,
                                bool behind_pointer);
  void resolve_non_generic_adts(const Program& program,
                                const std::string& module_name,
                                bool register_bare);
  Type check_adt_constructor(CallExpr& call, const std::string& base_name,
                             const std::string& variant_name);
  Type check_adt_method_call(CallExpr& call, const Type& receiver_type);

  // Expands struct names in an annotation into structs carrying their field
  // layout, recursively through arrays and tuples. A struct parsed from source
  // is only a name, and lowering cannot lay out or index a struct without its
  // fields; resolving here keeps the parser free of catalog knowledge.
  Type resolve_aggregate_type(const Type& type);
  Type resolve_aggregate_type(const Type& type,
                              std::unordered_set<std::string>& active,
                              bool behind_pointer = false);

  // Resolves a declaration's annotation and records it back on the AST node so
  // lowering sees the same type semantic analysis checked.
  void resolve_declaration_types(FunctionDecl& function);

  // Declarations the parser removed for this target, keyed by name (`Owner.member`
  // for members). When ordinary lookup fails, these turn a bare "undefined"
  // diagnostic into NRQ2017 naming the `@cfg(...)` that excluded the declaration.
  struct ExcludedDeclInfo {
    const Program::ExcludedDecl* declaration = nullptr;
    std::string module_name;
  };
  std::unordered_map<std::string, std::vector<ExcludedDeclInfo>>
      excluded_decls_;
  // One NRQ2017 per excluded declaration and source line: an annotation and a
  // struct initializer on the same `let` line name the same missing type.
  std::unordered_set<std::string> reported_excluded_decls_;
  void register_excluded_declarations(const Program& program,
                                      const std::string& module_name);
  bool report_excluded_declaration(
      std::initializer_list<std::string> candidates,
      const SourceLocation& location);

  // Looks a function up by the spelling used at the call site, falling back to
  // the current module's namespace for unqualified names.
  const FunctionSignature* find_function(const std::string& name) const;
  // A generic call's resolved symbol names the monomorphized instance, whose
  // signature carries the ownership and resource-domain semantics of the
  // instantiation; spelling the uninstantiated callee would lose them.
  const FunctionSignature* find_call_signature(const CallExpr& call) const;
  std::string resolve_module_alias(const std::string& name) const;
  bool is_suppressed_module_qualifier(const std::string& name) const;

  DiagnosticEngine& diagnostics_;
  // Target the platform builtins fold against. Defaults to the host platform.
  TargetPlatform target_platform_ = default_target_platform();
  nve::NvePolicy nve_policy_;
  nve::ffi::TrustPolicy nve_trust_policy_;
  nve::CapabilityRuntimePolicy capability_runtime_policy_;
  SymbolTable symbols_;
  Type current_return_type_;
  // Result types of the `attempt` expressions whose arms are being checked; a
  // `fallback` yields to the innermost one.
  std::vector<Type> attempt_result_types_;
  // The grouped attempt currently being checked: the error type its bubbles agree
  // on, and the value type its `resolve` statements produce.
  struct AttemptGroup {
    Type error_type;
    Type value_type;
  };
  std::vector<AttemptGroup> attempt_group_stack_;
  // Labels declared inside each active group body (nested groups excluded), so a
  // `goto` can be rejected for crossing an attempt boundary.
  std::vector<std::unordered_set<std::string>> attempt_group_labels_;
  // Every label that lives inside some group of the current function.
  std::unordered_set<std::string> labels_inside_groups_;
  // How many grouped attempt bodies enclose the statement being checked. Inside
  // one, a fallible call is only ever reached through `attempt <expr>`.
  int attempt_group_depth_ = 0;
  // How many missing-`attempt` reports the body currently being checked produced,
  // so the block itself does not also complain that its handler is unreachable.
  int missing_attempt_prefix_count_ = 0;
  bool current_return_shared_ = false;
  std::string current_return_resource_domain_;
  std::string current_return_borrow_parameter_;
  uint64_t current_return_borrow_allocation_id_ = 0;
  bool current_return_mutable_borrow_ = false;
  int loop_depth_ = 0;
  // Verification-contract placement context.
  std::vector<VerifyBlockRole> verify_block_roles_;
  bool current_function_has_self_ = false;
  // The declaration whose body is currently being checked; generated closures
  // and thunks inherit its capability requirements and exemption.
  const FunctionDecl* current_function_decl_ = nullptr;
  bool allow_old_in_condition_ = false;
  bool allow_result_in_condition_ = false;
  // Labels of the function currently being checked. Collected from the whole body
  // before the first statement is checked, because `goto` may name a label that
  // appears later in the function.
  std::vector<std::string> function_labels_;
  // `break` leaves a `switch` as it leaves a loop, while `continue` still needs an
  // enclosing loop: the two depth counts stay separate for that reason.
  int switch_depth_ = 0;
  std::vector<std::vector<SymbolTable>> loop_break_states_;
  std::vector<std::vector<SymbolTable>> loop_continue_states_;
  std::vector<std::size_t> loop_deferred_scope_depths_;
  std::string current_module_;
  // The unit whose members the code being checked may reach: a function is
  // written in one unit even when a call site in another monomorphizes it.
  std::string checked_module_;
  // Per-importing-module namespace bindings (`importing_mod -> (local_name -> canonical_target)`).
  std::unordered_map<std::string, std::unordered_map<std::string, std::string>>
      module_import_bindings_;
  // Default stems/canonical module names replaced by an explicit `as alias` in a
  // given importing module, so the unaliased stem is not reachable there.
  std::unordered_map<std::string, std::unordered_set<std::string>>
      module_suppressed_names_;
  // Canonical modules whose public exports are unqualified candidates in an
  // importing module. Every non-selective import participates, including an
  // aliased import: `import android as mobile;` still exposes `RecyclerView`
  // unqualified while `mobile.RecyclerView` remains the explicit route.
  std::unordered_map<std::string, std::vector<std::string>>
      module_unqualified_imports_;
  // Bare names imported with `import module.item;` in each importing module.
  // These are explicit and take priority over whole-module unqualified names.
  std::unordered_map<std::string, std::unordered_set<std::string>>
      module_selective_names_;
  // Deduplicates ambiguity diagnostics for one importing module and name.
  mutable std::unordered_set<std::string> reported_import_ambiguities_;
  // Deduplicates NRQ4001 warnings so a folded or re-checked expression reports
  // its redundant qualification once per source position.
  mutable std::unordered_set<std::string> reported_redundant_qualifications_;
  // What resolving a bare name through the import-aware lookup order would find
  // without reporting any diagnostic. Warning detection uses this probe instead
  // of the ordinary finders because those emit NRQ3042 on ambiguous imports.
  enum class BareBindingStatus { Missing, Unique, Ambiguous };
  struct BareBindingProbe {
    BareBindingStatus status = BareBindingStatus::Missing;
    std::string identity;
  };
  template <typename Map, typename Predicate, typename Identity>
  BareBindingProbe probe_bare_binding(const Map& catalog,
                                      const std::string& bare,
                                      Predicate is_public,
                                      Identity identity) const {
    const auto resolved_entry = [&](const typename Map::value_type& entry) {
      BareBindingProbe probe;
      probe.status = BareBindingStatus::Unique;
      probe.identity = identity(entry.second);
      return probe;
    };
    if (!current_module_.empty()) {
      const auto local = catalog.find(current_module_ + "." + bare);
      if (local != catalog.end()) return resolved_entry(*local);
    }
    if (is_selectively_imported(bare)) {
      const auto selective = catalog.find(bare);
      if (selective != catalog.end()) return resolved_entry(*selective);
    }
    const auto imports = module_unqualified_imports_.find(current_module_);
    if (imports != module_unqualified_imports_.end()) {
      std::vector<std::string> matches;
      for (const std::string& module : imports->second) {
        const std::string key = module + "." + bare;
        const auto entry = catalog.find(key);
        if (entry == catalog.end() || !is_public(entry->second)) continue;
        if (std::find(matches.begin(), matches.end(), key) == matches.end())
          matches.push_back(key);
      }
      if (matches.size() > 1)
        return BareBindingProbe{BareBindingStatus::Ambiguous, {}};
      if (matches.size() == 1)
        return resolved_entry(*catalog.find(matches.front()));
    }
    const auto fallback = catalog.find(bare);
    if (fallback != catalog.end()) return resolved_entry(*fallback);
    return {};
  }
  // Rewrites a written qualified spelling through the importing module's import
  // binding table. Returns false when its first segment is not an imported
  // module binding, which means the qualification is not redundant-by-import.
  bool rewrite_import_qualification(const std::string& written,
                                    std::string& canonical,
                                    std::string& bare) const;
  // True when a local or enclosing captured binding would intercept the bare
  // spelling before import-aware lookup reaches the catalog entry.
  bool bare_identifier_is_shadowed(const std::string& name) const;
  // Emits NRQ4001 for `written` at the root token location, underlining the
  // written qualification and suggesting `replacement`.
  void report_redundant_qualification(const std::string& written,
                                      const std::string& replacement,
                                      const SourceLocation& location);
  // Every symbol of a generic function template set under `key`, in the order
  // find_generic_functions returns them. Used to compare qualified and bare
  // template identity without triggering ambiguity diagnostics.
  std::vector<std::string> generic_function_identities(
      const std::string& key, bool require_public) const;
  struct BareGenericProbe {
    BareBindingStatus status = BareBindingStatus::Missing;
    std::vector<std::string> identities;
  };
  BareGenericProbe probe_bare_generic_functions(
      const std::string& bare) const;
  // True for names that the checker intercepts as language builtins before any
  // user-function lookup, so qualification cannot be dropped safely.
  static bool bare_callee_is_builtin(const std::string& name);
  // Renders type arguments in source-like form for warning messages. Types
  // declared in the current module carry its canonical prefix internally, so
  // that prefix is stripped to match how the module's own source spells them.
  std::string format_type_arguments(const std::vector<Type>& arguments) const;
  // Warning hooks for each expression shape that carries a module-qualified
  // reference. Each checks availability, identity and shadowing before warning.
  void warn_redundant_call_qualification(const CallExpr& call);
  void warn_redundant_generic_call_qualification(
      const CallExpr& call,
      const std::vector<const GenericFunctionInfo*>& qualified);
  void warn_redundant_variant_qualification(
      const std::string& written_base, const std::string& variant,
      const std::vector<Type>& type_arguments, bool generic_enum,
      const SourceLocation& location);
  void warn_redundant_static_call_qualification(const CallExpr& call,
                                                const std::string& type_name,
                                                const std::string& member);
  void warn_redundant_const_qualification(const std::string& written,
                                          const std::string& base_name,
                                          const std::string& member,
                                          const SourceLocation& location);
  void warn_redundant_struct_init_qualification(
      const StructInitExpr& expr, const std::string& written_struct);
  // Finds a public export `name` in one of `current_module_`'s unqualified
  // imported modules. A single candidate returns its catalog entry; two or more
  // candidates emit NRQ3042 and return null so no arbitrary winner is chosen.
  template <typename Map, typename Predicate>
  const typename Map::mapped_type* find_imported_export(
      const Map& catalog, const std::string& name, Predicate is_public,
      const char* kind) const {
    const auto imports = module_unqualified_imports_.find(current_module_);
    if (imports == module_unqualified_imports_.end()) return nullptr;
    std::vector<std::string> matches;
    for (const std::string& module : imports->second) {
      const std::string key = module + "." + name;
      const auto entry = catalog.find(key);
      if (entry == catalog.end() || !is_public(entry->second)) continue;
      if (std::find(matches.begin(), matches.end(), key) == matches.end())
        matches.push_back(key);
    }
    if (matches.empty()) return nullptr;
    if (matches.size() == 1) return &catalog.find(matches.front())->second;
    std::sort(matches.begin(), matches.end());
    const std::string dedup_key = current_module_ + "|" + kind + "|" + name;
    if (reported_import_ambiguities_.insert(dedup_key).second) {
      std::string modules;
      for (const std::string& key : matches) {
        if (!modules.empty()) modules += ", ";
        modules += "'" + key.substr(0, key.size() - name.size() - 1) + "'";
      }
      diagnostics_.error(
          diag::kAmbiguousImport, SourceLocation{},
          "ambiguous " + std::string(kind) + " '" + name +
              "' is exported by multiple imported modules (" + modules +
              "); qualify it as '" + matches.front() + "'");
    }
    return nullptr;
  }
  bool is_selectively_imported(const std::string& name) const {
    const auto it = module_selective_names_.find(current_module_);
    return it != module_selective_names_.end() && it->second.count(name) != 0;
  }
  uint64_t next_allocation_id_ = 1;
  // Monotonic identity for each tracked arena/pool. It is deliberately a
  // separate namespace from allocation ids so every reset/destroy check can
  // name the arena lifetime without conflating it with a pointer owner.
  int next_arena_id_ = 1;
  bool checking_deferred_cleanup_ = false;
  bool checking_lvalue_ = false;
  // Set while checking the operand of `&`, so creating a borrow does not also
  // report an ordinary overlapping read.
  bool checking_borrow_operand_ = false;
  // Recursion bounds for statements and expressions. Deep source is rejected
  // by the parser first; generated or desugared trees are stopped here instead
  // of exhausting the checker's stack. Expression checking uses a much larger
  // per-frame stack than block/statement dispatch, so its bound is tighter.
  static constexpr int kMaxCheckStatementDepth = 256;
  static constexpr int kMaxCheckExpressionDepth = 64;
  int check_statement_depth_ = 0;
  int check_expression_depth_ = 0;
  bool check_statement_depth_reported_ = false;
  bool check_expression_depth_reported_ = false;
  void report_statement_depth_limit(SourceLocation location);
  void report_expression_depth_limit(SourceLocation location);
  class CheckStatementDepthGuard {
   public:
    explicit CheckStatementDepthGuard(TypeChecker& checker) : checker_(checker) {
      ++checker_.check_statement_depth_;
    }
    ~CheckStatementDepthGuard() { --checker_.check_statement_depth_; }
    CheckStatementDepthGuard(const CheckStatementDepthGuard&) = delete;
    CheckStatementDepthGuard& operator=(const CheckStatementDepthGuard&) = delete;

   private:
    TypeChecker& checker_;
  };
  class CheckExpressionDepthGuard {
   public:
    explicit CheckExpressionDepthGuard(TypeChecker& checker) : checker_(checker) {
      ++checker_.check_expression_depth_;
    }
    ~CheckExpressionDepthGuard() { --checker_.check_expression_depth_; }
    CheckExpressionDepthGuard(const CheckExpressionDepthGuard&) = delete;
    CheckExpressionDepthGuard& operator=(const CheckExpressionDepthGuard&) = delete;

   private:
    TypeChecker& checker_;
  };
  // Literal range context: an unsuffixed literal above INT64_MAX is accepted
  // only as the direct operand of a uint64 cast or negated to INT64_MIN, and a
  // signed suffix literal may reach max+1 only when directly negated.
  bool casting_to_uint64_ = false;
  bool negating_literal_ = false;
  // Borrows already claimed by earlier arguments of the call currently being
  // checked. This makes argument ordering obey the same exclusivity rule as
  // live lexical borrows.
  std::vector<ActiveBorrow> active_call_borrows_;
  // Effect summary for the function body currently being checked.
  bool tracking_function_effects_ = false;
  std::vector<uint8_t> current_parameter_effects_;
  std::unordered_map<std::string, size_t> current_parameter_indices_;
  // Borrowed-field origins recovered from struct initializers, keyed by the
  // initializer expression so nested aggregates can contribute transitively.
  std::unordered_map<const Expr*, std::vector<BorrowTarget>> aggregate_borrows_;
  // Set while checking the base of a member access. A container element has no
  // value of its own, so `ps[i]` is only a legal expression when it is claimed
  // as the base of `ps[i].field`.
  bool checking_soa_column_base_ = false;
  // True while checking the base of a member access, which is not a whole-value
  // use of a partially initialized aggregate.
  bool checking_aggregate_base_ = false;
  // Names proven null/non-null by a branch condition. Only facts that hold on
  // every execution path reaching that branch are retained.
  struct NullFacts {
    std::unordered_set<std::string> nonnull;
    std::unordered_set<std::string> null;
  };
  NullFacts null_facts_for(const Expr& expr, bool truth) const;
  void apply_null_facts(const NullFacts& facts);
  // Names proven non-null in the current branch; branch-scoped, cleared on assignment.
  std::unordered_set<std::string> nonnull_proven_;
  std::vector<std::vector<DeferredCleanup>> deferred_calls_;
  std::unordered_map<std::string, FunctionSignature> functions_;
  // The `Result<T, E>` a constructor in the current initializer or return
  // expression is building. Empty when the destination is not a Result.
  Type expected_result_type_;
  // Expected type of the expression currently being checked (for inferring
  // generic struct/ADT type arguments from a variable annotation or return type).
  Type expected_value_type_;
  std::unordered_map<std::string, StructInfo> structs_;
  std::unordered_map<std::string, TypeAliasInfo> type_aliases_;
  std::string entry_module_;
  std::unordered_map<std::string, GenericStructInfo> generic_structs_;
  // Generic impl templates, keyed by `<interface> for <target>`, and the concrete
  // struct instances the program asked for, in the order they appeared. The
  // instance list is the work queue for per-target method cloning.
  std::unordered_map<std::string, GenericImplInfo> generic_impls_;
  std::unordered_set<std::string> reported_duplicate_generic_impls_;
  std::unordered_set<std::string> instantiated_generic_impl_targets_;
  std::vector<std::tuple<std::string, std::string, std::vector<Type>>>
      instantiated_generic_structs_;
  std::vector<PendingGenericImplMethod> pending_generic_impl_methods_;
  // Enum, ADT, const and class catalogs, keyed by the name a declaration introduced.
  std::unordered_map<std::string, EnumInfo> enums_;
  std::unordered_map<std::string, GenericEnumInfo> generic_enums_;
  std::unordered_map<std::string, AdtInfo> adts_;
  std::unordered_set<std::string> instantiating_structs_;
  std::unordered_set<std::string> instantiating_adts_;
  std::unordered_map<std::string, ConstInfo> consts_;
  std::unordered_map<std::string, ClassInfo> classes_;
  std::unordered_map<std::string, AsyncInfo> async_functions_;
  std::unordered_map<std::string, InterfaceInfo> interfaces_;
  std::unordered_map<std::string, ImplInfo> impls_;
  // Active associated-type binding overrides while an impl's signatures are
  // being compared against the interface contract, keyed by `Owner::Member`,
  // `InterfaceName::Member`, and bare member name.
  const std::unordered_map<std::string, Type>* active_associated_bindings_ =
      nullptr;
  // Associated-type bindings of the impl block a method body was written in,
  // kept per function so `Self::Item` still resolves when the body is checked
  // later, outside `check_impls`.
  std::unordered_map<
      const FunctionDecl*,
      std::shared_ptr<const std::unordered_map<std::string, Type>>>
      associated_bindings_by_function_;
  // Programs whose interface declarations were already cataloged in this check;
  // the driver calls `register_interfaces` twice per module, and re-running the
  // pass would repeat composition/conflict diagnostics.
  std::unordered_set<const Program*> registered_interface_programs_;
  // The built-in `Drop` interface's one method signature. The compiler owns it,
  // because teardown is part of the language rather than something a program
  // declares: `impl Drop for T { function drop() { ... } }` is enough to opt a
  // type into a user destructor.
  std::unique_ptr<FunctionDecl> builtin_drop_signature_;
  // The destructor each type provided with `impl Drop`, keyed by the type name.
  // Lowering reads the method through the AST link; the checker keeps the
  // declaration so it can answer `find_destructor` and reject manual calls.
  std::unordered_map<std::string, const FunctionDecl*> destructors_;
  // True for the language's own `Drop`, whether it was synthesized or (in an
  // older source) declared by hand.
  bool is_drop_interface(const std::string& name) const;
  const FunctionDecl* find_destructor(const std::string& type_name) const;
  // Ownership predicates are members because a `Drop` implementation on a
  // struct makes that struct an owned element even when its fields hold no
  // resource directly.
  std::string cleanup_for_type(const Type& type) const;
  bool contains_owned_resource(const Type& type) const;
  bool is_owned_element_type(const Type& type) const;
  bool is_owned_element_type(const Type& type,
                             std::unordered_set<std::string>& active) const;
  // Compile-time evaluation and static assertions (implemented in Comptime.cpp).
  // The evaluator is a nested class so it can read the checker's catalogs while
  // keeping its budgets and call stack local to one evaluation.
  class ComptimeEvaluator;
  struct PendingConstInfo {
    const ConstDecl* decl = nullptr;
    std::string module_name;
    std::vector<std::string> keys;
    enum class State { Pending, Evaluating, Done, Failed } state = State::Pending;
  };
  std::unordered_map<std::string, PendingConstInfo> pending_consts_;
  // Maps both the qualified key and the bare entry-module alias to the primary
  // pending key, so evaluation is shared between the two spellings.
  std::unordered_map<std::string, std::string> pending_const_alias_;
  bool checking_comptime_function_ = false;
  bool checking_async_function_ = false;
  // Registers a module's const declarations without evaluating them yet; values
  // are produced on demand so forward and cross-module references work.
  void declare_consts_in_module(Program& program, bool register_bare);
  bool ensure_const_evaluated(const std::string& qualified_key);
  void evaluate_pending_consts();
  void evaluate_static_asserts(Program& program);
  void check_static_assert_call(CallExpr& call);
  bool comptime_type_supported(const Type& type) const;
  // True when every nominal part of a resolved type names a declaration that
  // exists. `resolve_aggregate_type` leaves an undeclared name as an empty
  // nominal struct so ordinary checking can report it in context; type
  // introspection must reject that placeholder instead of measuring it.
  bool introspection_type_known(const Type& type) const;
  bool check_comptime_introspection(CallExpr& call);
  bool check_platform_builtin(CallExpr& call);
  bool eval_comptime_expression(const Expr& expr, const Type& expected,
                                FoldedConstant& out, std::string& error);
  StructFieldTable struct_field_table_;
  std::unordered_set<std::string> cyclic_structs_;

  // Active AST Program receiving synthesized closure functions and env structs.
  Program* current_program_ = nullptr;
  const BlockStmt* current_function_body_ = nullptr;
  // Interface bounds in force for a monomorphized function body, keyed by the
  // body being checked: concrete type name -> bound interface names.
  std::unordered_map<const BlockStmt*,
                     std::vector<std::pair<std::string, std::string>>>
      bound_interfaces_by_body_;
  uint64_t next_closure_id_ = 0;
  bool inferring_closure_return_ = false;
  std::vector<PendingClosureFunction> pending_closure_functions_;
  std::unordered_set<std::string> generated_fn_thunks_;
  std::string ensure_function_ref_thunk(const FunctionSignature& sig,
                                        const SourceLocation& location);

  struct EnclosingFrame {
    SymbolTable symbols;
    const BlockStmt* body = nullptr;
    Type return_type;
    bool return_shared = false;
    std::string return_resource_domain;
    std::string return_borrow_parameter;
    uint64_t return_borrow_allocation_id = 0;
    bool return_mutable_borrow = false;
    bool inferring_closure_return = false;
    int loop_depth = 0;
    int switch_depth = 0;
    std::vector<std::string> function_labels;
    std::vector<std::vector<DeferredCleanup>> deferred_calls;
    bool tracking_function_effects = false;
    std::vector<uint8_t> parameter_effects;
    std::unordered_map<std::string, size_t> parameter_indices;
    std::unordered_set<std::string> nonnull_proven;
    bool is_closure = false;
  };
  struct ActiveClosure {
    std::vector<ClosureExpr::Capture> captures;
    std::unordered_set<std::string> captured_names;
  };
  std::vector<EnclosingFrame> enclosing_frames_;
  std::vector<ActiveClosure> active_closures_;

  // Everything check_function() overwrites for the body it is checking. A body can
  // be checked while another one is: a generic call monomorphizes its instance and
  // checks it on the spot, so the outer function's state is saved and restored
  // around every check instead of being assumed to be the outermost one.
  struct FunctionStateSnapshot {
    const BlockStmt* current_function_body = nullptr;
    std::vector<std::string> function_labels;
    int loop_depth = 0;
    int switch_depth = 0;
    std::vector<VerifyBlockRole> verify_block_roles;
    bool function_has_self = false;
    bool allow_old_in_condition = false;
    bool allow_result_in_condition = false;
    std::vector<std::vector<SymbolTable>> loop_break_states;
    std::vector<std::vector<SymbolTable>> loop_continue_states;
    std::vector<std::size_t> loop_deferred_scope_depths;
    Type return_type;
    bool return_shared = false;
    std::string return_resource_domain;
    std::string return_borrow_parameter;
    uint64_t return_borrow_allocation_id = 0;
    bool return_mutable_borrow = false;
    bool tracking_function_effects = false;
    std::vector<uint8_t> parameter_effects;
    std::unordered_map<std::string, size_t> parameter_indices;
    std::vector<Type> attempt_result_types;
    std::vector<AttemptGroup> attempt_groups;
    std::vector<std::unordered_set<std::string>> attempt_group_labels;
    std::unordered_set<std::string> labels_inside_groups;
    int attempt_group_depth = 0;
    int missing_attempt_prefix_count = 0;
    std::unordered_set<std::string> nonnull_proven;
    std::vector<ActiveBorrow> active_call_borrows;
    std::vector<std::vector<DeferredCleanup>> deferred_calls;
    Type expected_value_type;
    Type expected_result_type;
    std::string checked_module;
    SymbolTable symbols;
    std::vector<EnclosingFrame> enclosing_frames;
    std::vector<ActiveClosure> active_closures;
    std::string current_module;
    bool checking_comptime_function = false;
    bool checking_async_function = false;
    const FunctionDecl* current_function_decl = nullptr;
    const std::unordered_map<std::string, Type>* active_associated_bindings =
        nullptr;
  };
  FunctionStateSnapshot capture_function_state() const;
  void restore_function_state(FunctionStateSnapshot& state);

  // Puts the enclosing function's state back on every exit path, including an
  // early return such as a foreign declaration: an instance is checked while its
  // caller is still being checked, and the caller must be left untouched.
  class FunctionStateGuard {
   public:
    explicit FunctionStateGuard(TypeChecker& checker)
        : checker_(checker), state_(checker.capture_function_state()) {}
    ~FunctionStateGuard() { checker_.restore_function_state(state_); }
    FunctionStateGuard(const FunctionStateGuard&) = delete;
    FunctionStateGuard& operator=(const FunctionStateGuard&) = delete;

   private:
    TypeChecker& checker_;
    FunctionStateSnapshot state_;
  };

  std::unordered_map<std::string, GenericFunctionInfo> generic_functions_;
  // Second and later same-named generic templates, keyed like the primary map.
  // Kept separate so every existing single-template lookup and the import
  // ambiguity helper continue to see one public entry per module and name.
  std::unordered_map<std::string, std::vector<GenericFunctionInfo>>
      generic_function_overloads_;
  // Generic method templates keyed by `<owner canonical>::<member name>`.
  std::unordered_map<std::string, GenericMethodInfo> generic_methods_;
  // Flattened declarations that are method templates, not global generic
  // functions: pass 1 skips them so they are never registered under their
  // `Class_method` name.
  std::unordered_set<const FunctionDecl*> generic_method_declarations_;
  // One entry per distinct generic method specialization, keyed by template and
  // the concrete owner + method type arguments, so repeated calls share a body.
  std::unordered_map<std::string, std::string> generic_method_instances_;
  std::unordered_map<std::string, const FunctionDecl*>
      generic_method_instance_declarations_;
  std::unordered_set<std::string> validated_generic_methods_;
  bool generic_method_bounds_ready_ = false;
  // One entry per distinct set of type arguments already monomorphized, keyed by
  // the template's symbol and the concrete types, so two calls written for the
  // same types share one function.
  std::unordered_map<std::string, std::string> generic_instances_;
  std::vector<PendingGenericFunction> pending_generic_functions_;
  // Bounded monomorphization: the depth of the synchronous instantiation chain,
  // the monotonic per-template count of instantiation work, and the templates
  // already reported so one runaway template produces one diagnostic.
  int instantiation_depth_ = 0;
  std::unordered_map<std::string, int> template_instantiation_counts_;
  std::unordered_set<std::string> reported_unbounded_templates_;
};

}  // namespace nirq
