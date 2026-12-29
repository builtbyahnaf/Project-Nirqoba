// Nirqoba typed IR (TIR): the typed, target-independent form Phase 1, 2 & 3 lowers
// from the AST and then translates into the `nrq` and standard MLIR dialects.
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "nirqoba/Common/CallingConvention.h"
#include "nirqoba/Common/Type.h"
#include "nirqoba/Diagnostics/SourceLocation.h"
#include "nirqoba/NVE/VerificationIR.h"

namespace nirq::tir {

// Handle to a value produced by an operation. `id` indexes into the function's
// value numbering; -1 means "no value" (for example a void call).
struct Value {
  int id = -1;
  Type type;
  ValueOwnership ownership = ValueOwnership::Trivial;
  // Arena/pool identity for ArenaBound values; 0 for every other value.
  int arena_id = 0;
  // 1 = arena, 2 = pool, 0 = not a tracked region value.
  int arena_kind = 0;

  bool is_valid() const { return id >= 0; }
};

// Why an owned value moved. The reason is metadata, not a runtime action: a
// move is always a change of responsible owner, never an implicit copy.
enum class TransferKind {
  Local,       // initializing or assigning a local binding
  Return,      // returning ownership to the caller
  Argument,    // passing ownership to a callee
  Field,       // moving an owned field out of an aggregate
  Element,     // moving an owned element out of a container
};

// How a value's lifetime is bound. `Lexical` covers a borrow that ends with its
// block; `Parameter` binds a borrow to a callee parameter that outlives the
// call; `Return` binds a returned borrow to a caller-supplied source.
enum class LifetimeKind {
  None,
  Lexical,
  Parameter,
  Return,
};

// A lifetime relationship preserved in TIR. `borrow` is the non-owning value
// and `source` is the owner it must not outlive. Returned borrows name the
// source parameter instead of a local value.
struct LifetimeRecord {
  Value borrow;
  Value source;
  LifetimeKind kind = LifetimeKind::None;
  std::string source_parameter;
  std::string field_path;
  bool mutable_access = false;
  SourceLocation location;
};

// A destruction obligation registered when an owning value is introduced. TIR
// represents the obligation separately from the release call so verification can
// reject a missing, duplicated or wrongly-typed discharge.
struct DestructionObligation {
  int id = -1;
  Value owner;
  Type type;
  std::string release;
  std::string resource_domain;
  SourceLocation location;
  bool discharged = false;
  bool transferred = false;
};

enum class OpKind {
  ConstantInt,       // result = integer_value
  ConstantNull,      // result = null/zero value of result.type
  ConstantFloat,     // result = float_value
  ConstantString,    // result = pointer to string_value
  Alloca,            // result = slot for slot_name of result.type
  Store,             // store operand into slot (lhs)
  Load,              // result = load from slot (lhs)
  Unary,             // result = <op> operand
  Binary,            // result = lhs <op> rhs
  Cast,              // result = cast(operand) with cast_kind
  Call,              // result = callee(arguments...)
  PrintString,       // write string_value to stdout through the runtime
  Print,             // write operand to stdout through the runtime
  Label,             // basic block label: label_id
  Branch,            // unconditional branch to label_id
  BranchCond,        // conditional branch: if operand then true_label else false_label
  Return,            // function exit, optional operand
  // Phase 4 aggregate operations:
  ArrayAlloca,       // alloca for a fixed-size array: result = ptr to array[length] of elem_type
  GetElementPtr,     // result = ptr to element: base_ptr + index (array) or field_index (struct/tuple)
  // A sub-byte array packs its elements: `lhs[operand]` is a bit field inside
  // the byte at `operand * packed_bit_width / 8`. The load shifts and masks the
  // byte, and a store masks the field out and inserts the new value.
  PackedArrayLoad,   // result = packed element lhs[operand]
  PackedArrayStore,  // lhs[operand] = rhs; result names the array
  SoaColumnPtr,      // result = ptr to one column element: lhs = container, operand = row index, field_index = field
  AddressOf,         // result = address of a stack slot: operand names the slot
  AggregatePack,     // pack multiple operands into an aggregate (tuple/struct) slot
  AggregateExtract,  // result = extract field_index from aggregate operand
  // Phase 5 sequence operations:
  Length,            // result = element count of operand (string or dynamic array)
  DynamicIndex,      // result = element lhs[operand] of a dynamic array
  // Growth: append operand to the dynamic array held in slot lhs. The slot is
  // part of the operation because the grown header has to be written back into
  // the binding's storage; result = the new length.
  ArrayAppend,
  // Phase 1 ownership operations. These carry ownership semantics in TIR and
  // lower to the same machine code as the operations they annotate.
  Move,              // result = tir.move operand; operand is no longer usable
  Borrow,            // operand = borrowed value, lhs = owner; no runtime action
  EndBorrow,         // operand = borrow whose lexical lifetime ended
  Drop,              // operand = owning value whose obligation is discharged
  // An aggregate's field walk: lhs names the aggregate (or a pointer to it) and
  // `release_fields`/`release_callees` name the managed fields. It is its own kind
  // rather than a Call so the escape and lifetime analyses do not read it as
  // passing the storage to a callee.
  AggregateFieldDestroy,
  Unreachable,       // marks a block control never reaches (emitted at a dead merge point)
  // Phase 15 closures & first-class functions:
  ClosureNew,        // result = { @callee, operand (env_ptr or null) } : fn(...) -> R
  FunctionRef,       // result = raw C function pointer @callee : ptr fn(...) -> R
  CallIndirect,      // result = operand(arguments...) through fat pointer or C fn ptr
  // A static interface table. `result` is the address of an immutable global
  // array of function addresses; `callee` names that global and `release_callees`
  // holds its entries in slot order, slot 0 being the drop entry. The table is
  // built once at compile time, so a coercion is a pointer, not a construction.
  VtableRef,
  // Phase 16a algebraic data types:
  AdtConstruct,      // result = variant tag (integer_value) with aggregate_elements
  AdtTag,            // result = discriminator tag (i32) of operand
  AdtProject,        // result = field_index payload of variant integer_value from operand
  // Sealed immutable state marker. `operand` names the storage slot and
  // `slot_name` carries its source name. It produces no runtime code; TIR
  // verification forbids later writes and unsupported escapes through the slot
  // or any address derived from it.
  Seal,
  // NVE static verification obligation marker. It carries no operands, produces
  // no runtime code, and is validated against Function::verification().
  VerifyObligation,
};

enum class UnaryOp {
  Negate,
  Plus,
  LogicalNot,
  BitwiseNot,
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
  LogicalOr,
};

enum class CastKind {
  Trunc,
  SExt,
  ZExt,
  SIToFP,
  UIToFP,
  // A quantized float has no LLVM type of its own, so a conversion to or from
  // one is a bit-twiddling call into the runtime: `MinifloatEncode` packs a
  // standard float into `minifloat_width` bits, `MinifloatDecode` unpacks one.
  MinifloatEncode,
  MinifloatDecode,
  FPToSI,
  FPToUI,
  FPExt,
  FPTrunc,
  BoolToInt,
  IntToBool,
  CharToInt,
  IntToChar,
};

std::string_view op_name(OpKind kind);
std::string_view binary_op_name(BinaryOp op);
std::string_view unary_op_name(UnaryOp op);
std::string_view cast_kind_name(CastKind kind);

struct Op {
  OpKind kind = OpKind::Return;
  SourceLocation location;
  // True when this operation has no direct AST node (e.g. scope-exit teardown,
  // async state-machine glue, or control-flow plumbing) and inherited its
  // enclosing context's location or is purely synthetic.
  bool compiler_generated = false;

  Value result;
  Value operand;
  Value lhs;
  Value rhs;

  BinaryOp binary_op = BinaryOp::Add;
  UnaryOp unary_op = UnaryOp::Negate;
  CastKind cast_kind = CastKind::Trunc;

  // Packed array geometry and the minifloat parameters a cast needs. The width
  // and signedness travel on the operation so lowering never has to recover a
  // type from the MLIR integer it builds.
  int packed_bit_width = 0;
  int packed_signed = 1;
  int minifloat_width = 0;
  int minifloat_exponent_bits = 0;
  int minifloat_has_sign = 1;
  int minifloat_source_quantized = 0;
  int minifloat_result_quantized = 0;
  // The source format when both sides are quantized: `float4 as float8` decodes
  // through the 4-bit format and re-encodes into the 8-bit one.
  int minifloat_source_width = 0;
  int minifloat_source_exponent_bits = 0;
  int minifloat_source_has_sign = 1;

  long long integer_value = 0;
  double float_value = 0.0;
  std::string string_value;
  std::string slot_name;
  std::string callee;
  std::vector<Value> arguments;

  int label_id = -1;
  int true_label = -1;
  int false_label = -1;
  int field_index = -1;           // GetElementPtr / AggregateExtract: field/element index
  std::vector<Value> aggregate_elements;  // AggregatePack: values to pack

  // AggregatePack: the managed fields of a packed aggregate, as declared field
  // indices with the release each one needs. A struct owns its fields, so the
  // aggregate owns the releases: whoever destroys it walks this list instead of
  // releasing the aggregate as a single value. Empty means the payload has no
  // field a destructor has to visit.
  std::vector<int> release_fields;
  std::vector<std::string> release_callees;
  // Runtime liveness flags for nested destructible fields, keyed by the
  // declaration-index path from the owner root. A false flag suppresses that
  // field's destructor because the field was moved out beforehand.
  std::vector<std::vector<int>> drop_guard_paths;
  std::vector<Value> drop_guard_values;
  // Call to `task.__spawn`: the generated function that releases the frame's
  // hoisted owning bindings when the task is destroyed. Empty when the machine
  // owns nothing.
  std::string frame_drop_callee;
  // AggregatePack: the destructor the packed type's `Drop` implementation
  // provides. Storage registries cannot see the AST, so the symbol travels with
  // the pack and is registered where the payload's storage is created.
  std::string drop_callee;

  // Call to a C symbol declared with `extern`. Such a callee has no TIR function
  // to read a signature from, so the argument types the ABI agrees on travel with
  // the operation. They differ from the argument types wherever an owned
  // aggregate is handed over as a raw pointer.
  bool external_call = false;
  // The declaration ends in `...`: the emitted declaration and the call both
  // carry a variadic function type, and every argument past the fixed prefix is
  // one of its own operands.
  bool external_variadic = false;
  CallingConvention external_calling_convention = CallingConvention::Default;
  size_t external_fixed_parameter_count = 0;
  std::vector<Type> external_parameter_types;

  // Store: the value is an existing shared reference, so the destination takes a
  // count of its own instead of inheriting the value's single ownership.
  bool stores_shared_reference = false;

  // Store: the destination names one field of an aggregate rather than a
  // binding, so the aggregate's ownership has to absorb the value.
  bool destination_is_aggregate_field = false;

  // Store: true when the destination already held a live value, so the store
  // inherits an obligation to release what was there. False for the first write
  // into a field, where the bytes are undefined and releasing them would be a
  // use of uninitialized storage.
  bool destination_holds_live_value = false;

  // Store: the destination field owns the block it points at and is being pointed
  // somewhere else, so the old block is released before the store. Only the block
  // is freed: the elements were copied into the new block, not destroyed.
  bool releases_previous_allocation = false;

  // Ownership metadata carried by Move/Borrow/Drop operations.
  TransferKind transfer_kind = TransferKind::Local;
  bool mutable_borrow = false;    // Borrow: exclusive access
  std::string borrow_path;        // Borrow: field path or empty for the whole value
  int obligation_id = -1;         // Drop: the obligation being discharged

  // AggregateFieldDestroy expansion: this field walk runs inside collector-owned
  // storage, whose shared fields the collector releases while tracing. Inline
  // struct/tuple/array leaves must skip shared releases; separately allocated
  // payload teardowns still release their own.
  bool skip_shared_releases = false;

  // VerifyObligation: durable NVE obligation identity and summary. The full
  // record lives in Function::verification(); this marker names it at the point
  // in the operation stream where the source obligation occurred.
  int verification_id = -1;
  std::string verification_kind;
  std::string verification_state;
  std::string verification_source;
  // Stable contract identity, scope ("function", "scoped", "loop", "object",
  // "call-site") and trust classification ("verified", "assumed", "external").
  std::string verification_contract;
  std::string verification_scope;
  std::string verification_trust;
};

class Function {
 public:
  struct Parameter {
    std::string name;
    Type type;
    Value value;
    ValueOwnership ownership = ValueOwnership::Trivial;
    std::string resource_domain;
  };

  Function(std::string name, Type return_type) : name_(std::move(name)), return_type_(return_type) {}

  const std::string& name() const { return name_; }
  const SourceLocation& location() const { return location_; }
  void set_location(SourceLocation location) {
    location_ = std::move(location);
    if (!current_location_.is_valid() && location_.is_valid()) {
      current_location_ = location_;
    }
  }
  bool is_compiler_generated() const { return compiler_generated_; }
  void set_compiler_generated(bool generated) {
    compiler_generated_ = generated;
    if (generated) current_compiler_generated_ = true;
  }

  // RAII scope that sets the ambient source location (and compiler-generated
  // flag) inherited by any TIR operation appended without an explicit AST
  // location inside its dynamic extent.
  struct LocationScope {
    Function& function;
    SourceLocation previous_location;
    bool previous_generated = false;

    LocationScope(Function& fn, const SourceLocation& loc,
                  bool generated = false)
        : function(fn),
          previous_location(fn.current_location_),
          previous_generated(fn.current_compiler_generated_) {
      if (loc.is_valid()) {
        fn.current_location_ = loc;
      }
      fn.current_compiler_generated_ = generated || fn.compiler_generated_;
    }
    ~LocationScope() {
      function.current_location_ = std::move(previous_location);
      function.current_compiler_generated_ = previous_generated;
    }
    LocationScope(const LocationScope&) = delete;
    LocationScope& operator=(const LocationScope&) = delete;
  };
  Type return_type() const { return return_type_; }
  ValueOwnership return_ownership() const { return return_ownership_; }
  void set_return_ownership(ValueOwnership ownership) { return_ownership_ = ownership; }
  const std::string& return_resource_domain() const { return return_resource_domain_; }
  void set_return_resource_domain(std::string domain) {
    return_resource_domain_ = std::move(domain);
  }
  const std::string& return_borrow_parameter() const {
    return return_borrow_parameter_;
  }
  void set_return_borrow_parameter(std::string parameter) {
    return_borrow_parameter_ = std::move(parameter);
  }

  // NVE verification table for this function. Null when the function has no
  // verify scopes; never synthesized from runtime behavior.
  const nve::FunctionVerification* verification() const {
    return has_verification_ ? &verification_ : nullptr;
  }
  void set_verification(nve::FunctionVerification verification) {
    verification_ = std::move(verification);
    has_verification_ = true;
  }

  // Lifetime relationships discovered while lowering. A borrow is always
  // recorded here as well as in the Borrow operation, so transformations can
  // query the relationship without scanning the operation stream.
  std::vector<LifetimeRecord>& lifetimes() { return lifetimes_; }
  const std::vector<LifetimeRecord>& lifetimes() const { return lifetimes_; }
  void add_lifetime(LifetimeRecord record) {
    lifetimes_.push_back(std::move(record));
  }

  // Destruction obligations. The id is stable for the function and is what a
  // Drop operation names; ids are never reused after a discharge.
  std::vector<DestructionObligation>& obligations() { return obligations_; }
  const std::vector<DestructionObligation>& obligations() const {
    return obligations_;
  }
  int add_obligation(Value owner, Type type, std::string release,
                     std::string resource_domain, SourceLocation location) {
    DestructionObligation obligation;
    obligation.id = next_obligation_id_++;
    obligation.owner = owner;
    obligation.type = std::move(type);
    obligation.release = std::move(release);
    obligation.resource_domain = std::move(resource_domain);
    obligation.location = location;
    obligations_.push_back(std::move(obligation));
    return obligations_.back().id;
  }
  DestructionObligation* obligation(int id) {
    for (DestructionObligation& obligation : obligations_)
      if (obligation.id == id) return &obligation;
    return nullptr;
  }
  const DestructionObligation* obligation(int id) const {
    for (const DestructionObligation& obligation : obligations_)
      if (obligation.id == id) return &obligation;
    return nullptr;
  }
  // First obligation for an owner slot that has not been discharged. Used when
  // a cleanup is emitted: the builder does not need to thread ids through the
  // deferred-call stack, only the slot.
  DestructionObligation* pending_obligation_for_owner(Value owner) {
    for (DestructionObligation& obligation : obligations_)
      if (!obligation.discharged && !obligation.transferred &&
          obligation.owner.id == owner.id)
        return &obligation;
    return nullptr;
  }

  std::vector<Op>& operations() { return operations_; }
  const std::vector<Op>& operations() const { return operations_; }

  // A Drop owns the release that discharges its obligation. Lowering expands
  // each Drop into the equivalent call at the last possible moment, so TIR (and
  // its verifier) sees one destruction record while MLIR still gets an ordinary
  // runtime call. Expansion copies the function, leaving the verified TIR intact.
  //
  // `suppressed_owners` names owners whose release is not a call at all.
  // Automated strategy selection puts their storage in the activation's scratch
  // arena, which is released wholesale; the Drop stays in the copy as the
  // ownership record it already is and expands into nothing.
  void expand_drop_operations_to_calls(
      const std::unordered_set<int>& suppressed_owners = {}) {
    std::vector<Op> expanded;
    expanded.reserve(operations_.size());
    for (Op& op : operations_) {
      if (op.kind != OpKind::Drop ||
          suppressed_owners.count(op.operand.id) != 0) {
        expanded.push_back(std::move(op));
        continue;
      }
      Op release;
      release.kind = OpKind::Call;
      release.location = op.location;
      release.compiler_generated = op.compiler_generated;
      release.callee = op.string_value;
      release.drop_guard_paths = op.drop_guard_paths;
      release.drop_guard_values = op.drop_guard_values;
      if (op.operand.is_valid()) release.arguments.push_back(op.operand);
      expanded.push_back(std::move(release));
    }
    operations_ = std::move(expanded);
  }

  // Cleanup nulls an owner slot after discharging it so a later cleanup at an
  // outer scope cannot reload the same owner. At a return there is no later
  // operation in the activation, so that constant and store are dead. Removing
  // them is a code-generation simplification, not a change to destruction:
  // the release call has already run and the obligation remains discharged.
  void remove_dead_slot_clears_before_return() {
    // A store is only safe to delete when it is the compiler's own cleanup of a
    // local slot. A user store such as `self.next = nullptr;` stores into memory
    // the function does not own, and the following `return` does not make it
    // dead: on the next call that slot is read back.
    const auto is_local_slot = [this](Value value) {
      for (const Op& op : operations_) {
        if ((op.kind == OpKind::Alloca || op.kind == OpKind::ArrayAlloca) &&
            op.result.id == value.id)
          return true;
      }
      return false;
    };
    for (std::size_t index = 0; index + 2 < operations_.size(); ++index) {
      Op& null_op = operations_[index];
      Op& clear = operations_[index + 1];
      Op& next = operations_[index + 2];
      if (null_op.kind != OpKind::ConstantNull ||
          clear.kind != OpKind::Store || next.kind != OpKind::Return)
        continue;
      if (clear.operand.id != null_op.result.id) continue;
      if (!clear.compiler_generated && !is_local_slot(clear.lhs)) continue;
      bool null_used_elsewhere = false;
      for (std::size_t other = 0; other < operations_.size(); ++other) {
        if (other == index || other == index + 1) continue;
        const Op& op = operations_[other];
        if (op.result.id == null_op.result.id || op.operand.id == null_op.result.id ||
            op.lhs.id == null_op.result.id || op.rhs.id == null_op.result.id) {
          null_used_elsewhere = true;
          break;
        }
        for (const Value argument : op.arguments)
          if (argument.id == null_op.result.id) null_used_elsewhere = true;
        for (const Value element : op.aggregate_elements)
          if (element.id == null_op.result.id) null_used_elsewhere = true;
        if (null_used_elsewhere) break;
      }
      if (null_used_elsewhere) continue;
      operations_.erase(operations_.begin() + static_cast<std::ptrdiff_t>(index),
                        operations_.begin() + static_cast<std::ptrdiff_t>(index + 2));
      index = index == 0 ? 0 : index - 1;
    }
  }

  const std::vector<Parameter>& parameters() const { return parameters_; }
  void add_parameter(std::string name, Type type, Value value,
                     ValueOwnership ownership = ValueOwnership::Trivial,
                     std::string resource_domain = {}) {
    parameters_.push_back(Parameter{std::move(name), type, value, ownership,
                                    std::move(resource_domain)});
  }

  // Reserves the next value number. Types are recorded so the verifier can
  // check operand types without re-deriving them.
  Value allocate_value(Type type,
                       ValueOwnership ownership = ValueOwnership::Trivial,
                       int arena_id = 0, int arena_kind = 0);
  int allocate_label() { return next_label_id_++; }

  void add_operation(Op op) {
    if (!op.location.is_valid()) {
      if (current_location_.is_valid()) {
        op.location = current_location_;
      } else if (location_.is_valid()) {
        op.location = location_;
      }
      op.compiler_generated = true;
    }
    if (current_compiler_generated_ || compiler_generated_) {
      op.compiler_generated = true;
    }
    operations_.push_back(std::move(op));
  }

  std::size_t value_count() const { return types_.size(); }
  // A caller that reports a malformed operation still asks about the value that
  // operation names. An id outside the records is a diagnostic, not a reason to
  // read past the vectors, so an absent record answers with a default.
  bool has_value(int id) const {
    return id >= 0 && static_cast<std::size_t>(id) < types_.size();
  }
  Type value_type(int id) const {
    if (!has_value(id)) return Type();
    return types_[static_cast<std::size_t>(id)];
  }
  ValueOwnership value_ownership(int id) const {
    if (!has_value(id)) return ValueOwnership::Trivial;
    return ownerships_[static_cast<std::size_t>(id)];
  }
  int value_arena_id(int id) const {
    if (!has_value(id)) return 0;
    return arena_ids_[static_cast<std::size_t>(id)];
  }
  int value_arena_kind(int id) const {
    if (!has_value(id)) return 0;
    return arena_kinds_[static_cast<std::size_t>(id)];
  }

 private:
  std::string name_;
  SourceLocation location_;
  bool compiler_generated_ = false;
  SourceLocation current_location_;
  bool current_compiler_generated_ = false;
  Type return_type_;
  ValueOwnership return_ownership_ = ValueOwnership::Trivial;
  std::string return_resource_domain_;
  std::string return_borrow_parameter_;
  std::vector<Parameter> parameters_;
  std::vector<Op> operations_;
  std::vector<Type> types_;
  std::vector<ValueOwnership> ownerships_;
  std::vector<int> arena_ids_;
  std::vector<int> arena_kinds_;
  std::vector<LifetimeRecord> lifetimes_;
  std::vector<DestructionObligation> obligations_;
  nve::FunctionVerification verification_;
  bool has_verification_ = false;
  int next_label_id_ = 0;
  int next_obligation_id_ = 0;
};

class Module {
 public:
  Function* add_function(std::unique_ptr<Function> function) {
    functions_.push_back(std::move(function));
    return functions_.back().get();
  }

  std::vector<std::unique_ptr<Function>>& functions() { return functions_; }
  const std::vector<std::unique_ptr<Function>>& functions() const { return functions_; }

  // Maps concrete struct type names to their emitted `Drop::drop` link symbols
  // across all modules so MLIR lowering can invoke user destructors even when
  // a value is heap-allocated or returned from a call rather than built by a
  // local AggregatePack literal.
  void register_destructor(std::string type_name, std::string symbol) {
    if (!type_name.empty() && !symbol.empty())
      destructors_[std::move(type_name)] = std::move(symbol);
  }
  const std::unordered_map<std::string, std::string>& destructors() const {
    return destructors_;
  }
  std::string destructor_for(const std::string& type_name) const {
    const auto found = destructors_.find(type_name);
    return found != destructors_.end() ? found->second : std::string{};
  }

 private:
  std::vector<std::unique_ptr<Function>> functions_;
  std::unordered_map<std::string, std::string> destructors_;
};

}  // namespace nirq::tir
