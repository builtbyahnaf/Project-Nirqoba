#include "nirqoba/TIR/Builder.h"

// The layout rules are the compiler's, not the backend's: a promoted binding
// asks for the same size an explicit allocation would, and two answers would
// drift apart.
#include "nirqoba/Lowering/DataLayout.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <utility>

namespace nirq {
using namespace std;
namespace {

constexpr const char* kUnresolvedSymbol = "NRQ4001";
constexpr const char* kUnsupportedExpression = "NRQ4002";

bool adt_owns_resources_tir(const Type& type,
                            std::unordered_set<std::string>& active) {
  if (!type.is_valid()) return false;
  if (type.is_owned_pointer() || type.is_owned_array() ||
      type.is_owned_string() || type.is_dynamic_array() ||
      type.is_shared_pointer() || type.is_soa())
    return true;
  if (type.is_array()) return adt_owns_resources_tir(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (adt_owns_resources_tir(element, active)) return true;
  }
  if (type.is_struct()) {
    const std::string key = "s:" + type.struct_name();
    if (!active.insert(key).second) return false;
    bool found = false;
    for (const auto& field : type.struct_fields()) {
      if (adt_owns_resources_tir(field.second, active)) {
        found = true;
        break;
      }
    }
    active.erase(key);
    return found;
  }
  if (type.is_adt()) {
    const std::string key = "a:" + type.adt_name();
    if (!active.insert(key).second) return false;
    bool found = false;
    for (const AdtVariant& v : type.adt_variants()) {
      for (const Type& p : v.payload_types) {
        if (adt_owns_resources_tir(p, active)) {
          found = true;
          break;
        }
      }
      if (found) break;
    }
    active.erase(key);
    return found;
  }
  return false;
}

bool contains_owned_array(const Type& type) {
  if (type.is_owned_array() || type.is_owned_pointer()) return true;
  if (type.is_array()) return contains_owned_array(type.element_type());
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_owned_array(element)) return true;
  }
  if (type.is_struct()) {
    for (const auto& field : type.struct_fields())
      if (contains_owned_array(field.second)) return true;
  }
  if (type.is_adt()) {
    std::unordered_set<std::string> active;
    return adt_owns_resources_tir(type, active);
  }
  return false;
}

bool contains_owned_resource_tir(const Type& type,
                                 std::unordered_set<std::string>& active) {
  if (type.is_owned_array() || type.is_owned_pointer() || type.is_soa() ||
      type.is_owned_string() || type.is_dynamic_array() ||
      type.is_shared_pointer())
    return true;
  if (type.is_array())
    return contains_owned_resource_tir(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_owned_resource_tir(element, active)) return true;
  }
  if (type.is_struct() && !type.struct_fields().empty()) {
    if (!active.insert(type.struct_name()).second) return false;
    bool found = false;
    for (const auto& field : type.struct_fields()) {
      if (contains_owned_resource_tir(field.second, active)) {
        found = true;
        break;
      }
    }
    active.erase(type.struct_name());
    return found;
  }
  if (type.is_adt()) return adt_owns_resources_tir(type, active);
  return false;
}

bool contains_owned_resource_tir(const Type& type) {
  std::unordered_set<std::string> active;
  return contains_owned_resource_tir(type, active);
}

// Ownership category of the value a release call destroys. The TIR value record
// must say what the release means; a bare Trivial load would let a Drop look
// like it discharged nothing.
ValueOwnership ownership_for_release(const std::string& callee) {
  if (callee == "memory.shared_release" || callee == "aggregate.shared_release")
    return ValueOwnership::Shared;
  if (callee == "memory.manual_release") return ValueOwnership::Manual;
  return ValueOwnership::Owned;
}

// Stable spelling of the storage a borrow selects. It mirrors the dotted field
// paths Sema already tracks, so a lifetime record and a Sema diagnostic name the
// same location. Dynamic indices are rendered as `[]` because their value is not
// known at compile time.
std::string borrow_path_spelling(const Expr& expression) {
  switch (expression.kind()) {
    case Expr::Kind::Name:
      return static_cast<const NameExpr&>(expression).name();
    case Expr::Kind::MemberAccess: {
      const auto& member = static_cast<const MemberAccessExpr&>(expression);
      const std::string base = borrow_path_spelling(member.base());
      if (base.empty()) return member.member();
      return base + "." + member.member();
    }
    case Expr::Kind::Index: {
      const auto& index = static_cast<const IndexExpr&>(expression);
      const std::string base = borrow_path_spelling(index.base());
      return base.empty() ? std::string("[]") : base + "[]";
    }
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(expression);
      if (unary.op() == UnaryOp::Dereference) {
        const std::string base = borrow_path_spelling(unary.operand());
        return base.empty() ? std::string("[]") : base + "[]";
      }
      return {};
    }
    default:
      return {};
  }
}

static bool is_release_callee(const std::string& callee) {
  return callee == "memory.deallocate" || callee == "memory.manual_release" ||
         callee == "memory.shared_release" ||
         callee == "array.owned_release" || callee == "soa.owned_release" ||
         callee == "aggregate.owned_drop" || callee == "aggregate.shared_release" ||
         callee == "file.close" || callee == "socket.close" ||
         callee == "mutex.destroy" || callee == "memory.secure_release" ||
         callee == "memory.unmap_file";
}

std::string cleanup_for_resource_domain(const std::string& domain) {
  if (domain == "file") return "file.close";
  if (domain == "socket") return "socket.close";
  if (domain == "mutex") return "mutex.destroy";
  if (domain == "mapping") return "memory.unmap_file";
  if (domain == "secure") return "memory.secure_release";
  return {};
}

tir::BinaryOp map_binary_op(BinaryOp op) {
  switch (op) {
    case BinaryOp::Add: return tir::BinaryOp::Add;
    case BinaryOp::Subtract: return tir::BinaryOp::Subtract;
    case BinaryOp::Multiply: return tir::BinaryOp::Multiply;
    case BinaryOp::Divide: return tir::BinaryOp::Divide;
    case BinaryOp::Remainder: return tir::BinaryOp::Remainder;
    case BinaryOp::Exponentiate: return tir::BinaryOp::Exponentiate;
    case BinaryOp::BitwiseAnd: return tir::BinaryOp::BitwiseAnd;
    case BinaryOp::BitwiseOr: return tir::BinaryOp::BitwiseOr;
    case BinaryOp::BitwiseXor: return tir::BinaryOp::BitwiseXor;
    case BinaryOp::ShiftLeft: return tir::BinaryOp::ShiftLeft;
    case BinaryOp::ShiftRight: return tir::BinaryOp::ShiftRight;
    case BinaryOp::Equal: return tir::BinaryOp::Equal;
    case BinaryOp::NotEqual: return tir::BinaryOp::NotEqual;
    case BinaryOp::Less: return tir::BinaryOp::Less;
    case BinaryOp::LessEqual: return tir::BinaryOp::LessEqual;
    case BinaryOp::Greater: return tir::BinaryOp::Greater;
    case BinaryOp::GreaterEqual: return tir::BinaryOp::GreaterEqual;
    case BinaryOp::LogicalAnd: return tir::BinaryOp::LogicalAnd;
    case BinaryOp::LogicalOr: return tir::BinaryOp::LogicalOr;
  }
  return tir::BinaryOp::Add;
}

tir::CastKind determine_cast_kind(Type src, Type dst) {
  // A quantized float converts through the runtime minifloat routines: LLVM has
  // no arithmetic or conversion for those widths, and the bit pattern is what
  // the conversion is about.
  if (src.is_quantized_float() && dst.is_float())
    return tir::CastKind::MinifloatDecode;
  if (src.is_float() && dst.is_quantized_float())
    return tir::CastKind::MinifloatEncode;
  if (src.is_quantized_float() && dst.is_quantized_float())
    return tir::CastKind::MinifloatDecode;
  if (src.is_integer() && dst.is_quantized_float())
    return tir::CastKind::MinifloatEncode;
  if (src.is_quantized_float() && dst.is_integer())
    return tir::CastKind::MinifloatDecode;
  if (src.is_integer() && dst.is_integer()) {
    if (dst.bit_width() < src.bit_width()) return tir::CastKind::Trunc;
    if (src.is_signed_integer()) return tir::CastKind::SExt;
    return tir::CastKind::ZExt;
  }
  if (src.is_integer() && dst.is_float()) {
    return src.is_signed_integer() ? tir::CastKind::SIToFP : tir::CastKind::UIToFP;
  }
  if (src.is_float() && dst.is_integer()) {
    return dst.is_signed_integer() ? tir::CastKind::FPToSI : tir::CastKind::FPToUI;
  }
  if (src.is_float() && dst.is_float()) {
    return dst.bit_width() > src.bit_width() ? tir::CastKind::FPExt : tir::CastKind::FPTrunc;
  }
  if (src.is_bool() && dst.is_integer()) return tir::CastKind::BoolToInt;
  if (src.is_integer() && dst.is_bool()) return tir::CastKind::IntToBool;
  if (src.is_char() && dst.is_integer()) return tir::CastKind::CharToInt;
  if (src.is_integer() && dst.is_char()) return tir::CastKind::IntToChar;
  return tir::CastKind::Trunc;
}

// True when an expression names storage something else already owns: a binding,
// an element, a dereferenced pointer, or a field of one of those. Anything else
// (a call result, an aggregate literal, a match value) is a produced value whose
// cleanup belongs to whoever consumes it.
bool denotes_existing_storage(const Expr& expression) {
  switch (expression.kind()) {
    case Expr::Kind::Name:
    case Expr::Kind::Index:
      return true;
    case Expr::Kind::Unary:
      return static_cast<const UnaryExpr&>(expression).op() ==
             UnaryOp::Dereference;
    case Expr::Kind::MemberAccess: {
      const auto& member = static_cast<const MemberAccessExpr&>(expression);
      if (member.is_enum_variant() || member.is_adt_unit_variant() ||
          member.folded_constant().is_valid())
        return false;
      if (member.base().type().is_pointer()) return true;
      return denotes_existing_storage(member.base());
    }
    // A call marked Borrowed returns a view of storage someone else owns, such
    // as a stored list element.
    case Expr::Kind::Call:
      return expression.ownership() == ValueOwnership::Borrowed;
    default:
      return false;
  }
}

// True when an expression builds a string buffer of its own rather than naming
// one: a nested concatenation, a text constructor, or a field pulled out of an
// rvalue aggregate (whose remainder has been released). Such a value has no
// binding to release it, so whichever expression consumes it releases it.
bool builds_owned_text_temporary(const Expr& expression) {
  if (!expression.type().is_owned_string()) return false;
  if (expression.ownership() == ValueOwnership::Borrowed ||
      expression.ownership() == ValueOwnership::MutableBorrowed)
    return false;
  if (expression.kind() == Expr::Kind::Binary ||
      expression.kind() == Expr::Kind::Call ||
      expression.kind() == Expr::Kind::Match)
    return true;
  if (expression.kind() == Expr::Kind::MemberAccess) {
    const auto& member = static_cast<const MemberAccessExpr&>(expression);
    return expression.ownership() == ValueOwnership::Owned &&
           (!member.base().type().is_pointer() ||
            member.base().type().is_owned_pointer()) &&
           (expression.transfers_ownership() ||
            !denotes_existing_storage(member.base()));
  }
  return false;
}

// Builds the `{present, value}` box a `@Nullable` scalar lives in. Both halves are
// written on every path, so the box is always fully initialized: absence is the
// flag, never an untouched payload.
tir::Value box_nullable_scalar(tir::Function& function, SourceLocation location,
                               const tir::Value& payload, const Type& boxed,
                               bool has_value) {
  tir::Value present = function.allocate_value(Type::bool_type());
  tir::Op flag;
  flag.kind = tir::OpKind::ConstantInt;
  flag.location = location;
  flag.result = present;
  flag.integer_value = has_value ? 1 : 0;
  function.add_operation(std::move(flag));

  tir::Value box = function.allocate_value(boxed);
  tir::Op pack;
  pack.kind = tir::OpKind::AggregatePack;
  pack.location = location;
  pack.aggregate_elements = {present, payload};
  pack.slot_name = boxed.struct_name();
  pack.result = box;
  function.add_operation(std::move(pack));
  return box;
}

// The four primitives a boxed value is built from: a boolean flag, a zero-filled
// slot for the half that is not live, a field read, and a text constant.
tir::Value constant_bool(tir::Function& function, SourceLocation location,
                         bool value) {
  tir::Value result = function.allocate_value(Type::bool_type());
  tir::Op op;
  op.kind = tir::OpKind::ConstantInt;
  op.location = location;
  op.result = result;
  op.integer_value = value ? 1 : 0;
  function.add_operation(std::move(op));
  return result;
}

tir::Value zero_value(tir::Function& function, SourceLocation location,
                      const Type& type) {
  tir::Value result = function.allocate_value(type);
  tir::Op op;
  op.kind = tir::OpKind::ConstantNull;
  op.location = location;
  op.result = result;
  function.add_operation(std::move(op));
  return result;
}

std::string runtime_guard_field(std::string text, std::size_t limit = 240) {
  for (char& c : text) {
    if (c == '\n' || c == '\r' || c == '\t' || c == '\0') c = ' ';
    if (c == '"') c = '\'';
  }
  if (text.size() > limit) {
    text.resize(limit);
    text += "...";
  }
  return text;
}

// Static metadata for one runtime guard. The runtime appends the failure
// category and obligation identity, so config/resource failures override the
// predicate category while keeping the clause's condition, source location,
// function and control-flow context. No runtime operand value is included.
std::string runtime_guard_message(const nve::Obligation& obligation,
                                  const SourceLocation& location) {
  std::string function = obligation.function_symbol.empty()
                             ? obligation.function_name
                             : obligation.function_symbol;
  std::string message =
      "kind=" + std::string(nve::obligation_kind_name(obligation.kind)) +
      " condition=\"" + runtime_guard_field(obligation.source_text) +
      "\" location=";
  if (location.file.empty()) {
    message += "<unknown>";
  } else {
    message += runtime_guard_field(location.file, 200);
  }
  message += ":" + std::to_string(location.line) + ":" +
             std::to_string(location.column);
  message += " function=" + runtime_guard_field(function, 160);
  message += " context=\"" +
             runtime_guard_field(obligation.control_flow_context, 120) + "\"";
  return message;
}

std::string runtime_guard_message(const nve::Obligation& obligation,
                                  const VerifyClause& clause) {
  return runtime_guard_message(
      obligation, obligation.location.is_valid() ? obligation.location
                                                 : clause.location);
}

tir::Value constant_text(tir::Function& function, SourceLocation location,
                         const std::string& text) {
  tir::Value result = function.allocate_value(Type::string_type());
  tir::Op op;
  op.kind = tir::OpKind::ConstantString;
  op.location = location;
  op.result = result;
  op.string_value = text;
  function.add_operation(std::move(op));
  return result;
}

// The value a slot holds. Field reads address a value, not the binding's address.
tir::Value load_value(tir::Function& function, SourceLocation location,
                      const tir::Value& slot) {
  tir::Value result = function.allocate_value(slot.type);
  tir::Op load;
  load.kind = tir::OpKind::Load;
  load.location = location;
  load.lhs = slot;
  load.result = result;
  function.add_operation(std::move(load));
  return result;
}

tir::Value extract_field(tir::Function& function, SourceLocation location,
                         const tir::Value& aggregate, int field_index,
                         const Type& field_type) {
  tir::Value result = function.allocate_value(field_type);
  tir::Op extract;
  extract.kind = tir::OpKind::AggregateExtract;
  extract.location = location;
  extract.operand = aggregate;
  extract.field_index = field_index;
  extract.result = result;
  function.add_operation(std::move(extract));
  return result;
}

// Hands an owned text buffer back once its last reader is done with it.
void emit_owned_text_release(tir::Function& function, SourceLocation location,
                             const tir::Value& value) {
  tir::Op release;
  release.kind = tir::OpKind::Call;
  release.location = location;
  release.callee = "file.free_text";
  release.arguments = {value};
  function.add_operation(std::move(release));
}

}  // namespace

unique_ptr<tir::Module> TirBuilder::lower(const Program& program) {
  auto module = make_unique<tir::Module>();
  lower_module("", program, *module);
  return module;
}

void TirBuilder::collect_destructors(const string& symbol_prefix,
                                     const Program& program,
                                     tir::Module& module) {
  if (current_module_ != &module) {
    interface_methods_.clear();
    impl_vtables_.clear();
    interface_method_slots_.clear();
    interface_method_slot_count_ = 0;
    functions_by_name_.clear();
    destructor_symbols_.clear();
    current_module_ = &module;
  }
  for (const Program::ImplMethodLink& link : program.impl_methods()) {
    if (link.declaration == nullptr || !link.declaration->is_destructor())
      continue;
    const std::string& interface = link.interface_name;
    const bool drop_interface =
        interface == "Drop" ||
        (interface.size() > 5 &&
         interface.compare(interface.size() - 5, 5, ".Drop") == 0);
    if (!drop_interface) continue;
    const std::string symbol =
        link.declaration->has_link_symbol()
            ? link.declaration->link_symbol()
            : (symbol_prefix.empty()
                   ? link.declaration->name()
                   : symbol_prefix + "." + link.declaration->name());
    destructor_symbols_[link.target_name] = symbol;
    module.register_destructor(link.target_name, symbol);
    if (!symbol_prefix.empty() && link.target_name.find('.') == string::npos) {
      const std::string qualified_target = symbol_prefix + "." + link.target_name;
      destructor_symbols_[qualified_target] = symbol;
      module.register_destructor(qualified_target, symbol);
    }
  }
}

void TirBuilder::lower_module(const string& symbol_prefix, const Program& program,
                              tir::Module& module) {
  if (current_module_ != &module) {
    interface_methods_.clear();
    impl_vtables_.clear();
    interface_method_slots_.clear();
    interface_method_slot_count_ = 0;
    functions_by_name_.clear();
    destructor_symbols_.clear();
  }
  symbol_prefix_ = symbol_prefix;
  current_module_ = &module;
  collect_destructors(symbol_prefix, program, module);
  register_interface_catalog(program);
  for (const auto& function : program.functions()) {
    // An extern declaration names a C symbol: there is no body to lower, and the
    // ABI it must match is described at each call site.
    if (function->is_external()) continue;
    // A generic declaration is a template. It has no concrete parameter types, so
    // there is no frame to lay out and no drop walk to emit; the instances Sema
    // produced for its call sites are ordinary functions beside it and are lowered
    // here like any other.
    if (function->is_generic()) continue;
    // A `comptime` function runs inside the compiler: its values are produced
    // during semantic analysis, so there is no run-time frame to emit.
    if (function->is_comptime()) continue;
    // The entry point is emitted as `main` and must not be prefixed, otherwise
    // the MSVC CRT would not find it. A monomorphized instance carries the symbol
    // it was registered under: its name belongs to the module that declared the
    // template, which is not necessarily the module the instance is emitted in.
    const string symbol =
        function->has_link_symbol()
            ? function->link_symbol()
            : symbol_prefix.empty() || function->name() == "main"
                  ? function->name()
                  : symbol_prefix + "." + function->name();
    current_verification_ = program.verification_for(symbol);
    emitted_verification_ids_.clear();
    lower_function(*function, symbol, module);
  }
  current_verification_ = nullptr;
  emitted_verification_ids_.clear();
}

void TirBuilder::emit_verification_marker(tir::Function& function,
                                          const nve::Obligation& obligation,
                                          const SourceLocation& location,
                                          bool before_terminator) {
  tir::Op marker;
  marker.kind = tir::OpKind::VerifyObligation;
  marker.location = location;
  marker.verification_id = static_cast<int>(obligation.id);
  marker.verification_kind = nve::obligation_kind_name(obligation.kind);
  marker.verification_state = nve::proof_state_name(obligation.state);
  marker.verification_source = obligation.source_text;
  marker.verification_contract = obligation.contract_id;
  marker.verification_scope = obligation.contract_scope;
  marker.verification_trust = nve::trust_classification_name(obligation.trust);
  emitted_verification_ids_.insert(marker.verification_id);
  function.add_operation(std::move(marker));
  if (!before_terminator) return;
  // A verify clause skipped as unreachable sits after the block terminator.
  // Move its metadata-only marker before that terminator so the TIR function
  // keeps its structural invariant that the final operation terminates.
  auto& operations = function.operations();
  if (operations.empty()) return;
  const std::size_t marker_index = operations.size() - 1;
  std::size_t terminator_index = operations.size();
  for (std::size_t i = marker_index; i > 0; --i) {
    const tir::OpKind kind = operations[i - 1].kind;
    if (kind == tir::OpKind::VerifyObligation) continue;
    if (kind == tir::OpKind::Return || kind == tir::OpKind::Branch ||
        kind == tir::OpKind::BranchCond ||
        kind == tir::OpKind::Unreachable) {
      terminator_index = i - 1;
    }
    break;
  }
  if (terminator_index >= marker_index) return;
  tir::Op moved = std::move(operations[marker_index]);
  operations.erase(operations.begin() +
                   static_cast<std::ptrdiff_t>(marker_index));
  operations.insert(operations.begin() +
                        static_cast<std::ptrdiff_t>(terminator_index),
                    std::move(moved));
}

void TirBuilder::lower_verify_statement(const VerifyStmt& verify,
                                        tir::Function& function,
                                        bool before_terminator) {
  // Every clause keeps its durable metadata marker. Static-proven clauses
  // emit no executable code. Runtime-enforced clauses evaluate their condition
  // exactly once at the clause point and pass the boolean result to the
  // mandatory runtime guard; the guard call consumes the value, so a
  // side-effecting condition can never be duplicated by lowering or folded
  // away by optimization.
  for (const VerifyClause& clause : verify.clauses()) {
    const SourceLocation marker_location =
        clause.condition_location.is_valid() ? clause.condition_location
                                             : clause.location;
    const nve::Obligation* obligation = find_verification_obligation(
        clause.kind, clause.scope, marker_location, clause.source_text);
    if (obligation == nullptr) {
      diagnostics_.error(
          diag::kVerifyPipelineIntegrity, verify.location(),
          "internal: verify clause has no matching NVE obligation record "
          "in function '" + function.name() + "'");
      return;
    }
    emit_verification_marker(function, *obligation, marker_location,
                             before_terminator);
    if (before_terminator || !clause.condition) continue;
    if (obligation->state != nve::ProofState::RuntimeEnforced) continue;
    if (clause.kind != VerifyClauseKind::Require &&
        clause.kind != VerifyClauseKind::Assert &&
        clause.kind != VerifyClauseKind::Reject)
      continue;
    tir::Value condition = lower_expression(*clause.condition, function);
    if (!condition.is_valid() || !condition.type.is_bool()) {
      diagnostics_.error(
          diag::kVerifyPipelineIntegrity, marker_location,
          "internal: runtime-enforced clause condition is not a boolean "
          "value in function '" + function.name() + "'");
      return;
    }
    if (clause.kind == VerifyClauseKind::Reject) {
      // An explicit runtime reject clause is a non-fatal rejection point. The
      // condition is evaluated once; a true (forbidden) result calls the fixed
      // rejection event and branches to a safe return, so the rejected
      // operation's remaining code does not run and the process does not crash.
      // The event carries no metadata beyond its fixed sentence.
      tir::Value allowed = function.allocate_value(Type::bool_type());
      tir::Op negate;
      negate.kind = tir::OpKind::Unary;
      negate.location = marker_location;
      negate.unary_op = tir::UnaryOp::LogicalNot;
      negate.operand = condition;
      negate.result = allowed;
      function.add_operation(std::move(negate));

      tir::Value status = function.allocate_value(Type::bool_type());
      tir::Op check;
      check.kind = tir::OpKind::Call;
      check.location = marker_location;
      check.callee = "nve.reject_guard";
      check.arguments = {allowed};
      check.result = status;
      function.add_operation(std::move(check));

      const int reject_label = function.allocate_label();
      const int continue_label = function.allocate_label();
      tir::Op branch;
      branch.kind = tir::OpKind::BranchCond;
      branch.location = marker_location;
      branch.operand = status;
      branch.true_label = continue_label;
      branch.false_label = reject_label;
      function.add_operation(std::move(branch));

      tir::Op reject_block;
      reject_block.kind = tir::OpKind::Label;
      reject_block.label_id = reject_label;
      function.add_operation(std::move(reject_block));

      // The rejected path leaves every lexical scope safely: borrows end and
      // owned/cleanup obligations are discharged, then the function returns a
      // zero value (or void). It never falls through to later statements.
      emit_all_end_borrows(function);
      emit_deferred_from(0, function);
      tir::Op safe_return;
      safe_return.kind = tir::OpKind::Return;
      safe_return.location = marker_location;
      if (!function.return_type().is_void()) {
        safe_return.operand =
            zero_value(function, marker_location, function.return_type());
      }
      function.add_operation(std::move(safe_return));

      tir::Op continue_block;
      continue_block.kind = tir::OpKind::Label;
      continue_block.label_id = continue_label;
      function.add_operation(std::move(continue_block));
      continue;
    }
    tir::Value passed = condition;
    tir::Value message = constant_text(
        function, marker_location, runtime_guard_message(*obligation, clause));
    tir::Value obligation_id = constant_text(
        function, marker_location, obligation->contract_id);
    tir::Value category = constant_text(
        function, marker_location,
        obligation->failure_category.empty() ? "runtime_guard"
                                             : obligation->failure_category);
    tir::Op guard;
    guard.kind = tir::OpKind::Call;
    guard.location = marker_location;
    guard.callee = "nve.runtime_guard";
    guard.arguments = {passed, message, obligation_id, category};
    function.add_operation(std::move(guard));
  }
}

void TirBuilder::emit_unreachable_verification_markers(
    const Stmt& statement, tir::Function& function) {
  switch (statement.kind()) {
    case Stmt::Kind::Verify:
      lower_verify_statement(static_cast<const VerifyStmt&>(statement),
                             function, true);
      return;
    case Stmt::Kind::Block: {
      const auto& block = static_cast<const BlockStmt&>(statement);
      for (const StmtPtr& child : block.statements())
        if (child) emit_unreachable_verification_markers(*child, function);
      return;
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(statement);
      emit_unreachable_verification_markers(branch.then_branch(), function);
      if (branch.else_branch())
        emit_unreachable_verification_markers(*branch.else_branch(), function);
      return;
    }
    case Stmt::Kind::While:
      emit_unreachable_verification_markers(
          static_cast<const WhileStmt&>(statement).body(), function);
      return;
    case Stmt::Kind::DoWhile:
      emit_unreachable_verification_markers(
          static_cast<const DoWhileStmt&>(statement).body(), function);
      return;
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(statement);
      if (loop.has_initializer())
        emit_unreachable_verification_markers(*loop.initializer(), function);
      if (loop.has_step())
        emit_unreachable_verification_markers(*loop.step(), function);
      emit_unreachable_verification_markers(loop.body(), function);
      return;
    }
    case Stmt::Kind::ForIn:
      emit_unreachable_verification_markers(
          static_cast<const ForInStmt&>(statement).body(), function);
      return;
    case Stmt::Kind::TaskScope:
      emit_unreachable_verification_markers(
          static_cast<const TaskScopeStmt&>(statement).body(), function);
      return;
    case Stmt::Kind::Timeout:
      emit_unreachable_verification_markers(
          static_cast<const TimeoutStmt&>(statement).body(), function);
      return;
    case Stmt::Kind::Switch: {
      const auto& selector = static_cast<const SwitchStmt&>(statement);
      for (const SwitchCase& arm : selector.cases())
        if (arm.body)
          emit_unreachable_verification_markers(*arm.body, function);
      return;
    }
    case Stmt::Kind::Match: {
      const auto& selector = static_cast<const MatchStmt&>(statement);
      for (const MatchStmtArm& arm : selector.arms())
        if (arm.body)
          emit_unreachable_verification_markers(*arm.body, function);
      return;
    }
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      if (label.body())
        emit_unreachable_verification_markers(*label.body(), function);
      return;
    }
    default:
      return;
  }
}

const nve::Obligation* TirBuilder::find_verification_obligation(
    VerifyClauseKind kind, VerifyClauseScope scope,
    const SourceLocation& location, const std::string& source) const {
  if (current_verification_ == nullptr) return nullptr;
  std::string kind_name;
  switch (kind) {
    case VerifyClauseKind::Require: kind_name = "require"; break;
    case VerifyClauseKind::Assert: kind_name = "assert"; break;
    case VerifyClauseKind::Ensure: kind_name = "ensure"; break;
    case VerifyClauseKind::Invariant: kind_name = "invariant"; break;
    case VerifyClauseKind::Reject: kind_name = "reject"; break;
  }
  std::string scope_name;
  switch (scope) {
    case VerifyClauseScope::FunctionScope: scope_name = "function"; break;
    case VerifyClauseScope::ScopedBlock: scope_name = "scoped"; break;
    case VerifyClauseScope::Loop: scope_name = "loop"; break;
    case VerifyClauseScope::ObjectState: scope_name = "object"; break;
    case VerifyClauseScope::CallSite: scope_name = "call-site"; break;
  }
  for (const nve::Obligation& obligation : current_verification_->obligations) {
    if (obligation.id >
        static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
      continue;
    if (emitted_verification_ids_.count(static_cast<int>(obligation.id)) != 0)
      continue;
    if (nve::obligation_kind_name(obligation.kind) != kind_name) continue;
    if (obligation.contract_scope != scope_name) continue;
    if (obligation.source_text != source) continue;
    if (obligation.location.file != location.file ||
        obligation.location.line != location.line ||
        obligation.location.column != location.column ||
        obligation.location.offset != location.offset)
      continue;
    return &obligation;
  }
  return nullptr;
}

std::vector<const nve::Obligation*> TirBuilder::call_site_obligations_at(
    const SourceLocation& location) const {
  std::vector<const nve::Obligation*> matches;
  if (current_verification_ == nullptr) return matches;
  for (const nve::Obligation& obligation : current_verification_->obligations) {
    if (obligation.id >
        static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
      continue;
    if (emitted_verification_ids_.count(static_cast<int>(obligation.id)) != 0)
      continue;
    if (obligation.contract_scope != "call-site") continue;
    if (obligation.location.file != location.file ||
        obligation.location.line != location.line ||
        obligation.location.column != location.column ||
        obligation.location.offset != location.offset)
      continue;
    matches.push_back(&obligation);
  }
  return matches;
}

void TirBuilder::emit_call_site_verification_markers(
    const CallExpr& call, tir::Function& function) {
  if (current_verification_ == nullptr) return;
  for (const nve::Obligation* obligation :
       call_site_obligations_at(call.location())) {
    emit_verification_marker(function, *obligation, obligation->location);
  }
}

const nve::Obligation* TirBuilder::find_pending_memory_obligation(
    nve::ObligationKind kind, const SourceLocation& location) const {
  if (current_verification_ == nullptr) return nullptr;
  for (const nve::Obligation& obligation : current_verification_->obligations) {
    if (obligation.id >
        static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
      continue;
    if (emitted_verification_ids_.count(static_cast<int>(obligation.id)) != 0)
      continue;
    if (obligation.contract_scope != "memory") continue;
    if (obligation.kind != kind) continue;
    if (obligation.location.file != location.file ||
        obligation.location.line != location.line ||
        obligation.location.column != location.column ||
        obligation.location.offset != location.offset)
      continue;
    return &obligation;
  }
  return nullptr;
}

void TirBuilder::emit_memory_obligation_at(const SourceLocation& location,
                                           tir::Function& function,
                                           const tir::Value& pointer,
                                           const tir::Value& index) {
  if (current_verification_ == nullptr) return;
  if (function.verification() == nullptr) return;
  std::vector<const nve::Obligation*> pending;
  for (const nve::Obligation& obligation : current_verification_->obligations) {
    if (obligation.id >
        static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
      continue;
    if (emitted_verification_ids_.count(static_cast<int>(obligation.id)) != 0)
      continue;
    if (obligation.contract_scope != "memory") continue;
    if (obligation.location.file != location.file ||
        obligation.location.line != location.line ||
        obligation.location.column != location.column ||
        obligation.location.offset != location.offset)
      continue;
    pending.push_back(&obligation);
  }
  for (const nve::Obligation* obligation : pending) {
    const int id = static_cast<int>(obligation->id);
    if (emitted_verification_ids_.count(id) != 0) continue;
    emit_verification_marker(function, *obligation, obligation->location);
    if (obligation->state != nve::ProofState::RuntimeEnforced) continue;
    tir::Value passed;
    if (obligation->kind == nve::ObligationKind::MemoryNullability) {
      if (!pointer.is_valid()) continue;
      tir::Value null_value = function.allocate_value(pointer.type);
      tir::Op null_op;
      null_op.kind = tir::OpKind::ConstantNull;
      null_op.location = obligation->location;
      null_op.result = null_value;
      function.add_operation(std::move(null_op));
      passed = function.allocate_value(Type::bool_type());
      tir::Op compare;
      compare.kind = tir::OpKind::Binary;
      compare.location = obligation->location;
      compare.binary_op = tir::BinaryOp::NotEqual;
      compare.lhs = pointer;
      compare.rhs = null_value;
      compare.result = passed;
      function.add_operation(std::move(compare));
    } else if (obligation->kind == nve::ObligationKind::MemoryBounds) {
      if (!index.is_valid() || obligation->static_bound < 0) continue;
      const Type index_type =
          index.type.is_valid() ? index.type : Type::u64_type();
      auto constant_int = [&](long long value) {
        tir::Value constant = function.allocate_value(index_type);
        tir::Op op;
        op.kind = tir::OpKind::ConstantInt;
        op.location = obligation->location;
        op.result = constant;
        op.integer_value = value;
        function.add_operation(std::move(op));
        return constant;
      };
      auto compare = [&](tir::BinaryOp op_kind, const tir::Value& lhs,
                         const tir::Value& rhs) {
        tir::Value result = function.allocate_value(Type::bool_type());
        tir::Op op;
        op.kind = tir::OpKind::Binary;
        op.location = obligation->location;
        op.binary_op = op_kind;
        op.lhs = lhs;
        op.rhs = rhs;
        op.result = result;
        function.add_operation(std::move(op));
        return result;
      };
      const tir::Value zero = constant_int(0);
      const tir::Value bound = constant_int(obligation->static_bound);
      const tir::Value lower_ok =
          compare(tir::BinaryOp::GreaterEqual, index, zero);
      const tir::Value upper_ok = compare(tir::BinaryOp::Less, index, bound);
      tir::Value both = function.allocate_value(Type::bool_type());
      tir::Op conjunction;
      conjunction.kind = tir::OpKind::Binary;
      conjunction.location = obligation->location;
      // BitwiseAnd on two boolean operands is the LLVM i1 AndOp; the TIR/MLIR
      // binary lowering has no separate non-short-circuit boolean conjunction.
      conjunction.binary_op = tir::BinaryOp::BitwiseAnd;
      conjunction.lhs = lower_ok;
      conjunction.rhs = upper_ok;
      conjunction.result = both;
      function.add_operation(std::move(conjunction));
      passed = both;
    } else {
      continue;
    }
    if (!passed.is_valid()) continue;
    tir::Value message = constant_text(
        function, obligation->location,
        runtime_guard_message(*obligation, obligation->location));
    tir::Value obligation_id =
        constant_text(function, obligation->location, obligation->contract_id);
    tir::Value category = constant_text(
        function, obligation->location,
        obligation->failure_category.empty() ? "runtime_guard"
                                             : obligation->failure_category);
    tir::Op guard;
    guard.kind = tir::OpKind::Call;
    guard.location = obligation->location;
    guard.callee = "nve.runtime_guard";
    guard.arguments = {passed, message, obligation_id, category};
    function.add_operation(std::move(guard));
  }
}

void TirBuilder::emit_unbound_memory_markers(tir::Function& function) {
  if (current_verification_ == nullptr) return;
  if (function.verification() == nullptr) return;
  for (const nve::Obligation& obligation : current_verification_->obligations) {
    if (obligation.id >
        static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
      continue;
    if (obligation.contract_scope != "memory") continue;
    if (emitted_verification_ids_.count(static_cast<int>(obligation.id)) != 0)
      continue;
    if (obligation.state == nve::ProofState::RuntimeEnforced) {
      diagnostics_.error(
          diag::kVerifyPipelineIntegrity, obligation.location,
          "internal: runtime-enforced memory obligation " +
              std::to_string(obligation.id) + " (" +
              nve::obligation_kind_name(obligation.kind) +
              ") in function '" + function.name() +
              "' was not bound to a guarded operation");
      continue;
    }
    emit_verification_marker(function, obligation, obligation.location, true);
  }
}

void TirBuilder::lower_function(const FunctionDecl& function, const string& symbol,
                                tir::Module& module) {
  auto body = make_unique<tir::Function>(symbol, function.return_type());
  body->set_location(function.location());
  if (!function.location().is_valid() ||
      symbol.find("AsyncState_") != string::npos ||
      symbol.rfind("__iface_drop_", 0) == 0 ||
      symbol.find("__async_") != string::npos) {
    body->set_compiler_generated(true);
  }
  if (!function.return_resource_domain().empty()) {
    body->set_return_ownership(ValueOwnership::Owned);
    body->set_return_resource_domain(function.return_resource_domain());
  }
  if (function.returns_shared()) body->set_return_ownership(ValueOwnership::Shared);
  else if (!function.return_borrow_parameter().empty())
    body->set_return_ownership(function.returns_mutable_borrow()
                                   ? ValueOwnership::MutableBorrowed
                                   : ValueOwnership::Borrowed);
  else if (function.return_type().is_owned_array())
    body->set_return_ownership(ValueOwnership::Owned);
  else if (contains_owned_array(function.return_type()))
    body->set_return_ownership(ValueOwnership::Owned);
  if (!function.return_borrow_parameter().empty()) {
    body->set_return_borrow_parameter(function.return_borrow_parameter());
    tir::LifetimeRecord lifetime;
    lifetime.kind = tir::LifetimeKind::Return;
    lifetime.source_parameter = function.return_borrow_parameter();
    lifetime.mutable_access = function.returns_mutable_borrow();
    lifetime.location = function.location();
    body->add_lifetime(std::move(lifetime));
  }
  if (current_verification_ != nullptr &&
      current_verification_->function_symbol == symbol) {
    body->set_verification(*current_verification_);
  }
  tir::Function* function_ir = module.add_function(move(body));
  current_function_ = function_ir;

  scopes_.clear();
  boxed_slots_.clear();
  readonly_working_slots_.clear();
  readonly_source_versions_.clear();
  loop_stack_.clear();
  deferred_expressions_.clear();
  conditional_depth_ = 0;
  transfer_context_ = tir::TransferKind::Local;
  borrow_scopes_.clear();
  escaping_borrows_.clear();
  push_scope();
  borrow_scopes_.emplace_back();
  deferred_expressions_.emplace_back();

  for (const Parameter& parameter : function.parameters()) {
    const ValueOwnership ownership = parameter.shared
        ? ValueOwnership::Shared
        : parameter.borrowed || parameter.type.is_readonly_reference()
        ? (parameter.mutable_borrow && !parameter.type.is_readonly_reference()
               ? ValueOwnership::MutableBorrowed
               : ValueOwnership::Borrowed)
        : parameter.type.is_array_view()
        ? ValueOwnership::Borrowed
        : (((parameter.type.is_pointer() && !parameter.type.is_unowned_ffi_pointer()) ||
            parameter.type.is_owned_array() ||
            contains_owned_array(parameter.type) ||
            parameter.type.is_owned_string() ||
            parameter.type.is_dynamic_array())
                                       ? ValueOwnership::Owned
                                       : ValueOwnership::Trivial);
    tir::Value param_val = function_ir->allocate_value(parameter.type, ownership);
    function_ir->add_parameter(parameter.name, parameter.type, param_val, ownership,
                               parameter.resource_domain);
    if (parameter.borrowed || parameter.type.is_readonly_reference()) {
      // A borrowed parameter's lifetime is owned by the caller. Keeping the
      // record here preserves that relationship through TIR transformations.
      tir::LifetimeRecord lifetime;
      lifetime.borrow = param_val;
      lifetime.kind = tir::LifetimeKind::Parameter;
      lifetime.source_parameter = parameter.name;
      lifetime.mutable_access =
          parameter.mutable_borrow && !parameter.type.is_readonly_reference();
      lifetime.location = parameter.location;
      function_ir->add_lifetime(std::move(lifetime));
    }

    if (parameter.boxed_capture) {
      std::string cell_cleanup;
      if (!parameter.borrowed && !parameter.type.is_readonly_reference()) {
        if (parameter.shared) {
          cell_cleanup = "memory.shared_release";
        } else if (parameter.type.is_owned_array()) {
          cell_cleanup = "array.owned_release";
        } else if (parameter.type.is_soa()) {
          cell_cleanup = "soa.owned_release";
        } else if (parameter.type.is_owned_string()) {
          cell_cleanup = "file.free_text";
        } else if (parameter.type.is_dynamic_array()) {
          cell_cleanup = "nrq_array_free";
        } else if (contains_owned_array(parameter.type) ||
                   (!parameter.type.is_pointer() &&
                    contains_owned_resource_tir(parameter.type))) {
          cell_cleanup = "aggregate.owned_drop";
        } else if (!parameter.resource_domain.empty()) {
          cell_cleanup = cleanup_for_resource_domain(parameter.resource_domain);
        } else if (parameter.type.is_pointer() &&
                   !parameter.type.is_unowned_ffi_pointer()) {
          cell_cleanup = "memory.deallocate";
        }
      }
      const std::string cell_drop = ensure_cell_drop_function(
          parameter.type, cell_cleanup, parameter.location);
      const Type cell_ptr_type = Type::pointer_type(parameter.type);
      tir::Value sz_val = function_ir->allocate_value(Type::u64_type());
      {
        tir::Op sz_op;
        sz_op.kind = tir::OpKind::ConstantInt;
        sz_op.location = parameter.location;
        sz_op.result = sz_val;
        sz_op.integer_value = static_cast<long long>(
            std::max<uint64_t>(1, nirq::type_size(parameter.type)));
        function_ir->add_operation(move(sz_op));
      }
      tir::Value cell_ptr = function_ir->allocate_value(cell_ptr_type);
      {
        tir::Op alloc_op;
        alloc_op.kind = tir::OpKind::Call;
        alloc_op.location = parameter.location;
        alloc_op.callee = "closure.alloc_cell";
        alloc_op.drop_callee = cell_drop;
        alloc_op.arguments.push_back(sz_val);
        alloc_op.result = cell_ptr;
        function_ir->add_operation(move(alloc_op));
      }
      tir::Value zero = function_ir->allocate_value(Type::u64_type());
      {
        tir::Op z;
        z.kind = tir::OpKind::ConstantInt;
        z.location = parameter.location;
        z.result = zero;
        z.integer_value = 0;
        function_ir->add_operation(move(z));
      }
      tir::Value elem_ptr = function_ir->allocate_value(parameter.type);
      {
        tir::Op gep;
        gep.kind = tir::OpKind::GetElementPtr;
        gep.location = parameter.location;
        gep.lhs = cell_ptr;
        gep.operand = zero;
        gep.field_index = -1;
        gep.result = elem_ptr;
        function_ir->add_operation(move(gep));
      }
      {
        tir::Op init_store;
        init_store.kind = tir::OpKind::Store;
        init_store.location = parameter.location;
        init_store.lhs = elem_ptr;
        init_store.operand = param_val;
        init_store.result = elem_ptr;
        function_ir->add_operation(move(init_store));
      }
      tir::Value slot = function_ir->allocate_value(cell_ptr_type);
      {
        tir::Op alloca;
        alloca.kind = tir::OpKind::Alloca;
        alloca.location = parameter.location;
        alloca.result = slot;
        alloca.slot_name = parameter.name;
        function_ir->add_operation(move(alloca));
      }
      {
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = parameter.location;
        store.lhs = slot;
        store.operand = cell_ptr;
        store.result = slot;
        function_ir->add_operation(move(store));
      }
      boxed_slots_.insert(slot.id);
      scopes_.back().emplace(parameter.name, slot);
      continue;
    }

    tir::Value slot = function_ir->allocate_value(parameter.type);
    tir::Op alloca;
    alloca.kind = tir::OpKind::Alloca;
    alloca.location = parameter.location;
    alloca.result = slot;
    alloca.slot_name = parameter.name;
    function_ir->add_operation(move(alloca));

    tir::Op store;
    store.kind = tir::OpKind::Store;
    store.location = parameter.location;
    store.lhs = slot;
    store.operand = param_val;
    store.result = slot;
    function_ir->add_operation(move(store));

    scopes_.back().emplace(parameter.name, slot);
    if (!parameter.borrowed && !parameter.type.is_readonly_reference()) {
      const bool needs_resource_release =
          (parameter.type.is_pointer() &&
           !parameter.type.is_unowned_ffi_pointer()) ||
          parameter.type.is_owned_array() ||
          contains_owned_array(parameter.type) ||
          parameter.type.is_owned_string() ||
          parameter.type.is_dynamic_array() ||
          contains_owned_resource_tir(parameter.type);
      const bool needs_nested_drop = has_nested_destructor(parameter.type);
      const std::string parameter_drop =
          destructor_symbol_for(parameter.type);
      if (needs_resource_release || !parameter_drop.empty() ||
          needs_nested_drop) {
        DeferredCall cleanup;
        if (needs_resource_release) {
          // A dynamic array parameter owns its buffer, so the callee releases it at
          // its own scope exit. The release takes the container value; the lowering
          // hands the runtime the buffer field, which is the only part it owns.
          cleanup.callee = parameter.shared ? "memory.shared_release"
              : parameter.type.is_owned_array() ? "array.owned_release"
              : parameter.type.is_soa() ? "soa.owned_release"
              : parameter.type.is_owned_string() ? "file.free_text"
              : parameter.type.is_dynamic_array() ? "nrq_array_free"
              : (contains_owned_array(parameter.type) ||
                 (!parameter.type.is_pointer() &&
                  contains_owned_resource_tir(parameter.type)))
                    ? "aggregate.owned_drop"
              : !parameter.resource_domain.empty()
                    ? cleanup_for_resource_domain(parameter.resource_domain)
                    : "memory.deallocate";
        } else if (needs_nested_drop) {
          cleanup.callee = "aggregate.owned_drop";
        } else {
          cleanup.callee = "aggregate.user_drop";
        }
        cleanup.location = parameter.location;
        cleanup.automatic = true;
        cleanup.owner_slot = slot;
        cleanup.drop_callee = parameter_drop;
        if (!parameter_drop.empty() || needs_nested_drop) {
          cleanup.drop_live_slot = allocate_drop_live_flag(
              *function_ir, parameter.location, parameter.name);
        }
        populate_drop_guards(cleanup, *function_ir);
        if (needs_resource_release) {
          register_obligation(slot, cleanup.callee, parameter.location,
                              *function_ir);
        }
        deferred_expressions_.front().push_back(std::move(cleanup));
      }
    }
  }

  function_labels_.clear();
  collect_function_labels(function.body(), *function_ir);
  lower_block(function.body(), *function_ir);
  if (!block_terminated(*function_ir)) {
    emit_end_borrows(*function_ir);
    emit_deferred_from(0, *function_ir);
  }
  emit_unbound_memory_markers(*function_ir);
  deferred_expressions_.clear();
  borrow_scopes_.clear();
  current_function_ = nullptr;
  pop_scope();

  // Every block must end in a terminator. A void function may fall off the end
  // of its body, so it gets an implicit `return`. A non-void function can still
  // end on a merge label when every branch already returned (sema proves there
  // is no real fall-through), and that leftover block is simply unreachable.
  if (!block_terminated(*function_ir)) {
    tir::Op terminator;
    terminator.kind = function.return_type().is_void() ? tir::OpKind::Return
                                                       : tir::OpKind::Unreachable;
    terminator.location = function.location();
    function_ir->add_operation(move(terminator));
  }
}

bool TirBuilder::block_terminated(const tir::Function& function) {
  const auto& operations = function.operations();
  for (auto it = operations.rbegin(); it != operations.rend(); ++it) {
    // VerifyObligation is metadata-only: an unreachable clause still emits its
    // marker after the block terminator, and that marker must not make the
    // block look like it can fall through.
    if (it->kind == tir::OpKind::VerifyObligation) continue;
    switch (it->kind) {
      case tir::OpKind::Return:
      case tir::OpKind::Branch:
      case tir::OpKind::BranchCond:
      case tir::OpKind::Unreachable:
        return true;
      default:
        return false;
    }
  }
  return false;
}

static bool contains_shared_pointer_impl(const Type& type,
                                         std::unordered_set<std::string>& active) {
  if (type.is_shared_pointer()) return true;
  if (type.is_array()) return contains_shared_pointer_impl(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_shared_pointer_impl(element, active)) return true;
  }
  if (type.is_struct()) {
    const std::string key = "s:" + type.struct_name();
    if (!active.insert(key).second) return false;
    for (const auto& field : type.struct_fields())
      if (contains_shared_pointer_impl(field.second, active)) return true;
  }
  if (type.is_adt()) {
    const std::string key = "a:" + type.adt_name();
    if (!active.insert(key).second) return false;
    for (const AdtVariant& v : type.adt_variants())
      for (const Type& p : v.payload_types)
        if (contains_shared_pointer_impl(p, active)) return true;
  }
  return false;
}

static bool contains_shared_pointer(const Type& type) {
  std::unordered_set<std::string> active;
  return contains_shared_pointer_impl(type, active);
}

void TirBuilder::report_lower_statement_depth_limit(SourceLocation location) {
  if (lower_statement_depth_reported_) return;
  lower_statement_depth_reported_ = true;
  diagnostics_.error(
      diag::kLoweringNestingLimit, location,
      "source nesting is deeper than TIR lowering supports (" +
          std::to_string(kMaxLowerStatementDepth) + " statement levels)");
}

void TirBuilder::report_lower_expression_depth_limit(SourceLocation location) {
  if (lower_expression_depth_reported_) return;
  lower_expression_depth_reported_ = true;
  diagnostics_.error(
      diag::kLoweringNestingLimit, location,
      "expression nesting is deeper than TIR lowering supports (" +
          std::to_string(kMaxLowerExpressionDepth) + " levels)");
}

void TirBuilder::lower_block(const BlockStmt& block, tir::Function& function) {
  if (lower_statement_depth_ >= kMaxLowerStatementDepth) {
    report_lower_statement_depth_limit(block.location());
    return;
  }
  LowerStatementDepthGuard depth_guard(*this);
  tir::Function::LocationScope block_loc(function, block.location());
  push_scope();
  borrow_scopes_.emplace_back();
  deferred_expressions_.emplace_back();
  for (const StmtPtr& statement : block.statements()) {
    // Statements after `return`, `break` or `continue` are unreachable and the
    // backend cannot represent operations behind a terminator, so they are
    // dropped. Two kinds are exceptions: a label is a branch target, so its
    // block must exist even when the code that falls into it is dead; and a
    // verify clause is metadata-only (the static engine still records a
    // vacuous obligation for it), so its marker must be emitted even when the
    // clause itself is unreachable.
    if (block_terminated(function) && statement->kind() != Stmt::Kind::Label) {
      emit_unreachable_verification_markers(*statement, function);
      continue;
    }
    lower_statement(*statement, function);
  }
  if (!block_terminated(function)) {
    // Ends borrows before the owning scope releases its values: a borrow must
    // never outlive the owner whose cleanup runs at this boundary.
    tir::Function::LocationScope cleanup_loc(function, block.location(),
                                             /*generated=*/true);
    emit_end_borrows(function);
    emit_deferred_from(deferred_expressions_.size() - 1, function);
  }
  deferred_expressions_.pop_back();
  borrow_scopes_.pop_back();
  pop_scope();
}

void TirBuilder::emit_move(const tir::Value& source, tir::Function& function,
                           const SourceLocation& location, tir::Value& result) {
  if (!source.is_valid()) return;
  // A move produces a distinct value number even though lowering aliases the
  // source. The alias is what lets verification say "the source is no longer
  // usable" without inventing a runtime copy.
  result = function.allocate_value(source.type, source.ownership, source.arena_id,
                                  source.arena_kind);
  tir::Op move_op;
  move_op.kind = tir::OpKind::Move;
  move_op.location = location;
  move_op.operand = source;
  move_op.result = result;
  move_op.transfer_kind = transfer_context_;
  function.add_operation(std::move(move_op));
}

void TirBuilder::emit_end_borrows(tir::Function& function) {
  if (borrow_scopes_.empty()) return;
  for (tir::Value borrow : borrow_scopes_.back()) {
    // A borrow returned to the caller remains valid there and is not ended at
    // this scope boundary.
    if (escaping_borrows_.count(borrow.id) != 0) continue;
    tir::Op end;
    end.kind = tir::OpKind::EndBorrow;
    end.operand = borrow;
    function.add_operation(std::move(end));
  }
  borrow_scopes_.back().clear();
}

void TirBuilder::emit_all_end_borrows(tir::Function& function) {
  // A terminator closes every lexical scope at once, innermost first. Do not
  // clear the outer vectors: this return may sit inside a conditional branch,
  // and the fallthrough path still needs those outer borrows intact when their
  // enclosing blocks exit normally.
  emit_end_borrows_from(0, function);
}

void TirBuilder::emit_end_borrows_from(std::size_t depth,
                                       tir::Function& function) {
  // Innermost first, so a borrow of a borrow is ended before its source. The
  // scopes stay in place: `break` and `continue` end them only on the branch
  // they emit, and the enclosing block's own exit still has to close them.
  for (std::size_t level = borrow_scopes_.size(); level > depth; --level) {
    for (tir::Value borrow : borrow_scopes_[level - 1]) {
      if (escaping_borrows_.count(borrow.id) != 0) continue;
      tir::Op end;
      end.kind = tir::OpKind::EndBorrow;
      end.operand = borrow;
      function.add_operation(std::move(end));
    }
  }
}

static Type pattern_effective_type(const Pattern& pattern,
                                   const Type& fallback) {
  if (pattern.resolved_type.is_valid()) return pattern.resolved_type;
  return fallback;
}

static std::vector<Type> pattern_variant_payloads(const Type& subject_type,
                                                  const Pattern& pattern) {
  if (!subject_type.is_adt()) return {};
  for (const AdtVariant& variant : subject_type.adt_variants()) {
    if ((pattern.resolved_adt_tag >= 0 &&
         variant.tag == pattern.resolved_adt_tag) ||
        (!pattern.pattern_variant_name.empty() &&
         variant.name == pattern.pattern_variant_name))
      return variant.payload_types;
  }
  return {};
}

static Type pattern_payload_element_type(const Pattern& variant,
                                         const std::vector<Type>& payloads,
                                         std::size_t index) {
  if (index < payloads.size() && payloads[index].is_valid())
    return payloads[index];
  if (index < variant.elements.size() && variant.elements[index]) {
    const Pattern& child = *variant.elements[index];
    if (child.resolved_type.is_valid()) return child.resolved_type;
    if (child.kind == PatternKind::Binding && child.binding.type.is_valid())
      return child.binding.type;
  }
  return Type::i32_type();
}

// Maps each array-pattern element position to the array index it destructures.
// Sema records the mapping on each element; the derivation mirrors Sema's rule
// so a hand-built pattern without resolved indices still lowers correctly.
static std::vector<int> pattern_array_mapping(const Pattern& pattern,
                                              const Type& subject_type) {
  const std::size_t total = pattern.elements.size();
  std::vector<int> mapping(total, -1);
  bool has_resolved = false;
  for (std::size_t i = 0; i < total; ++i) {
    const Pattern* element = pattern.elements[i].get();
    if (!element || element->kind == PatternKind::Rest) continue;
    if (element->resolved_field_index >= 0) has_resolved = true;
  }
  if (has_resolved) {
    for (std::size_t i = 0; i < total; ++i) {
      const Pattern* element = pattern.elements[i].get();
      if (element && element->kind != PatternKind::Rest &&
          element->resolved_field_index >= 0)
        mapping[i] = element->resolved_field_index;
    }
    return mapping;
  }
  const std::size_t length =
      subject_type.is_array() ? subject_type.array_length() : total;
  if (!pattern.has_rest) {
    for (std::size_t i = 0; i < total && i < length; ++i)
      mapping[i] = static_cast<int>(i);
    return mapping;
  }
  const std::size_t rest_index = pattern.rest_index;
  const std::size_t after =
      total > rest_index + 1 ? total - (rest_index + 1) : 0;
  for (std::size_t i = 0; i < total; ++i) {
    const Pattern* element = pattern.elements[i].get();
    if (!element || element->kind == PatternKind::Rest) continue;
    std::size_t target = 0;
    if (i < rest_index) {
      target = i;
    } else {
      if (after == 0 || length < after) continue;
      target = length - after + (i - rest_index - 1);
    }
    if (target < length) mapping[i] = static_cast<int>(target);
  }
  return mapping;
}

bool TirBuilder::pattern_always_matches(const Pattern& pattern) const {
  switch (pattern.kind) {
    case PatternKind::Wildcard:
    case PatternKind::Rest:
      return true;
    case PatternKind::Binding:
      return pattern.subpattern ? pattern_always_matches(*pattern.subpattern)
                                : true;
    case PatternKind::Or:
      for (const auto& element : pattern.elements)
        if (element && pattern_always_matches(*element)) return true;
      return false;
    case PatternKind::Struct:
      for (const PatternField& field : pattern.fields)
        if (field.pattern && !pattern_always_matches(*field.pattern))
          return false;
      return true;
    case PatternKind::Tuple:
    case PatternKind::Array:
      for (const auto& element : pattern.elements)
        if (element && !pattern_always_matches(*element)) return false;
      return true;
    default:
      return false;
  }
}

bool TirBuilder::pattern_contains_or(const Pattern& pattern) const {
  if (pattern.kind == PatternKind::Or) return true;
  if (pattern.subpattern && pattern_contains_or(*pattern.subpattern))
    return true;
  for (const auto& element : pattern.elements)
    if (element && pattern_contains_or(*element)) return true;
  for (const PatternField& field : pattern.fields)
    if (field.pattern && pattern_contains_or(*field.pattern)) return true;
  return false;
}

void TirBuilder::collect_or_patterns(const Pattern& pattern,
                                     std::vector<const Pattern*>& out) const {
  if (pattern.kind == PatternKind::Or) out.push_back(&pattern);
  if (pattern.subpattern) collect_or_patterns(*pattern.subpattern, out);
  for (const auto& element : pattern.elements)
    if (element) collect_or_patterns(*element, out);
  for (const PatternField& field : pattern.fields)
    if (field.pattern) collect_or_patterns(*field.pattern, out);
}

void TirBuilder::collect_pattern_bindings(
    const Pattern& pattern, std::vector<const PatternBinding*>& out) const {
  switch (pattern.kind) {
    case PatternKind::Binding:
      if (!pattern.binding.name.empty() && pattern.binding.name != "_")
        out.push_back(&pattern.binding);
      if (pattern.subpattern)
        collect_pattern_bindings(*pattern.subpattern, out);
      return;
    case PatternKind::Or:
    case PatternKind::Variant:
    case PatternKind::Tuple:
    case PatternKind::Array:
      for (const auto& element : pattern.elements)
        if (element) collect_pattern_bindings(*element, out);
      return;
    case PatternKind::Struct:
      for (const PatternField& field : pattern.fields)
        if (field.pattern) collect_pattern_bindings(*field.pattern, out);
      return;
    default:
      return;
  }
}

void TirBuilder::allocate_pattern_binding_slots(
    const Pattern& pattern,
    std::unordered_map<std::string, tir::Value>& slots,
    std::vector<std::pair<const PatternBinding*, tir::Value>>& bindings,
    const SourceLocation& fallback_location, tir::Function& function) {
  std::vector<const PatternBinding*> collected;
  collect_pattern_bindings(pattern, collected);
  for (const PatternBinding* binding : collected) {
    if (binding == nullptr || binding->name.empty() || binding->name == "_")
      continue;
    if (slots.find(binding->name) != slots.end()) continue;
    const Type slot_type =
        binding->type.is_valid() ? binding->type : Type::i32_type();
    tir::Value slot = function.allocate_value(slot_type);
    tir::Op alloca;
    alloca.kind = tir::OpKind::Alloca;
    alloca.location = binding->location.is_valid() ? binding->location
                                                   : fallback_location;
    alloca.result = slot;
    alloca.slot_name = binding->name;
    function.add_operation(std::move(alloca));
    slots.emplace(binding->name, slot);
    bindings.emplace_back(binding, slot);
    if (!scopes_.empty()) scopes_.back().emplace(binding->name, slot);
  }
}

tir::Value TirBuilder::lower_pattern_test(
    const Pattern& pattern, const tir::Value& subject,
    const Type& subject_type,
    std::unordered_map<const Pattern*, tir::Value>& or_slots,
    tir::Function& function, const tir::Value& cached_tag) {
  const SourceLocation location = pattern.location;
  const Type effective = pattern_effective_type(
      pattern, subject_type.is_valid() ? subject_type : subject.type);

  auto make_int_constant = [&](const Type& type, long long value) {
    Type constant_type = type.is_valid() ? type : Type::i32_type();
    tir::Value result = function.allocate_value(constant_type);
    tir::Op op;
    op.kind = tir::OpKind::ConstantInt;
    op.location = location;
    op.integer_value = value;
    op.result = result;
    function.add_operation(std::move(op));
    return result;
  };
  auto compare_equal = [&](const tir::Value& lhs, const tir::Value& rhs) {
    tir::Value result = function.allocate_value(Type::bool_type());
    tir::Op compare;
    compare.kind = tir::OpKind::Binary;
    compare.binary_op = tir::BinaryOp::Equal;
    compare.location = location;
    compare.lhs = lhs;
    compare.rhs = rhs;
    compare.result = result;
    function.add_operation(std::move(compare));
    return result;
  };
  auto read_tag = [&]() {
    if (cached_tag.is_valid()) return cached_tag;
    tir::Value tag = function.allocate_value(Type::i32_type());
    tir::Op op;
    op.kind = tir::OpKind::AdtTag;
    op.location = location;
    op.operand = subject;
    op.result = tag;
    function.add_operation(std::move(op));
    return tag;
  };
  auto combine_and = [&](const std::vector<std::function<tir::Value()>>& parts) {
    if (parts.empty()) return constant_bool(function, location, true);
    if (parts.size() == 1) return parts[0]();
    tir::Value result = function.allocate_value(Type::bool_type());
    {
      tir::Op alloca;
      alloca.kind = tir::OpKind::Alloca;
      alloca.location = location;
      alloca.result = result;
      alloca.slot_name = "$pattern_test";
      function.add_operation(std::move(alloca));
    }
    {
      tir::Value falsity = constant_bool(function, location, false);
      tir::Op store;
      store.kind = tir::OpKind::Store;
      store.location = location;
      store.lhs = result;
      store.operand = falsity;
      store.result = result;
      function.add_operation(std::move(store));
    }
    const int pass_label = function.allocate_label();
    const int fail_label = function.allocate_label();
    const int done_label = function.allocate_label();
    std::vector<int> next_labels(parts.size(), -1);
    for (std::size_t i = 1; i < parts.size(); ++i)
      next_labels[i] = function.allocate_label();
    for (std::size_t i = 0; i < parts.size(); ++i) {
      if (i > 0) {
        tir::Op label;
        label.kind = tir::OpKind::Label;
        label.label_id = next_labels[i];
        function.add_operation(std::move(label));
      }
      tir::Value condition = parts[i]();
      const bool last = i + 1 == parts.size();
      tir::Op branch;
      branch.kind = tir::OpKind::BranchCond;
      branch.location = location;
      branch.operand = condition;
      branch.true_label = last ? pass_label : next_labels[i + 1];
      branch.false_label = fail_label;
      function.add_operation(std::move(branch));
    }
    {
      tir::Op label;
      label.kind = tir::OpKind::Label;
      label.label_id = pass_label;
      function.add_operation(std::move(label));
    }
    {
      tir::Value truth = constant_bool(function, location, true);
      tir::Op store;
      store.kind = tir::OpKind::Store;
      store.location = location;
      store.lhs = result;
      store.operand = truth;
      store.result = result;
      function.add_operation(std::move(store));
    }
    {
      tir::Op jump;
      jump.kind = tir::OpKind::Branch;
      jump.location = location;
      jump.label_id = done_label;
      function.add_operation(std::move(jump));
    }
    {
      tir::Op label;
      label.kind = tir::OpKind::Label;
      label.label_id = fail_label;
      function.add_operation(std::move(label));
    }
    {
      tir::Op jump;
      jump.kind = tir::OpKind::Branch;
      jump.location = location;
      jump.label_id = done_label;
      function.add_operation(std::move(jump));
    }
    {
      tir::Op label;
      label.kind = tir::OpKind::Label;
      label.label_id = done_label;
      function.add_operation(std::move(label));
    }
    return load_value(function, location, result);
  };

  switch (pattern.kind) {
    case PatternKind::Wildcard:
    case PatternKind::Rest:
      return constant_bool(function, location, true);
    case PatternKind::Binding:
      if (pattern.subpattern)
        return lower_pattern_test(*pattern.subpattern, subject, effective,
                                  or_slots, function, cached_tag);
      return constant_bool(function, location, true);
    case PatternKind::Literal: {
      const Type subject_value_type =
          subject.type.is_valid() ? subject.type : effective;
      switch (pattern.literal_kind) {
        case PatternLiteralKind::Integer:
        case PatternLiteralKind::Char: {
          tir::Value expected =
              make_int_constant(subject_value_type, pattern.int_value);
          return compare_equal(subject, expected);
        }
        case PatternLiteralKind::EnumVariant: {
          tir::Value expected =
              make_int_constant(subject_value_type, pattern.resolved_enum_value);
          return compare_equal(subject, expected);
        }
        case PatternLiteralKind::Bool: {
          const Type bool_type =
              subject_value_type.is_bool() ? subject_value_type : Type::bool_type();
          tir::Value expected =
              make_int_constant(bool_type, pattern.bool_value ? 1 : 0);
          return compare_equal(subject, expected);
        }
        case PatternLiteralKind::Float: {
          Type float_type = subject_value_type.is_float()
                                ? subject_value_type
                                : Type::f64_type();
          tir::Value expected = function.allocate_value(float_type);
          tir::Op constant;
          constant.kind = tir::OpKind::ConstantFloat;
          constant.location = location;
          constant.float_value = pattern.float_value;
          constant.result = expected;
          function.add_operation(std::move(constant));
          return compare_equal(subject, expected);
        }
        case PatternLiteralKind::String: {
          tir::Value expected =
              constant_text(function, location, pattern.string_value);
          tir::Value equal = function.allocate_value(Type::bool_type());
          tir::Op compare;
          compare.kind = tir::OpKind::Call;
          compare.callee = "string.equals";
          compare.location = location;
          compare.arguments = {subject, expected};
          compare.result = equal;
          function.add_operation(std::move(compare));
          return equal;
        }
        case PatternLiteralKind::AdtUnitVariant: {
          const int tag_value =
              pattern.resolved_adt_tag >= 0 ? pattern.resolved_adt_tag : 0;
          tir::Value expected = make_int_constant(Type::i32_type(), tag_value);
          return compare_equal(read_tag(), expected);
        }
        case PatternLiteralKind::None:
          return constant_bool(function, location, true);
      }
      return constant_bool(function, location, true);
    }
    case PatternKind::Range: {
      Type bound_type = subject.type.is_valid() ? subject.type : effective;
      if (!bound_type.is_valid()) bound_type = Type::i32_type();
      auto compare_bound = [&](tir::BinaryOp op, long long value) {
        tir::Value bound = make_int_constant(bound_type, value);
        tir::Value result = function.allocate_value(Type::bool_type());
        tir::Op compare;
        compare.kind = tir::OpKind::Binary;
        compare.binary_op = op;
        compare.location = location;
        compare.lhs = subject;
        compare.rhs = bound;
        compare.result = result;
        function.add_operation(std::move(compare));
        return result;
      };
      std::vector<std::function<tir::Value()>> parts;
      const long long low = pattern.range_low;
      const long long high = pattern.range_high;
      const bool inclusive = pattern.range_inclusive;
      parts.push_back([&, low]() {
        return compare_bound(tir::BinaryOp::GreaterEqual, low);
      });
      parts.push_back([&, high, inclusive]() {
        return compare_bound(inclusive ? tir::BinaryOp::LessEqual
                                       : tir::BinaryOp::Less,
                             high);
      });
      return combine_and(parts);
    }
    case PatternKind::Or: {
      const std::size_t count = pattern.elements.size();
      if (count == 0) return constant_bool(function, location, true);
      tir::Value selector = function.allocate_value(Type::i32_type());
      {
        tir::Op alloca;
        alloca.kind = tir::OpKind::Alloca;
        alloca.location = location;
        alloca.result = selector;
        alloca.slot_name = "$or_select";
        function.add_operation(std::move(alloca));
      }
      or_slots[&pattern] = selector;
      if (count == 1) {
        tir::Value index_zero = make_int_constant(Type::i32_type(), 0);
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = location;
        store.lhs = selector;
        store.operand = index_zero;
        store.result = selector;
        function.add_operation(std::move(store));
        return lower_pattern_test(*pattern.elements.front(), subject, effective,
                                  or_slots, function, cached_tag);
      }
      tir::Value result = function.allocate_value(Type::bool_type());
      {
        tir::Op alloca;
        alloca.kind = tir::OpKind::Alloca;
        alloca.location = location;
        alloca.result = result;
        alloca.slot_name = "$or_test";
        function.add_operation(std::move(alloca));
      }
      {
        tir::Value falsity = constant_bool(function, location, false);
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = location;
        store.lhs = result;
        store.operand = falsity;
        store.result = result;
        function.add_operation(std::move(store));
      }
      const int pass_label = function.allocate_label();
      const int fail_label = function.allocate_label();
      const int done_label = function.allocate_label();
      std::vector<int> alt_labels(count, -1);
      std::vector<int> select_labels(count, -1);
      for (std::size_t i = 0; i < count; ++i) {
        alt_labels[i] = function.allocate_label();
        select_labels[i] = function.allocate_label();
      }
      for (std::size_t i = 0; i < count; ++i) {
        if (i > 0) {
          tir::Op label;
          label.kind = tir::OpKind::Label;
          label.label_id = alt_labels[i];
          function.add_operation(std::move(label));
        }
        const Pattern* alternative = pattern.elements[i].get();
        tir::Value matches =
            alternative
                ? lower_pattern_test(*alternative, subject, effective, or_slots,
                                     function, cached_tag)
                : constant_bool(function, location, false);
        tir::Op branch;
        branch.kind = tir::OpKind::BranchCond;
        branch.location = location;
        branch.operand = matches;
        branch.true_label = select_labels[i];
        branch.false_label =
            i + 1 < count ? alt_labels[i + 1] : fail_label;
        function.add_operation(std::move(branch));
      }
      for (std::size_t i = 0; i < count; ++i) {
        tir::Op label;
        label.kind = tir::OpKind::Label;
        label.label_id = select_labels[i];
        function.add_operation(std::move(label));
        tir::Value index_value =
            make_int_constant(Type::i32_type(), static_cast<long long>(i));
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = location;
        store.lhs = selector;
        store.operand = index_value;
        store.result = selector;
        function.add_operation(std::move(store));
        tir::Op jump;
        jump.kind = tir::OpKind::Branch;
        jump.location = location;
        jump.label_id = pass_label;
        function.add_operation(std::move(jump));
      }
      {
        tir::Op label;
        label.kind = tir::OpKind::Label;
        label.label_id = pass_label;
        function.add_operation(std::move(label));
      }
      {
        tir::Value truth = constant_bool(function, location, true);
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = location;
        store.lhs = result;
        store.operand = truth;
        store.result = result;
        function.add_operation(std::move(store));
      }
      {
        tir::Op jump;
        jump.kind = tir::OpKind::Branch;
        jump.location = location;
        jump.label_id = done_label;
        function.add_operation(std::move(jump));
      }
      {
        tir::Op label;
        label.kind = tir::OpKind::Label;
        label.label_id = fail_label;
        function.add_operation(std::move(label));
      }
      {
        tir::Op jump;
        jump.kind = tir::OpKind::Branch;
        jump.location = location;
        jump.label_id = done_label;
        function.add_operation(std::move(jump));
      }
      {
        tir::Op label;
        label.kind = tir::OpKind::Label;
        label.label_id = done_label;
        function.add_operation(std::move(label));
      }
      return load_value(function, location, result);
    }
    case PatternKind::Variant: {
      if (!effective.is_adt()) {
        const Type subject_value_type =
            subject.type.is_valid() ? subject.type : effective;
        tir::Value expected = make_int_constant(
            subject_value_type, pattern.resolved_enum_value);
        return compare_equal(subject, expected);
      }
      const int tag_value =
          pattern.resolved_adt_tag >= 0 ? pattern.resolved_adt_tag : 0;
      std::vector<std::function<tir::Value()>> parts;
      parts.push_back([&, tag_value]() {
        tir::Value expected = make_int_constant(Type::i32_type(), tag_value);
        return compare_equal(read_tag(), expected);
      });
      const std::vector<Type> payloads =
          pattern_variant_payloads(effective, pattern);
      for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
        const Pattern* child = pattern.elements[i].get();
        if (!child || child->kind == PatternKind::Rest) continue;
        if (pattern_always_matches(*child) && !pattern_contains_or(*child))
          continue;
        const std::size_t payload_index =
            child->resolved_field_index >= 0
                ? static_cast<std::size_t>(child->resolved_field_index)
                : i;
        const Type payload_type =
            pattern_payload_element_type(pattern, payloads, payload_index);
        parts.push_back([&, child, payload_index, payload_type]() {
          tir::Value projected = function.allocate_value(payload_type);
          tir::Op project;
          project.kind = tir::OpKind::AdtProject;
          project.location = child->location;
          project.operand = subject;
          project.integer_value = tag_value;
          project.field_index = static_cast<int>(payload_index);
          project.result = projected;
          function.add_operation(std::move(project));
          return lower_pattern_test(*child, projected, payload_type, or_slots,
                                    function);
        });
      }
      return combine_and(parts);
    }
    case PatternKind::Tuple: {
      const std::vector<Type>& elements = effective.tuple_elements();
      std::vector<std::function<tir::Value()>> parts;
      for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
        const Pattern* child = pattern.elements[i].get();
        if (!child) continue;
        if (pattern_always_matches(*child) && !pattern_contains_or(*child))
          continue;
        const std::size_t index = child->resolved_field_index >= 0
                                      ? static_cast<std::size_t>(
                                            child->resolved_field_index)
                                      : i;
        Type element_type =
            index < elements.size() && elements[index].is_valid()
                ? elements[index]
                : pattern_effective_type(*child, Type::i32_type());
        if (!element_type.is_valid()) element_type = Type::i32_type();
        parts.push_back([&, child, index, element_type]() {
          tir::Value element = extract_field(
              function, child->location, subject, static_cast<int>(index),
              element_type);
          return lower_pattern_test(*child, element, element_type, or_slots,
                                    function);
        });
      }
      return combine_and(parts);
    }
    case PatternKind::Struct: {
      const std::vector<std::pair<std::string, Type>>& fields =
          effective.struct_fields();
      std::vector<std::function<tir::Value()>> parts;
      for (const PatternField& field : pattern.fields) {
        const Pattern* child = field.pattern.get();
        if (!child) continue;
        if (pattern_always_matches(*child) && !pattern_contains_or(*child))
          continue;
        int index = field.field_index >= 0
                        ? field.field_index
                        : (child->resolved_field_index >= 0
                               ? child->resolved_field_index
                               : -1);
        if (index < 0) continue;
        Type field_type;
        if (static_cast<std::size_t>(index) < fields.size() &&
            fields[static_cast<std::size_t>(index)].second.is_valid())
          field_type = fields[static_cast<std::size_t>(index)].second;
        else
          field_type = pattern_effective_type(*child, Type::i32_type());
        if (!field_type.is_valid()) field_type = Type::i32_type();
        parts.push_back([&, child, index, field_type]() {
          tir::Value value =
              extract_field(function, child->location, subject, index,
                            field_type);
          return lower_pattern_test(*child, value, field_type, or_slots,
                                    function);
        });
      }
      return combine_and(parts);
    }
    case PatternKind::Array: {
      const std::vector<int> mapping = pattern_array_mapping(pattern, effective);
      const Type element_type = effective.is_array()
                                    ? effective.element_type()
                                    : Type::i32_type();
      std::vector<std::function<tir::Value()>> parts;
      for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
        const Pattern* child = pattern.elements[i].get();
        if (!child || child->kind == PatternKind::Rest) continue;
        if (mapping[i] < 0) continue;
        if (pattern_always_matches(*child) && !pattern_contains_or(*child))
          continue;
        Type child_type = element_type.is_valid() ? element_type
                                                  : pattern_effective_type(
                                                        *child, Type::i32_type());
        if (!child_type.is_valid()) child_type = Type::i32_type();
        const int index = mapping[i];
        parts.push_back([&, child, index, child_type]() {
          tir::Value element =
              extract_field(function, child->location, subject, index,
                            child_type);
          return lower_pattern_test(*child, element, child_type, or_slots,
                                    function);
        });
      }
      return combine_and(parts);
    }
  }
  return constant_bool(function, location, true);
}

void TirBuilder::materialize_pattern_bindings(
    const Pattern& pattern, const tir::Value& subject,
    const Type& subject_type, bool consuming,
    const std::unordered_map<std::string, tir::Value>& binding_slots,
    std::unordered_map<const Pattern*, tir::Value>& or_slots,
    tir::Function& function) {
  const SourceLocation location = pattern.location;
  const Type effective = pattern_effective_type(
      pattern, subject_type.is_valid() ? subject_type : subject.type);

  auto bind_slot = [&](const PatternBinding& binding) {
    if (binding.name.empty() || binding.name == "_") return;
    const auto found = binding_slots.find(binding.name);
    if (found == binding_slots.end() || !found->second.is_valid()) return;
    tir::Op store;
    store.kind = tir::OpKind::Store;
    store.location =
        binding.location.is_valid() ? binding.location : location;
    store.lhs = found->second;
    store.operand = subject;
    store.result = found->second;
    function.add_operation(std::move(store));
  };
  auto field_needs_release = [&](const Type& type) {
    if (!type.is_valid()) return false;
    return !destructor_symbol_for(type).empty() ||
           contains_owned_resource_tir(type) || has_nested_destructor(type);
  };

  switch (pattern.kind) {
    case PatternKind::Wildcard:
    case PatternKind::Rest:
      if (consuming) release_owned_value(effective, subject, location, function);
      return;
    case PatternKind::Binding: {
      bind_slot(pattern.binding);
      if (pattern.subpattern) {
        materialize_pattern_bindings(*pattern.subpattern, subject, effective,
                                     consuming, binding_slots, or_slots,
                                     function);
        return;
      }
      if (pattern.binding.name.empty() || pattern.binding.name == "_") {
        if (consuming)
          release_owned_value(effective, subject, location, function);
      }
      return;
    }
    case PatternKind::Literal:
    case PatternKind::Range:
      if (consuming) release_owned_value(effective, subject, location, function);
      return;
    case PatternKind::Or: {
      if (pattern.elements.empty()) {
        if (consuming)
          release_owned_value(effective, subject, location, function);
        return;
      }
      const auto find_selector = or_slots.find(&pattern);
      if (pattern.elements.size() == 1 || find_selector == or_slots.end() ||
          !find_selector->second.is_valid()) {
        if (pattern.elements.front())
          materialize_pattern_bindings(*pattern.elements.front(), subject,
                                       effective, consuming, binding_slots,
                                       or_slots, function);
        return;
      }
      tir::Value selector =
          load_value(function, location, find_selector->second);
      const std::size_t count = pattern.elements.size();
      std::vector<int> alternative_labels(count, -1);
      for (std::size_t i = 0; i < count; ++i)
        alternative_labels[i] = function.allocate_label();
      const int merge_label = function.allocate_label();
      for (std::size_t i = 0; i + 1 < count; ++i) {
        tir::Value index_value = function.allocate_value(Type::i32_type());
        tir::Op constant;
        constant.kind = tir::OpKind::ConstantInt;
        constant.location = location;
        constant.integer_value = static_cast<long long>(i);
        constant.result = index_value;
        function.add_operation(std::move(constant));
        tir::Value equal = function.allocate_value(Type::bool_type());
        tir::Op compare;
        compare.kind = tir::OpKind::Binary;
        compare.binary_op = tir::BinaryOp::Equal;
        compare.location = location;
        compare.lhs = selector;
        compare.rhs = index_value;
        compare.result = equal;
        function.add_operation(std::move(compare));
        const int next_label = function.allocate_label();
        tir::Op branch;
        branch.kind = tir::OpKind::BranchCond;
        branch.location = location;
        branch.operand = equal;
        branch.true_label = alternative_labels[i];
        branch.false_label = next_label;
        function.add_operation(std::move(branch));
        tir::Op next;
        next.kind = tir::OpKind::Label;
        next.label_id = next_label;
        function.add_operation(std::move(next));
      }
      {
        tir::Op jump;
        jump.kind = tir::OpKind::Branch;
        jump.location = location;
        jump.label_id = alternative_labels[count - 1];
        function.add_operation(std::move(jump));
      }
      for (std::size_t i = 0; i < count; ++i) {
        tir::Op label;
        label.kind = tir::OpKind::Label;
        label.label_id = alternative_labels[i];
        function.add_operation(std::move(label));
        if (pattern.elements[i])
          materialize_pattern_bindings(*pattern.elements[i], subject,
                                       effective, consuming, binding_slots,
                                       or_slots, function);
        tir::Op jump;
        jump.kind = tir::OpKind::Branch;
        jump.location = location;
        jump.label_id = merge_label;
        function.add_operation(std::move(jump));
      }
      tir::Op merge;
      merge.kind = tir::OpKind::Label;
      merge.label_id = merge_label;
      function.add_operation(std::move(merge));
      return;
    }
    case PatternKind::Variant: {
      if (!effective.is_adt()) {
        if (consuming)
          release_owned_value(effective, subject, location, function);
        return;
      }
      const int tag_value =
          pattern.resolved_adt_tag >= 0 ? pattern.resolved_adt_tag : 0;
      const std::vector<Type> payloads =
          pattern_variant_payloads(effective, pattern);
      std::unordered_set<int> claimed;
      for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
        const Pattern* child = pattern.elements[i].get();
        if (!child || child->kind == PatternKind::Rest) continue;
        const std::size_t payload_index =
            child->resolved_field_index >= 0
                ? static_cast<std::size_t>(child->resolved_field_index)
                : i;
        claimed.insert(static_cast<int>(payload_index));
        const Type payload_type =
            pattern_payload_element_type(pattern, payloads, payload_index);
        tir::Value projected = function.allocate_value(payload_type);
        tir::Op project;
        project.kind = tir::OpKind::AdtProject;
        project.location = child->location;
        project.operand = subject;
        project.integer_value = tag_value;
        project.field_index = static_cast<int>(payload_index);
        project.result = projected;
        function.add_operation(std::move(project));
        materialize_pattern_bindings(*child, projected, payload_type,
                                     consuming, binding_slots, or_slots,
                                     function);
      }
      if (consuming) {
        for (std::size_t i = 0; i < payloads.size(); ++i) {
          if (claimed.count(static_cast<int>(i)) != 0) continue;
          const Type& payload_type = payloads[i];
          if (!field_needs_release(payload_type)) continue;
          tir::Value projected = function.allocate_value(payload_type);
          tir::Op project;
          project.kind = tir::OpKind::AdtProject;
          project.location = location;
          project.operand = subject;
          project.integer_value = tag_value;
          project.field_index = static_cast<int>(i);
          project.result = projected;
          function.add_operation(std::move(project));
          release_owned_value(payload_type, projected, location, function);
        }
      }
      return;
    }
    case PatternKind::Tuple: {
      const std::vector<Type>& elements = effective.tuple_elements();
      std::unordered_set<int> claimed;
      for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
        const Pattern* child = pattern.elements[i].get();
        if (!child) continue;
        const int index = child->resolved_field_index >= 0
                              ? child->resolved_field_index
                              : static_cast<int>(i);
        if (index < 0) continue;
        claimed.insert(index);
        Type element_type;
        if (static_cast<std::size_t>(index) < elements.size() &&
            elements[static_cast<std::size_t>(index)].is_valid())
          element_type = elements[static_cast<std::size_t>(index)];
        else
          element_type = pattern_effective_type(*child, Type::i32_type());
        if (!element_type.is_valid()) element_type = Type::i32_type();
        tir::Value element = extract_field(function, child->location, subject,
                                           index, element_type);
        materialize_pattern_bindings(*child, element, element_type, consuming,
                                     binding_slots, or_slots, function);
      }
      if (consuming) {
        for (std::size_t i = 0; i < elements.size(); ++i) {
          if (claimed.count(static_cast<int>(i)) != 0) continue;
          const Type& element_type = elements[i];
          if (!field_needs_release(element_type)) continue;
          tir::Value element = extract_field(function, location, subject,
                                             static_cast<int>(i), element_type);
          release_owned_value(element_type, element, location, function);
        }
      }
      return;
    }
    case PatternKind::Struct: {
      const std::vector<std::pair<std::string, Type>>& fields =
          effective.struct_fields();
      std::unordered_set<int> claimed;
      for (const PatternField& field : pattern.fields) {
        const Pattern* child = field.pattern.get();
        if (!child) continue;
        int index = field.field_index >= 0
                        ? field.field_index
                        : (child->resolved_field_index >= 0
                               ? child->resolved_field_index
                               : -1);
        if (index < 0) continue;
        claimed.insert(index);
        Type field_type;
        if (static_cast<std::size_t>(index) < fields.size() &&
            fields[static_cast<std::size_t>(index)].second.is_valid())
          field_type = fields[static_cast<std::size_t>(index)].second;
        else
          field_type = pattern_effective_type(*child, Type::i32_type());
        if (!field_type.is_valid()) field_type = Type::i32_type();
        tir::Value value = extract_field(function, child->location, subject,
                                         index, field_type);
        materialize_pattern_bindings(*child, value, field_type, consuming,
                                     binding_slots, or_slots, function);
      }
      if (consuming) {
        for (std::size_t i = 0; i < fields.size(); ++i) {
          if (claimed.count(static_cast<int>(i)) != 0) continue;
          const Type& field_type = fields[i].second;
          if (!field_needs_release(field_type)) continue;
          tir::Value value = extract_field(function, location, subject,
                                           static_cast<int>(i), field_type);
          release_owned_value(field_type, value, location, function);
        }
      }
      return;
    }
    case PatternKind::Array: {
      const std::vector<int> mapping = pattern_array_mapping(pattern, effective);
      const std::size_t length =
          effective.is_array() ? effective.array_length() : 0;
      const Type element_type = effective.is_array()
                                    ? effective.element_type()
                                    : Type::i32_type();
      std::unordered_set<int> claimed;
      for (std::size_t i = 0; i < pattern.elements.size(); ++i) {
        const Pattern* child = pattern.elements[i].get();
        if (!child || child->kind == PatternKind::Rest) continue;
        if (i >= mapping.size() || mapping[i] < 0) continue;
        const int index = mapping[i];
        claimed.insert(index);
        Type child_type = element_type.is_valid()
                              ? element_type
                              : pattern_effective_type(*child, Type::i32_type());
        if (!child_type.is_valid()) child_type = Type::i32_type();
        tir::Value element = extract_field(function, child->location, subject,
                                           index, child_type);
        materialize_pattern_bindings(*child, element, child_type, consuming,
                                     binding_slots, or_slots, function);
      }
      if (consuming && element_type.is_valid() &&
          field_needs_release(element_type)) {
        for (std::size_t i = 0; i < length; ++i) {
          if (claimed.count(static_cast<int>(i)) != 0) continue;
          tir::Value element = extract_field(function, location, subject,
                                             static_cast<int>(i), element_type);
          release_owned_value(element_type, element, location, function);
        }
      }
      return;
    }
  }
}

void TirBuilder::register_pattern_binding_cleanups(
    const std::vector<std::pair<const PatternBinding*, tir::Value>>& bindings,
    const Type& subject_type, tir::Function& function) {
  for (const auto& entry : bindings) {
    const PatternBinding* binding = entry.first;
    const tir::Value slot = entry.second;
    if (binding == nullptr || !slot.is_valid()) continue;
    if (binding->borrowed) continue;
    if (binding->name.empty() || binding->name == "_") continue;
    Type type = binding->type.is_valid()
                    ? binding->type
                    : (subject_type.is_valid() ? subject_type : slot.type);
    if (!type.is_valid()) continue;
    const std::string drop_callee = destructor_symbol_for(type);
    const bool nested_drop = has_nested_destructor(type);
    const bool needs_cleanup = !binding->cleanup_callee.empty() ||
                               !drop_callee.empty() || nested_drop;
    if (!needs_cleanup) continue;
    const bool owns_resources =
        !binding->cleanup_callee.empty() || contains_owned_resource_tir(type);
    const std::string resource_cleanup =
        !binding->cleanup_callee.empty()
            ? binding->cleanup_callee
            : (contains_owned_resource_tir(type) || nested_drop)
                  ? std::string("aggregate.owned_drop")
                  : std::string{};
    DeferredCall cleanup;
    cleanup.callee =
        resource_cleanup.empty() ? std::string("aggregate.user_drop")
                                 : resource_cleanup;
    cleanup.location = binding->location;
    cleanup.automatic = true;
    cleanup.owner_slot = slot;
    cleanup.drop_callee = drop_callee;
    if (!drop_callee.empty() || nested_drop)
      cleanup.drop_live_slot =
          allocate_drop_live_flag(function, cleanup.location, binding->name);
    populate_drop_guards(cleanup, function);
    if (owns_resources)
      register_obligation(slot, cleanup.callee, cleanup.location, function);
    deferred_expressions_.back().push_back(std::move(cleanup));
  }
}

void TirBuilder::release_owned_value(
    const Type& type, const tir::Value& value, const SourceLocation& location,
    tir::Function& function, const std::vector<int>* suppressed_path,
    const std::vector<std::pair<std::vector<int>, tir::Value>>* guards) {
  if (!value.is_valid() || value.type.is_void() || !type.is_valid()) return;
  // Non-owning categories keep their source alive; releasing one would end a
  // lifetime the value never had.
  const ValueOwnership ownership = value.ownership;
  if (ownership == ValueOwnership::Borrowed ||
      ownership == ValueOwnership::MutableBorrowed ||
      ownership == ValueOwnership::Weak || ownership == ValueOwnership::Raw ||
      ownership == ValueOwnership::GcManaged ||
      ownership == ValueOwnership::ArenaBound)
    return;
  const std::string user_drop = destructor_symbol_for(type);
  const bool owns_resources = contains_owned_resource_tir(type);
  const bool nested_drop = has_nested_destructor(type);
  if (user_drop.empty() && !owns_resources && !nested_drop) return;

  std::string release;
  if (type.is_owned_string()) {
    release = "file.free_text";
  } else if (type.is_dynamic_array()) {
    release = "nrq_array_free";
  } else if (type.is_owned_array()) {
    release = "array.owned_release";
  } else if (type.is_soa()) {
    release = "soa.owned_release";
  } else if (type.is_shared_pointer()) {
    release = "memory.shared_release";
  } else if (type.is_owned_pointer()) {
    release = type.is_resource_pointer()
                  ? cleanup_for_resource_domain(type.resource_domain())
                  : "memory.deallocate";
  } else if (type.is_struct() || type.is_tuple() || type.is_adt() ||
             type.is_array() || owns_resources || nested_drop) {
    release = "aggregate.owned_drop";
  }

  // A user destructor takes the address of the value, so the value is spilled
  // to a slot first. The destructor sees the same object its owner would have
  // destroyed.
  tir::Value target = value;
  if (!user_drop.empty()) {
    tir::Value slot = function.allocate_value(type);
    tir::Op alloca_op;
    alloca_op.kind = tir::OpKind::Alloca;
    alloca_op.location = location;
    alloca_op.result = slot;
    alloca_op.slot_name = "$discard";
    function.add_operation(std::move(alloca_op));
    tir::Op store;
    store.kind = tir::OpKind::Store;
    store.location = location;
    store.lhs = slot;
    store.operand = value;
    store.result = slot;
    function.add_operation(std::move(store));
    tir::Value address = function.allocate_value(Type::pointer_type(type));
    tir::Op address_op;
    address_op.kind = tir::OpKind::AddressOf;
    address_op.location = location;
    address_op.operand = slot;
    address_op.result = address;
    function.add_operation(std::move(address_op));
    tir::Op call;
    call.kind = tir::OpKind::Call;
    call.location = location;
    call.callee = user_drop;
    call.arguments = {address};
    function.add_operation(std::move(call));
    // The destructor ran first, as it does for a binding; the field walk then
    // releases whatever the value still owns.
    if (release.empty()) return;
    target = load_value(function, location, slot);
  }
  if (!release.empty()) {
    tir::Op call;
    call.kind = tir::OpKind::Call;
    call.location = location;
    call.callee = release;
    call.arguments = {target};
    if (release == "aggregate.owned_drop" && suppressed_path != nullptr &&
        !suppressed_path->empty()) {
      tir::Value falsity = function.allocate_value(Type::bool_type());
      tir::Op c;
      c.kind = tir::OpKind::ConstantInt;
      c.location = location;
      c.result = falsity;
      c.integer_value = 0;
      function.add_operation(std::move(c));
      call.drop_guard_paths.push_back(*suppressed_path);
      call.drop_guard_values.push_back(falsity);
    }
    if (release == "aggregate.owned_drop" && guards != nullptr) {
      for (const auto& guard : *guards) {
        if (!guard.second.is_valid()) continue;
        call.drop_guard_paths.push_back(guard.first);
        call.drop_guard_values.push_back(guard.second);
      }
    }
    function.add_operation(std::move(call));
  }
}

void TirBuilder::discard_temporary(const Expr& expression,
                                   const tir::Value& value,
                                   const SourceLocation& location,
                                   tir::Function& function) {
  if (!value.is_valid() || value.type.is_void()) return;
  // A name, a field of existing storage, or an element denotes storage the
  // enclosing binding still owns; only a produced value has no other owner to
  // release it. A field pulled out of an rvalue aggregate is a produced value:
  // its base has already been released, so the extracted field is released here.
  if (expression.kind() == Expr::Kind::Name ||
      expression.kind() == Expr::Kind::Index)
    return;
  if (expression.kind() == Expr::Kind::MemberAccess) {
    const auto& member = static_cast<const MemberAccessExpr&>(expression);
    if (denotes_existing_storage(member.base()) &&
        !expression.transfers_ownership())
      return;
  }
  // Sema records what the expression produces; the TIR value record is only a
  // fallback because an aggregate literal is packed with a plain value record.
  // A non-owning category keeps its source alive, so there is nothing to end
  // here. A trivially owned value may still carry a `Drop` type, which Sema
  // classifies as Trivial because the value owns no buffer.
  ValueOwnership ownership = expression.ownership();
  if (ownership == ValueOwnership::Trivial) ownership = value.ownership;
  if (ownership == ValueOwnership::Borrowed ||
      ownership == ValueOwnership::MutableBorrowed ||
      ownership == ValueOwnership::Weak || ownership == ValueOwnership::Raw ||
      ownership == ValueOwnership::GcManaged ||
      ownership == ValueOwnership::ArenaBound)
    return;
  const Type type = expression.type().is_valid() ? expression.type()
                                                 : value.type;
  release_owned_value(type, value, location, function);
}

void TirBuilder::register_obligation(const tir::Value& slot,
                                     const std::string& callee,
                                     const SourceLocation& location,
                                     tir::Function& function) {
  if (!slot.is_valid() || callee.empty()) return;
  // One live obligation per owner slot. A slot that was moved out or already
  // discharged and then receives a new owner needs a fresh obligation: reusing
  // the transferred one would make the new destruction invisible to verification.
  for (const tir::DestructionObligation& obligation : function.obligations())
    if (obligation.owner.id == slot.id && !obligation.transferred &&
        !obligation.discharged)
      return;
  function.add_obligation(slot, slot.type, callee, /*resource_domain=*/{},
                          location);
}

// The operation that produced a value. Values are numbered in emission order, so
// the defining operation is the last one that names this result.
static const tir::Op* defining_operation(const tir::Function& function,
                                         const tir::Value& value) {
  for (auto op = function.operations().rbegin();
       op != function.operations().rend(); ++op)
    if (op->result.is_valid() && op->result.id == value.id) return &*op;
  return nullptr;
}

// The release one managed field needs, or false when the field owns nothing.
// Where the value came from decides the release: storage a C function handed over
// goes back to the foreign allocator, because the runtime's own releases hand a
// pointer to the deterministic allocator that issued it and abort on anything
// else.
static bool managed_field_release(const Type& type,
                                  const tir::Function& function,
                                  const tir::Value& value,
                                  std::string& release) {
  const tir::Op* origin = defining_operation(function, value);
  const bool foreign = origin != nullptr && origin->kind == tir::OpKind::Call &&
                       origin->external_call;
  if (type.is_owned_string()) {
    release = foreign ? "nrq_ffi_free" : "file.free_text";
    return true;
  }
  if (type.is_dynamic_array()) {
    release = foreign ? "nrq_ffi_free" : "nrq_array_free";
    return true;
  }
  // A fixed array owns its buffer the same way, but its release takes the whole
  // aggregate: only field zero is a pointer, and the runtime releases that.
  if (type.is_owned_array()) {
    release = "array.owned_release";
    return true;
  }
  // A resource handle's release is its domain's destructor, not a collector
  // collection: the registry names the domains it can release as teardown kinds.
  if (type.is_resource_pointer()) {
    release = cleanup_for_resource_domain(type.resource_domain());
    return !release.empty();
  }
  if (type.is_soa()) {
    release = "soa.owned_release";
    return true;
  }
  if (type.is_shared_pointer()) {
    release = "memory.shared_release";
    return true;
  }
  if (type.is_owned_pointer()) {
    release = foreign ? "nrq_ffi_free" : "memory.deallocate";
    return true;
  }
  if ((type.is_struct() || type.is_tuple() || type.is_adt() || type.is_array()) &&
      contains_owned_resource_tir(type) && !foreign) {
    release = "aggregate.owned_drop";
    return true;
  }
  return false;
}

static bool has_nested_managed_aggregate(const Type& type) {
  if (type.is_owned_pointer()) {
    const Type& payload = type.element_type();
    return (payload.is_struct() || payload.is_tuple() || payload.is_adt() ||
            payload.is_array()) && contains_owned_resource_tir(payload);
  }
  if (type.is_struct() || type.is_tuple() || type.is_adt() || type.is_array())
    return contains_owned_resource_tir(type);
  return false;
}

tir::Value TirBuilder::allocate_drop_live_flag(tir::Function& function,
                                               SourceLocation location,
                                               const std::string& name,
                                               bool initial) {
  tir::Value flag_slot = function.allocate_value(Type::bool_type());
  {
    tir::Op alloca;
    alloca.kind = tir::OpKind::Alloca;
    alloca.location = location;
    alloca.result = flag_slot;
    alloca.slot_name = "$drop_live_" + name;
    function.add_operation(std::move(alloca));
  }
  tir::Value truth = function.allocate_value(Type::bool_type());
  {
    tir::Op c;
    c.kind = tir::OpKind::ConstantInt;
    c.location = location;
    c.result = truth;
    c.integer_value = initial ? 1 : 0;
    function.add_operation(std::move(c));
  }
  {
    tir::Op st;
    st.kind = tir::OpKind::Store;
    st.location = location;
    st.lhs = flag_slot;
    st.operand = truth;
    st.result = flag_slot;
    function.add_operation(std::move(st));
  }
  return flag_slot;
}

void TirBuilder::collect_drop_guard_paths(
    const Type& type, std::vector<int>& prefix,
    std::vector<std::vector<int>>& out,
    std::unordered_set<std::string>& active) const {
  if (!type.is_valid() || out.size() >= 1024) return;
  auto descend = [&](const Type& field_type, int index) {
    if (out.size() >= 1024) return;
    prefix.push_back(index);
    if (!destructor_symbol_for(field_type).empty()) out.push_back(prefix);
    collect_drop_guard_paths(field_type, prefix, out, active);
    prefix.pop_back();
  };
  if (type.is_struct()) {
    if (type.struct_fields().empty()) return;
    if (!active.insert(type.struct_name()).second) return;
    for (std::size_t index = 0; index < type.struct_fields().size(); ++index)
      descend(type.struct_fields()[index].second, static_cast<int>(index));
    active.erase(type.struct_name());
  } else if (type.is_tuple()) {
    const std::vector<Type>& elements = type.tuple_elements();
    for (std::size_t index = 0; index < elements.size(); ++index)
      descend(elements[index], static_cast<int>(index));
  } else if (type.is_array()) {
    const std::size_t length = type.array_length();
    if (length > 4096) return;
    for (std::size_t index = 0; index < length; ++index)
      descend(type.element_type(), static_cast<int>(index));
  }
}

void TirBuilder::populate_drop_guards(DeferredCall& cleanup,
                                      tir::Function& function,
                                      bool initial) {
  if (!cleanup.owner_slot.is_valid() || !cleanup.drop_guards.empty()) return;
  const Type& type = cleanup.owner_slot.type;
  if (!type.is_valid() ||
      !(type.is_struct() || type.is_tuple() || type.is_array()))
    return;
  std::vector<std::vector<int>> paths;
  std::vector<int> prefix;
  std::unordered_set<std::string> active;
  collect_drop_guard_paths(type, prefix, paths, active);
  for (std::size_t index = 0; index < paths.size(); ++index) {
    tir::Value flag = allocate_drop_live_flag(
        function, cleanup.location,
        "guard_" + std::to_string(index), initial);
    cleanup.drop_guards.emplace_back(std::move(paths[index]), flag);
  }
}

bool TirBuilder::resolve_guard_path(const Expr& expression,
                                    tir::Value& root_slot,
                                    std::vector<int>& path) {
  switch (expression.kind()) {
    case Expr::Kind::Name: {
      tir::Value slot =
          lookup_slot(static_cast<const NameExpr&>(expression).name());
      if (!slot.is_valid()) return false;
      root_slot = slot;
      return true;
    }
    case Expr::Kind::MemberAccess: {
      const auto& member = static_cast<const MemberAccessExpr&>(expression);
      const Type& base_type = member.base().type();
      if (!base_type.is_valid() || base_type.is_pointer() ||
          base_type.is_dynamic_array() || base_type.is_owned_array() ||
          base_type.is_array_view())
        return false;
      tir::Value base_slot;
      std::vector<int> base_path;
      if (!resolve_guard_path(member.base(), base_slot, base_path))
        return false;
      int index = -1;
      if (member.is_tuple_access()) {
        if (!base_type.is_tuple()) return false;
        index = member.tuple_index();
        if (index < 0 ||
            static_cast<std::size_t>(index) >=
                base_type.tuple_elements().size())
          return false;
      } else {
        if (!base_type.is_struct()) return false;
        const auto& fields = base_type.struct_fields();
        for (std::size_t i = 0; i < fields.size(); ++i) {
          if (fields[i].first == member.member()) {
            index = static_cast<int>(i);
            break;
          }
        }
        if (index < 0) return false;
      }
      root_slot = base_slot;
      path = std::move(base_path);
      path.push_back(index);
      return true;
    }
    case Expr::Kind::Index: {
      const auto& index_expr = static_cast<const IndexExpr&>(expression);
      const Type& base_type = index_expr.base().type();
      if (!base_type.is_valid() || !base_type.is_array()) return false;
      if (index_expr.index().kind() != Expr::Kind::IntegerLiteral)
        return false;
      const auto& literal =
          static_cast<const IntegerLiteralExpr&>(index_expr.index());
      const long long value = literal.value();
      if (literal.is_null_pointer() || value < 0 ||
          static_cast<std::size_t>(value) >= base_type.array_length())
        return false;
      tir::Value base_slot;
      std::vector<int> base_path;
      if (!resolve_guard_path(index_expr.base(), base_slot, base_path))
        return false;
      root_slot = base_slot;
      path = std::move(base_path);
      path.push_back(static_cast<int>(value));
      return true;
    }
    default:
      return false;
  }
}

void TirBuilder::apply_drop_guards(const Expr& lvalue, bool live,
                                   tir::Function& function,
                                   const SourceLocation& location) {
  tir::Value root_slot;
  std::vector<int> path;
  if (!resolve_guard_path(lvalue, root_slot, path)) return;
  if (path.empty()) {
    set_drop_live_flag(root_slot, live, function, location);
    return;
  }
  for (auto& scope : deferred_expressions_) {
    for (auto& deferred : scope) {
      if (!deferred.active || !deferred.owner_slot.is_valid() ||
          deferred.owner_slot.id != root_slot.id || deferred.drop_guards.empty())
        continue;
      tir::Value constant;
      bool have_constant = false;
      for (auto& entry : deferred.drop_guards) {
        const std::vector<int>& guard_path = entry.first;
        if (!entry.second.is_valid() || guard_path.size() < path.size())
          continue;
        bool prefix = true;
        for (std::size_t k = 0; k < path.size(); ++k) {
          if (guard_path[k] != path[k]) {
            prefix = false;
            break;
          }
        }
        if (!prefix) continue;
        if (!have_constant) {
          constant = function.allocate_value(Type::bool_type());
          tir::Op c;
          c.kind = tir::OpKind::ConstantInt;
          c.location = location;
          c.result = constant;
          c.integer_value = live ? 1 : 0;
          function.add_operation(std::move(c));
          have_constant = true;
        }
        tir::Op st;
        st.kind = tir::OpKind::Store;
        st.location = location;
        st.lhs = entry.second;
        st.operand = constant;
        st.result = entry.second;
        function.add_operation(std::move(st));
      }
    }
  }
}

void TirBuilder::set_drop_live_flag(const tir::Value& owner_slot, bool live,
                                    tir::Function& function,
                                    SourceLocation location) {
  if (!owner_slot.is_valid()) return;
  for (auto& scope : deferred_expressions_) {
    for (auto& deferred : scope) {
      if (!deferred.active || !deferred.owner_slot.is_valid() ||
          deferred.owner_slot.id != owner_slot.id)
        continue;
      tir::Value val;
      bool have_val = false;
      auto flag_value = [&]() -> tir::Value {
        if (!have_val) {
          val = function.allocate_value(Type::bool_type());
          tir::Op c;
          c.kind = tir::OpKind::ConstantInt;
          c.location = location;
          c.result = val;
          c.integer_value = live ? 1 : 0;
          function.add_operation(std::move(c));
          have_val = true;
        }
        return val;
      };
      auto store_flag = [&](const tir::Value& flag) {
        tir::Op st;
        st.kind = tir::OpKind::Store;
        st.location = location;
        st.lhs = flag;
        st.operand = flag_value();
        st.result = flag;
        function.add_operation(std::move(st));
      };
      if (deferred.drop_live_slot.is_valid())
        store_flag(deferred.drop_live_slot);
      if (live) {
        for (const auto& entry : deferred.drop_guards)
          if (entry.second.is_valid()) store_flag(entry.second);
      }
    }
  }
}

void TirBuilder::emit_destruction(const DeferredCall& deferred,
                                  tir::Function& function) {
  if (!deferred.owner_slot.is_valid()) return;
  tir::Function::LocationScope cleanup_loc(function, deferred.location,
                                           /*generated=*/true);
  if (deferred.drop_live_slot.is_valid()) {
    tir::Value is_live = function.allocate_value(Type::bool_type());
    {
      tir::Op ld;
      ld.kind = tir::OpKind::Load;
      ld.location = deferred.location;
      ld.lhs = deferred.drop_live_slot;
      ld.result = is_live;
      function.add_operation(std::move(ld));
    }
    const int run_label = function.allocate_label();
    const int skip_label = function.allocate_label();
    {
      tir::Op br;
      br.kind = tir::OpKind::BranchCond;
      br.location = deferred.location;
      br.operand = is_live;
      br.true_label = run_label;
      br.false_label = skip_label;
      function.add_operation(std::move(br));
    }
    {
      tir::Op lbl;
      lbl.kind = tir::OpKind::Label;
      lbl.label_id = run_label;
      function.add_operation(std::move(lbl));
    }
    tir::Value falsity = function.allocate_value(Type::bool_type());
    {
      tir::Op c;
      c.kind = tir::OpKind::ConstantInt;
      c.location = deferred.location;
      c.result = falsity;
      c.integer_value = 0;
      function.add_operation(std::move(c));
    }
    {
      tir::Op st;
      st.kind = tir::OpKind::Store;
      st.location = deferred.location;
      st.lhs = deferred.drop_live_slot;
      st.operand = falsity;
      st.result = deferred.drop_live_slot;
      function.add_operation(std::move(st));
    }
    emit_destruction_body(deferred, function);
    {
      tir::Op jmp;
      jmp.kind = tir::OpKind::Branch;
      jmp.location = deferred.location;
      jmp.label_id = skip_label;
      function.add_operation(std::move(jmp));
    }
    {
      tir::Op lbl;
      lbl.kind = tir::OpKind::Label;
      lbl.label_id = skip_label;
      function.add_operation(std::move(lbl));
    }
    return;
  }
  emit_destruction_body(deferred, function);
}

void TirBuilder::emit_destruction_body(const DeferredCall& deferred,
                                       tir::Function& function) {
  if (!deferred.owner_slot.is_valid()) return;
  // Load every field liveness flag once at the destruction point so branches
  // and release operations in this body read the same runtime state.
  std::vector<std::pair<std::vector<int>, tir::Value>> guard_values;
  for (const auto& entry : deferred.drop_guards) {
    if (!entry.second.is_valid()) continue;
    tir::Value loaded = function.allocate_value(Type::bool_type());
    tir::Op ld;
    ld.kind = tir::OpKind::Load;
    ld.location = deferred.location;
    ld.lhs = entry.second;
    ld.result = loaded;
    function.add_operation(std::move(ld));
    guard_values.emplace_back(entry.first, loaded);
  }
  auto attach_guards = [&](tir::Op& target, int strip_field) {
    for (const auto& guard : guard_values) {
      std::vector<int> path;
      if (strip_field >= 0) {
        if (guard.first.size() <= 1 || guard.first.front() != strip_field)
          continue;
        path.assign(guard.first.begin() + 1, guard.first.end());
      } else {
        path = guard.first;
      }
      target.drop_guard_paths.push_back(std::move(path));
      target.drop_guard_values.push_back(guard.second);
    }
  };
  auto exact_guard = [&](int field) {
    for (const auto& guard : guard_values)
      if (guard.first.size() == 1 && guard.first.front() == field)
        return guard.second;
    return tir::Value{};
  };
  // The program's own destructor runs before the compiler's teardown: it is the
  // last code that sees the value whole, so the fields it reads are still there.
  // The call receives the address of the slot, which is the receiver every impl
  // method is flattened with.
  if (!deferred.drop_callee.empty()) {
    const Type aggregate = deferred.owner_slot.type;
    tir::Value address = function.allocate_value(Type::pointer_type(aggregate));
    tir::Op address_op;
    address_op.kind = tir::OpKind::AddressOf;
    address_op.location = deferred.location;
    address_op.operand = deferred.owner_slot;
    address_op.result = address;
    function.add_operation(std::move(address_op));
    tir::Op call;
    call.kind = tir::OpKind::Call;
    call.location = deferred.location;
    call.callee = deferred.drop_callee;
    call.arguments.push_back(address);
    function.add_operation(std::move(call));
    // A type with no managed fields or resource teardown has nothing left to
    // walk afterwards, so its destruction ends here. When a resource cleanup
    // (such as `aggregate.owned_drop` on a call-returned `List<T>`) accompanies
    // the destructor, keep the slot intact so the follow-up release runs next.
    if (deferred.field_releases.empty() &&
        (deferred.callee.empty() || deferred.callee == "aggregate.user_drop")) {
      tir::Value null_value = function.allocate_value(aggregate);
      tir::Op null_op;
      null_op.kind = tir::OpKind::ConstantNull;
      null_op.location = deferred.location;
      null_op.result = null_value;
      function.add_operation(std::move(null_op));
      tir::Op clear;
      clear.kind = tir::OpKind::Store;
      clear.location = deferred.location;
      clear.lhs = deferred.owner_slot;
      clear.operand = null_value;
      clear.result = deferred.owner_slot;
      function.add_operation(std::move(clear));
      return;
    }
  }
  // An aggregate owns its fields, so its destruction is one release per managed
  // field and never a release of the aggregate itself: the memory belongs to the
  // binding that holds it, and the fields own what is inside.
  if (!deferred.field_releases.empty()) {
    // One operation stands for the whole field walk. Lowering expands it - or
    // drops it, when the storage belongs to an arena or a pool and the registry
    // destroys the fields instead - so the decision is made where the ownership
    // of the storage is known, not here.
    tir::Value target = deferred.owner_slot;
    if (deferred.deref_owner_slot_for_field_destroy) {
      target = load_value(function, deferred.location, deferred.owner_slot);
    }
    tir::Op teardown;
    teardown.kind = tir::OpKind::AggregateFieldDestroy;
    teardown.location = deferred.location;
    teardown.lhs = target;
    teardown.operand = target;
    for (const std::pair<int, std::string>& field : deferred.field_releases) {
      teardown.release_fields.push_back(field.first);
      teardown.release_callees.push_back(field.second);
    }
    attach_guards(teardown, -1);
    function.add_operation(std::move(teardown));
    // An aggregate the code still holds is emptied like any other owner. A
    // pointer already names storage that some other owner releases, so clearing it
    // would only detach the program from a value it may still read.
    if (!deferred.deref_owner_slot_for_field_destroy &&
        !deferred.owner_slot.type.is_pointer()) {
      // Tear down any remaining owned or `Drop`-implementing struct fields that
      // were not covered by `field_releases` (such as nested `Drop` structs or
      // owned pointer fields) in reverse declaration order without double-dropping
      // fields already handled by `AggregateFieldDestroy`.
      if (deferred.owner_slot.type.is_struct() &&
          !deferred.owner_slot.type.struct_fields().empty()) {
        std::unordered_set<int> covered;
        for (const auto& field : deferred.field_releases)
          covered.insert(field.first);
        const auto& fields = deferred.owner_slot.type.struct_fields();
        for (std::size_t idx = fields.size(); idx-- > 0;) {
          if (covered.count(static_cast<int>(idx)) != 0) continue;
          const Type& field_type = fields[idx].second;
          const std::string fdrop = destructor_symbol_for(field_type);
          const bool fowned = contains_owned_resource_tir(field_type) ||
                              has_nested_destructor(field_type);
          if (fdrop.empty() && !fowned) continue;
          const tir::Value field_guard = exact_guard(static_cast<int>(idx));
          int guarded_skip_label = -1;
          if (field_guard.is_valid()) {
            const int run_label = function.allocate_label();
            guarded_skip_label = function.allocate_label();
            tir::Op br;
            br.kind = tir::OpKind::BranchCond;
            br.location = deferred.location;
            br.operand = field_guard;
            br.true_label = run_label;
            br.false_label = guarded_skip_label;
            function.add_operation(std::move(br));
            tir::Op run_lbl;
            run_lbl.kind = tir::OpKind::Label;
            run_lbl.location = deferred.location;
            run_lbl.label_id = run_label;
            function.add_operation(std::move(run_lbl));
          }
          tir::Value fptr = function.allocate_value(field_type);
          {
            tir::Op gep;
            gep.kind = tir::OpKind::GetElementPtr;
            gep.location = deferred.location;
            gep.lhs = deferred.owner_slot;
            gep.field_index = static_cast<int>(idx);
            gep.string_value = fields[idx].first;
            gep.result = fptr;
            function.add_operation(std::move(gep));
          }
          tir::Value fval = function.allocate_value(field_type);
          {
            tir::Op ld;
            ld.kind = tir::OpKind::Load;
            ld.location = deferred.location;
            ld.lhs = fptr;
            ld.result = fval;
            function.add_operation(std::move(ld));
          }
          auto release_for_field = [](const Type& type) -> std::string {
            if (type.is_soa()) return "soa.owned_release";
            if (type.is_shared_pointer()) return "memory.shared_release";
            if (type.is_dynamic_array()) return "nrq_array_free";
            if (type.is_owned_string()) return "file.free_text";
            if (type.is_owned_array()) return "array.owned_release";
            if (type.is_resource_pointer()) {
              const std::string cleanup =
                  cleanup_for_resource_domain(type.resource_domain());
              if (!cleanup.empty()) return cleanup;
            }
            return "aggregate.owned_drop";
          };
          if (!fdrop.empty()) {
            tir::Value tmp = function.allocate_value(field_type);
            {
              tir::Op alloca_op;
              alloca_op.kind = tir::OpKind::Alloca;
              alloca_op.location = deferred.location;
              alloca_op.result = tmp;
              alloca_op.slot_name = "$field_drop_" + fields[idx].first;
              function.add_operation(std::move(alloca_op));
            }
            {
              tir::Op st;
              st.kind = tir::OpKind::Store;
              st.location = deferred.location;
              st.lhs = tmp;
              st.operand = fval;
              st.result = tmp;
              function.add_operation(std::move(st));
            }
            tir::Value addr =
                function.allocate_value(Type::pointer_type(field_type));
            {
              tir::Op addr_op;
              addr_op.kind = tir::OpKind::AddressOf;
              addr_op.location = deferred.location;
              addr_op.operand = tmp;
              addr_op.result = addr;
              function.add_operation(std::move(addr_op));
            }
            {
              tir::Op dcall;
              dcall.kind = tir::OpKind::Call;
              dcall.location = deferred.location;
              dcall.callee = fdrop;
              dcall.arguments.push_back(addr);
              function.add_operation(std::move(dcall));
            }
            if (fowned) {
              tir::Value after = function.allocate_value(field_type);
              {
                tir::Op ld_after;
                ld_after.kind = tir::OpKind::Load;
                ld_after.location = deferred.location;
                ld_after.lhs = tmp;
                ld_after.result = after;
                function.add_operation(std::move(ld_after));
              }
              tir::Op drop_sub;
              drop_sub.kind = tir::OpKind::Call;
              drop_sub.location = deferred.location;
              drop_sub.callee = release_for_field(field_type);
              drop_sub.arguments.push_back(after);
              attach_guards(drop_sub, static_cast<int>(idx));
              function.add_operation(std::move(drop_sub));
            }
          } else {
            tir::Op drop_sub;
            drop_sub.kind = tir::OpKind::Call;
            drop_sub.location = deferred.location;
            drop_sub.callee = release_for_field(field_type);
            drop_sub.arguments.push_back(fval);
            attach_guards(drop_sub, static_cast<int>(idx));
            function.add_operation(std::move(drop_sub));
          }
          if (guarded_skip_label >= 0) {
            tir::Op jmp;
            jmp.kind = tir::OpKind::Branch;
            jmp.location = deferred.location;
            jmp.label_id = guarded_skip_label;
            function.add_operation(std::move(jmp));
            tir::Op skip_lbl;
            skip_lbl.kind = tir::OpKind::Label;
            skip_lbl.location = deferred.location;
            skip_lbl.label_id = guarded_skip_label;
            function.add_operation(std::move(skip_lbl));
          }
        }
      }
      tir::Value null_value = function.allocate_value(deferred.owner_slot.type);
      tir::Op null_op;
      null_op.kind = tir::OpKind::ConstantNull;
      null_op.location = deferred.location;
      null_op.result = null_value;
      function.add_operation(std::move(null_op));
      tir::Op clear;
      clear.kind = tir::OpKind::Store;
      clear.location = deferred.location;
      clear.lhs = deferred.owner_slot;
      clear.operand = null_value;
      clear.result = deferred.owner_slot;
      function.add_operation(std::move(clear));
    }
    return;
  }
  tir::Value owner = function.allocate_value(
      deferred.owner_slot.type, ownership_for_release(deferred.callee));
  tir::Op load;
  load.kind = tir::OpKind::Load;
  load.location = deferred.location;
  load.lhs = deferred.owner_slot;
  load.result = owner;
  function.add_operation(std::move(load));

  register_obligation(deferred.owner_slot, deferred.callee, deferred.location,
                      function);
  tir::DestructionObligation* obligation =
      function.pending_obligation_for_owner(deferred.owner_slot);
  if (obligation != nullptr) {
    // An ADT has no flat field layout: which half owns storage depends on the
    // tag the value carries right now. The release is a real call, because the
    // lowering expands it into a tag test per variant; a marker alone would
    // leave the payload's storage behind.
    if (deferred.callee == "aggregate.owned_drop" && owner.type.is_adt()) {
      tir::Op call;
      call.kind = tir::OpKind::Call;
      call.location = deferred.location;
      call.callee = deferred.callee;
      call.arguments = {owner};
      attach_guards(call, -1);
      function.add_operation(std::move(call));
      obligation->discharged = true;
    } else {
    tir::Op drop;
    drop.kind = tir::OpKind::Drop;
    drop.location = deferred.location;
    drop.operand = owner;
    drop.obligation_id = obligation->id;
    drop.string_value = deferred.callee;
    attach_guards(drop, -1);
    function.add_operation(std::move(drop));
    obligation->discharged = true;
    }
  } else {
    tir::Op call;
    call.kind = tir::OpKind::Call;
    call.location = deferred.location;
    call.callee = deferred.callee;
    call.arguments = {owner};
    attach_guards(call, -1);
    function.add_operation(std::move(call));
  }

  tir::Value null_value = function.allocate_value(deferred.owner_slot.type);
  tir::Op null_op;
  null_op.kind = tir::OpKind::ConstantNull;
  null_op.location = deferred.location;
  null_op.result = null_value;
  function.add_operation(std::move(null_op));
  tir::Op clear;
  clear.kind = tir::OpKind::Store;
  clear.location = deferred.location;
  clear.lhs = deferred.owner_slot;
  clear.operand = null_value;
  clear.result = deferred.owner_slot;
  function.add_operation(std::move(clear));
}

void TirBuilder::emit_deferred_from(size_t scope_depth, tir::Function& function,
                                   int skip_owner_slot) {
  for (size_t depth = deferred_expressions_.size(); depth > scope_depth; --depth) {
    const auto& expressions = deferred_expressions_[depth - 1];
    for (auto deferred = expressions.rbegin(); deferred != expressions.rend(); ++deferred) {
      if (!deferred->active) continue;
      if (skip_owner_slot >= 0 && deferred->owner_slot.is_valid() &&
          deferred->owner_slot.id == skip_owner_slot)
        continue;
      if (deferred->callee == "__iface_drop") {
        emit_interface_drop(*deferred, function);
        continue;
      }
      if (deferred->callee == "print" && deferred->arguments.size() == 1) {
        tir::Op print;
        print.kind = tir::OpKind::Print;
        print.location = deferred->location;
        print.operand = deferred->arguments.front();
        function.add_operation(move(print));
        continue;
      }
      if (deferred->automatic) {
        emit_destruction(*deferred, function);
        continue;
      }
      if (deferred->release_slot_on_exit && deferred->owner_slot.is_valid()) {
        tir::Value current = load_value(function, deferred->location, deferred->owner_slot);
        tir::Op rel;
        rel.kind = tir::OpKind::Call;
        rel.location = deferred->location;
        rel.callee = deferred->callee;
        rel.arguments.push_back(current);
        function.add_operation(std::move(rel));
        continue;
      }
      tir::Op call;
      call.kind = tir::OpKind::Call;
      call.location = deferred->location;
      call.callee = deferred->callee;
      call.arguments.reserve(deferred->arguments.size());
      for (std::size_t idx = 0; idx < deferred->arguments.size(); ++idx) {
        tir::Value arg = deferred->arguments[idx];
        const bool move_on_exit =
            idx < deferred->move_arguments_on_exit.size() &&
            deferred->move_arguments_on_exit[idx];
        if (move_on_exit &&
            (arg.ownership == ValueOwnership::Owned ||
             arg.ownership == ValueOwnership::Shared)) {
          TransferContextGuard transfer_guard(transfer_context_,
                                              tir::TransferKind::Argument);
          tir::Value moved;
          emit_move(arg, function, deferred->location, moved);
          arg = moved;
        }
        call.arguments.push_back(arg);
      }
      if (deferred->result_type.is_valid() && !deferred->result_type.is_void())
        call.result = function.allocate_value(deferred->result_type);
      function.add_operation(move(call));
      if (deferred->clear_owner_slot_after_call &&
          deferred->owner_slot.is_valid()) {
        if (deferred->owner_slot.type.is_pointer() ||
            deferred->owner_slot.type.is_owned_string()) {
          tir::Value null_value = function.allocate_value(deferred->owner_slot.type);
          tir::Op null_op;
          null_op.kind = tir::OpKind::ConstantNull;
          null_op.location = deferred->location;
          null_op.result = null_value;
          function.add_operation(std::move(null_op));
          tir::Op clear;
          clear.kind = tir::OpKind::Store;
          clear.location = deferred->location;
          clear.lhs = deferred->owner_slot;
          clear.operand = null_value;
          clear.result = deferred->owner_slot;
          function.add_operation(std::move(clear));
        }
        set_drop_live_flag(deferred->owner_slot, false, function,
                           deferred->location);
      }
    }
  }
}

void TirBuilder::suppress_automatic_cleanup(const tir::Value& slot) {
  if (!slot.is_valid()) return;
  for (auto& scope : deferred_expressions_)
    for (auto& pending : scope)
      if (pending.automatic && pending.active &&
          pending.owner_slot.is_valid() && pending.owner_slot.id == slot.id)
        pending.active = false;
  // An explicit release call destroys the value here, while any other transfer
  // passes the obligation to the new owner. Verification can distinguish the
  // two, and completeness no longer reports either as a lost obligation.
  if (current_function_ != nullptr) {
    if (tir::DestructionObligation* obligation =
            current_function_->pending_obligation_for_owner(slot)) {
      if (lowering_release_argument_)
        obligation->discharged = true;
      else
        obligation->transferred = true;
    }
  }
}

void TirBuilder::consume_adt_slot(const Expr& subject_expr,
                                  const SourceLocation& location,
                                  tir::Function& function) {
  if (subject_expr.kind() != Expr::Kind::Name) return;
  const tir::Value slot =
      lookup_slot(static_cast<const NameExpr&>(subject_expr).name());
  if (!slot.is_valid()) return;
  if (conditional_depth_ == 0) suppress_automatic_cleanup(slot);
  if (!subject_expr.transfers_ownership()) {
    tir::Value null_value = function.allocate_value(slot.type);
    tir::Op null_op;
    null_op.kind = tir::OpKind::ConstantNull;
    null_op.location = location;
    null_op.result = null_value;
    function.add_operation(std::move(null_op));
    tir::Op clear;
    clear.kind = tir::OpKind::Store;
    clear.location = location;
    clear.lhs = slot;
    clear.operand = null_value;
    clear.result = slot;
    function.add_operation(std::move(clear));
  }
  set_drop_live_flag(slot, false, function, location);
}

void TirBuilder::track_assignment_cleanup(const tir::Value& slot,
                                          const std::string& callee,
                                          const SourceLocation& location,
                                          tir::Function& function) {
  if (!slot.is_valid()) return;
  const std::string drop_callee = destructor_symbol_for(slot.type);
  const bool nested_drop = has_nested_destructor(slot.type);
  std::string effective = callee;
  if (effective.empty() && (!drop_callee.empty() || nested_drop)) {
    effective = (slot.type.is_struct() || slot.type.is_tuple() ||
                 slot.type.is_array())
                    ? "aggregate.owned_drop"
                    : "aggregate.user_drop";
  }
  if (effective.empty() && drop_callee.empty() && !nested_drop) return;
  std::size_t owner_scope = scopes_.empty() ? 0 : scopes_.size() - 1;
  for (std::size_t depth = scopes_.size(); depth > 0; --depth) {
    bool found_slot = false;
    for (const auto& binding : scopes_[depth - 1])
      if (binding.second.id == slot.id) found_slot = true;
    if (found_slot) {
      owner_scope = depth - 1;
      break;
    }
  }
  if (owner_scope >= deferred_expressions_.size()) return;

  DeferredCall* inactive = nullptr;
  for (auto& pending : deferred_expressions_[owner_scope]) {
    if (!pending.automatic || !pending.owner_slot.is_valid() ||
        pending.owner_slot.id != slot.id || pending.release_slot_on_exit)
      continue;
    if (pending.active) {
      if (pending.callee.empty()) pending.callee = effective;
      if (pending.drop_callee.empty()) pending.drop_callee = drop_callee;
      if ((!drop_callee.empty() || nested_drop) &&
          !pending.drop_live_slot.is_valid())
        pending.drop_live_slot = allocate_drop_live_flag(
            function, location, "assign_drop");
      populate_drop_guards(pending, function);
      return;
    }
    if (!inactive) inactive = &pending;
  }
  if (inactive) {
    inactive->active = true;
    inactive->location = location;
    if (inactive->callee.empty()) inactive->callee = effective;
    if (inactive->drop_callee.empty()) inactive->drop_callee = drop_callee;
    if ((!drop_callee.empty() || nested_drop) &&
        !inactive->drop_live_slot.is_valid())
      inactive->drop_live_slot = allocate_drop_live_flag(
          function, location, "assign_drop");
    populate_drop_guards(*inactive, function);
    if (!inactive->callee.empty() &&
        inactive->callee != "aggregate.user_drop" &&
        inactive->callee != "aggregate.field_destroy")
      register_obligation(slot, inactive->callee, location, function);
    return;
  }

  DeferredCall cleanup;
  cleanup.callee = effective;
  cleanup.location = location;
  cleanup.automatic = true;
  cleanup.owner_slot = slot;
  cleanup.drop_callee = drop_callee;
  if (!drop_callee.empty() || nested_drop)
    cleanup.drop_live_slot =
        allocate_drop_live_flag(function, location, "assign_drop");
  populate_drop_guards(cleanup, function);
  if (!effective.empty() && effective != "aggregate.user_drop" &&
      effective != "aggregate.field_destroy")
    register_obligation(slot, effective, location, function);
  deferred_expressions_[owner_scope].push_back(std::move(cleanup));
}

void TirBuilder::restore_owned_cleanup(const tir::Value& slot,
                                       const std::string& provided_callee,
                                       const SourceLocation& location,
                                       tir::Function& function) {
  if (!slot.is_valid()) return;
  std::size_t owner_scope = scopes_.empty() ? 0 : scopes_.size() - 1;
  for (std::size_t depth = scopes_.size(); depth > 0; --depth) {
    bool found_slot = false;
    for (const auto& binding : scopes_[depth - 1])
      if (binding.second.id == slot.id) found_slot = true;
    if (found_slot) {
      owner_scope = depth - 1;
      break;
    }
  }
  if (owner_scope >= deferred_expressions_.size()) return;

  const Type type = slot.type;
  const std::string drop_callee = destructor_symbol_for(type);
  const bool nested_drop = has_nested_destructor(type);
  const bool owns_resources =
      contains_owned_resource_tir(type) || !provided_callee.empty();
  std::string callee = provided_callee;
  if (callee.empty()) {
    if (type.is_owned_string()) {
      callee = "file.free_text";
    } else if (type.is_dynamic_array()) {
      callee = "nrq_array_free";
    } else if (type.is_owned_array()) {
      callee = "array.owned_release";
    } else if (type.is_soa()) {
      callee = "soa.owned_release";
    } else if (type.is_shared_pointer()) {
      callee = "memory.shared_release";
    } else if (type.is_owned_pointer()) {
      const std::string& domain = type.resource_domain();
      if (domain == "file") callee = "file.close";
      else if (domain == "socket") callee = "socket.close";
      else if (domain == "mutex") callee = "mutex.destroy";
      else if (domain == "mapping") callee = "memory.unmap_file";
      else if (domain == "secure") callee = "memory.secure_release";
      else callee = "memory.deallocate";
    } else if (type.is_struct() || type.is_tuple() || type.is_adt() ||
               type.is_array()) {
      if (contains_owned_resource_tir(type) || nested_drop)
        callee = "aggregate.owned_drop";
      else if (!drop_callee.empty())
        callee = "aggregate.user_drop";
    }
  }
  if (callee.empty() && drop_callee.empty() && !nested_drop) return;

  DeferredCall* existing = nullptr;
  for (auto& pending : deferred_expressions_[owner_scope]) {
    if (!pending.automatic || !pending.owner_slot.is_valid() ||
        pending.owner_slot.id != slot.id)
      continue;
    if (pending.release_slot_on_exit) continue;
    existing = &pending;
    break;
  }
  const bool needs_obligation =
      owns_resources && !callee.empty() && callee != "aggregate.user_drop" &&
      callee != "aggregate.field_destroy";
  if (existing != nullptr) {
    existing->active = true;
    existing->location = location;
    if (existing->callee.empty()) existing->callee = callee;
    if (existing->drop_callee.empty()) existing->drop_callee = drop_callee;
    if ((!drop_callee.empty() || nested_drop) &&
        !existing->drop_live_slot.is_valid()) {
      existing->drop_live_slot = allocate_drop_live_flag(
          function, location, "restore_drop");
    }
    populate_drop_guards(*existing, function);
    if (needs_obligation && existing->field_releases.empty())
      register_obligation(slot, existing->callee, location, function);
    return;
  }

  DeferredCall cleanup;
  cleanup.callee = callee;
  cleanup.location = location;
  cleanup.automatic = true;
  cleanup.owner_slot = slot;
  cleanup.drop_callee = drop_callee;
  if (!drop_callee.empty() || nested_drop)
    cleanup.drop_live_slot =
        allocate_drop_live_flag(function, location, "restore_drop");
  populate_drop_guards(cleanup, function);
  if (needs_obligation)
    register_obligation(slot, cleanup.callee, location, function);
  deferred_expressions_[owner_scope].push_back(std::move(cleanup));
}

void TirBuilder::lower_statement(const Stmt& statement, tir::Function& function) {
  if (lower_statement_depth_ >= kMaxLowerStatementDepth) {
    report_lower_statement_depth_limit(statement.location());
    return;
  }
  LowerStatementDepthGuard depth_guard(*this);
  tir::Function::LocationScope stmt_loc(function, statement.location());
  switch (statement.kind()) {
    case Stmt::Kind::Block:
      lower_block(static_cast<const BlockStmt&>(statement), function);
      return;
    case Stmt::Kind::Destructuring: {
      const auto& dest = static_cast<const DestructuringStmt&>(statement);
      Type value_type = dest.value().type();
      const tir::Value agg_val =
          load_pattern_subject(dest.value(), value_type, function);
      if (dest.pattern_ptr() != nullptr) {
        const Pattern& pattern = *dest.pattern_ptr();
        std::unordered_map<std::string, tir::Value> binding_slots;
        std::vector<std::pair<const PatternBinding*, tir::Value>> bindings;
        allocate_pattern_binding_slots(pattern, binding_slots, bindings,
                                       dest.location(), function);
        std::unordered_map<const Pattern*, tir::Value> or_slots;
        const Type pattern_type = pattern.resolved_type.is_valid()
                                      ? pattern.resolved_type
                                      : agg_val.type;
        materialize_pattern_bindings(pattern, agg_val, pattern_type,
                                     /*consuming=*/false, binding_slots,
                                     or_slots, function);
        return;
      }
      const Type& agg_type = agg_val.type;
      const std::vector<std::string>& names = dest.names();
      const std::size_t count = names.size();

      for (std::size_t i = 0; i < count; ++i) {
        Type elem_type;
        if (agg_type.is_tuple() && i < agg_type.tuple_elements().size()) {
          elem_type = agg_type.tuple_elements()[i];
        } else if (agg_type.is_array()) {
          elem_type = agg_type.element_type();
        } else {
          continue;
        }

        // Extract element i from the aggregate.
        tir::Value extracted = function.allocate_value(elem_type);
        {
          tir::Op ext_op;
          ext_op.kind = tir::OpKind::AggregateExtract;
          ext_op.location = dest.location();
          ext_op.operand = agg_val;
          ext_op.field_index = static_cast<int>(i);
          ext_op.result = extracted;
          function.add_operation(std::move(ext_op));
        }

        // Alloca for the bound name.
        tir::Value slot = function.allocate_value(elem_type);
        {
          tir::Op alloca;
          alloca.kind = tir::OpKind::Alloca;
          alloca.location = dest.location();
          alloca.result = slot;
          alloca.slot_name = names[i];
          function.add_operation(std::move(alloca));
        }

        // Store extracted value into slot.
        {
          tir::Op store;
          store.kind = tir::OpKind::Store;
          store.location = dest.location();
          store.lhs = slot;
          store.operand = extracted;
          store.result = slot;
          function.add_operation(std::move(store));
        }

        scopes_.back().emplace(names[i], slot);
      }
      return;
    }
    case Stmt::Kind::Seal: {
      const auto& seal = static_cast<const SealStmt&>(statement);
      const tir::Value slot = lookup_slot(seal.name());
      if (!slot.is_valid()) {
        diagnostics_.error(kUnresolvedSymbol, seal.location(),
                           "internal: sealed binding '" + seal.name() +
                               "' has no TIR slot");
        return;
      }
      tir::Op op;
      op.kind = tir::OpKind::Seal;
      op.location = seal.location();
      op.operand = slot;
      op.slot_name = seal.name();
      function.add_operation(std::move(op));
      return;
    }
    case Stmt::Kind::VariableDeclaration: {
      const auto& declaration = static_cast<const VariableDeclarationStmt&>(statement);
      if (declaration.readonly_kind() ==
          ReadonlyDeclarationKind::ReadonlyReference) {
        const tir::Value source_slot =
            lookup_slot(declaration.readonly_source_name());
        if (!source_slot.is_valid()) {
          diagnostics_.error(kUnresolvedSymbol, declaration.location(),
                             "internal: readonly source '" +
                                 declaration.readonly_source_name() +
                                 "' has no TIR slot");
          return;
        }
        const Type ref_type = declaration.annotation();
        tir::Value slot = function.allocate_value(ref_type);
        tir::Op alloca;
        alloca.kind = tir::OpKind::Alloca;
        alloca.location = declaration.location();
        alloca.result = slot;
        alloca.slot_name = declaration.name();
        function.add_operation(std::move(alloca));
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = declaration.location();
        store.lhs = slot;
        store.operand = source_slot;
        store.result = slot;
        function.add_operation(std::move(store));
        scopes_.back().emplace(declaration.name(), slot);
        return;
      }
      if (declaration.readonly_kind() ==
          ReadonlyDeclarationKind::TrackedWorking) {
        const tir::Value source_slot =
            lookup_slot(declaration.readonly_source_name());
        if (!source_slot.is_valid()) {
          diagnostics_.error(kUnresolvedSymbol, declaration.location(),
                             "internal: readonly source '" +
                                 declaration.readonly_source_name() +
                                 "' has no TIR slot");
          return;
        }
        const Type element_type = declaration.has_annotation()
                                      ? declaration.annotation()
                                      : declaration.initializer().type();
        tir::Value version_slot;
        const auto existing = readonly_source_versions_.find(source_slot.id);
        if (existing != readonly_source_versions_.end()) {
          version_slot = existing->second;
        } else {
          version_slot = function.allocate_value(Type::u64_type());
          tir::Op version_alloca;
          version_alloca.kind = tir::OpKind::Alloca;
          version_alloca.location = declaration.location();
          version_alloca.result = version_slot;
          version_alloca.slot_name = "$ro_version_" +
                                     declaration.readonly_source_name();
          function.add_operation(std::move(version_alloca));
          tir::Value zero = function.allocate_value(Type::u64_type());
          tir::Op zero_op;
          zero_op.kind = tir::OpKind::ConstantInt;
          zero_op.location = declaration.location();
          zero_op.result = zero;
          zero_op.integer_value = 0;
          function.add_operation(std::move(zero_op));
          tir::Op init_version;
          init_version.kind = tir::OpKind::Store;
          init_version.location = declaration.location();
          init_version.lhs = version_slot;
          init_version.operand = zero;
          init_version.result = version_slot;
          function.add_operation(std::move(init_version));
          readonly_source_versions_.emplace(source_slot.id, version_slot);
        }
        const Type handle_type = Type::pointer_type(Type::u8_type());
        tir::Value handle_slot = function.allocate_value(handle_type);
        tir::Op alloca;
        alloca.kind = tir::OpKind::Alloca;
        alloca.location = declaration.location();
        alloca.result = handle_slot;
        alloca.slot_name = declaration.name();
        function.add_operation(std::move(alloca));
        tir::Value bytes = function.allocate_value(Type::u64_type());
        tir::Op size_op;
        size_op.kind = tir::OpKind::ConstantInt;
        size_op.location = declaration.location();
        size_op.result = bytes;
        size_op.integer_value = static_cast<long long>(
            std::max<uint64_t>(1, nirq::type_size(element_type)));
        function.add_operation(std::move(size_op));
        tir::Value handle = function.allocate_value(handle_type);
        tir::Op create;
        create.kind = tir::OpKind::Call;
        create.location = declaration.location();
        create.callee = "readonly.create";
        create.arguments = {source_slot, version_slot, bytes};
        create.result = handle;
        function.add_operation(std::move(create));
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = declaration.location();
        store.lhs = handle_slot;
        store.operand = handle;
        store.result = handle_slot;
        function.add_operation(std::move(store));
        scopes_.back().emplace(declaration.name(), handle_slot);
        readonly_working_slots_.emplace(handle_slot.id, element_type);
        DeferredCall cleanup;
        cleanup.callee = "readonly.destroy";
        cleanup.location = declaration.location();
        cleanup.release_slot_on_exit = true;
        cleanup.owner_slot = handle_slot;
        deferred_expressions_.back().push_back(std::move(cleanup));
        return;
      }
      const Type declared_type = declaration.has_annotation()
                                     ? declaration.annotation()
                                     : Type{};
      tir::Value initial = lower_coerced(declaration.initializer(), declared_type, function);
      const Type slot_type = declaration.has_annotation() ? declaration.annotation() : initial.type;
      if (slot_type.is_nullable_scalar()) {
        // `@Nullable int x = nullptr` and `@Nullable int x = 5` differ only in the
        // flag; the payload is the same slot either way.
        initial = box_nullable_scalar(
            function, declaration.location(), initial, slot_type,
            !(declaration.initializer().kind() == Expr::Kind::IntegerLiteral &&
              static_cast<const IntegerLiteralExpr&>(declaration.initializer())
                  .is_null_pointer()));
      }

      if (declaration.is_boxed_capture()) {
        const std::string cell_drop = ensure_cell_drop_function(
            slot_type, declaration.cleanup_callee(), declaration.location());
        const Type cell_ptr_type = Type::pointer_type(slot_type);
        tir::Value sz_val = function.allocate_value(Type::u64_type());
        {
          tir::Op sz_op;
          sz_op.kind = tir::OpKind::ConstantInt;
          sz_op.location = declaration.location();
          sz_op.result = sz_val;
          sz_op.integer_value = static_cast<long long>(
              std::max<uint64_t>(1, nirq::type_size(slot_type)));
          function.add_operation(std::move(sz_op));
        }
        tir::Value cell_ptr = function.allocate_value(cell_ptr_type);
        {
          tir::Op alloc_op;
          alloc_op.kind = tir::OpKind::Call;
          alloc_op.location = declaration.location();
          alloc_op.callee = "closure.alloc_cell";
          alloc_op.drop_callee = cell_drop;
          alloc_op.arguments.push_back(sz_val);
          alloc_op.result = cell_ptr;
          function.add_operation(std::move(alloc_op));
        }
        tir::Value zero = function.allocate_value(Type::u64_type());
        {
          tir::Op z;
          z.kind = tir::OpKind::ConstantInt;
          z.location = declaration.location();
          z.result = zero;
          z.integer_value = 0;
          function.add_operation(std::move(z));
        }
        tir::Value elem_ptr = function.allocate_value(slot_type);
        {
          tir::Op gep;
          gep.kind = tir::OpKind::GetElementPtr;
          gep.location = declaration.location();
          gep.lhs = cell_ptr;
          gep.operand = zero;
          gep.field_index = -1;
          gep.result = elem_ptr;
          function.add_operation(std::move(gep));
        }
        {
          tir::Op init_store;
          init_store.kind = tir::OpKind::Store;
          init_store.location = declaration.location();
          init_store.lhs = elem_ptr;
          init_store.operand = initial;
          init_store.result = elem_ptr;
          function.add_operation(std::move(init_store));
        }
        tir::Value slot = function.allocate_value(cell_ptr_type);
        {
          tir::Op alloca;
          alloca.kind = tir::OpKind::Alloca;
          alloca.location = declaration.location();
          alloca.result = slot;
          alloca.slot_name = declaration.name();
          function.add_operation(std::move(alloca));
        }
        {
          tir::Op store;
          store.kind = tir::OpKind::Store;
          store.location = declaration.location();
          store.lhs = slot;
          store.operand = cell_ptr;
          store.result = slot;
          function.add_operation(std::move(store));
        }
        boxed_slots_.insert(slot.id);
        scopes_.back().emplace(declaration.name(), slot);
        return;
      }

      tir::Value slot = function.allocate_value(slot_type);
      tir::Op alloca;
      alloca.kind = tir::OpKind::Alloca;
      alloca.location = declaration.location();
      alloca.result = slot;
      alloca.slot_name = declaration.name();
      function.add_operation(std::move(alloca));

      tir::Op store;
      store.kind = tir::OpKind::Store;
      store.location = declaration.location();
      store.operand = initial;
      store.lhs = slot;
      store.result = slot;
      function.add_operation(std::move(store));

      scopes_.back().emplace(declaration.name(), slot);
      if (declaration.is_sealed()) {
        // The declaration's initialization store has already been emitted; the
        // marker follows it so TIR verification rejects every later write or
        // unsupported escape. The marker emits no runtime code.
        tir::Op seal;
        seal.kind = tir::OpKind::Seal;
        seal.location = declaration.location();
        seal.operand = slot;
        seal.slot_name = declaration.name();
        function.add_operation(std::move(seal));
      }
      // A stored-element view names storage the list or aggregate still owns:
      // registering an automatic cleanup here would destroy the element a second
      // time. The slot holds the view value; later assignments decide whether it
      // becomes an owner again.
      if (declaration.is_stored_element_view()) return;

      // Copying an aggregate with shared fields acquires one reference per copied
      // field; a transferring initializer moves them instead and must not retain.
      const Expr& copy_source = declaration.initializer();
      const bool copies_shared_aggregate =
          copy_source.kind() == Expr::Kind::MemberAccess ||
          (copy_source.kind() == Expr::Kind::Name &&
           copy_source.ownership() == ValueOwnership::Shared);
      if (contains_shared_pointer(slot_type) && copies_shared_aggregate &&
          !copy_source.transfers_ownership()) {
        tir::Op retain;
        retain.kind = tir::OpKind::Call;
        retain.location = declaration.location();
        retain.callee = "aggregate.shared_retain";
        retain.arguments.push_back(initial);
        function.add_operation(std::move(retain));
      }

      // An interface made from an allocated temporary owns that object: no binding
      // names the object, so only the interface can release it. A coercion of a
      // named allocation leaves ownership with that binding, which already frees
      // the object on its own scope exit.
      if (is_interface_object(slot_type) &&
          declaration.initializer().kind() == Expr::Kind::Call &&
          declaration.initializer().type().is_pointer() &&
          declaration.cleanup_callee().empty() &&
          !declaration.initializer().transfers_ownership()) {
        DeferredCall cleanup;
        cleanup.callee = "__iface_drop";
        cleanup.location = declaration.location();
        cleanup.automatic = true;
        cleanup.owner_slot = slot;
        deferred_expressions_.back().push_back(std::move(cleanup));
      }
      // The binding owns the aggregate, and the aggregate owns its managed
      // fields: destruction walks those fields rather than releasing the binding
      // as one value, whose memory is the binding's own frame slot.
      std::vector<std::pair<int, std::string>> field_releases;
      const tir::Op* initial_origin = defining_operation(function, initial);
      const bool initial_external_call =
          initial_origin != nullptr && initial_origin->kind == tir::OpKind::Call &&
          initial_origin->external_call;
      bool foreign_nested_fields = false;
      if (initial_external_call && slot_type.is_struct()) {
        for (const auto& field : slot_type.struct_fields())
          foreign_nested_fields |= has_nested_managed_aggregate(field.second);
      }
      if (!foreign_nested_fields && initial_origin != nullptr &&
          initial_origin->kind == tir::OpKind::AggregatePack &&
          initial.ownership != ValueOwnership::ArenaBound) {
        for (std::size_t i = 0; i < initial_origin->release_fields.size() &&
                                i < initial_origin->release_callees.size();
             ++i)
          field_releases.emplace_back(initial_origin->release_fields[i],
                                      initial_origin->release_callees[i]);
      } else if (!foreign_nested_fields && !initial_external_call &&
                 declaration.initializer().kind() == Expr::Kind::Call &&
                 slot_type.is_struct() &&
                 initial.ownership != ValueOwnership::ArenaBound) {
        // Returned aggregates have no AggregatePack producer at the call site.
        // Their managed fields still transfer to this binding and need the
        // ordinary aggregate field teardown registered below.
        const auto& fields = slot_type.struct_fields();
        for (std::size_t i = 0; i < fields.size(); ++i) {
          std::string release;
          if (managed_field_release(fields[i].second, function, initial,
                                    release))
            field_releases.emplace_back(static_cast<int>(i),
                                        std::move(release));
        }
      }
      // The generic nested drop path cannot preserve foreign allocator
      // provenance. Leave this rare external nested case untouched rather than
      // pass foreign blocks to the deterministic allocator's checked free.
      if (foreign_nested_fields) return;
      // A type that implements `Drop` runs its own destructor as part of the same
      // destruction. Registering it with the field walk keeps one cleanup per
      // binding, so every path that destroys the binding - scope exit, an early
      // return, a failed `attempt` - runs the program's teardown first.
      const std::string drop_callee = destructor_symbol_for(slot_type);
      const bool nested_drop = has_nested_destructor(slot_type);
      // `uninit` zeroes the slot and initializes fields one at a time through
      // assignments. Its field guards must start false so cleanup skips fields
      // that were never assigned instead of running `Drop` on zeroed storage.
      const bool uninitialized_declaration =
          declaration.initializer().kind() == Expr::Kind::StructInit &&
          static_cast<const StructInitExpr&>(declaration.initializer())
              .is_uninitialized();
      if (declaration.initializer().kind() == Expr::Kind::Name &&
          !declaration.initializer().transfers_ownership() &&
          (!drop_callee.empty() || nested_drop)) {
        const tir::Value src_slot = lookup_slot(
            static_cast<const NameExpr&>(declaration.initializer()).name());
        if (src_slot.is_valid() && src_slot.id != slot.id) {
          set_drop_live_flag(src_slot, false, function, declaration.location());
          if (conditional_depth_ == 0) suppress_automatic_cleanup(src_slot);
        }
      }
      if (!field_releases.empty()) {
        DeferredCall cleanup;
        cleanup.callee = "aggregate.field_destroy";
        cleanup.location = declaration.location();
        cleanup.automatic = true;
        cleanup.owner_slot = slot;
        cleanup.field_releases = std::move(field_releases);
        cleanup.drop_callee = drop_callee;
        if (!drop_callee.empty() || nested_drop) {
          cleanup.drop_live_slot = allocate_drop_live_flag(
              function, declaration.location(), declaration.name());
        }
        populate_drop_guards(cleanup, function, !uninitialized_declaration);
        deferred_expressions_.back().push_back(std::move(cleanup));
        return;
      }
      if (!drop_callee.empty()) {
        DeferredCall cleanup;
        const bool owns_resources =
            initial.ownership != ValueOwnership::ArenaBound &&
            (!declaration.cleanup_callee().empty() ||
             contains_owned_resource_tir(slot_type));
        const std::string resource_cleanup =
            initial.ownership == ValueOwnership::ArenaBound
                ? std::string{}
                : !declaration.cleanup_callee().empty()
                      ? declaration.cleanup_callee()
                      : (contains_owned_resource_tir(slot_type) || nested_drop)
                            ? std::string("aggregate.owned_drop")
                            : std::string{};
        cleanup.callee = resource_cleanup.empty() ? "aggregate.user_drop"
                                                  : resource_cleanup;
        cleanup.location = declaration.location();
        cleanup.automatic = true;
        cleanup.owner_slot = slot;
        cleanup.drop_callee = drop_callee;
        cleanup.drop_live_slot = allocate_drop_live_flag(
            function, declaration.location(), declaration.name());
        if (owns_resources) {
          register_obligation(slot, cleanup.callee, declaration.location(),
                              function);
        }
        populate_drop_guards(cleanup, function, !uninitialized_declaration);
        deferred_expressions_.back().push_back(std::move(cleanup));
        return;
      }
      // Arena-bound storage belongs to the arena; a per-binding release would
      // free inside the region or bypass its bulk lifetime. Sema suppresses the
      // cleanup, and this guard keeps a stale cleanup annotation from
      // reintroducing it.
      if (!declaration.cleanup_callee().empty() &&
          initial.ownership != ValueOwnership::ArenaBound) {
        DeferredCall cleanup;
        cleanup.callee = declaration.cleanup_callee();
        cleanup.location = declaration.location();
        cleanup.automatic = true;
        cleanup.owner_slot = slot;
        if (nested_drop) {
          cleanup.drop_live_slot = allocate_drop_live_flag(
              function, declaration.location(), declaration.name());
        }
        populate_drop_guards(cleanup, function, !uninitialized_declaration);
        register_obligation(slot, cleanup.callee, declaration.location(),
                            function);
        deferred_expressions_.back().push_back(std::move(cleanup));
      } else if (slot_type.is_owned_pointer() &&
                 initial.ownership != ValueOwnership::ArenaBound &&
                 initial.ownership != ValueOwnership::Borrowed &&
                 initial.ownership != ValueOwnership::Raw) {
        // A returned owned pointer has no source binding to carry its release.
        // Register the same typed pointer release used by explicit drops; the
        // lowering walks managed pointee fields before freeing the block.
        DeferredCall cleanup;
        cleanup.callee = slot_type.is_resource_pointer()
                             ? cleanup_for_resource_domain(
                                   slot_type.resource_domain())
                             : "memory.deallocate";
        cleanup.location = declaration.location();
        cleanup.automatic = true;
        cleanup.owner_slot = slot;
        register_obligation(slot, cleanup.callee, declaration.location(),
                            function);
        deferred_expressions_.back().push_back(std::move(cleanup));
      } else if (nested_drop &&
                 initial.ownership != ValueOwnership::ArenaBound) {
        DeferredCall cleanup;
        cleanup.callee = "aggregate.owned_drop";
        cleanup.location = declaration.location();
        cleanup.automatic = true;
        cleanup.owner_slot = slot;
        cleanup.drop_live_slot = allocate_drop_live_flag(
            function, declaration.location(), declaration.name());
        populate_drop_guards(cleanup, function, !uninitialized_declaration);
        deferred_expressions_.back().push_back(std::move(cleanup));
      } else if (slot.type.is_task() &&
                 (declaration.initializer().kind() == Expr::Kind::Launch ||
                  declaration.initializer().kind() == Expr::Kind::Call)) {
        // Local `Task<T>` bindings initialized from a spawn/call own a
        // reference-counted handle and release it automatically on scope exit
        // (unless returned). Reads from variables/fields/arrays do not.
        DeferredCall cleanup;
        cleanup.callee = "task.release";
        cleanup.location = declaration.location();
        cleanup.release_slot_on_exit = true;
        cleanup.owner_slot = slot;
        deferred_expressions_.back().push_back(std::move(cleanup));
      }
      return;
    }
    case Stmt::Kind::Assignment: {
      const auto& assignment = static_cast<const AssignmentStmt&>(statement);
      tir::Value value = lower_coerced(assignment.value(),
                                       assignment.target().type(), function);
      // `array[i] = value` for a sub-byte element writes the bit field inside
      // the byte: there is no whole-byte address to store through.
      if (assignment.target().kind() == Expr::Kind::Index) {
        const auto& index_expr =
            static_cast<const IndexExpr&>(assignment.target());
        const Type array_type = index_expr.base().type();
        if (array_type.is_array() &&
            array_type.element_type().is_bit_packed_element()) {
          const tir::Value base_ptr =
              resolve_lvalue_ptr(index_expr.base(), function, true);
          const tir::Value position =
              lower_expression(index_expr.index(), function);
          if (base_ptr.is_valid() && position.is_valid()) {
            tir::Op packed;
            packed.kind = tir::OpKind::PackedArrayStore;
            packed.location = assignment.location();
            packed.lhs = base_ptr;
            packed.operand = position;
            packed.rhs = value;
            packed.result = base_ptr;
            packed.packed_bit_width =
                array_type.element_type().packed_bit_width();
            packed.packed_signed =
                array_type.element_type().is_signed_integer() ? 1 : 0;
            function.add_operation(std::move(packed));
            bump_readonly_source_version(assignment.target(), function);
            return;
          }
        }
      }
      const tir::Value slot = resolve_lvalue_ptr(assignment.target(), function, true);
      if (slot.is_valid() && slot.type.is_nullable_scalar()) {
        value = box_nullable_scalar(
            function, assignment.location(), value, slot.type,
            !(assignment.value().kind() == Expr::Kind::IntegerLiteral &&
              static_cast<const IntegerLiteralExpr&>(assignment.value())
                  .is_null_pointer()));
      }
      if (!slot.is_valid()) {
        diagnostics_.error(kUnresolvedSymbol, assignment.target().location(),
                           "internal: assignment target has no TIR slot");
        return;
      }
      // An assignment to a simple name may overwrite an owner that is still
      // live on some path. The active automatic cleanup is the precise signal:
      // an unconditional move or explicit release deactivates it, while a
      // conditional release leaves it armed and the slot null only on that path.
      // Destroying now (a null release on the moved path) prevents the overwrite
      // from leaking the value that is still owned on the other path.
      bool destroys_before_store = false;
      if (assignment.target().kind() == Expr::Kind::Name &&
          !(assignment.value().kind() == Expr::Kind::Name &&
            static_cast<const NameExpr&>(assignment.value()).name() ==
                static_cast<const NameExpr&>(assignment.target()).name())) {
        for (auto& scope : deferred_expressions_) {
          for (auto& pending : scope) {
            if (!pending.active || !pending.owner_slot.is_valid() ||
                pending.owner_slot.id != slot.id)
              continue;
            if (pending.release_slot_on_exit) {
              tir::Value old_val = load_value(function, assignment.location(), slot);
              tir::Op rel;
              rel.kind = tir::OpKind::Call;
              rel.location = assignment.location();
              rel.callee = pending.callee;
              rel.arguments.push_back(old_val);
              function.add_operation(std::move(rel));
              destroys_before_store = true;
              break;
            }
            if (!pending.automatic) continue;
            if (pending.callee == "__iface_drop") {
              emit_interface_drop(pending, function);
            } else {
              emit_destruction(pending, function);
            }
            destroys_before_store = true;
            break;
          }
          if (destroys_before_store) break;
        }
      }
      // Overwriting a managed member or element destroys the value it held
      // before the new value lands. The value is loaded first because the
      // release runs through a temporary, and self-assignment of the same field
      // path keeps the value alive. Pointer-like and shared fields have their
      // own release paths below and in lowering, so they are left alone here.
      auto needs_overwrite_release = [&](const Type& type) {
        if (!type.is_valid()) return false;
        if (type.is_owned_pointer() || type.is_owned_array() || type.is_soa() ||
            type.is_shared_pointer())
          return false;
        return !destructor_symbol_for(type).empty() ||
               contains_owned_resource_tir(type) ||
               has_nested_destructor(type);
      };
      bool destination_is_live = false;
      if (assignment.target().kind() == Expr::Kind::MemberAccess) {
        destination_is_live = assignment.destination_holds_live_value();
      } else if (assignment.target().kind() == Expr::Kind::Index) {
        const Type& base_type =
            static_cast<const IndexExpr&>(assignment.target()).base().type();
        // An `owned_array<T>` is raw fixed capacity whose valid prefix is
        // tracked by its enclosing container, so an indexed store initializes
        // an element rather than overwriting a proven-live value.
        destination_is_live =
            base_type.is_array() || base_type.is_dynamic_array() ||
            base_type.is_array_view();
      } else if (assignment.target().kind() == Expr::Kind::Unary &&
                 static_cast<const UnaryExpr&>(assignment.target()).op() ==
                     UnaryOp::Dereference) {
        // A dereferenced aggregate is live only once an earlier whole-value
        // store registered its field teardown against the pointer binding. The
        // lvalue is a zero-index GEP over the loaded pointer, so trace back to
        // the slot the pointer was loaded from, mirroring the tracking in the
        // AggregatePack cleanup below. A repeated `*p = Struct{...}` then
        // releases the previous pointee's fields instead of overwriting them.
        tir::Value pointer;
        if (const tir::Op* gep_op = defining_operation(function, slot);
            gep_op != nullptr && gep_op->kind == tir::OpKind::GetElementPtr &&
            gep_op->lhs.is_valid())
          pointer = gep_op->lhs;
        if (pointer.is_valid()) {
          tir::Value owner = pointer;
          if (const tir::Op* load_op = defining_operation(function, pointer);
              load_op != nullptr && load_op->kind == tir::OpKind::Load &&
              load_op->lhs.is_valid())
            owner = load_op->lhs;
          for (const auto& scope : deferred_expressions_) {
            for (const auto& pending : scope) {
              if (pending.active && pending.automatic &&
                  pending.owner_slot.is_valid() &&
                  pending.owner_slot.id == owner.id &&
                  pending.deref_owner_slot_for_field_destroy &&
                  pending.callee == "aggregate.field_destroy") {
                destination_is_live = true;
                break;
              }
            }
            if (destination_is_live) break;
          }
        }
      }
      if (destination_is_live && needs_overwrite_release(slot.type)) {
        const bool same_member_path =
            assignment.target().kind() == Expr::Kind::MemberAccess &&
            assignment.value().kind() == Expr::Kind::MemberAccess &&
            !borrow_path_spelling(assignment.target()).empty() &&
            borrow_path_spelling(assignment.target()) ==
                borrow_path_spelling(assignment.value());
        if (!same_member_path) {
          tir::Value previous =
              load_value(function, assignment.location(), slot);
          std::vector<std::pair<std::vector<int>, tir::Value>> overwrite_guards;
          tir::Value exact_guard;
          if (assignment.target().kind() == Expr::Kind::MemberAccess ||
              assignment.target().kind() == Expr::Kind::Index) {
            tir::Value guard_root;
            std::vector<int> guard_path;
            if (resolve_guard_path(assignment.target(), guard_root,
                                   guard_path) &&
                !guard_path.empty()) {
              for (auto& scope : deferred_expressions_) {
                for (auto& pending : scope) {
                  if (!pending.active || !pending.owner_slot.is_valid() ||
                      pending.owner_slot.id != guard_root.id ||
                      pending.drop_guards.empty())
                    continue;
                  for (const auto& entry : pending.drop_guards) {
                    if (!entry.second.is_valid()) continue;
                    const std::vector<int>& guard_entry = entry.first;
                    if (guard_entry.size() < guard_path.size()) continue;
                    bool prefix = true;
                    for (std::size_t k = 0; k < guard_path.size(); ++k) {
                      if (guard_entry[k] != guard_path[k]) {
                        prefix = false;
                        break;
                      }
                    }
                    if (!prefix) continue;
                    tir::Value loaded_guard =
                        function.allocate_value(Type::bool_type());
                    tir::Op load_guard;
                    load_guard.kind = tir::OpKind::Load;
                    load_guard.location = assignment.location();
                    load_guard.lhs = entry.second;
                    load_guard.result = loaded_guard;
                    function.add_operation(std::move(load_guard));
                    if (guard_entry.size() == guard_path.size()) {
                      exact_guard = loaded_guard;
                    } else {
                      std::vector<int> relative(
                          guard_entry.begin() + guard_path.size(),
                          guard_entry.end());
                      overwrite_guards.emplace_back(std::move(relative),
                                                    loaded_guard);
                    }
                  }
                }
              }
            }
          }
          auto emit_release = [&]() {
            release_owned_value(slot.type, previous, assignment.location(),
                                function, nullptr, &overwrite_guards);
          };
          if (exact_guard.is_valid()) {
            const int run_label = function.allocate_label();
            const int skip_label = function.allocate_label();
            tir::Op br;
            br.kind = tir::OpKind::BranchCond;
            br.location = assignment.location();
            br.operand = exact_guard;
            br.true_label = run_label;
            br.false_label = skip_label;
            function.add_operation(std::move(br));
            tir::Op run;
            run.kind = tir::OpKind::Label;
            run.label_id = run_label;
            function.add_operation(std::move(run));
            emit_release();
            tir::Op skip_jump;
            skip_jump.kind = tir::OpKind::Branch;
            skip_jump.location = assignment.location();
            skip_jump.label_id = skip_label;
            function.add_operation(std::move(skip_jump));
            tir::Op skip;
            skip.kind = tir::OpKind::Label;
            skip.label_id = skip_label;
            function.add_operation(std::move(skip));
          } else {
            emit_release();
          }
        }
      }
      tir::Op store;
      store.kind = tir::OpKind::Store;
      store.location = assignment.location();
      store.operand = value;
      store.lhs = slot;
      store.result = slot;
      store.destination_holds_live_value =
          assignment.destination_holds_live_value();
      store.destination_is_aggregate_field =
          assignment.target().kind() == Expr::Kind::MemberAccess;
      // Re-pointing an owned field at a fresh block is a handoff: the block the
      // field held is released, and the new one takes its place. The elements
      // were copied out first, so this frees storage only.
      store.releases_previous_allocation =
          store.destination_is_aggregate_field &&
          store.destination_holds_live_value &&
          (assignment.target().type().is_owned_pointer() ||
           assignment.target().type().is_owned_array());
      // A reference read out of storage keeps the count its source still owns, so
      // the destination takes one of its own. A fresh allocation or a literal has
      // no other owner and hands its single count to the destination instead.
      const Expr& stored = assignment.value();
      store.stores_shared_reference =
          stored.kind() == Expr::Kind::MemberAccess ||
          (stored.kind() == Expr::Kind::Name &&
           stored.ownership() == ValueOwnership::Shared);
      function.add_operation(std::move(store));
      bump_readonly_source_version(assignment.target(), function);
      if (assignment.target().kind() == Expr::Kind::MemberAccess ||
          assignment.target().kind() == Expr::Kind::Index) {
        apply_drop_guards(assignment.target(), true, function,
                          assignment.location());
      }
      if (assignment.target().kind() == Expr::Kind::Name &&
          assignment.stored_element_view()) {
        set_drop_live_flag(slot, false, function, assignment.location());
        suppress_automatic_cleanup(slot);
        return;
      }
      const Expr& copy_source = assignment.value();
      const bool copies_shared_aggregate =
          copy_source.kind() == Expr::Kind::MemberAccess ||
          (copy_source.kind() == Expr::Kind::Name &&
           copy_source.ownership() == ValueOwnership::Shared);
      if (contains_shared_pointer(slot.type) && copies_shared_aggregate &&
          !copy_source.transfers_ownership()) {
        tir::Op retain;
        retain.kind = tir::OpKind::Call;
        retain.location = assignment.location();
        retain.callee = "aggregate.shared_retain";
        retain.arguments.push_back(value);
        function.add_operation(std::move(retain));
      }
      // An aggregate literal assigned through a pointer transfers its managed
      // fields to the storage the pointer names. The destination's lifetime now
      // owns them, so the cleanup is pushed against the destination pointer and
      // runs when that scope ends - unless the storage belongs to an arena or a
      // pool, whose registry destroys the fields instead.
      // Shared storage is destroyed by its final release, which the runtime runs
      // through the registry the allocation site filled in. A walk here would
      // free the same fields a second time, at a frame that does not own them.
      const tir::Op* aggregate_origin = defining_operation(function, value);
      const bool aggregate_external_call =
          aggregate_origin != nullptr &&
          aggregate_origin->kind == tir::OpKind::Call &&
          aggregate_origin->external_call;
      std::vector<std::pair<int, std::string>> value_releases;
      if (aggregate_origin != nullptr &&
          aggregate_origin->kind == tir::OpKind::AggregatePack) {
        for (std::size_t i = 0; i < aggregate_origin->release_fields.size() &&
                                i < aggregate_origin->release_callees.size(); ++i)
          value_releases.emplace_back(aggregate_origin->release_fields[i],
                                      aggregate_origin->release_callees[i]);
      } else if (!aggregate_external_call &&
                 assignment.value().kind() == Expr::Kind::Call &&
                 slot.type.is_struct()) {
        // A function result transfers the struct as a whole, but has no
        // AggregatePack producer. Reconstruct the same field release table from
        // its declared layout so dereference stores can track its pointee.
        const auto& fields = slot.type.struct_fields();
        for (std::size_t i = 0; i < fields.size(); ++i) {
          std::string release;
          if (managed_field_release(fields[i].second, function, value,
                                    release))
            value_releases.emplace_back(static_cast<int>(i), std::move(release));
        }
      }
      if (aggregate_origin != nullptr && aggregate_origin->kind == tir::OpKind::Call &&
          aggregate_origin->external_call && slot.type.is_struct()) {
        for (const auto& field : slot.type.struct_fields()) {
          if (has_nested_managed_aggregate(field.second)) {
            // Do not route nested foreign-owned blocks into aggregate.owned_drop;
            // that shared drop walker only knows the language allocator.
            value_releases.clear();
            tir::Value foreign_owner = slot;
            bool foreign_deref_owner = false;
            if (const tir::Op* destination_op = defining_operation(function, slot);
                destination_op != nullptr &&
                destination_op->kind == tir::OpKind::GetElementPtr &&
                destination_op->lhs.is_valid()) {
              foreign_owner = destination_op->lhs;
              if (const tir::Op* load_op =
                      defining_operation(function, foreign_owner);
                  load_op != nullptr && load_op->kind == tir::OpKind::Load &&
                  load_op->lhs.is_valid()) {
                foreign_owner = load_op->lhs;
                foreign_deref_owner = true;
              }
            }
            // A prior language-origin assignment may already have installed a
            // deferred field walk (and pointer cleanup) for this same owner.
            // Turn those entries off: their old release table is not valid for
            // the newly stored foreign nested payload. This deliberately leaves
            // the destination allocated rather than risk an invalid free.
            for (auto& scope : deferred_expressions_)
              for (auto& pending : scope) {
                if (!pending.active || !pending.automatic ||
                    !pending.owner_slot.is_valid() ||
                    pending.owner_slot.id != foreign_owner.id)
                  continue;
                if (pending.callee == "aggregate.field_destroy" &&
                    pending.deref_owner_slot_for_field_destroy ==
                        foreign_deref_owner) {
                  pending.active = false;
                  pending.field_releases.clear();
                  pending.drop_callee.clear();
                  pending.drop_live_slot = tir::Value{};
                  pending.drop_guards.clear();
                } else if (foreign_deref_owner &&
                           (pending.callee == "memory.deallocate" ||
                            pending.callee == "aggregate.owned_drop")) {
                  pending.active = false;
                  pending.field_releases.clear();
                  pending.drop_callee.clear();
                  pending.drop_live_slot = tir::Value{};
                  pending.drop_guards.clear();
                }
              }
            break;
          }
        }
      }
      if (!value_releases.empty() && !assignment.destination_is_shared_storage()) {
        // `*name` lowers to a zero index into the pointer the binding holds. The
        // pointer itself is the value the lifetime analysis tracks, so the record
        // names it: a destination an arena or a pool owns then matches the
        // region's aliases and the registry keeps the teardown instead.
        tir::Value destination = slot;
        bool machine_field = false;
        for (auto op = function.operations().rbegin();
             op != function.operations().rend(); ++op) {
          if (!op->result.is_valid() || op->result.id != slot.id) continue;
          // A store names its destination as its own result, so it says nothing
          // about where the pointer came from.
          if (op->kind == tir::OpKind::Store) continue;
          if (op->kind == tir::OpKind::GetElementPtr && op->lhs.is_valid() &&
              op->lhs.type.is_pointer() &&
              op->lhs.type.element_type().is_struct()) {
            const std::string& owner =
                op->lhs.type.element_type().struct_name();
            // A coroutine's hoisted state outlives the step it was assigned in.
            // Registering a cleanup against a machine field would run at the
            // suspension return and free a value the next step still reads, so
            // the field is left to the machine instead.
            if (owner.rfind("AsyncState_", 0) == 0) machine_field = true;
            // A dereference (`*name`, index -1) and an element walk (`arr[i]`)
            // name the aggregate the pointer points at, so the pointer itself is
            // what the region analysis tracks. A named field such as
            // `self.pair` is a field of its own: folding it back to the struct
            // would apply the field's release table to the wrong layout.
            else if (op->field_index < 0 || op->operand.is_valid())
              destination = op->lhs;
          }
          break;
        }
        if (machine_field) return;
        // Attach field teardown to the owner variable's declaring scope rather
        // than the current inner block, so an assignment inside `if`/loop does
        // not destroy the outer variable's fields when the inner block exits.
        std::size_t owner_scope =
            deferred_expressions_.empty() ? 0 : deferred_expressions_.size() - 1;
        tir::Value tracked_owner = destination;
        bool deref_owner = false;
        auto find_slot_scope = [&](int slot_id, std::size_t& out_scope) -> bool {
          for (std::size_t depth = scopes_.size(); depth > 0; --depth) {
            for (const auto& binding : scopes_[depth - 1]) {
              if (binding.second.id == slot_id) {
                out_scope = depth - 1;
                return true;
              }
            }
          }
          return false;
        };
        if (!find_slot_scope(destination.id, owner_scope)) {
          // For `*p = StructInit`, `destination` is the loaded pointer value;
          // trace back to `p`'s declaring slot so teardown lives in `p`'s
          // declaring scope and dominates scope exit.
          if (const tir::Op* dest_op = defining_operation(function, destination);
              dest_op != nullptr && dest_op->kind == tir::OpKind::Load &&
              dest_op->lhs.is_valid()) {
            std::size_t ptr_scope = owner_scope;
            if (find_slot_scope(dest_op->lhs.id, ptr_scope)) {
              owner_scope = ptr_scope;
              tracked_owner = dest_op->lhs;
              deref_owner = true;
            }
          }
        }
        std::vector<std::pair<int, std::string>> releases;
        releases = value_releases;
        if (owner_scope < deferred_expressions_.size()) {
          for (auto& pending : deferred_expressions_[owner_scope]) {
            if (pending.automatic && pending.owner_slot.is_valid() &&
                pending.owner_slot.id == tracked_owner.id &&
                pending.deref_owner_slot_for_field_destroy == deref_owner &&
                (!pending.field_releases.empty() ||
                 pending.callee == "aggregate.field_destroy")) {
              pending.field_releases = std::move(releases);
              pending.active = true;
              if (pending.drop_callee.empty())
                pending.drop_callee = destructor_symbol_for(slot.type);
              if (!pending.drop_callee.empty() ||
                  has_nested_destructor(slot.type)) {
                if (!pending.drop_live_slot.is_valid())
                  pending.drop_live_slot = allocate_drop_live_flag(
                      function, assignment.location(), "field_destroy");
              }
              populate_drop_guards(pending, function);
              set_drop_live_flag(tracked_owner, true, function,
                                 assignment.location());
              return;
            }
          }
        }
        DeferredCall teardown;
        teardown.callee = "aggregate.field_destroy";
        teardown.location = assignment.location();
        teardown.automatic = true;
        teardown.owner_slot = tracked_owner;
        teardown.deref_owner_slot_for_field_destroy = deref_owner;
        teardown.field_releases = std::move(releases);
        teardown.drop_callee = destructor_symbol_for(slot.type);
        if (!teardown.drop_callee.empty() || has_nested_destructor(slot.type)) {
          teardown.drop_live_slot = allocate_drop_live_flag(
              function, assignment.location(), "field_destroy");
        }
        populate_drop_guards(teardown, function);
        if (owner_scope < deferred_expressions_.size())
          deferred_expressions_[owner_scope].push_back(std::move(teardown));
        else
          deferred_expressions_.back().push_back(std::move(teardown));
        return;
      }
      bool restored_cleanup = false;
      if (assignment.target().kind() == Expr::Kind::Name &&
          assignment.restores_owned_cleanup()) {
        restore_owned_cleanup(slot, assignment.cleanup_callee(),
                              assignment.location(), function);
        restored_cleanup = true;
      }
      if (assignment.target().kind() == Expr::Kind::Name) {
        set_drop_live_flag(slot, true, function, assignment.location());
      }
      if (!restored_cleanup &&
          assignment.target().kind() == Expr::Kind::Name) {
        track_assignment_cleanup(slot, assignment.cleanup_callee(),
                                 assignment.location(), function);
      }
      return;
    }
    case Stmt::Kind::CompoundAssignment: {
      const auto& assignment = static_cast<const CompoundAssignmentStmt&>(statement);
      const tir::Value slot = resolve_lvalue_ptr(assignment.target(), function, true);
      if (!slot.is_valid()) {
        diagnostics_.error(kUnresolvedSymbol, assignment.target().location(),
                           "internal: compound assignment target has no TIR slot");
        return;
      }
      tir::Value current_val = function.allocate_value(slot.type);
      tir::Op load;
      load.kind = tir::OpKind::Load;
      load.location = assignment.target().location();
      load.lhs = slot;
      load.result = current_val;
      function.add_operation(std::move(load));

      tir::Value rhs_val = lower_expression(assignment.value(), function);
      tir::Value res_val = function.allocate_value(slot.type);
      tir::Op bin;
      bin.kind = tir::OpKind::Binary;
      bin.location = assignment.location();
      bin.binary_op = map_binary_op(assignment.op());
      bin.lhs = current_val;
      bin.rhs = rhs_val;
      bin.result = res_val;
      function.add_operation(std::move(bin));

      tir::Op store;
      store.kind = tir::OpKind::Store;
      store.location = assignment.location();
      store.operand = res_val;
      store.lhs = slot;
      store.result = slot;
      function.add_operation(std::move(store));
      bump_readonly_source_version(assignment.target(), function);
      return;
    }
    case Stmt::Kind::Resolve: {
      const auto& resolve = static_cast<const ResolveStmt&>(statement);
      // Semantic analysis rejects a `resolve` with no enclosing group; an empty
      // stack here means the pipeline skipped that diagnostic.
      if (attempt_stack_.empty()) return;
      const AttemptContext context = attempt_stack_.back();
      tir::Value value = lower_expression(resolve.value(), function);
      if (!context.result_slot.is_valid()) return;
      tir::Op store;
      store.kind = tir::OpKind::Store;
      store.location = resolve.location();
      store.lhs = context.result_slot;
      store.operand = value;
      store.result = context.result_slot;
      function.add_operation(std::move(store));
      tir::Op branch;
      branch.kind = tir::OpKind::Branch;
      branch.location = resolve.location();
      branch.label_id = context.merge_label;
      function.add_operation(std::move(branch));
      return;
    }
    case Stmt::Kind::Fallback: {
      const auto& fallback = static_cast<const FallbackStmt&>(statement);
      // Semantic analysis rejects a `fallback` with no enclosing attempt, so an
      // empty stack here means the pipeline skipped that diagnostic.
      if (attempt_stack_.empty()) return;
      const AttemptContext context = attempt_stack_.back();
      tir::Value value = lower_expression(fallback.value(), function);
      tir::Op store;
      store.kind = tir::OpKind::Store;
      store.location = fallback.location();
      store.lhs = context.result_slot;
      store.operand = value;
      store.result = context.result_slot;
      function.add_operation(std::move(store));
      tir::Op branch;
      branch.kind = tir::OpKind::Branch;
      branch.location = fallback.location();
      branch.label_id = context.merge_label;
      function.add_operation(std::move(branch));
      return;
    }
    case Stmt::Kind::If: {
      const auto& if_stmt = static_cast<const IfStmt&>(statement);
      // An `is` test keeps the tested value in hand so the true edge can bind
      // whatever the pattern captured and the subject is evaluated exactly once.
      const IsExpr* projected_test = nullptr;
      tir::Value projected_subject;
      bool has_pattern_bindings = false;
      std::unordered_map<const Pattern*, tir::Value> projected_or_slots;
      tir::Value cond;
      if (if_stmt.condition().kind() == Expr::Kind::Is) {
        const auto& test = static_cast<const IsExpr&>(if_stmt.condition());
        projected_test = &test;
        Type projected_subject_type = test.subject().type();
        projected_subject = load_pattern_subject(test.subject(),
                                                 projected_subject_type,
                                                 function);
        if (test.pattern() != nullptr) {
          std::vector<const PatternBinding*> bindings;
          collect_pattern_bindings(*test.pattern(), bindings);
          has_pattern_bindings = !bindings.empty();
        } else {
          has_pattern_bindings = !test.bindings().empty();
        }
        cond = lower_is_test(test, projected_subject, function,
                             has_pattern_bindings ? &projected_or_slots
                                                  : nullptr);
      } else {
        cond = lower_expression(if_stmt.condition(), function);
      }
      int then_label = function.allocate_label();
      int else_label = if_stmt.has_else() ? function.allocate_label() : -1;
      int merge_label = function.allocate_label();

      tir::Op br_cond;
      br_cond.kind = tir::OpKind::BranchCond;
      br_cond.location = if_stmt.location();
      br_cond.operand = cond;
      br_cond.true_label = then_label;
      br_cond.false_label = if_stmt.has_else() ? else_label : merge_label;
      function.add_operation(std::move(br_cond));

      // Then block
      tir::Op then_lbl;
      then_lbl.kind = tir::OpKind::Label;
      then_lbl.label_id = then_label;
      function.add_operation(std::move(then_lbl));
      {
        ConditionalRegion branch_region(conditional_depth_);
        // The payload binding is branch-scoped: the slot exists only on the edge
        // where the discriminator matched, and the scope is popped with the block.
        const bool scoped_bindings =
            projected_test != nullptr && has_pattern_bindings;
        if (scoped_bindings) {
          push_scope();
          borrow_scopes_.emplace_back();
          deferred_expressions_.emplace_back();
          if (projected_test->pattern() != nullptr) {
            const Pattern& pattern = *projected_test->pattern();
            std::unordered_map<std::string, tir::Value> binding_slots;
            std::vector<std::pair<const PatternBinding*, tir::Value>> bindings;
            allocate_pattern_binding_slots(pattern, binding_slots, bindings,
                                           projected_test->location(), function);
            const Type pattern_type =
                pattern.resolved_type.is_valid() ? pattern.resolved_type
                                                 : projected_subject.type;
            materialize_pattern_bindings(pattern, projected_subject,
                                         pattern_type, /*consuming=*/false,
                                         binding_slots, projected_or_slots,
                                         function);
          } else {
            for (std::size_t index = 0;
                 index < projected_test->bindings().size(); ++index) {
              const SwitchPatternBinding& binding =
                  projected_test->bindings()[index];
              if (binding.name == "_" || !binding.type.is_valid()) continue;
              tir::Value projected = function.allocate_value(binding.type);
              tir::Op project;
              project.kind = tir::OpKind::AdtProject;
              project.location = binding.location;
              project.operand = projected_subject;
              project.integer_value = projected_test->resolved_tag();
              project.field_index = static_cast<int>(index);
              project.result = projected;
              function.add_operation(std::move(project));

              tir::Value slot = function.allocate_value(binding.type);
              tir::Op alloca;
              alloca.kind = tir::OpKind::Alloca;
              alloca.location = binding.location;
              alloca.slot_name = binding.name;
              alloca.result = slot;
              function.add_operation(std::move(alloca));

              tir::Op store;
              store.kind = tir::OpKind::Store;
              store.location = binding.location;
              store.lhs = slot;
              store.operand = projected;
              store.result = slot;
              function.add_operation(std::move(store));
              scopes_.back().emplace(binding.name, slot);
            }
          }
        }
        lower_block(if_stmt.then_branch(), function);
        if (scoped_bindings) {
          deferred_expressions_.pop_back();
          borrow_scopes_.pop_back();
          pop_scope();
        }
      }
      if (!block_terminated(function)) {
        tir::Op br_then;
        br_then.kind = tir::OpKind::Branch;
        br_then.label_id = merge_label;
        function.add_operation(std::move(br_then));
      }

      // Else block
      if (if_stmt.has_else()) {
        tir::Op else_lbl;
        else_lbl.kind = tir::OpKind::Label;
        else_lbl.label_id = else_label;
        function.add_operation(std::move(else_lbl));
        {
          ConditionalRegion branch_region(conditional_depth_);
          lower_statement(*if_stmt.else_branch(), function);
        }
        if (!block_terminated(function)) {
          tir::Op br_else;
          br_else.kind = tir::OpKind::Branch;
          br_else.label_id = merge_label;
          function.add_operation(std::move(br_else));
        }
      }

      // Merge block
      tir::Op merge_lbl;
      merge_lbl.kind = tir::OpKind::Label;
      merge_lbl.label_id = merge_label;
      function.add_operation(std::move(merge_lbl));
      return;
    }
    case Stmt::Kind::While: {
      const auto& while_stmt = static_cast<const WhileStmt&>(statement);
      int header_label = function.allocate_label();
      int body_label = function.allocate_label();
      int exit_label = function.allocate_label();

      loop_stack_.push_back(LoopContext{exit_label, header_label,
                                        deferred_expressions_.size(),
                                        borrow_scopes_.size()});

      tir::Op br_head;
      br_head.kind = tir::OpKind::Branch;
      br_head.label_id = header_label;
      function.add_operation(std::move(br_head));

      // Header block
      tir::Op head_lbl;
      head_lbl.kind = tir::OpKind::Label;
      head_lbl.label_id = header_label;
      function.add_operation(std::move(head_lbl));
      tir::Value cond;
      {
        ConditionalRegion condition_region(conditional_depth_);
        cond = lower_expression(while_stmt.condition(), function);
      }
      tir::Op br_cond;
      br_cond.kind = tir::OpKind::BranchCond;
      br_cond.location = while_stmt.location();
      br_cond.operand = cond;
      br_cond.true_label = body_label;
      br_cond.false_label = exit_label;
      function.add_operation(std::move(br_cond));

      // Body block
      tir::Op body_lbl;
      body_lbl.kind = tir::OpKind::Label;
      body_lbl.label_id = body_label;
      function.add_operation(std::move(body_lbl));
      {
        ConditionalRegion body_region(conditional_depth_);
        lower_block(while_stmt.body(), function);
      }
      if (!block_terminated(function)) {
        tir::Op br_loop;
        br_loop.kind = tir::OpKind::Branch;
        br_loop.label_id = header_label;
        function.add_operation(std::move(br_loop));
      }

      // Exit block
      tir::Op exit_lbl;
      exit_lbl.kind = tir::OpKind::Label;
      exit_lbl.label_id = exit_label;
      function.add_operation(std::move(exit_lbl));

      loop_stack_.pop_back();
      return;
    }
    case Stmt::Kind::For: {
      const auto& for_stmt = static_cast<const ForStmt&>(statement);
      // The initializer has its own scope: its owned values are destroyed when
      // the loop exits, not when the enclosing block exits. Continue does not
      // leave this scope; break, a false condition, and return do.
      push_scope();
      deferred_expressions_.emplace_back();
      const std::size_t for_cleanup_scope = deferred_expressions_.size() - 1;
      if (for_stmt.has_initializer()) {
        lower_statement(*for_stmt.initializer(), function);
      }

      int header_label = function.allocate_label();
      int body_label = function.allocate_label();
      int step_label = function.allocate_label();
      int exit_label = function.allocate_label();

      loop_stack_.push_back(LoopContext{exit_label, step_label,
                                        deferred_expressions_.size(),
                                        borrow_scopes_.size()});

      tir::Op br_head;
      br_head.kind = tir::OpKind::Branch;
      br_head.label_id = header_label;
      function.add_operation(std::move(br_head));

      // Header block
      tir::Op head_lbl;
      head_lbl.kind = tir::OpKind::Label;
      head_lbl.label_id = header_label;
      function.add_operation(std::move(head_lbl));
      if (for_stmt.has_condition()) {
        ConditionalRegion condition_region(conditional_depth_);
        tir::Value cond = lower_expression(*for_stmt.condition(), function);
        tir::Op br_cond;
        br_cond.kind = tir::OpKind::BranchCond;
        br_cond.location = for_stmt.location();
        br_cond.operand = cond;
        br_cond.true_label = body_label;
        br_cond.false_label = exit_label;
        function.add_operation(std::move(br_cond));
      } else {
        tir::Op br_body;
        br_body.kind = tir::OpKind::Branch;
        br_body.label_id = body_label;
        function.add_operation(std::move(br_body));
      }

      // Body block
      tir::Op body_lbl;
      body_lbl.kind = tir::OpKind::Label;
      body_lbl.label_id = body_label;
      function.add_operation(std::move(body_lbl));
      {
        ConditionalRegion body_region(conditional_depth_);
        lower_block(for_stmt.body(), function);
      }
      if (!block_terminated(function)) {
        tir::Op br_step;
        br_step.kind = tir::OpKind::Branch;
        br_step.label_id = step_label;
        function.add_operation(std::move(br_step));
      }

      // Step block
      tir::Op step_lbl;
      step_lbl.kind = tir::OpKind::Label;
      step_lbl.label_id = step_label;
      function.add_operation(std::move(step_lbl));
      if (for_stmt.has_step()) {
        ConditionalRegion step_region(conditional_depth_);
        lower_statement(*for_stmt.step(), function);
      }
      if (!block_terminated(function)) {
        tir::Op br_next;
        br_next.kind = tir::OpKind::Branch;
        br_next.label_id = header_label;
        function.add_operation(std::move(br_next));
      }

      // Exit block. Both break and a false condition arrive here, so the
      // initializer scope is released exactly once on the loop's exit edge.
      tir::Op exit_lbl;
      exit_lbl.kind = tir::OpKind::Label;
      exit_lbl.label_id = exit_label;
      function.add_operation(std::move(exit_lbl));
      emit_deferred_from(for_cleanup_scope, function);

      loop_stack_.pop_back();
      deferred_expressions_.pop_back();
      pop_scope();
      return;
    }
    case Stmt::Kind::ForIn: {
      const auto& for_in = static_cast<const ForInStmt&>(statement);
      const Type container_type = for_in.container().type();
      const Type element_type = for_in.element_type().is_valid()
                                    ? for_in.element_type()
                                    : container_type.element_type();

      tir::Value container_val;
      tir::Value container_ptr;
      tir::Value length_val;

      if (container_type.is_array()) {
        container_ptr = resolve_lvalue_ptr(for_in.container(), function);
        if (!container_ptr.is_valid()) {
          const tir::Value array_value = lower_expression(for_in.container(), function);
          container_ptr = function.allocate_value(array_value.type);
          tir::Op alloca;
          alloca.kind = tir::OpKind::Alloca;
          alloca.location = for_in.container().location();
          alloca.result = container_ptr;
          alloca.slot_name = "$for_in_arr";
          function.add_operation(std::move(alloca));

          tir::Op store;
          store.kind = tir::OpKind::Store;
          store.location = for_in.container().location();
          store.lhs = container_ptr;
          store.operand = array_value;
          store.result = container_ptr;
          function.add_operation(std::move(store));
        }
        length_val = function.allocate_value(Type::int_type());
        tir::Op len_op;
        len_op.kind = tir::OpKind::ConstantInt;
        len_op.location = for_in.location();
        len_op.integer_value = static_cast<long long>(container_type.array_length());
        len_op.result = length_val;
        function.add_operation(std::move(len_op));
      } else {
        container_val = lower_expression(for_in.container(), function);
        length_val = function.allocate_value(Type::int_type());
        if (container_type.is_dynamic_array()) {
          tir::Op extract;
          extract.kind = tir::OpKind::AggregateExtract;
          extract.location = for_in.location();
          extract.operand = container_val;
          extract.field_index = 1;
          extract.string_value = "length";
          extract.result = length_val;
          function.add_operation(std::move(extract));
        } else {
          tir::Op len_op;
          len_op.kind = tir::OpKind::Length;
          len_op.location = for_in.location();
          len_op.operand = container_val;
          len_op.result = length_val;
          function.add_operation(std::move(len_op));
        }
      }

      // var int idx = 0;
      tir::Value idx_slot = function.allocate_value(Type::int_type());
      {
        tir::Op alloca;
        alloca.kind = tir::OpKind::Alloca;
        alloca.location = for_in.location();
        alloca.result = idx_slot;
        alloca.slot_name = "$for_in_idx";
        function.add_operation(std::move(alloca));

        tir::Value zero = function.allocate_value(Type::int_type());
        tir::Op zero_op;
        zero_op.kind = tir::OpKind::ConstantInt;
        zero_op.location = for_in.location();
        zero_op.integer_value = 0;
        zero_op.result = zero;
        function.add_operation(std::move(zero_op));

        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = for_in.location();
        store.lhs = idx_slot;
        store.operand = zero;
        store.result = idx_slot;
        function.add_operation(std::move(store));
      }

      const int header_label = function.allocate_label();
      const int body_label = function.allocate_label();
      const int step_label = function.allocate_label();
      const int exit_label = function.allocate_label();

      // `break` exits the loop and `continue` routes to the index-increment block.
      loop_stack_.push_back(
          LoopContext{exit_label, step_label, deferred_expressions_.size(),
                      borrow_scopes_.size()});

      tir::Op br_head;
      br_head.kind = tir::OpKind::Branch;
      br_head.label_id = header_label;
      function.add_operation(std::move(br_head));

      // Header: while (idx < container.length)
      tir::Op head_lbl;
      head_lbl.kind = tir::OpKind::Label;
      head_lbl.label_id = header_label;
      function.add_operation(std::move(head_lbl));
      {
        tir::Value cur_idx = function.allocate_value(Type::int_type());
        tir::Op load_idx;
        load_idx.kind = tir::OpKind::Load;
        load_idx.location = for_in.location();
        load_idx.lhs = idx_slot;
        load_idx.result = cur_idx;
        function.add_operation(std::move(load_idx));

        tir::Value cond = function.allocate_value(Type::bool_type());
        tir::Op cmp;
        cmp.kind = tir::OpKind::Binary;
        cmp.location = for_in.location();
        cmp.binary_op = tir::BinaryOp::Less;
        cmp.lhs = cur_idx;
        cmp.rhs = length_val;
        cmp.result = cond;
        function.add_operation(std::move(cmp));

        tir::Op br_cond;
        br_cond.kind = tir::OpKind::BranchCond;
        br_cond.location = for_in.location();
        br_cond.operand = cond;
        br_cond.true_label = body_label;
        br_cond.false_label = exit_label;
        function.add_operation(std::move(br_cond));
      }

      // Body: let T item = container[idx]; { body }
      tir::Op body_lbl;
      body_lbl.kind = tir::OpKind::Label;
      body_lbl.label_id = body_label;
      function.add_operation(std::move(body_lbl));
      {
        ConditionalRegion body_region(conditional_depth_);
        push_scope();

        tir::Value cur_idx = function.allocate_value(Type::int_type());
        tir::Op load_idx;
        load_idx.kind = tir::OpKind::Load;
        load_idx.location = for_in.item_location();
        load_idx.lhs = idx_slot;
        load_idx.result = cur_idx;
        function.add_operation(std::move(load_idx));

        tir::Value elem_val;
        if (container_type.is_array()) {
          tir::Value elem_ptr = function.allocate_value(
              element_type, ValueOwnership::Trivial, container_ptr.arena_id,
              container_ptr.arena_kind);
          tir::Op gep;
          gep.kind = tir::OpKind::GetElementPtr;
          gep.location = for_in.item_location();
          gep.lhs = container_ptr;
          gep.operand = cur_idx;
          gep.field_index = -1;
          gep.result = elem_ptr;
          function.add_operation(std::move(gep));

          elem_val = function.allocate_value(element_type);
          tir::Op load_elem;
          load_elem.kind = tir::OpKind::Load;
          load_elem.location = for_in.item_location();
          load_elem.lhs = elem_ptr;
          load_elem.result = elem_val;
          function.add_operation(std::move(load_elem));
        } else {
          elem_val = function.allocate_value(element_type);
          tir::Op idx_op;
          idx_op.kind = tir::OpKind::DynamicIndex;
          idx_op.location = for_in.item_location();
          idx_op.lhs = container_val;
          idx_op.operand = cur_idx;
          idx_op.result = elem_val;
          function.add_operation(std::move(idx_op));
        }

        tir::Value item_slot = function.allocate_value(element_type);
        tir::Op item_alloca;
        item_alloca.kind = tir::OpKind::Alloca;
        item_alloca.location = for_in.item_location();
        item_alloca.result = item_slot;
        item_alloca.slot_name = for_in.item_name();
        function.add_operation(std::move(item_alloca));

        tir::Op item_store;
        item_store.kind = tir::OpKind::Store;
        item_store.location = for_in.item_location();
        item_store.lhs = item_slot;
        item_store.operand = elem_val;
        item_store.result = item_slot;
        function.add_operation(std::move(item_store));

        scopes_.back()[for_in.item_name()] = item_slot;
        lower_block(for_in.body(), function);
        pop_scope();
      }
      if (!block_terminated(function)) {
        tir::Op br_step;
        br_step.kind = tir::OpKind::Branch;
        br_step.label_id = step_label;
        function.add_operation(std::move(br_step));
      }

      // Step: idx = idx + 1;
      tir::Op step_lbl;
      step_lbl.kind = tir::OpKind::Label;
      step_lbl.label_id = step_label;
      function.add_operation(std::move(step_lbl));
      {
        tir::Value cur_idx = function.allocate_value(Type::int_type());
        tir::Op load_idx;
        load_idx.kind = tir::OpKind::Load;
        load_idx.location = for_in.location();
        load_idx.lhs = idx_slot;
        load_idx.result = cur_idx;
        function.add_operation(std::move(load_idx));

        tir::Value one = function.allocate_value(Type::int_type());
        tir::Op one_op;
        one_op.kind = tir::OpKind::ConstantInt;
        one_op.location = for_in.location();
        one_op.integer_value = 1;
        one_op.result = one;
        function.add_operation(std::move(one_op));

        tir::Value next_idx = function.allocate_value(Type::int_type());
        tir::Op add;
        add.kind = tir::OpKind::Binary;
        add.location = for_in.location();
        add.binary_op = tir::BinaryOp::Add;
        add.lhs = cur_idx;
        add.rhs = one;
        add.result = next_idx;
        function.add_operation(std::move(add));

        tir::Op store_idx;
        store_idx.kind = tir::OpKind::Store;
        store_idx.location = for_in.location();
        store_idx.lhs = idx_slot;
        store_idx.operand = next_idx;
        store_idx.result = idx_slot;
        function.add_operation(std::move(store_idx));

        tir::Op br_next;
        br_next.kind = tir::OpKind::Branch;
        br_next.label_id = header_label;
        function.add_operation(std::move(br_next));
      }

      // Exit block
      tir::Op exit_lbl;
      exit_lbl.kind = tir::OpKind::Label;
      exit_lbl.label_id = exit_label;
      function.add_operation(std::move(exit_lbl));

      loop_stack_.pop_back();
      return;
    }
    case Stmt::Kind::Match: {
      lower_match_statement(static_cast<const MatchStmt&>(statement), function);
      return;
    }
    case Stmt::Kind::Switch: {
      const auto& switch_stmt = static_cast<const SwitchStmt&>(statement);
      const std::size_t case_count = switch_stmt.cases().size();
      const bool reference_subject =
          switch_stmt.subject().type().is_valid() &&
          switch_stmt.subject().type().is_readonly_reference();
      Type subject_type = switch_stmt.subject().type();
      const tir::Value subject =
          load_pattern_subject(switch_stmt.subject(), subject_type, function);
      const bool adt_subject = subject_type.is_adt();
      const bool consuming = switch_stmt.consumes_adt_subject();

      if (adt_subject && consuming &&
          switch_stmt.subject().kind() == Expr::Kind::Name) {
        const tir::Value slot = lookup_slot(
            static_cast<const NameExpr&>(switch_stmt.subject()).name());
        if (slot.is_valid()) {
          if (conditional_depth_ == 0) suppress_automatic_cleanup(slot);
          if (!switch_stmt.subject().transfers_ownership()) {
            tir::Value null_value = function.allocate_value(slot.type);
            tir::Op null_op;
            null_op.kind = tir::OpKind::ConstantNull;
            null_op.location = switch_stmt.subject().location();
            null_op.result = null_value;
            function.add_operation(std::move(null_op));
            tir::Op clear;
            clear.kind = tir::OpKind::Store;
            clear.location = switch_stmt.subject().location();
            clear.lhs = slot;
            clear.operand = null_value;
            clear.result = slot;
            function.add_operation(std::move(clear));
          }
        }
      }

      tir::Value subject_tag;
      if (adt_subject) {
        subject_tag = function.allocate_value(Type::i32_type());
        tir::Op tag_op;
        tag_op.kind = tir::OpKind::AdtTag;
        tag_op.location = switch_stmt.subject().location();
        tag_op.operand = subject;
        tag_op.result = subject_tag;
        function.add_operation(std::move(tag_op));
      }

      // The switch owns a cleanup scope so `break` can unwind the arm it leaves.
      // Each arm's block has its own scope on top of this one.
      deferred_expressions_.emplace_back();
      const std::size_t switch_cleanup_scope = deferred_expressions_.size() - 1;

      const int exit_label = function.allocate_label();
      std::vector<int> body_labels(case_count);
      std::vector<int> test_labels(case_count, -1);
      std::vector<std::unordered_map<const Pattern*, tir::Value>> arm_or_slots(
          case_count);
      for (std::size_t index = 0; index < case_count; ++index)
        body_labels[index] = function.allocate_label();
      for (std::size_t index = 0; index < case_count; ++index) {
        const SwitchCase& arm = switch_stmt.cases()[index];
        if (arm.pattern != nullptr &&
            (!pattern_always_matches(*arm.pattern) ||
             pattern_contains_or(*arm.pattern))) {
          test_labels[index] = function.allocate_label();
        }
      }

      auto chain_next = [&](std::size_t index) {
        for (std::size_t next = index + 1; next < case_count; ++next) {
          return test_labels[next] >= 0 ? test_labels[next]
                                        : body_labels[next];
        }
        return exit_label;
      };

      const int entry_label =
          case_count == 0
              ? exit_label
              : (test_labels[0] >= 0 ? test_labels[0] : body_labels[0]);
      {
        tir::Op enter;
        enter.kind = tir::OpKind::Branch;
        enter.location = switch_stmt.location();
        enter.label_id = entry_label;
        function.add_operation(std::move(enter));
      }

      // Tests are emitted before the arm bodies; each failure branches to the
      // next arm in source order, so arm order alone decides which arm runs and
      // there is no fall-through between bodies.
      for (std::size_t index = 0; index < case_count; ++index) {
        if (test_labels[index] < 0) continue;
        const SwitchCase& arm = switch_stmt.cases()[index];
        tir::Op start;
        start.kind = tir::OpKind::Label;
        start.label_id = test_labels[index];
        function.add_operation(std::move(start));

        const SourceLocation test_loc =
            arm.pattern != nullptr && arm.pattern->location.is_valid()
                ? arm.pattern->location
                : (arm.body ? arm.body->location() : switch_stmt.location());
        tir::Value matches = lower_pattern_test(
            *arm.pattern, subject, subject_type, arm_or_slots[index], function,
            subject_tag);
        tir::Op branch;
        branch.kind = tir::OpKind::BranchCond;
        branch.location = test_loc;
        branch.operand = matches;
        branch.true_label = body_labels[index];
        branch.false_label = chain_next(index);
        function.add_operation(std::move(branch));
      }

      // `continue` inside an arm still belongs to the loop around the switch.
      int enclosing_continue = -1;
      std::size_t enclosing_continue_depth = switch_cleanup_scope;
      for (auto context = loop_stack_.rbegin(); context != loop_stack_.rend();
           ++context) {
        if (!context->is_loop) continue;
        enclosing_continue = context->continue_label;
        enclosing_continue_depth = context->deferred_scope_depth;
        break;
      }

      for (std::size_t index = 0; index < case_count; ++index) {
        const SwitchCase& arm = switch_stmt.cases()[index];
        tir::Op start;
        start.kind = tir::OpKind::Label;
        start.label_id = body_labels[index];
        function.add_operation(std::move(start));
        loop_stack_.push_back(LoopContext{exit_label, enclosing_continue,
                                          switch_cleanup_scope,
                                          borrow_scopes_.size(),
                                          /*is_loop=*/false});
        {
          ConditionalRegion arm_region(conditional_depth_);
          push_scope();
          deferred_expressions_.emplace_back();
          const std::size_t pattern_scope = deferred_expressions_.size() - 1;
          std::unordered_map<std::string, tir::Value> binding_slots;
          std::vector<std::pair<const PatternBinding*, tir::Value>> bindings;
          if (arm.pattern != nullptr) {
            const SourceLocation bind_location =
                arm.pattern->location.is_valid() ? arm.pattern->location
                                                 : switch_stmt.location();
            allocate_pattern_binding_slots(*arm.pattern, binding_slots,
                                           bindings, bind_location, function);
            const Type pattern_type =
                arm.pattern->resolved_type.is_valid()
                    ? arm.pattern->resolved_type
                    : subject_type;
            if (arm.guard != nullptr) {
              materialize_pattern_bindings(
                  *arm.pattern, subject, pattern_type, /*consuming=*/false,
                  binding_slots, arm_or_slots[index], function);
              tir::Value guard_cond = lower_expression(*arm.guard, function);
              const int pass_label = function.allocate_label();
              tir::Op branch;
              branch.kind = tir::OpKind::BranchCond;
              branch.location = arm.guard->location();
              branch.operand = guard_cond;
              branch.true_label = pass_label;
              branch.false_label = chain_next(index);
              function.add_operation(std::move(branch));
              tir::Op pass;
              pass.kind = tir::OpKind::Label;
              pass.label_id = pass_label;
              function.add_operation(std::move(pass));
              materialize_pattern_bindings(*arm.pattern, subject, pattern_type,
                                           consuming, binding_slots,
                                           arm_or_slots[index], function);
              if (!reference_subject)
                register_pattern_binding_cleanups(bindings, subject_type,
                                                  function);
            } else {
              materialize_pattern_bindings(*arm.pattern, subject, pattern_type,
                                           consuming, binding_slots,
                                           arm_or_slots[index], function);
              if (!reference_subject)
                register_pattern_binding_cleanups(bindings, subject_type,
                                                  function);
            }
          } else if (consuming) {
            release_owned_value(
                subject_type, subject,
                arm.body ? arm.body->location() : switch_stmt.location(),
                function);
          }
          lower_block(*arm.body, function);
          if (!block_terminated(function)) {
            emit_deferred_from(pattern_scope, function);
          }
          deferred_expressions_.pop_back();
          pop_scope();
        }
        loop_stack_.pop_back();
        if (!block_terminated(function)) {
          tir::Op leave;
          leave.kind = tir::OpKind::Branch;
          leave.label_id = exit_label;
          function.add_operation(std::move(leave));
        }
      }
      // A `continue` inside an arm unwinds to the loop, which is further out than
      // this scope; the arm's own block already ran its cleanups on the way.
      (void)enclosing_continue_depth;

      tir::Op exit;
      exit.kind = tir::OpKind::Label;
      exit.label_id = exit_label;
      function.add_operation(std::move(exit));
      deferred_expressions_.pop_back();
      return;
    }
    case Stmt::Kind::Break: {
      const LoopContext& context = loop_stack_.back();
      // The branch leaves every scope the loop body opened, so its borrows end
      // here, before the deferred cleanup releases the owners they point into.
      emit_end_borrows_from(context.borrow_scope_depth, function);
      emit_deferred_from(context.deferred_scope_depth, function);
      tir::Op br;
      br.kind = tir::OpKind::Branch;
      br.location = statement.location();
      br.label_id = context.break_label;
      function.add_operation(std::move(br));
      return;
    }
    case Stmt::Kind::Continue: {
      // `continue` always targets a loop, so an enclosing `switch` is skipped: the
      // loop's own iteration scope is what has to be unwound.
      const LoopContext* target = nullptr;
      for (auto context = loop_stack_.rbegin(); context != loop_stack_.rend();
           ++context) {
        if (!context->is_loop) continue;
        target = &*context;
        break;
      }
      if (target == nullptr) {
        diagnostics_.error(kUnresolvedSymbol, statement.location(),
                           "internal: 'continue' has no enclosing loop");
        return;
      }
      emit_end_borrows_from(target->borrow_scope_depth, function);
      emit_deferred_from(target->deferred_scope_depth, function);
      tir::Op br;
      br.kind = tir::OpKind::Branch;
      br.location = statement.location();
      br.label_id = target->continue_label;
      function.add_operation(std::move(br));
      return;
    }
    case Stmt::Kind::Return: {
      const auto& return_statement = static_cast<const ReturnStmt&>(statement);
      tir::Op op;
      op.kind = tir::OpKind::Return;
      op.location = return_statement.location();
      if (return_statement.has_value() &&
          !return_statement.implicit_promotion_name().empty()) {
        // The binding's storage becomes an allocation the CDMM selector owns, the
        // value moves into it, and the pointer is what leaves the frame. Every
        // record this frame made about the binding is the caller's now: leaving
        // them armed would free the same storage twice, once at this return and
        // once at the caller's release.
        const std::string& promoted = return_statement.implicit_promotion_name();
        const tir::Value slot = lookup_slot(promoted);
        if (!slot.is_valid()) {
          diagnostics_.error(kUnresolvedSymbol, return_statement.location(),
                             "internal: promoted binding '" + promoted +
                                 "' has no TIR slot");
          return;
        }
        for (auto& scope : deferred_expressions_)
          for (DeferredCall& pending : scope)
            if (pending.automatic && pending.owner_slot.is_valid() &&
                pending.owner_slot.id == slot.id)
              pending.active = false;
        if (tir::DestructionObligation* obligation =
                current_function_->pending_obligation_for_owner(slot)) {
          obligation->discharged = true;
          obligation->transferred = true;
        }
        const bool shared = return_statement.implicit_promotion_shared();
        tir::Value bytes = function.allocate_value(Type::int_type());
        tir::Op size_op;
        size_op.kind = tir::OpKind::ConstantInt;
        size_op.location = return_statement.location();
        size_op.result = bytes;
        size_op.integer_value = static_cast<long long>(nirq::type_size(slot.type));
        function.add_operation(std::move(size_op));
        tir::Value allocated = function.allocate_value(
            Type::pointer_type(slot.type),
            shared ? ValueOwnership::Shared : ValueOwnership::Owned);
        tir::Op allocate;
        allocate.kind = tir::OpKind::Call;
        allocate.location = return_statement.location();
        allocate.callee = shared ? "memory.shared_allocate" : "memory.allocate";
        allocate.arguments = {bytes};
        allocate.result = allocated;
        function.add_operation(std::move(allocate));
        tir::Value moved = function.allocate_value(slot.type,
                                                   ValueOwnership::Owned);
        tir::Op load;
        load.kind = tir::OpKind::Load;
        load.location = return_statement.location();
        load.lhs = slot;
        load.result = moved;
        function.add_operation(std::move(load));
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = return_statement.location();
        store.operand = moved;
        store.lhs = allocated;
        store.result = allocated;
        function.add_operation(std::move(store));
        op.operand = allocated;
      } else if (return_statement.has_value()) {
        if (return_statement.value()->kind() == Expr::Kind::Name &&
            return_statement.value()->type().is_task()) {
          const tir::Value returned_slot = lookup_slot(
              static_cast<const NameExpr&>(*return_statement.value()).name());
          if (returned_slot.is_valid()) {
            for (auto& scope : deferred_expressions_) {
              for (auto& pending : scope) {
                if (pending.release_slot_on_exit && pending.active &&
                    pending.owner_slot.is_valid() &&
                    pending.owner_slot.id == returned_slot.id) {
                  pending.active = false;
                }
              }
            }
          }
        }
        TransferContextGuard guard(transfer_context_, tir::TransferKind::Return);
        op.operand = lower_coerced(*return_statement.value(),
                                   function.return_type(), function);
        if (op.operand.is_valid() &&
            (op.operand.ownership == ValueOwnership::Borrowed ||
             op.operand.ownership == ValueOwnership::MutableBorrowed))
          escaping_borrows_.insert(op.operand.id);
      }
      // A return ends every lexical scope. Borrows owned by those scopes must be
      // marked ended before the terminator; only a borrow being returned is
      // deliberately left open for the caller.
      emit_all_end_borrows(function);
      // A returned local of a type with a destructor is handed to the caller, not
      // destroyed here: its bits are the value the caller now owns, and running
      // the destructor before the `ret` would destroy what was just returned.
      int returned_owner_slot = -1;
      if (return_statement.has_value() &&
          return_statement.value()->kind() == Expr::Kind::Name) {
        const tir::Value returned = lookup_slot(
            static_cast<const NameExpr&>(*return_statement.value()).name());
        if (returned.is_valid() &&
            (!destructor_symbol_for(returned.type).empty() ||
             has_nested_destructor(returned.type) ||
             is_interface_object(returned.type)))
          returned_owner_slot = returned.id;
      }
      // A suspension return leaves the machine's hoisted bindings in place for
      // the next step, so this step's cleanups must not fire here.
      if (!return_statement.suspends_machine())
        emit_deferred_from(0, function, returned_owner_slot);
      function.add_operation(std::move(op));
      return;
    }
    case Stmt::Kind::Timeout: {
      const auto& region = static_cast<const TimeoutStmt&>(statement);
      tir::Op enter;
      enter.kind = tir::OpKind::Call;
      enter.callee = "task.__timeout_enter";
      enter.location = region.location();
      enter.arguments.push_back(lower_expression(region.duration(), function));
      enter.result = function.allocate_value(Type::pointer_type(Type::void_type()));
      function.add_operation(std::move(enter));

      push_scope();
      borrow_scopes_.emplace_back();
      deferred_expressions_.emplace_back();

      DeferredCall exit_call;
      exit_call.callee = "task.__timeout_exit";
      exit_call.location = region.location();
      exit_call.result_type = Type::void_type();
      exit_call.arguments.push_back(enter.result);
      deferred_expressions_.back().push_back(std::move(exit_call));

      for (const StmtPtr& child : region.body().statements()) {
        if (block_terminated(function) && child->kind() != Stmt::Kind::Label) {
          emit_unreachable_verification_markers(*child, function);
          continue;
        }
        lower_statement(*child, function);
      }
      if (!block_terminated(function)) {
        emit_end_borrows(function);
        emit_deferred_from(deferred_expressions_.size() - 1, function);
      }
      deferred_expressions_.pop_back();
      borrow_scopes_.pop_back();
      pop_scope();
      return;
    }
    case Stmt::Kind::StreamFor: {
      // The parser expands `await for` inside an async function, and semantic
      // analysis rejects one that survives outside it, so a node that reaches
      // lowering means the pipeline skipped that diagnostic.
      diagnostics_.error(kUnresolvedSymbol, statement.location(),
                         "internal: 'await for' reached TIR lowering unexpanded");
      return;
    }
    case Stmt::Kind::TaskScope: {
      const auto& scope = static_cast<const TaskScopeStmt&>(statement);
      tir::Op enter;
      enter.kind = tir::OpKind::Call;
      enter.callee = "task.__scope_enter";
      enter.location = scope.location();
      enter.result = function.allocate_value(Type::pointer_type(Type::void_type()));
      function.add_operation(enter);

      push_scope();
      borrow_scopes_.emplace_back();
      deferred_expressions_.emplace_back();

      DeferredCall exit_call;
      exit_call.callee = "task.__scope_exit";
      exit_call.location = scope.location();
      exit_call.result_type = Type::void_type();
      exit_call.arguments.push_back(enter.result);
      deferred_expressions_.back().push_back(std::move(exit_call));

      for (const StmtPtr& child : scope.body().statements()) {
        if (block_terminated(function) && child->kind() != Stmt::Kind::Label) {
          emit_unreachable_verification_markers(*child, function);
          continue;
        }
        lower_statement(*child, function);
      }
      if (!block_terminated(function)) {
        emit_end_borrows(function);
        emit_deferred_from(deferred_expressions_.size() - 1, function);
      }
      deferred_expressions_.pop_back();
      borrow_scopes_.pop_back();
      pop_scope();
      return;
    }
    case Stmt::Kind::DeferredCleanup: {
      const auto& deferred = static_cast<const DeferredCleanupStmt&>(statement);
      const auto& call = static_cast<const CallExpr&>(deferred.expression());
      DeferredCall lowered;
      lowered.callee = call.has_resolved_symbol() ? call.resolved_symbol() : call.callee();
      lowered.location = call.location();
      lowered.result_type = call.type();
      lowered.arguments.reserve(call.arguments().size());
      lowered.move_arguments_on_exit.reserve(call.arguments().size());
      for (const ExprPtr& argument : call.arguments()) {
        const bool transfers = argument->transfers_ownership();
        if (argument->kind() == Expr::Kind::Name) {
          const tir::Value slot = lookup_slot(
              static_cast<const NameExpr&>(*argument).name());
          if (slot.is_valid()) {
            // An explicit defer in the owner's own lexical scope runs exactly
            // when that scope's automatic cleanup would run, so it supersedes
            // it. A defer outside any branch or loop is unconditional and may
            // also supersede an outer scope's declaration cleanup. A defer in
            // a conditional scope keeps outer automatic fallbacks; it still
            // clears the slot when it does run.
            auto suppress_matching = [&](std::vector<DeferredCall>& scope) {
              for (auto& pending : scope) {
                if (pending.automatic && pending.active &&
                    pending.owner_slot.is_valid() &&
                    pending.owner_slot.id == slot.id &&
                    (pending.callee == lowered.callee || transfers)) {
                  lowered.owner_slot = slot;
                  lowered.clear_owner_slot_after_call = true;
                  pending.active = false;
                }
              }
            };
            suppress_matching(deferred_expressions_.back());
            if (conditional_depth_ == 0)
              for (auto& scope : deferred_expressions_) suppress_matching(scope);
            // The defer itself is the destruction of this owner. Without this,
            // a superseded automatic cleanup leaves a resolved obligation behind.
            if (lowered.owner_slot.is_valid() && current_function_ != nullptr)
              if (tir::DestructionObligation* obligation =
                      current_function_->pending_obligation_for_owner(
                          lowered.owner_slot))
                obligation->discharged = true;
            if (!lowered.owner_slot.is_valid()) {
              for (auto& scope : deferred_expressions_)
                for (auto& pending : scope)
                  if (pending.automatic && pending.active &&
                      pending.owner_slot.is_valid() &&
                      pending.owner_slot.id == slot.id &&
                      (pending.callee == lowered.callee || transfers)) {
                    lowered.owner_slot = slot;
                    lowered.clear_owner_slot_after_call = true;
                  }
            }
          }
        }
        const bool saved_deferred = lowering_deferred_argument_;
        lowering_deferred_argument_ = true;
        lowered.arguments.push_back(lower_expression(*argument, function));
        lowering_deferred_argument_ = saved_deferred;
        lowered.move_arguments_on_exit.push_back(transfers);
      }
      deferred_expressions_.back().push_back(std::move(lowered));
      return;
    }
    case Stmt::Kind::DoWhile: {
      const auto& loop = static_cast<const DoWhileStmt&>(statement);
      const int body_label = function.allocate_label();
      const int condition_label = function.allocate_label();
      const int exit_label = function.allocate_label();

      // The body is entered before the condition is read. `continue` belongs to
      // the condition, since that is where the next iteration is decided, and
      // `break` leaves through the exit block like any other loop.
      loop_stack_.push_back(
          LoopContext{exit_label, condition_label, deferred_expressions_.size(),
                      borrow_scopes_.size()});

      tir::Op branch_to_body;
      branch_to_body.kind = tir::OpKind::Branch;
      branch_to_body.label_id = body_label;
      function.add_operation(std::move(branch_to_body));

      tir::Op body_block;
      body_block.kind = tir::OpKind::Label;
      body_block.label_id = body_label;
      function.add_operation(std::move(body_block));
      {
        ConditionalRegion body_region(conditional_depth_);
        lower_block(loop.body(), function);
      }
      if (!block_terminated(function)) {
        tir::Op branch_to_condition;
        branch_to_condition.kind = tir::OpKind::Branch;
        branch_to_condition.label_id = condition_label;
        function.add_operation(std::move(branch_to_condition));
      }

      tir::Op condition_block;
      condition_block.kind = tir::OpKind::Label;
      condition_block.label_id = condition_label;
      function.add_operation(std::move(condition_block));
      tir::Value condition;
      {
        ConditionalRegion condition_region(conditional_depth_);
        condition = lower_expression(loop.condition(), function);
      }
      tir::Op branch_on_condition;
      branch_on_condition.kind = tir::OpKind::BranchCond;
      branch_on_condition.location = loop.location();
      branch_on_condition.operand = condition;
      branch_on_condition.true_label = body_label;
      branch_on_condition.false_label = exit_label;
      function.add_operation(std::move(branch_on_condition));

      tir::Op exit_block;
      exit_block.kind = tir::OpKind::Label;
      exit_block.label_id = exit_label;
      function.add_operation(std::move(exit_block));

      loop_stack_.pop_back();
      return;
    }
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      const auto found = function_labels_.find(label.name());
      if (found == function_labels_.end()) {
        diagnostics_.error(kUnresolvedSymbol, label.location(),
                           "internal: label '" + label.name() + "' has no TIR block");
        return;
      }
      tir::Op label_block;
      label_block.kind = tir::OpKind::Label;
      label_block.location = label.location();
      label_block.label_id = found->second;
      function.add_operation(std::move(label_block));
      if (label.body()) lower_statement(*label.body(), function);
      return;
    }
    case Stmt::Kind::Goto: {
      const auto& jump = static_cast<const GotoStmt&>(statement);
      const auto found = function_labels_.find(jump.label());
      if (found == function_labels_.end()) {
        diagnostics_.error(kUnresolvedSymbol, jump.location(),
                           "internal: goto target '" + jump.label() +
                               "' has no TIR block");
        return;
      }
      tir::Op branch;
      branch.kind = tir::OpKind::Branch;
      branch.location = jump.location();
      branch.label_id = found->second;
      function.add_operation(std::move(branch));
      return;
    }
    case Stmt::Kind::Verify:
      lower_verify_statement(static_cast<const VerifyStmt&>(statement),
                             function);
      return;
    case Stmt::Kind::Expression: {
      const auto& expression_statement = static_cast<const ExprStmt&>(statement);
      const tir::Value value = lower_expression(expression_statement.expr(), function);
      discard_temporary(expression_statement.expr(), value,
                        expression_statement.location(), function);
      return;
    }
  }
}

void TirBuilder::collect_function_labels(const Stmt& statement,
                                        tir::Function& function) {
  switch (statement.kind()) {
    case Stmt::Kind::Verify:
      // Verification clauses never introduce labels or evaluate conditions.
      return;
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      function_labels_.emplace(label.name(), function.allocate_label());
      if (label.body()) collect_function_labels(*label.body(), function);
      return;
    }
    case Stmt::Kind::Block: {
      const auto& block = static_cast<const BlockStmt&>(statement);
      for (const StmtPtr& child : block.statements())
        collect_function_labels(*child, function);
      return;
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(statement);
      collect_function_labels(branch.then_branch(), function);
      if (branch.else_branch()) collect_function_labels(*branch.else_branch(), function);
      return;
    }
    case Stmt::Kind::While:
      collect_function_labels(static_cast<const WhileStmt&>(statement).body(),
                              function);
      return;
    case Stmt::Kind::DoWhile:
      collect_function_labels(static_cast<const DoWhileStmt&>(statement).body(),
                              function);
      return;
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(statement);
      if (loop.has_initializer()) collect_function_labels(*loop.initializer(), function);
      if (loop.has_step()) collect_function_labels(*loop.step(), function);
      collect_function_labels(loop.body(), function);
      return;
    }
    case Stmt::Kind::ForIn:
      collect_function_labels(static_cast<const ForInStmt&>(statement).body(), function);
      return;
    case Stmt::Kind::TaskScope:
      collect_function_labels(static_cast<const TaskScopeStmt&>(statement).body(), function);
      return;
    case Stmt::Kind::Timeout:
      collect_function_labels(static_cast<const TimeoutStmt&>(statement).body(), function);
      return;
      return;
    case Stmt::Kind::Switch: {
      const auto& selector = static_cast<const SwitchStmt&>(statement);
      for (const SwitchCase& arm : selector.cases()) {
        if (arm.body) collect_function_labels(*arm.body, function);
      }
      return;
    }
    case Stmt::Kind::Match: {
      const auto& selector = static_cast<const MatchStmt&>(statement);
      for (const MatchStmtArm& arm : selector.arms()) {
        if (arm.body) collect_function_labels(*arm.body, function);
      }
      return;
    }
    default:
      return;
  }
}

// Reads one of the four things a `Result` answers. The box is already a value, so
// this works the same whether the program named it through a binding or wrote the
// producing call directly in front of the dot. `unwrap` and `unwrap_err` abort
// through the panic path when the half they want is not the live one.
namespace {
// The tag a canonical `Result` gives a variant. The enum is source-declared, so
// the tags come from its declarations rather than a fixed layout.
int result_variant_tag(const Type& result_type, const char* name,
                       int fallback) {
  for (const AdtVariant& variant : result_type.adt_variants())
    if (variant.name == name) return variant.tag;
  return fallback;
}
}  // namespace

tir::Value TirBuilder::lower_result_operation(const CallExpr& call,
                                              const tir::Value& box,
                                              tir::Function& function) {
  // A binding spells the operation as `name.member`; a call result spells it as
  // the member alone, because the value is in front of the dot.
  const std::string& callee = call.callee();
  const std::size_t dot = callee.rfind('.');
  const std::string member =
      dot == std::string::npos ? callee : callee.substr(dot + 1);
  const Type boxed = box.type;
  const int ok_tag = result_variant_tag(boxed, "Ok", 0);
  const int err_tag = result_variant_tag(boxed, "Err", 1);

  // The tag is the enum's own discriminator, read with the same operation a
  // `match` uses, so `is_ok` and a pattern agree about what the value is.
  const tir::Value observed = function.allocate_value(Type::i32_type());
  tir::Op tag_op;
  tag_op.kind = tir::OpKind::AdtTag;
  tag_op.location = call.location();
  tag_op.operand = box;
  tag_op.result = observed;
  function.add_operation(std::move(tag_op));

  auto compare_tag = [&](int tag) {
    tir::Value expected = function.allocate_value(Type::i32_type());
    tir::Op constant;
    constant.kind = tir::OpKind::ConstantInt;
    constant.location = call.location();
    constant.integer_value = tag;
    constant.result = expected;
    function.add_operation(std::move(constant));
    tir::Value result = function.allocate_value(Type::bool_type());
    tir::Op compare;
    compare.kind = tir::OpKind::Binary;
    compare.location = call.location();
    compare.binary_op = tir::BinaryOp::Equal;
    compare.lhs = observed;
    compare.rhs = expected;
    compare.result = result;
    function.add_operation(std::move(compare));
    return result;
  };

  if (member == "is_ok") return compare_tag(ok_tag);
  if (member == "is_err") return compare_tag(err_tag);

  const bool wants_ok = member == "unwrap";
  const int wanted_tag = wants_ok ? ok_tag : err_tag;
  const Type payload_type =
      wants_ok ? boxed.result_value_type() : boxed.result_error_type();
  const tir::Value matches = compare_tag(wanted_tag);
  const int payload_label = function.allocate_label();
  const int abort_label = function.allocate_label();
  tir::Op branch;
  branch.kind = tir::OpKind::BranchCond;
  branch.location = call.location();
  branch.operand = matches;
  branch.true_label = payload_label;
  branch.false_label = abort_label;
  function.add_operation(std::move(branch));

  tir::Op abort;
  abort.kind = tir::OpKind::Label;
  abort.label_id = abort_label;
  function.add_operation(std::move(abort));
  tir::Op report;
  report.kind = tir::OpKind::Call;
  report.location = call.location();
  report.callee = "panic";
  report.arguments = {constant_text(function, call.location(),
                                    wants_ok ? "unwrap on an Err value"
                                             : "unwrap_err on an Ok value")};
  function.add_operation(std::move(report));
  tir::Op unreachable;
  unreachable.kind = tir::OpKind::Unreachable;
  unreachable.location = call.location();
  function.add_operation(std::move(unreachable));

  tir::Op present;
  present.kind = tir::OpKind::Label;
  present.label_id = payload_label;
  function.add_operation(std::move(present));

  tir::Value payload = function.allocate_value(payload_type);
  tir::Op project;
  project.kind = tir::OpKind::AdtProject;
  project.location = call.location();
  project.operand = box;
  project.integer_value = wanted_tag;
  project.field_index = 0;
  project.result = payload;
  function.add_operation(std::move(project));
  return payload;
}

tir::Value TirBuilder::lower_adt_method_call(const CallExpr& call,
                                             tir::Function& function) {
  if (!call.receiver()) return tir::Value{};
  const tir::Value box = lower_expression(*call.receiver(), function);
  if (!box.is_valid() || !box.type.is_adt()) return tir::Value{};
  const std::string& method = call.adt_builtin_method();

  if ((method == "unwrap" || method == "unwrap_err" || method == "unwrap_or") &&
      contains_owned_array(box.type)) {
    consume_adt_slot(*call.receiver(), call.location(), function);
  }

  auto resolve_variant_tag = [&](const char* primary,
                                 const char* secondary) -> int {
    for (const AdtVariant& v : box.type.adt_variants())
      if (v.name == primary) return v.tag;
    if (secondary != nullptr) {
      for (const AdtVariant& v : box.type.adt_variants())
        if (v.name == secondary) return v.tag;
    }
    return 0;
  };

  auto emit_value_release = [&](const Type& value_type, const tir::Value& val) {
    std::string rel;
    if (value_type.is_owned_string()) rel = "file.free_text";
    else if (value_type.is_dynamic_array()) rel = "nrq_array_free";
    else if (value_type.is_owned_array()) rel = "array.owned_release";
    else if (value_type.is_soa()) rel = "soa.owned_release";
    else if (value_type.is_shared_pointer()) rel = "memory.shared_release";
    else if (value_type.is_owned_pointer()) {
      rel = value_type.is_resource_pointer()
                ? cleanup_for_resource_domain(value_type.resource_domain())
                : "memory.deallocate";
    } else if (value_type.is_adt() || contains_owned_array(value_type) ||
               value_type.is_struct() || value_type.is_tuple() ||
               value_type.is_array()) {
      rel = "aggregate.owned_drop";
    }
    if (!rel.empty()) {
      tir::Op r;
      r.kind = tir::OpKind::Call;
      r.location = call.location();
      r.callee = rel;
      r.arguments = {val};
      function.add_operation(std::move(r));
    }
  };

  tir::Value tag = function.allocate_value(Type::i32_type());
  tir::Op tag_op;
  tag_op.kind = tir::OpKind::AdtTag;
  tag_op.location = call.location();
  tag_op.operand = box;
  tag_op.result = tag;
  function.add_operation(std::move(tag_op));

  auto compare_tag = [&](int target_tag) -> tir::Value {
    tir::Value expected = function.allocate_value(Type::i32_type());
    tir::Op c;
    c.kind = tir::OpKind::ConstantInt;
    c.location = call.location();
    c.integer_value = target_tag;
    c.result = expected;
    function.add_operation(std::move(c));

    tir::Value eq = function.allocate_value(Type::bool_type());
    tir::Op cmp;
    cmp.kind = tir::OpKind::Binary;
    cmp.location = call.location();
    cmp.binary_op = tir::BinaryOp::Equal;
    cmp.lhs = tag;
    cmp.rhs = expected;
    cmp.result = eq;
    function.add_operation(std::move(cmp));
    return eq;
  };

  if (method == "is_some" || method == "is_ok" ||
      method == "is_none" || method == "is_err") {
    const int want_tag =
        (method == "is_some" || method == "is_ok")
            ? resolve_variant_tag("Some", "Ok")
            : resolve_variant_tag("None", "Err");
    const tir::Value cond = compare_tag(want_tag);
    if (call.receiver()->kind() != Expr::Kind::Name &&
        contains_owned_array(box.type)) {
      emit_value_release(box.type, box);
    }
    return cond;
  }

  const Type res_type = call.type();
  ValueOwnership proj_own = ValueOwnership::Trivial;
  if (res_type.is_owned_pointer() || res_type.is_owned_array() ||
      res_type.is_owned_string() || res_type.is_dynamic_array() ||
      res_type.is_soa() || contains_owned_array(res_type)) {
    proj_own = ValueOwnership::Owned;
  } else if (res_type.is_shared_pointer()) {
    proj_own = ValueOwnership::Shared;
  }

  if (method == "unwrap_or") {
    const int some_tag = resolve_variant_tag("Some", "Ok");
    tir::Value fallback_val;
    if (!call.arguments().empty()) {
      TransferContextGuard guard(transfer_context_, tir::TransferKind::Argument);
      fallback_val = lower_expression(*call.arguments()[0], function);
      if (call.arguments()[0]->transfers_ownership() &&
          call.arguments()[0]->kind() == Expr::Kind::Name) {
        const tir::Value fb_slot = lookup_slot(
            static_cast<const NameExpr&>(*call.arguments()[0]).name());
        if (fb_slot.is_valid() && conditional_depth_ == 0) {
          suppress_automatic_cleanup(fb_slot);
        }
      }
    } else {
      fallback_val = zero_value(function, call.location(), res_type);
    }

    tir::Value res_slot = function.allocate_value(res_type);
    tir::Op alloca;
    alloca.kind = tir::OpKind::Alloca;
    alloca.location = call.location();
    alloca.slot_name = "$adt_unwrap_or";
    alloca.result = res_slot;
    function.add_operation(std::move(alloca));

    const int some_label = function.allocate_label();
    const int none_label = function.allocate_label();
    const int merge_label = function.allocate_label();

    const tir::Value is_some = compare_tag(some_tag);
    tir::Op br;
    br.kind = tir::OpKind::BranchCond;
    br.location = call.location();
    br.operand = is_some;
    br.true_label = some_label;
    br.false_label = none_label;
    function.add_operation(std::move(br));

    tir::Op s_lbl;
    s_lbl.kind = tir::OpKind::Label;
    s_lbl.label_id = some_label;
    function.add_operation(std::move(s_lbl));
    {
      tir::Value projected = function.allocate_value(res_type, proj_own);
      tir::Op proj;
      proj.kind = tir::OpKind::AdtProject;
      proj.location = call.location();
      proj.operand = box;
      proj.integer_value = some_tag;
      proj.field_index = 0;
      proj.result = projected;
      function.add_operation(std::move(proj));

      tir::Op st;
      st.kind = tir::OpKind::Store;
      st.location = call.location();
      st.lhs = res_slot;
      st.operand = projected;
      st.result = res_slot;
      function.add_operation(std::move(st));

      if (proj_own != ValueOwnership::Trivial && fallback_val.is_valid()) {
        emit_value_release(res_type, fallback_val);
      }

      tir::Op j;
      j.kind = tir::OpKind::Branch;
      j.label_id = merge_label;
      function.add_operation(std::move(j));
    }

    tir::Op n_lbl;
    n_lbl.kind = tir::OpKind::Label;
    n_lbl.label_id = none_label;
    function.add_operation(std::move(n_lbl));
    {
      if (contains_owned_array(box.type)) {
        emit_value_release(box.type, box);
      }
      tir::Op st;
      st.kind = tir::OpKind::Store;
      st.location = call.location();
      st.lhs = res_slot;
      st.operand = fallback_val;
      st.result = res_slot;
      function.add_operation(std::move(st));

      tir::Op j;
      j.kind = tir::OpKind::Branch;
      j.label_id = merge_label;
      function.add_operation(std::move(j));
    }

    tir::Op m_lbl;
    m_lbl.kind = tir::OpKind::Label;
    m_lbl.label_id = merge_label;
    function.add_operation(std::move(m_lbl));
    tir::Value out = function.allocate_value(res_type, proj_own);
    tir::Op ld;
    ld.kind = tir::OpKind::Load;
    ld.location = call.location();
    ld.lhs = res_slot;
    ld.result = out;
    function.add_operation(std::move(ld));
    return out;
  }

  const bool wants_err = (method == "unwrap_err");
  const int want_tag = wants_err ? resolve_variant_tag("Err", "None")
                                 : resolve_variant_tag("Some", "Ok");
  const int present_label = function.allocate_label();
  const int abort_label = function.allocate_label();
  const tir::Value cond = compare_tag(want_tag);
  tir::Op branch;
  branch.kind = tir::OpKind::BranchCond;
  branch.location = call.location();
  branch.operand = cond;
  branch.true_label = present_label;
  branch.false_label = abort_label;
  function.add_operation(std::move(branch));

  tir::Op abort;
  abort.kind = tir::OpKind::Label;
  abort.label_id = abort_label;
  function.add_operation(std::move(abort));
  tir::Op report;
  report.kind = tir::OpKind::Call;
  report.location = call.location();
  report.callee = "panic";
  report.arguments = {constant_text(
      function, call.location(),
      wants_err ? "unwrap_err on a valid value" : "unwrap on an empty or error value")};
  function.add_operation(std::move(report));
  tir::Op unreachable;
  unreachable.kind = tir::OpKind::Unreachable;
  unreachable.location = call.location();
  function.add_operation(std::move(unreachable));

  tir::Op present;
  present.kind = tir::OpKind::Label;
  present.label_id = present_label;
  function.add_operation(std::move(present));
  tir::Value projected = function.allocate_value(res_type, proj_own);
  tir::Op proj;
  proj.kind = tir::OpKind::AdtProject;
  proj.location = call.location();
  proj.operand = box;
  proj.integer_value = want_tag;
  proj.field_index = 0;
  proj.result = projected;
  function.add_operation(std::move(proj));
  return projected;
}

// Route an error value to the arm that names its variant. The caller has already
// branched to the dispatch point and stored the error in `error_slot`; this emits
// the discriminator chain and every arm body, each of which leaves control.
void TirBuilder::lower_attempt_routing(const AttemptExpr& attempt, tir::Value error_slot,
                                       tir::Value result_slot, int merge_label,
                                       tir::Function& function) {
  const bool variants_known =
      attempt.error_type().is_adt() || attempt.error_type().is_enum();
  // A plain enum is its own integer value, so its variants are compared as constants
  // of that enum type rather than through a discriminator read.
  const Type compare_type =
      attempt.error_type().is_enum() ? attempt.error_type() : Type::i32_type();

  std::vector<int> arm_labels;
  arm_labels.reserve(attempt.arms().size());
  int default_label = -1;
  for (std::size_t index = 0; index < attempt.arms().size(); ++index) {
    const int label = function.allocate_label();
    arm_labels.push_back(label);
    if (attempt.arms()[index].is_default) default_label = label;
  }

  if (variants_known) {
    // An ADT error carries its variants in a discriminator; a payload-free enum *is*
    // its variant, so the value itself is what the arms compare against.
    tir::Value error_tag = error_slot;
    if (attempt.error_type().is_adt()) {
      error_tag = function.allocate_value(Type::i32_type());
      tir::Op read_tag;
      read_tag.kind = tir::OpKind::AdtTag;
      read_tag.location = attempt.location();
      read_tag.operand = load_value(function, attempt.location(), error_slot);
      read_tag.result = error_tag;
      function.add_operation(std::move(read_tag));
    } else {
      error_tag = load_value(function, attempt.location(), error_slot);
    }

    for (std::size_t index = 0; index < attempt.arms().size(); ++index) {
      const AttemptArm& arm = attempt.arms()[index];
      if (arm.is_default || arm.resolved_tags.empty()) continue;
      // One branch per tag a variant is routed by: `error_type A OR B` sends both
      // discriminators to the same arm without building a boolean first.
      for (const int resolved : arm.resolved_tags) {
        tir::Value constant = function.allocate_value(compare_type);
        tir::Op constant_op;
        constant_op.kind = tir::OpKind::ConstantInt;
        constant_op.location = arm.location;
        constant_op.integer_value = resolved;
        constant_op.result = constant;
        function.add_operation(std::move(constant_op));

        tir::Value equal = function.allocate_value(Type::bool_type());
        tir::Op compare;
        compare.kind = tir::OpKind::Binary;
        compare.binary_op = tir::BinaryOp::Equal;
        compare.location = arm.location;
        compare.lhs = error_tag;
        compare.rhs = constant;
        compare.result = equal;
        function.add_operation(std::move(compare));

        const int next_check = function.allocate_label();
        tir::Op choose_arm;
        choose_arm.kind = tir::OpKind::BranchCond;
        choose_arm.location = arm.location;
        choose_arm.operand = equal;
        choose_arm.true_label = arm_labels[index];
        choose_arm.false_label = next_check;
        function.add_operation(std::move(choose_arm));

        tir::Op next_start;
        next_start.kind = tir::OpKind::Label;
        next_start.label_id = next_check;
        function.add_operation(std::move(next_start));
      }
    }
  }
  {
    tir::Op remainder;
    if (default_label >= 0) {
      remainder.kind = tir::OpKind::Branch;
      remainder.label_id = default_label;
    } else {
      // Exhaustiveness was checked, so no error tag reaches this point. Marking it
      // unreachable keeps the block well formed instead of falling into a merge with
      // an uninitialized result.
      remainder.kind = tir::OpKind::Unreachable;
    }
    remainder.location = attempt.location();
    function.add_operation(std::move(remainder));
  }

  for (std::size_t index = 0; index < attempt.arms().size(); ++index) {
    const AttemptArm& arm = attempt.arms()[index];
    tir::Op arm_start;
    arm_start.kind = tir::OpKind::Label;
    arm_start.label_id = arm_labels[index];
    function.add_operation(std::move(arm_start));
    if (!arm.body) {
      tir::Op leave;
      leave.kind = tir::OpKind::Branch;
      leave.location = arm.location;
      leave.label_id = merge_label;
      function.add_operation(std::move(leave));
      continue;
    }
    attempt_stack_.push_back(AttemptContext{result_slot, merge_label});
    push_scope();
    borrow_scopes_.emplace_back();
    deferred_expressions_.emplace_back();
    scopes_.back().emplace("error", error_slot);
    lower_statement(*arm.body, function);
    if (!block_terminated(function)) {
      tir::Op leave;
      leave.kind = tir::OpKind::Branch;
      leave.location = arm.location;
      leave.label_id = merge_label;
      function.add_operation(std::move(leave));
    }
    deferred_expressions_.pop_back();
    borrow_scopes_.pop_back();
    pop_scope();
    attempt_stack_.pop_back();
  }
}

// `attempt <expr>` with no handler: unwrap on success, bubble on failure. The error
// is stored into the enclosing group's slot and control jumps to its dispatch point,
// so the group's handler sees exactly the value this operation produced.
tir::Value TirBuilder::lower_attempt_bubble(const AttemptExpr& attempt,
                                            tir::Function& function) {
  const Type value_type = attempt.type();
  tir::Value subject = lower_expression(attempt.subject(), function);
  if (!subject.is_valid()) return tir::Value{};
  if (attempt.subject().type().is_adt() &&
      contains_owned_array(attempt.subject().type())) {
    consume_adt_slot(attempt.subject(), attempt.location(), function);
  }

  tir::Value slot = function.allocate_value(value_type);
  tir::Op alloca;
  alloca.kind = tir::OpKind::Alloca;
  alloca.location = attempt.location();
  alloca.slot_name = "__attempt_value";
  alloca.result = slot;
  function.add_operation(std::move(alloca));

  const int ok_label = function.allocate_label();
  const int err_label = function.allocate_label();
  const int merge_label = function.allocate_label();

  tir::Value tag = function.allocate_value(Type::i32_type());
  tir::Op read_tag;
  read_tag.kind = tir::OpKind::AdtTag;
  read_tag.location = attempt.location();
  read_tag.operand = subject;
  read_tag.result = tag;
  function.add_operation(std::move(read_tag));

  tir::Value ok_tag_value = function.allocate_value(Type::i32_type());
  tir::Op ok_constant;
  ok_constant.kind = tir::OpKind::ConstantInt;
  ok_constant.location = attempt.location();
  ok_constant.integer_value = attempt.ok_tag();
  ok_constant.result = ok_tag_value;
  function.add_operation(std::move(ok_constant));

  tir::Value is_ok = function.allocate_value(Type::bool_type());
  tir::Op compare_ok;
  compare_ok.kind = tir::OpKind::Binary;
  compare_ok.binary_op = tir::BinaryOp::Equal;
  compare_ok.location = attempt.location();
  compare_ok.lhs = tag;
  compare_ok.rhs = ok_tag_value;
  compare_ok.result = is_ok;
  function.add_operation(std::move(compare_ok));

  tir::Op choose;
  choose.kind = tir::OpKind::BranchCond;
  choose.location = attempt.location();
  choose.operand = is_ok;
  choose.true_label = ok_label;
  choose.false_label = err_label;
  function.add_operation(std::move(choose));

  tir::Op ok_start;
  ok_start.kind = tir::OpKind::Label;
  ok_start.label_id = ok_label;
  function.add_operation(std::move(ok_start));
  {
    tir::Value payload = function.allocate_value(value_type);
    tir::Op project;
    project.kind = tir::OpKind::AdtProject;
    project.location = attempt.location();
    project.operand = subject;
    project.integer_value = attempt.ok_tag();
    project.field_index = 0;
    project.result = payload;
    function.add_operation(std::move(project));

    tir::Op store;
    store.kind = tir::OpKind::Store;
    store.location = attempt.location();
    store.lhs = slot;
    store.operand = payload;
    store.result = slot;
    function.add_operation(std::move(store));

    tir::Op leave;
    leave.kind = tir::OpKind::Branch;
    leave.location = attempt.location();
    leave.label_id = merge_label;
    function.add_operation(std::move(leave));
  }

  tir::Op err_start;
  err_start.kind = tir::OpKind::Label;
  err_start.label_id = err_label;
  function.add_operation(std::move(err_start));
  if (!error_routes_.empty()) {
    const ErrorRoute route = error_routes_.back();
    int err_tag = -1;
    for (const AdtVariant& variant : attempt.subject().type().adt_variants()) {
      if (variant.name == "Err") err_tag = variant.tag;
    }
    if (err_tag >= 0) {
      tir::Value error_value = function.allocate_value(attempt.error_type());
      tir::Op project_error;
      project_error.kind = tir::OpKind::AdtProject;
      project_error.location = attempt.location();
      project_error.operand = subject;
      project_error.integer_value = err_tag;
      project_error.field_index = 0;
      project_error.result = error_value;
      function.add_operation(std::move(project_error));

      tir::Op error_store;
      error_store.kind = tir::OpKind::Store;
      error_store.location = attempt.location();
      error_store.lhs = route.error_slot;
      error_store.operand = error_value;
      error_store.result = route.error_slot;
      function.add_operation(std::move(error_store));
    }
    // The drop walk: everything this block owns and has initialized so far is
    // released here, before control leaves for the handler. Nirqoba has no stack
    // unwinding, so this is what makes an early failure cost exactly the locals it
    // abandoned and nothing else. The error slot is already stored, so releasing the
    // block's own values cannot disturb the error being carried out.
    emit_deferred_from(route.deferred_depth, function);
    tir::Op bubble;
    bubble.kind = tir::OpKind::Branch;
    bubble.location = attempt.location();
    bubble.label_id = route.dispatch_label;
    function.add_operation(std::move(bubble));
  }

  tir::Op merge;
  merge.kind = tir::OpKind::Label;
  merge.label_id = merge_label;
  function.add_operation(std::move(merge));
  return load_value(function, attempt.location(), slot);
}

// `attempt { ... } fetch_error { ... }`. Every `attempt <expr>` in the body lands on
// the dispatch point with its error already stored; the arms recover through
// `resolve` or `fallback`, both of which write the one result slot.
tir::Value TirBuilder::lower_attempt_grouped(const AttemptExpr& attempt,
                                             tir::Function& function) {
  const Type result_type = attempt.type();
  const bool has_value = result_type.is_valid() && !result_type.is_void();

  tir::Value result_slot;
  if (has_value) {
    result_slot = function.allocate_value(result_type);
    tir::Op alloca;
    alloca.kind = tir::OpKind::Alloca;
    alloca.location = attempt.location();
    alloca.slot_name = "__attempt_result";
    alloca.result = result_slot;
    function.add_operation(std::move(alloca));
  }

  // A group with no fallible operation of its own has nothing to route: it is only
  // a scope that produces its `resolve` value.
  const bool routes_errors = attempt.error_type().is_valid();
  tir::Value error_slot;
  int dispatch_label = -1;
  if (routes_errors) {
    error_slot = function.allocate_value(attempt.error_type());
    tir::Op error_alloca;
    error_alloca.kind = tir::OpKind::Alloca;
    error_alloca.location = attempt.location();
    error_alloca.slot_name = "error";
    error_alloca.result = error_slot;
    function.add_operation(std::move(error_alloca));
    dispatch_label = function.allocate_label();
  }

  const int merge_label = function.allocate_label();

  if (routes_errors)
    error_routes_.push_back(
        ErrorRoute{error_slot, dispatch_label, deferred_expressions_.size()});
  attempt_stack_.push_back(AttemptContext{result_slot, merge_label});
  lower_block(attempt.body(), function);
  if (!block_terminated(function)) {
    tir::Op leave;
    leave.kind = tir::OpKind::Branch;
    leave.location = attempt.location();
    leave.label_id = merge_label;
    function.add_operation(std::move(leave));
  }
  attempt_stack_.pop_back();
  if (routes_errors) error_routes_.pop_back();

  if (routes_errors) {
    tir::Op dispatch;
    dispatch.kind = tir::OpKind::Label;
    dispatch.label_id = dispatch_label;
    function.add_operation(std::move(dispatch));
    lower_attempt_routing(attempt, error_slot, result_slot, merge_label, function);
  }

  tir::Op merge;
  merge.kind = tir::OpKind::Label;
  merge.label_id = merge_label;
  function.add_operation(std::move(merge));
  if (!has_value) return tir::Value{};
  return load_value(function, attempt.location(), result_slot);
}

// `attempt <expr> fetch_error { ... }`: one Result resolved where it is written.
tir::Value TirBuilder::load_pattern_subject(const Expr& subject_expr,
                                            Type& subject_type,
                                            tir::Function& function) {
  tir::Value subject = lower_expression(subject_expr, function);
  if (subject_expr.type().is_valid() &&
      subject_expr.type().is_readonly_reference()) {
    const Type pointee = subject_expr.type().element_type();
    // `readonly T&` lowers to a pointer to the referred storage. Load through
    // a zero-offset GEP, the same shape `*ref` uses.
    tir::Value zero = function.allocate_value(Type::u64_type());
    tir::Op zero_op;
    zero_op.kind = tir::OpKind::ConstantInt;
    zero_op.location = subject_expr.location();
    zero_op.integer_value = 0;
    zero_op.result = zero;
    function.add_operation(std::move(zero_op));
    tir::Value elem_ptr = function.allocate_value(pointee);
    tir::Op gep;
    gep.kind = tir::OpKind::GetElementPtr;
    gep.location = subject_expr.location();
    gep.lhs = subject;
    gep.operand = zero;
    gep.field_index = -1;
    gep.result = elem_ptr;
    function.add_operation(std::move(gep));
    tir::Value loaded = function.allocate_value(pointee);
    tir::Op load;
    load.kind = tir::OpKind::Load;
    load.location = subject_expr.location();
    load.lhs = elem_ptr;
    load.result = loaded;
    function.add_operation(std::move(load));
    subject = loaded;
    subject_type = pointee;
  }
  return subject;
}

tir::Value TirBuilder::lower_match(const MatchExpr& match,
                                   tir::Function& function) {
  const bool reference_subject =
      match.subject().type().is_valid() &&
      match.subject().type().is_readonly_reference();
  Type subject_type = match.subject().type();
  const tir::Value subject =
      load_pattern_subject(match.subject(), subject_type, function);
  const bool adt_subject = subject_type.is_adt();
  const bool consuming = match.consumes_adt_subject();

  // A consumed subject is moved out of its binding here: its payload belongs to
  // the arm that binds it, and the binding it came from must not free it too.
  if (adt_subject && consuming) {
    consume_adt_slot(match.subject(), match.location(), function);
  }

  tir::Value subject_tag;
  if (adt_subject) {
    subject_tag = function.allocate_value(Type::i32_type());
    tir::Op tag_op;
    tag_op.kind = tir::OpKind::AdtTag;
    tag_op.location = match.subject().location();
    tag_op.operand = subject;
    tag_op.result = subject_tag;
    function.add_operation(std::move(tag_op));
  }

  // One slot is the merge point: exactly one arm writes it, and the expression's
  // value is what was written. No path reaches the merge without having produced
  // a value, because the checker proved the patterns complete.
  const Type result_type =
      match.type().is_valid() ? match.type() : Type::error();
  // A match whose arms produce nothing (`match x { ... => print(...) }`) has no
  // result storage and behaves like a statement-form match with expression arms.
  const bool has_result = !result_type.is_void();
  tir::Value result_slot;
  if (has_result) {
    result_slot = function.allocate_value(result_type);
    tir::Op alloca;
    alloca.kind = tir::OpKind::Alloca;
    alloca.location = match.location();
    alloca.result = result_slot;
    alloca.slot_name = "$match";
    function.add_operation(std::move(alloca));
  }

  const std::size_t arm_count = match.arms().size();
  std::vector<int> body_labels(arm_count);
  std::vector<int> test_labels(arm_count, -1);
  std::vector<std::unordered_map<const Pattern*, tir::Value>> arm_or_slots(
      arm_count);
  for (std::size_t index = 0; index < arm_count; ++index) {
    body_labels[index] = function.allocate_label();
    const MatchArm& arm = match.arms()[index];
    if (arm.pattern != nullptr &&
        (!pattern_always_matches(*arm.pattern) ||
         pattern_contains_or(*arm.pattern))) {
      test_labels[index] = function.allocate_label();
    }
  }
  const int merge_label = function.allocate_label();

  // Where an arm goes when its pattern does not select or its guard fails: the
  // next arm in source order, whichever shape it takes, else the merge point
  // (which exhaustiveness makes unreachable).
  auto chain_next = [&](std::size_t index) {
    for (std::size_t next = index + 1; next < arm_count; ++next) {
      return test_labels[next] >= 0 ? test_labels[next] : body_labels[next];
    }
    return merge_label;
  };

  const int entry = arm_count == 0
                        ? merge_label
                        : (test_labels[0] >= 0 ? test_labels[0]
                                               : body_labels[0]);
  tir::Op enter;
  enter.kind = tir::OpKind::Branch;
  enter.location = match.location();
  enter.label_id = entry;
  function.add_operation(std::move(enter));

  // Tests only decide whether the pattern matches; a guard runs inside its arm,
  // where the bindings the pattern made exist.
  for (std::size_t index = 0; index < arm_count; ++index) {
    const MatchArm& arm = match.arms()[index];
    if (test_labels[index] < 0) continue;
    tir::Op start;
    start.kind = tir::OpKind::Label;
    start.label_id = test_labels[index];
    function.add_operation(std::move(start));

    const SourceLocation test_loc =
        arm.pattern != nullptr && arm.pattern->location.is_valid()
            ? arm.pattern->location
            : (arm.body ? arm.body->location() : match.location());
    tir::Value matches = lower_pattern_test(
        *arm.pattern, subject, subject_type, arm_or_slots[index], function,
        subject_tag);
    tir::Op branch;
    branch.kind = tir::OpKind::BranchCond;
    branch.location = test_loc;
    branch.operand = matches;
    branch.true_label = body_labels[index];
    branch.false_label = chain_next(index);
    function.add_operation(std::move(branch));
  }

  for (std::size_t index = 0; index < arm_count; ++index) {
    const MatchArm& arm = match.arms()[index];
    tir::Op start;
    start.kind = tir::OpKind::Label;
    start.label_id = body_labels[index];
    function.add_operation(std::move(start));

    {
      ConditionalRegion arm_region(conditional_depth_);
      push_scope();
      deferred_expressions_.emplace_back();
      const std::size_t arm_scope = deferred_expressions_.size() - 1;

      std::unordered_map<std::string, tir::Value> binding_slots;
      std::vector<std::pair<const PatternBinding*, tir::Value>> bindings;
      if (arm.pattern != nullptr) {
        const SourceLocation bind_location =
            arm.pattern->location.is_valid()
                ? arm.pattern->location
                : (arm.body ? arm.body->location() : match.location());
        allocate_pattern_binding_slots(*arm.pattern, binding_slots, bindings,
                                       bind_location, function);
        const Type pattern_type =
            arm.pattern->resolved_type.is_valid()
                ? arm.pattern->resolved_type
                : subject_type;
        if (arm.guard != nullptr) {
          // A guard sees the bindings the pattern made without taking ownership
          // yet. If it fails, control moves to the next arm while the subject's
          // payload stays alive for whichever arm actually selects.
          materialize_pattern_bindings(
              *arm.pattern, subject, pattern_type, /*consuming=*/false,
              binding_slots, arm_or_slots[index], function);
          const tir::Value guard_value =
              lower_expression(*arm.guard, function);
          const int guard_pass = function.allocate_label();
          tir::Op guard_branch;
          guard_branch.kind = tir::OpKind::BranchCond;
          guard_branch.location = arm.guard->location();
          guard_branch.operand = guard_value;
          guard_branch.true_label = guard_pass;
          guard_branch.false_label = chain_next(index);
          function.add_operation(std::move(guard_branch));

          tir::Op passed;
          passed.kind = tir::OpKind::Label;
          passed.label_id = guard_pass;
          function.add_operation(std::move(passed));
          materialize_pattern_bindings(*arm.pattern, subject, pattern_type,
                                       consuming, binding_slots,
                                       arm_or_slots[index], function);
          if (!reference_subject)
            register_pattern_binding_cleanups(bindings, subject_type, function);
        } else {
          materialize_pattern_bindings(*arm.pattern, subject, pattern_type,
                                       consuming, binding_slots,
                                       arm_or_slots[index], function);
          if (!reference_subject)
            register_pattern_binding_cleanups(bindings, subject_type, function);
        }
      } else if (consuming) {
        // No binding reads the payload of a consumed subject, so the arm that
        // selected it releases it before producing its own value.
        release_owned_value(
            subject_type, subject,
            arm.body ? arm.body->location() : match.location(), function);
      }

      const tir::Value produced = lower_expression(*arm.body, function);
      if (block_terminated(function)) {
        deferred_expressions_.pop_back();
        pop_scope();
        continue;
      }

      // A payload the arm hands back by name leaves with the value: it belongs to
      // whoever receives the match's value, so this arm must not free it.
      if (arm.body->kind() == Expr::Kind::Name) {
        const tir::Value named =
            lookup_slot(static_cast<const NameExpr&>(*arm.body).name());
        if (named.is_valid()) {
          for (DeferredCall& pending : deferred_expressions_.back()) {
            if (pending.automatic && pending.owner_slot.is_valid() &&
                pending.owner_slot.id == named.id)
              pending.active = false;
          }
          if (tir::DestructionObligation* obligation =
                  current_function_->pending_obligation_for_owner(named)) {
            obligation->discharged = true;
            obligation->transferred = true;
          }
        }
      }

      if (has_result) {
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = arm.body->location();
        store.lhs = result_slot;
        store.operand = produced;
        store.result = result_slot;
        function.add_operation(std::move(store));
      }

      emit_deferred_from(arm_scope, function);
      deferred_expressions_.pop_back();
      pop_scope();
    }

    if (!block_terminated(function)) {
      tir::Op leave;
      leave.kind = tir::OpKind::Branch;
      leave.location = arm.body->location();
      leave.label_id = merge_label;
      function.add_operation(std::move(leave));
    }
  }

  tir::Op merge;
  merge.kind = tir::OpKind::Label;
  merge.label_id = merge_label;
  function.add_operation(std::move(merge));
  if (!has_result) return tir::Value{};
  return load_value(function, match.location(), result_slot);
}

void TirBuilder::lower_match_statement(const MatchStmt& match,
                                       tir::Function& function) {
  const bool reference_subject =
      match.subject().type().is_valid() &&
      match.subject().type().is_readonly_reference();
  Type subject_type = match.subject().type();
  const tir::Value subject =
      load_pattern_subject(match.subject(), subject_type, function);
  const bool adt_subject = subject_type.is_adt();
  const bool consuming = match.consumes_adt_subject();
  if (adt_subject && consuming)
    consume_adt_slot(match.subject(), match.location(), function);

  tir::Value subject_tag;
  if (adt_subject) {
    subject_tag = function.allocate_value(Type::i32_type());
    tir::Op tag_op;
    tag_op.kind = tir::OpKind::AdtTag;
    tag_op.location = match.subject().location();
    tag_op.operand = subject;
    tag_op.result = subject_tag;
    function.add_operation(std::move(tag_op));
  }

  const std::size_t arm_count = match.arms().size();
  std::vector<int> body_labels(arm_count);
  std::vector<int> test_labels(arm_count, -1);
  std::vector<std::unordered_map<const Pattern*, tir::Value>> arm_or_slots(
      arm_count);
  for (std::size_t index = 0; index < arm_count; ++index) {
    body_labels[index] = function.allocate_label();
    const MatchStmtArm& arm = match.arms()[index];
    if (arm.pattern != nullptr &&
        (!pattern_always_matches(*arm.pattern) ||
         pattern_contains_or(*arm.pattern))) {
      test_labels[index] = function.allocate_label();
    }
  }
  const int exit_label = function.allocate_label();

  auto chain_next = [&](std::size_t index) {
    for (std::size_t next = index + 1; next < arm_count; ++next) {
      return test_labels[next] >= 0 ? test_labels[next] : body_labels[next];
    }
    return exit_label;
  };

  const int entry = arm_count == 0
                        ? exit_label
                        : (test_labels[0] >= 0 ? test_labels[0]
                                               : body_labels[0]);
  {
    tir::Op enter;
    enter.kind = tir::OpKind::Branch;
    enter.location = match.location();
    enter.label_id = entry;
    function.add_operation(std::move(enter));
  }

  for (std::size_t index = 0; index < arm_count; ++index) {
    const MatchStmtArm& arm = match.arms()[index];
    if (test_labels[index] < 0) continue;
    tir::Op start;
    start.kind = tir::OpKind::Label;
    start.label_id = test_labels[index];
    function.add_operation(std::move(start));
    const SourceLocation test_loc =
        arm.pattern != nullptr && arm.pattern->location.is_valid()
            ? arm.pattern->location
            : (arm.body ? arm.body->location() : match.location());
    tir::Value matches = lower_pattern_test(
        *arm.pattern, subject, subject_type, arm_or_slots[index], function,
        subject_tag);
    tir::Op branch;
    branch.kind = tir::OpKind::BranchCond;
    branch.location = test_loc;
    branch.operand = matches;
    branch.true_label = body_labels[index];
    branch.false_label = chain_next(index);
    function.add_operation(std::move(branch));
  }

  for (std::size_t index = 0; index < arm_count; ++index) {
    const MatchStmtArm& arm = match.arms()[index];
    tir::Op start;
    start.kind = tir::OpKind::Label;
    start.label_id = body_labels[index];
    function.add_operation(std::move(start));

    {
      ConditionalRegion arm_region(conditional_depth_);
      push_scope();
      deferred_expressions_.emplace_back();
      const std::size_t arm_scope = deferred_expressions_.size() - 1;
      std::unordered_map<std::string, tir::Value> binding_slots;
      std::vector<std::pair<const PatternBinding*, tir::Value>> bindings;
      if (arm.pattern != nullptr) {
        const SourceLocation bind_location =
            arm.pattern->location.is_valid()
                ? arm.pattern->location
                : (arm.body ? arm.body->location() : match.location());
        allocate_pattern_binding_slots(*arm.pattern, binding_slots, bindings,
                                       bind_location, function);
        const Type pattern_type =
            arm.pattern->resolved_type.is_valid()
                ? arm.pattern->resolved_type
                : subject_type;
        if (arm.guard != nullptr) {
          materialize_pattern_bindings(
              *arm.pattern, subject, pattern_type, /*consuming=*/false,
              binding_slots, arm_or_slots[index], function);
          const tir::Value guard_value =
              lower_expression(*arm.guard, function);
          const int guard_pass = function.allocate_label();
          tir::Op guard_branch;
          guard_branch.kind = tir::OpKind::BranchCond;
          guard_branch.location = arm.guard->location();
          guard_branch.operand = guard_value;
          guard_branch.true_label = guard_pass;
          guard_branch.false_label = chain_next(index);
          function.add_operation(std::move(guard_branch));
          tir::Op passed;
          passed.kind = tir::OpKind::Label;
          passed.label_id = guard_pass;
          function.add_operation(std::move(passed));
          materialize_pattern_bindings(*arm.pattern, subject, pattern_type,
                                       consuming, binding_slots,
                                       arm_or_slots[index], function);
          if (!reference_subject)
            register_pattern_binding_cleanups(bindings, subject_type, function);
        } else {
          materialize_pattern_bindings(*arm.pattern, subject, pattern_type,
                                       consuming, binding_slots,
                                       arm_or_slots[index], function);
          if (!reference_subject)
            register_pattern_binding_cleanups(bindings, subject_type, function);
        }
      } else if (consuming) {
        release_owned_value(
            subject_type, subject,
            arm.body ? arm.body->location() : match.location(), function);
      }

      if (arm.body) lower_block(*arm.body, function);
      if (!block_terminated(function)) {
        emit_deferred_from(arm_scope, function);
      }
      deferred_expressions_.pop_back();
      pop_scope();
    }
    if (!block_terminated(function)) {
      tir::Op leave;
      leave.kind = tir::OpKind::Branch;
      leave.location = arm.body ? arm.body->location() : match.location();
      leave.label_id = exit_label;
      function.add_operation(std::move(leave));
    }
  }

  tir::Op exit;
  exit.kind = tir::OpKind::Label;
  exit.label_id = exit_label;
  function.add_operation(std::move(exit));
}

tir::Value TirBuilder::lower_propagate(const PropagateExpr& propagate,
                                        tir::Function& function) {
  if (current_function_ == nullptr) return tir::Value{};
  const Type boxed = propagate.operand().type();
  const Type enclosing = current_function_->return_type();
  const bool from_result = boxed.is_result();
  const bool from_option = boxed.is_option();
  if ((from_result && !enclosing.is_result()) ||
      (from_option && !enclosing.is_option()))
    return tir::Value{};

  const tir::Value result =
      lower_expression(propagate.operand(), function);
  if (!result.is_valid()) return tir::Value{};
  // The binding is consumed by the propagation: on both paths its bits leave
  // for the caller, so its own scope teardown stands down.
  if (propagate.operand().kind() == Expr::Kind::Name)
    suppress_automatic_cleanup(lookup_slot(
        static_cast<const NameExpr&>(propagate.operand()).name()));

  const int ok_tag = from_result ? result_variant_tag(boxed, "Ok", 0)
                                 : result_variant_tag(boxed, "Some", 0);
  const int failure_tag = from_result ? result_variant_tag(boxed, "Err", 1)
                                      : result_variant_tag(boxed, "None", 1);

  const tir::Value observed = function.allocate_value(Type::i32_type());
  tir::Op tag_op;
  tag_op.kind = tir::OpKind::AdtTag;
  tag_op.location = propagate.location();
  tag_op.operand = result;
  tag_op.result = observed;
  function.add_operation(std::move(tag_op));

  tir::Value expected_ok = function.allocate_value(Type::i32_type());
  tir::Op ok_constant;
  ok_constant.kind = tir::OpKind::ConstantInt;
  ok_constant.location = propagate.location();
  ok_constant.integer_value = ok_tag;
  ok_constant.result = expected_ok;
  function.add_operation(std::move(ok_constant));

  tir::Value matches = function.allocate_value(Type::bool_type());
  tir::Op compare;
  compare.kind = tir::OpKind::Binary;
  compare.location = propagate.location();
  compare.binary_op = tir::BinaryOp::Equal;
  compare.lhs = observed;
  compare.rhs = expected_ok;
  compare.result = matches;
  function.add_operation(std::move(compare));

  const int ok_label = function.allocate_label();
  const int failure_label = function.allocate_label();
  tir::Op branch;
  branch.kind = tir::OpKind::BranchCond;
  branch.location = propagate.location();
  branch.operand = matches;
  branch.true_label = ok_label;
  branch.false_label = failure_label;
  function.add_operation(std::move(branch));

  tir::Op failure;
  failure.kind = tir::OpKind::Label;
  failure.label_id = failure_label;
  function.add_operation(std::move(failure));

  // Propagating is a return: every defer, automatic cleanup, user Drop,
  // field release and CDMM region exit in the frame runs before control leaves.
  emit_deferred_from(0, function);

  tir::Value out = function.allocate_value(enclosing);
  if (from_result) {
    tir::Value extracted =
        function.allocate_value(boxed.result_error_type());
    tir::Op project_error;
    project_error.kind = tir::OpKind::AdtProject;
    project_error.location = propagate.location();
    project_error.operand = result;
    project_error.integer_value = failure_tag;
    project_error.field_index = 0;
    project_error.result = extracted;
    function.add_operation(std::move(project_error));

    if (propagate.has_conversion_symbol()) {
      // An `Into<T>` method takes the implicit receiver by address, so spill
      // the projected error to a slot and pass that slot's address.
      tir::Value spill = function.allocate_value(extracted.type);
      tir::Op alloca_op;
      alloca_op.kind = tir::OpKind::Alloca;
      alloca_op.location = propagate.location();
      alloca_op.result = spill;
      alloca_op.slot_name = "$propagate_error";
      function.add_operation(std::move(alloca_op));
      tir::Op store;
      store.kind = tir::OpKind::Store;
      store.location = propagate.location();
      store.lhs = spill;
      store.operand = extracted;
      store.result = spill;
      function.add_operation(std::move(store));
      tir::Value address =
          function.allocate_value(Type::pointer_type(extracted.type));
      tir::Op address_op;
      address_op.kind = tir::OpKind::AddressOf;
      address_op.location = propagate.location();
      address_op.operand = spill;
      address_op.result = address;
      function.add_operation(std::move(address_op));
      tir::Value converted =
          function.allocate_value(enclosing.result_error_type());
      tir::Op conversion;
      conversion.kind = tir::OpKind::Call;
      conversion.location = propagate.location();
      conversion.callee = propagate.conversion_symbol();
      conversion.arguments = {address};
      conversion.result = converted;
      function.add_operation(std::move(conversion));
      extracted = converted;
    }

    tir::Op construct;
    construct.kind = tir::OpKind::AdtConstruct;
    construct.location = propagate.location();
    construct.integer_value = result_variant_tag(enclosing, "Err", 1);
    construct.aggregate_elements = {extracted};
    construct.result = out;
    function.add_operation(std::move(construct));
  } else {
    // Option absence carries no payload: the return value is `None`.
    tir::Op construct;
    construct.kind = tir::OpKind::AdtConstruct;
    construct.location = propagate.location();
    construct.integer_value = result_variant_tag(enclosing, "None", 1);
    construct.result = out;
    function.add_operation(std::move(construct));
  }

  tir::Op leave;
  leave.kind = tir::OpKind::Return;
  leave.location = propagate.location();
  leave.operand = out;
  function.add_operation(std::move(leave));

  tir::Op resume;
  resume.kind = tir::OpKind::Label;
  resume.label_id = ok_label;
  function.add_operation(std::move(resume));

  const Type value_type = from_result ? boxed.result_value_type()
                                      : boxed.option_value_type();
  tir::Value payload = function.allocate_value(value_type);
  tir::Op project_payload;
  project_payload.kind = tir::OpKind::AdtProject;
  project_payload.location = propagate.location();
  project_payload.operand = result;
  project_payload.integer_value = ok_tag;
  project_payload.field_index = 0;
  project_payload.result = payload;
  function.add_operation(std::move(project_payload));
  return payload;
}

tir::Value TirBuilder::lower_attempt(const AttemptExpr& attempt,
                                     tir::Function& function) {
  if (attempt.form() == AttemptForm::Grouped)
    return lower_attempt_grouped(attempt, function);
  if (attempt.form() == AttemptForm::Bubble)
    return lower_attempt_bubble(attempt, function);

  const Type value_type = attempt.type();
  tir::Value subject = lower_expression(attempt.subject(), function);
  if (!subject.is_valid()) return tir::Value{};
  if (attempt.subject().type().is_adt() &&
      contains_owned_array(attempt.subject().type())) {
    consume_adt_slot(attempt.subject(), attempt.location(), function);
  }

  tir::Value slot = function.allocate_value(value_type);
  tir::Op alloca;
  alloca.kind = tir::OpKind::Alloca;
  alloca.location = attempt.location();
  alloca.slot_name = "__attempt_result";
  alloca.result = slot;
  function.add_operation(std::move(alloca));

  const int merge_label = function.allocate_label();
  const int ok_label = function.allocate_label();
  const int err_label = function.allocate_label();

  // Is the Result the success variant?
  tir::Value tag = function.allocate_value(Type::i32_type());
  tir::Op read_tag;
  read_tag.kind = tir::OpKind::AdtTag;
  read_tag.location = attempt.location();
  read_tag.operand = subject;
  read_tag.result = tag;
  function.add_operation(std::move(read_tag));

  tir::Value ok_tag_value = function.allocate_value(Type::i32_type());
  tir::Op ok_constant;
  ok_constant.kind = tir::OpKind::ConstantInt;
  ok_constant.location = attempt.location();
  ok_constant.integer_value = attempt.ok_tag();
  ok_constant.result = ok_tag_value;
  function.add_operation(std::move(ok_constant));

  tir::Value is_ok = function.allocate_value(Type::bool_type());
  tir::Op compare_ok;
  compare_ok.kind = tir::OpKind::Binary;
  compare_ok.binary_op = tir::BinaryOp::Equal;
  compare_ok.location = attempt.location();
  compare_ok.lhs = tag;
  compare_ok.rhs = ok_tag_value;
  compare_ok.result = is_ok;
  function.add_operation(std::move(compare_ok));

  tir::Op choose;
  choose.kind = tir::OpKind::BranchCond;
  choose.location = attempt.location();
  choose.operand = is_ok;
  choose.true_label = ok_label;
  choose.false_label = err_label;
  function.add_operation(std::move(choose));

  // Success: the payload is the value this expression produces.
  tir::Op ok_start;
  ok_start.kind = tir::OpKind::Label;
  ok_start.label_id = ok_label;
  function.add_operation(std::move(ok_start));
  {
    tir::Value payload = function.allocate_value(value_type);
    tir::Op project;
    project.kind = tir::OpKind::AdtProject;
    project.location = attempt.location();
    project.operand = subject;
    project.integer_value = attempt.ok_tag();
    project.field_index = 0;
    project.result = payload;
    function.add_operation(std::move(project));

    tir::Op store;
    store.kind = tir::OpKind::Store;
    store.location = attempt.location();
    store.lhs = slot;
    store.operand = payload;
    store.result = slot;
    function.add_operation(std::move(store));

    tir::Op leave;
    leave.kind = tir::OpKind::Branch;
    leave.location = attempt.location();
    leave.label_id = merge_label;
    function.add_operation(std::move(leave));
  }

  // Failure: store the error value, then route it to the arm that names it.
  tir::Op err_start;
  err_start.kind = tir::OpKind::Label;
  err_start.label_id = err_label;
  function.add_operation(std::move(err_start));

  int err_tag = -1;
  for (const AdtVariant& variant : attempt.subject().type().adt_variants()) {
    if (variant.name == "Err") err_tag = variant.tag;
  }
  tir::Value error_slot = function.allocate_value(attempt.error_type());
  tir::Op error_alloca;
  error_alloca.kind = tir::OpKind::Alloca;
  error_alloca.location = attempt.location();
  error_alloca.slot_name = "error";
  error_alloca.result = error_slot;
  function.add_operation(std::move(error_alloca));
  if (err_tag >= 0) {
    tir::Value error_value = function.allocate_value(attempt.error_type());
    tir::Op project_error;
    project_error.kind = tir::OpKind::AdtProject;
    project_error.location = attempt.location();
    project_error.operand = subject;
    project_error.integer_value = err_tag;
    project_error.field_index = 0;
    project_error.result = error_value;
    function.add_operation(std::move(project_error));

    tir::Op error_store;
    error_store.kind = tir::OpKind::Store;
    error_store.location = attempt.location();
    error_store.lhs = error_slot;
    error_store.operand = error_value;
    error_store.result = error_slot;
    function.add_operation(std::move(error_store));
  }

  lower_attempt_routing(attempt, error_slot, slot, merge_label, function);

  tir::Op merge;
  merge.kind = tir::OpKind::Label;
  merge.label_id = merge_label;
  function.add_operation(std::move(merge));
  return load_value(function, attempt.location(), slot);
}

// The discriminator check of `value is Pattern`. The subject arrives already
// lowered so an `if` that also projects the payload evaluates it once.
tir::Value TirBuilder::lower_is_test(
    const IsExpr& test, tir::Value subject, tir::Function& function,
    std::unordered_map<const Pattern*, tir::Value>* or_slots) {
  if (test.pattern() != nullptr) {
    std::unordered_map<const Pattern*, tir::Value> local_slots;
    auto& slots = or_slots != nullptr ? *or_slots : local_slots;
    const Pattern& pattern = *test.pattern();
    Type subject_type = pattern.resolved_type.is_valid()
                            ? pattern.resolved_type
                            : test.subject().type();
    if (!subject_type.is_valid()) subject_type = subject.type;
    return lower_pattern_test(pattern, subject, subject_type, slots, function);
  }
  tir::Value tag = function.allocate_value(Type::i32_type());
  tir::Op read_tag;
  read_tag.kind = tir::OpKind::AdtTag;
  read_tag.location = test.location();
  read_tag.operand = subject;
  read_tag.result = tag;
  function.add_operation(std::move(read_tag));

  tir::Value expected = function.allocate_value(Type::i32_type());
  tir::Op constant;
  constant.kind = tir::OpKind::ConstantInt;
  constant.location = test.location();
  constant.integer_value = test.resolved_tag();
  constant.result = expected;
  function.add_operation(std::move(constant));

  tir::Value equal = function.allocate_value(Type::bool_type());
  tir::Op compare;
  compare.kind = tir::OpKind::Binary;
  compare.binary_op = tir::BinaryOp::Equal;
  compare.location = test.location();
  compare.lhs = tag;
  compare.rhs = expected;
  compare.result = equal;
  function.add_operation(std::move(compare));
  return equal;
}

tir::Value TirBuilder::lower_folded_constant(const FoldedConstant& fc,
                                             const Type& type,
                                             const SourceLocation& location,
                                             tir::Function& function) {
  if (fc.kind == FoldedConstant::Kind::None) return tir::Value{};
  const Type value_type = type.is_valid() ? type : Type::int_type();
  switch (fc.kind) {
    case FoldedConstant::Kind::Int:
    case FoldedConstant::Kind::Bool:
    case FoldedConstant::Kind::Char: {
      tir::Value result = function.allocate_value(value_type);
      tir::Op op;
      op.kind = tir::OpKind::ConstantInt;
      op.location = location;
      op.result = result;
      op.integer_value = fc.kind == FoldedConstant::Kind::Int
                             ? fc.int_value
                             : fc.kind == FoldedConstant::Kind::Bool
                                   ? (fc.bool_value ? 1 : 0)
                                   : static_cast<long long>(fc.char_value);
      function.add_operation(std::move(op));
      return result;
    }
    case FoldedConstant::Kind::Float: {
      tir::Value result = function.allocate_value(value_type);
      tir::Op op;
      op.kind = tir::OpKind::ConstantFloat;
      op.location = location;
      op.result = result;
      op.float_value = fc.float_value;
      function.add_operation(std::move(op));
      return result;
    }
    case FoldedConstant::Kind::String: {
      tir::Value result = function.allocate_value(value_type);
      tir::Op op;
      op.kind = tir::OpKind::ConstantString;
      op.location = location;
      op.result = result;
      op.string_value = fc.string_value;
      function.add_operation(std::move(op));
      return result;
    }
    case FoldedConstant::Kind::Array: {
      const Type array_type =
          value_type.is_array()
              ? value_type
              : Type::array_type(Type::int_type(), fc.elements.size());
      tir::Value slot = function.allocate_value(array_type);
      {
        tir::Op alloca;
        alloca.kind = tir::OpKind::ArrayAlloca;
        alloca.location = location;
        alloca.result = slot;
        alloca.slot_name = "$const_array";
        alloca.integer_value = static_cast<long long>(fc.elements.size());
        function.add_operation(std::move(alloca));
      }
      const Type elem_type =
          array_type.is_array() ? array_type.element_type() : Type{};
      for (std::size_t i = 0; i < fc.elements.size(); ++i) {
        const tir::Value elem_val = lower_folded_constant(
            fc.elements[i], elem_type, location, function);
        if (!elem_val.is_valid()) continue;
        tir::Value idx_val = function.allocate_value(Type::int_type());
        {
          tir::Op idx_op;
          idx_op.kind = tir::OpKind::ConstantInt;
          idx_op.location = location;
          idx_op.result = idx_val;
          idx_op.integer_value = static_cast<long long>(i);
          function.add_operation(std::move(idx_op));
        }
        if (elem_type.is_valid() && elem_type.is_bit_packed_element()) {
          tir::Op packed;
          packed.kind = tir::OpKind::PackedArrayStore;
          packed.location = location;
          packed.lhs = slot;
          packed.operand = idx_val;
          packed.rhs = elem_val;
          packed.result = slot;
          packed.packed_bit_width = elem_type.packed_bit_width();
          packed.packed_signed = elem_type.is_signed_integer() ? 1 : 0;
          function.add_operation(std::move(packed));
          continue;
        }
        tir::Value elem_ptr = function.allocate_value(elem_type);
        {
          tir::Op gep;
          gep.kind = tir::OpKind::GetElementPtr;
          gep.location = location;
          gep.lhs = slot;
          gep.operand = idx_val;
          gep.field_index = static_cast<int>(i);
          gep.result = elem_ptr;
          function.add_operation(std::move(gep));
        }
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = location;
        store.lhs = elem_ptr;
        store.operand = elem_val;
        store.result = elem_ptr;
        function.add_operation(std::move(store));
      }
      tir::Value loaded = function.allocate_value(array_type);
      tir::Op load;
      load.kind = tir::OpKind::Load;
      load.location = location;
      load.lhs = slot;
      load.result = loaded;
      function.add_operation(std::move(load));
      return loaded;
    }
    case FoldedConstant::Kind::Tuple:
    case FoldedConstant::Kind::Struct: {
      const bool is_tuple = fc.kind == FoldedConstant::Kind::Tuple;
      std::vector<Type> element_types;
      if (is_tuple) {
        element_types = value_type.tuple_elements();
      } else {
        for (const auto& field : value_type.struct_fields())
          element_types.push_back(field.second);
      }
      std::vector<tir::Value> elements;
      elements.reserve(fc.elements.size());
      for (std::size_t i = 0; i < fc.elements.size(); ++i) {
        const Type element_type =
            i < element_types.size() ? element_types[i] : Type{};
        elements.push_back(lower_folded_constant(fc.elements[i], element_type,
                                                 location, function));
      }
      tir::Value result = function.allocate_value(value_type);
      tir::Op pack;
      pack.kind = tir::OpKind::AggregatePack;
      pack.location = location;
      pack.aggregate_elements = std::move(elements);
      if (!is_tuple) {
        pack.slot_name = value_type.is_struct() ? value_type.struct_name()
                                                : fc.type_name;
        pack.drop_callee = destructor_symbol_for(value_type);
      }
      pack.result = result;
      function.add_operation(std::move(pack));
      return result;
    }
    case FoldedConstant::Kind::EnumVariant: {
      int tag = fc.variant_tag;
      std::vector<Type> payload_types;
      if (value_type.is_adt()) {
        for (const AdtVariant& variant : value_type.adt_variants()) {
          const bool matches =
              fc.variant_tag >= 0 ? variant.tag == fc.variant_tag
                                  : variant.name == fc.variant_name;
          if (!matches) continue;
          tag = variant.tag;
          payload_types = variant.payload_types;
          break;
        }
      }
      std::vector<tir::Value> payload;
      payload.reserve(fc.elements.size());
      for (std::size_t i = 0; i < fc.elements.size(); ++i) {
        const Type payload_type =
            i < payload_types.size() ? payload_types[i] : Type{};
        payload.push_back(lower_folded_constant(fc.elements[i], payload_type,
                                                location, function));
      }
      tir::Value result = function.allocate_value(value_type);
      tir::Op construct;
      construct.kind = tir::OpKind::AdtConstruct;
      construct.location = location;
      construct.integer_value = tag;
      construct.aggregate_elements = std::move(payload);
      construct.result = result;
      function.add_operation(std::move(construct));
      return result;
    }
    case FoldedConstant::Kind::None:
      return tir::Value{};
  }
  return tir::Value{};
}

tir::Value TirBuilder::lower_expression(const Expr& expr, tir::Function& function) {
  if (lower_expression_depth_ >= kMaxLowerExpressionDepth) {
    report_lower_expression_depth_limit(expr.location());
    return tir::Value{};
  }
  LowerExpressionDepthGuard depth_guard(*this);
  tir::Function::LocationScope expr_loc(function, expr.location());
  switch (expr.kind()) {
    case Expr::Kind::IntegerLiteral: {
      const auto& literal = static_cast<const IntegerLiteralExpr&>(expr);
      Type lit_type = literal.type().is_valid() ? literal.type() : Type::int_type();
      tir::Value result = function.allocate_value(lit_type);
      tir::Op op;
      // A null pointer literal is a null pointer value, not the integer zero: the op
      // keeps the pointer type so printing and comparisons see a pointer.
      op.kind = literal.is_null_pointer() ? tir::OpKind::ConstantNull
                                         : tir::OpKind::ConstantInt;
      op.location = literal.location();
      op.result = result;
      op.integer_value = literal.value();
      function.add_operation(std::move(op));
      return result;
    }
    case Expr::Kind::FloatLiteral: {
      const auto& literal = static_cast<const FloatLiteralExpr&>(expr);
      Type lit_type = literal.type().is_valid() ? literal.type() : Type::f64_type();
      tir::Value result = function.allocate_value(lit_type);
      tir::Op op;
      op.kind = tir::OpKind::ConstantFloat;
      op.location = literal.location();
      op.result = result;
      op.float_value = literal.value();
      function.add_operation(std::move(op));
      return result;
    }
    case Expr::Kind::CharLiteral: {
      const auto& literal = static_cast<const CharLiteralExpr&>(expr);
      tir::Value result = function.allocate_value(Type::char_type());
      tir::Op op;
      op.kind = tir::OpKind::ConstantInt;
      op.location = literal.location();
      op.result = result;
      op.integer_value = literal.value();
      function.add_operation(std::move(op));
      return result;
    }
    case Expr::Kind::BoolLiteral: {
      const auto& literal = static_cast<const BoolLiteralExpr&>(expr);
      tir::Value result = function.allocate_value(Type::bool_type());
      tir::Op op;
      op.kind = tir::OpKind::ConstantInt;
      op.location = literal.location();
      op.result = result;
      op.integer_value = literal.value() ? 1 : 0;
      function.add_operation(std::move(op));
      return result;
    }
    case Expr::Kind::StringLiteral: {
      const auto& literal = static_cast<const StringLiteralExpr&>(expr);
      tir::Value result = function.allocate_value(Type::string_type());
      tir::Op op;
      op.kind = tir::OpKind::ConstantString;
      op.location = literal.location();
      op.result = result;
      op.string_value = literal.value();
      function.add_operation(std::move(op));
      return result;
    }
    case Expr::Kind::Name: {
      const auto& name = static_cast<const NameExpr&>(expr);
      if (name.folded_constant().is_valid()) {
        const FoldedConstant& fc = name.folded_constant();
        Type const_type = name.type().is_valid() ? name.type() : Type::int_type();
        return lower_folded_constant(fc, const_type, name.location(), function);
      }
      if (name.degrades_to_c_fn_ptr()) {
        tir::Value result = function.allocate_value(name.type());
        tir::Op op;
        op.kind = tir::OpKind::FunctionRef;
        op.location = name.location();
        op.callee = name.c_fn_symbol();
        op.result = result;
        function.add_operation(std::move(op));
        return result;
      }
      if (name.is_function_ref()) {
        tir::Value result = function.allocate_value(name.type());
        tir::Op op;
        op.kind = tir::OpKind::ClosureNew;
        op.location = name.location();
        op.callee = name.function_ref_symbol();
        op.result = result;
        function.add_operation(std::move(op));
        return result;
      }
      const tir::Value slot = lookup_slot(name.name());
      if (!slot.is_valid()) {
        diagnostics_.error(kUnresolvedSymbol, name.location(),
                           "internal: variable '" + name.name() + "' has no TIR slot");
        return tir::Value{};
      }
      if (const auto working = readonly_working_slots_.find(slot.id);
          working != readonly_working_slots_.end()) {
        const tir::Value handle = load_value(function, name.location(), slot);
        const Type element_type = working->second;
        tir::Value reference = function.allocate_value(
            element_type, ValueOwnership::Trivial);
        tir::Op read_ptr;
        read_ptr.kind = tir::OpKind::Call;
        read_ptr.location = name.location();
        read_ptr.callee = "readonly.read_ptr";
        read_ptr.arguments = {handle};
        read_ptr.result = reference;
        function.add_operation(std::move(read_ptr));
        tir::Value result = function.allocate_value(element_type);
        tir::Op load;
        load.kind = tir::OpKind::Load;
        load.location = name.location();
        load.lhs = reference;
        load.result = result;
        function.add_operation(std::move(load));
        return result;
      }
      if (boxed_slots_.count(slot.id) != 0) {
        tir::Value cell_ptr = function.allocate_value(slot.type);
        {
          tir::Op load_ptr;
          load_ptr.kind = tir::OpKind::Load;
          load_ptr.location = name.location();
          load_ptr.result = cell_ptr;
          load_ptr.lhs = slot;
          function.add_operation(std::move(load_ptr));
        }
        tir::Value zero = function.allocate_value(Type::u64_type());
        {
          tir::Op z;
          z.kind = tir::OpKind::ConstantInt;
          z.location = name.location();
          z.result = zero;
          z.integer_value = 0;
          function.add_operation(std::move(z));
        }
        const Type elem_type = slot.type.element_type();
        tir::Value elem_ptr = function.allocate_value(elem_type);
        {
          tir::Op gep;
          gep.kind = tir::OpKind::GetElementPtr;
          gep.location = name.location();
          gep.lhs = cell_ptr;
          gep.operand = zero;
          gep.field_index = -1;
          gep.result = elem_ptr;
          function.add_operation(std::move(gep));
        }
        tir::Value result = function.allocate_value(elem_type, name.ownership(),
                                                    name.arena_id(),
                                                    name.arena_kind());
        {
          tir::Op load_val;
          load_val.kind = tir::OpKind::Load;
          load_val.location = name.location();
          load_val.result = result;
          load_val.lhs = elem_ptr;
          function.add_operation(std::move(load_val));
        }
        return result;
      }
      tir::Value result = function.allocate_value(slot.type, name.ownership(),
                                                  name.arena_id(),
                                                  name.arena_kind());
      tir::Op op;
      op.kind = tir::OpKind::Load;
      op.location = name.location();
      op.result = result;
      op.lhs = slot;
      function.add_operation(std::move(op));
      if (expr.transfers_ownership() && !lowering_deferred_argument_) {
        // First make the ownership transfer explicit for owned/shared values,
        // then invalidate the source slot and clear any user-Drop liveness flag
        // so the source's teardown cannot run on moved storage.
        if (result.ownership == ValueOwnership::Owned ||
            result.ownership == ValueOwnership::Shared) {
          tir::Value moved;
          emit_move(result, function, name.location(), moved);
          result = moved;
        }
        tir::Value null_value = function.allocate_value(slot.type);
        tir::Op null_op;
        null_op.kind = tir::OpKind::ConstantNull;
        null_op.location = name.location();
        null_op.result = null_value;
        function.add_operation(std::move(null_op));
        tir::Op clear;
        clear.kind = tir::OpKind::Store;
        clear.location = name.location();
        clear.lhs = slot;
        clear.operand = null_value;
        clear.result = slot;
        function.add_operation(std::move(clear));
        set_drop_live_flag(slot, false, function, name.location());
        // A transfer outside any branch, loop body, or conditional evaluation
        // executes on every path that reaches the owner's scope exit, so the
        // automatic cleanup can never observe a live value there.
        if (conditional_depth_ == 0) suppress_automatic_cleanup(slot);
      }
      return result;
    }
    case Expr::Kind::Conditional: {
      const auto& conditional = static_cast<const ConditionalExpr&>(expr);
      const Type result_type =
          expr.type().is_valid() ? expr.type() : Type::error();
      // Both branches write the same slot, and each is lowered inside its own
      // block, so the branch that was not taken never runs: an allocation or a
      // side effect on one side costs nothing on the other.
      tir::Value slot = function.allocate_value(result_type);
      tir::Op alloca;
      alloca.kind = tir::OpKind::Alloca;
      alloca.location = conditional.location();
      alloca.result = slot;
      alloca.slot_name = "$conditional";
      function.add_operation(std::move(alloca));

      const tir::Value cond =
          lower_expression(conditional.condition(), function);
      const int then_label = function.allocate_label();
      const int else_label = function.allocate_label();
      const int merge_label = function.allocate_label();
      tir::Op branch;
      branch.kind = tir::OpKind::BranchCond;
      branch.location = conditional.location();
      branch.operand = cond;
      branch.true_label = then_label;
      branch.false_label = else_label;
      function.add_operation(std::move(branch));

      auto lower_branch = [&](const Expr& value, int label) {
        tir::Op start;
        start.kind = tir::OpKind::Label;
        start.label_id = label;
        function.add_operation(std::move(start));
        ConditionalRegion branch_region(conditional_depth_);
        const tir::Value produced = lower_expression(value, function);
        if (block_terminated(function)) return;
        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = value.location();
        store.lhs = slot;
        store.operand = produced;
        store.result = slot;
        function.add_operation(std::move(store));
        tir::Op leave;
        leave.kind = tir::OpKind::Branch;
        leave.label_id = merge_label;
        function.add_operation(std::move(leave));
      };
      lower_branch(conditional.then_value(), then_label);
      lower_branch(conditional.else_value(), else_label);

      tir::Op merge;
      merge.kind = tir::OpKind::Label;
      merge.label_id = merge_label;
      function.add_operation(std::move(merge));
      return load_value(function, conditional.location(), slot);
    }
    case Expr::Kind::Match:
      return lower_match(static_cast<const MatchExpr&>(expr), function);
    case Expr::Kind::Propagate:
      return lower_propagate(static_cast<const PropagateExpr&>(expr),
                             function);
    case Expr::Kind::Attempt:
      return lower_attempt(static_cast<const AttemptExpr&>(expr), function);
    case Expr::Kind::Is: {
      const auto& test = static_cast<const IsExpr&>(expr);
      Type subject_type = test.subject().type();
      const tir::Value subject =
          load_pattern_subject(test.subject(), subject_type, function);
      return lower_is_test(test, subject, function);
    }
    case Expr::Kind::Await: {
      const auto& awaited = static_cast<const AwaitExpr&>(expr);
      const tir::Value handle = lower_expression(awaited.operand(), function);
      // A name, a field and a container element all name a handle the body
      // already owns or borrows. `await tasks[i]` waits on an element the array
      // owns, so releasing it here would destroy storage the array still holds.
      const bool owns_temporary =
          awaited.operand().kind() != Expr::Kind::Name &&
          awaited.operand().kind() != Expr::Kind::MemberAccess &&
          awaited.operand().kind() != Expr::Kind::Index;
      tir::Value result;
      if (awaited.type().is_valid() && !awaited.type().is_void()) {
        result = function.allocate_value(awaited.type());
      }
      tir::Op op;
      op.kind = tir::OpKind::Call;
      op.location = awaited.location();
      op.callee = "task.__await_sync";
      op.arguments.push_back(handle);
      op.result = result;
      function.add_operation(std::move(op));
      if (owns_temporary) {
        tir::Op rel;
        rel.kind = tir::OpKind::Call;
        rel.location = awaited.location();
        rel.callee = "task.release";
        rel.arguments.push_back(handle);
        function.add_operation(std::move(rel));
      }
      return result;
    }
    case Expr::Kind::Launch: {
      const auto& launched = static_cast<const LaunchExpr&>(expr);
      tir::Value frame_val = lower_expression(launched.call(), function);
      tir::Value pool_val = function.allocate_value(Type::i32_type());
      {
        tir::Op pool_op;
        pool_op.kind = tir::OpKind::ConstantInt;
        pool_op.location = launched.location();
        pool_op.result = pool_val;
        pool_op.integer_value = launched.is_io_pool() ? 1 : 0;
        function.add_operation(std::move(pool_op));
      }
      tir::Value result = function.allocate_value(launched.type());
      tir::Op spawn;
      spawn.kind = tir::OpKind::Call;
      spawn.location = launched.location();
      spawn.callee = "task.__spawn";
      spawn.string_value = launched.step_symbol();
      spawn.frame_drop_callee = launched.drop_symbol();
      spawn.arguments.push_back(frame_val);
      spawn.arguments.push_back(pool_val);
      spawn.result = result;
      function.add_operation(std::move(spawn));
      return result;
    }
    case Expr::Kind::Cast: {
      const auto& cast = static_cast<const CastExpr&>(expr);
      const tir::Value operand = lower_expression(cast.operand(), function);
      tir::CastKind cast_kind = determine_cast_kind(cast.operand().type(), cast.target_type());
      tir::Value result = function.allocate_value(cast.target_type());
      tir::Op op;
      op.kind = tir::OpKind::Cast;
      op.location = cast.location();
      op.result = result;
      op.operand = operand;
      op.cast_kind = cast_kind;
      {
        const Type& cast_source = cast.operand().type();
        const Type& cast_target = cast.target_type();
        const Type target_format = cast_target.is_quantized_float()
                                        ? cast_target
                                        : cast_source;
        const Type source_format = cast_source.is_quantized_float()
                                       ? cast_source
                                       : cast_target;
        op.minifloat_width = target_format.bit_width();
        op.minifloat_exponent_bits = target_format.minifloat_exponent_bits();
        op.minifloat_has_sign = target_format.minifloat_has_sign() ? 1 : 0;
        op.minifloat_source_quantized = cast_source.is_quantized_float() ? 1 : 0;
        op.minifloat_result_quantized = cast_target.is_quantized_float() ? 1 : 0;
        op.minifloat_source_width = source_format.bit_width();
        op.minifloat_source_exponent_bits =
            source_format.minifloat_exponent_bits();
        op.minifloat_source_has_sign =
            source_format.minifloat_has_sign() ? 1 : 0;
      }
      function.add_operation(std::move(op));
      return result;
    }
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      if (unary.op() == UnaryOp::PreIncrement ||
          unary.op() == UnaryOp::PreDecrement ||
          unary.op() == UnaryOp::PostIncrement ||
          unary.op() == UnaryOp::PostDecrement) {
        // The operand names storage, so its address is computed once and both the
        // read and the write go through it. Prefix yields the updated value,
        // postfix the value that was there before the update.
        const bool adds = unary.op() == UnaryOp::PreIncrement ||
                          unary.op() == UnaryOp::PostIncrement;
        const bool prefix = unary.op() == UnaryOp::PreIncrement ||
                            unary.op() == UnaryOp::PreDecrement;
        const tir::Value slot = resolve_lvalue_ptr(unary.operand(), function, true);
        if (!slot.is_valid()) {
          diagnostics_.error(kUnresolvedSymbol, unary.location(),
                             "internal: increment target has no TIR slot");
          return tir::Value{};
        }
        tir::Value previous = function.allocate_value(slot.type);
        tir::Op load;
        load.kind = tir::OpKind::Load;
        load.location = unary.location();
        load.lhs = slot;
        load.result = previous;
        function.add_operation(std::move(load));

        tir::Value one = function.allocate_value(slot.type);
        tir::Op literal;
        literal.location = unary.location();
        literal.result = one;
        if (slot.type.is_float()) {
          literal.kind = tir::OpKind::ConstantFloat;
          literal.float_value = 1.0;
        } else {
          literal.kind = tir::OpKind::ConstantInt;
          literal.integer_value = 1;
        }
        function.add_operation(std::move(literal));

        tir::Value updated = function.allocate_value(slot.type);
        tir::Op arithmetic;
        arithmetic.kind = tir::OpKind::Binary;
        arithmetic.location = unary.location();
        arithmetic.binary_op =
            adds ? tir::BinaryOp::Add : tir::BinaryOp::Subtract;
        arithmetic.lhs = previous;
        arithmetic.rhs = one;
        arithmetic.result = updated;
        function.add_operation(std::move(arithmetic));

        tir::Op store;
        store.kind = tir::OpKind::Store;
        store.location = unary.location();
        store.operand = updated;
        store.lhs = slot;
        store.result = slot;
        function.add_operation(std::move(store));
        bump_readonly_source_version(unary.operand(), function);
        return prefix ? updated : previous;
      }
      if (unary.op() == UnaryOp::AddressOf) {
        // `&x` yields the address of the existing stack slot. Sema has already
        // restricted the operand to an addressable lvalue, so the slot lookup can
        // only fail if the two stages disagree; that is reported as internal.
        const tir::Value slot = resolve_lvalue_ptr(unary.operand(), function);
        if (!slot.is_valid()) {
          diagnostics_.error(kUnresolvedSymbol, unary.location(),
                             "internal: address-of target has no TIR slot");
          return tir::Value{};
        }
        const bool mutable_borrow =
            unary.ownership() != ValueOwnership::Borrowed;
        tir::Value address = function.allocate_value(
            unary.type().is_valid() ? unary.type() : Type::pointer_type(slot.type),
            mutable_borrow ? ValueOwnership::MutableBorrowed
                           : ValueOwnership::Borrowed,
            slot.arena_id, slot.arena_kind);
        tir::Op op;
        op.kind = tir::OpKind::AddressOf;
        op.location = unary.location();
        op.result = address;
        op.operand = slot;
        function.add_operation(std::move(op));

        // Record the borrow relationship explicitly. `slot` is the owner's
        // storage, so the borrow's lifetime is bound to that storage's scope.
        tir::Op borrow;
        borrow.kind = tir::OpKind::Borrow;
        borrow.location = unary.location();
        borrow.operand = address;
        borrow.lhs = slot;
        borrow.mutable_borrow = mutable_borrow;
        borrow.borrow_path = borrow_path_spelling(unary.operand());
        function.add_operation(std::move(borrow));
        tir::LifetimeRecord lifetime;
        lifetime.borrow = address;
        lifetime.source = slot;
        lifetime.kind = tir::LifetimeKind::Lexical;
        lifetime.field_path = borrow_path_spelling(unary.operand());
        lifetime.mutable_access = mutable_borrow;
        lifetime.location = unary.location();
        function.add_lifetime(std::move(lifetime));
        if (!borrow_scopes_.empty()) borrow_scopes_.back().push_back(address);
        return address;
      }
      if (unary.op() == UnaryOp::Dereference) {
        // `*p` is `p[0]`: one GEP at offset zero and a load, reusing the pointer
        // element addressing the index path already uses.
        const tir::Value pointer = lower_expression(unary.operand(), function);
        if (!pointer.is_valid()) return tir::Value{};
        emit_memory_obligation_at(unary.location(), function, pointer,
                                  tir::Value{});
        const Type elem_type =
            unary.type().is_valid() ? unary.type() : pointer.type.element_type();
        tir::Value zero = function.allocate_value(Type::u64_type());
        tir::Op zero_op;
        zero_op.kind = tir::OpKind::ConstantInt;
        zero_op.location = unary.location();
        zero_op.integer_value = 0;
        zero_op.result = zero;
        function.add_operation(std::move(zero_op));
        tir::Value elem_ptr = function.allocate_value(
            elem_type, ValueOwnership::Trivial, pointer.arena_id,
            pointer.arena_kind);
        tir::Op gep;
        gep.kind = tir::OpKind::GetElementPtr;
        gep.location = unary.location();
        gep.lhs = pointer;
        gep.operand = zero;
        gep.field_index = -1;
        gep.result = elem_ptr;
        function.add_operation(std::move(gep));
        tir::Value loaded = function.allocate_value(elem_type);
        tir::Op load;
        load.kind = tir::OpKind::Load;
        load.location = unary.location();
        load.lhs = elem_ptr;
        load.result = loaded;
        function.add_operation(std::move(load));
        return loaded;
      }
      const tir::Value operand = lower_expression(unary.operand(), function);
      if (unary.op() == UnaryOp::Plus) {
        return operand;
      }
      tir::UnaryOp unary_op = tir::UnaryOp::Negate;
      switch (unary.op()) {
        case UnaryOp::Negate: unary_op = tir::UnaryOp::Negate; break;
        case UnaryOp::LogicalNot: unary_op = tir::UnaryOp::LogicalNot; break;
        case UnaryOp::BitwiseNot: unary_op = tir::UnaryOp::BitwiseNot; break;
        default: break;
      }
      tir::Value result = function.allocate_value(unary.type().is_valid() ? unary.type() : operand.type);
      tir::Op op;
      op.kind = tir::OpKind::Unary;
      op.location = unary.location();
      op.result = result;
      op.operand = operand;
      op.unary_op = unary_op;
      function.add_operation(std::move(op));
      return result;
    }
    case Expr::Kind::Binary: {
      const auto& binary = static_cast<const BinaryExpr&>(expr);
      // The checker rewrote an overloaded operator into the trait method call it
      // means. Lowering sees the call, so the operator has no lowering of its own.
      if (binary.has_desugared())
        return lower_expression(binary.desugared(), function);

      // A `@Nullable` scalar compared against nullptr asks the presence flag and
      // never reads the payload, which is why an empty box compares safely.
      if ((binary.op() == BinaryOp::Equal || binary.op() == BinaryOp::NotEqual) &&
          (binary.lhs().type().is_nullable_scalar() ||
           binary.rhs().type().is_nullable_scalar())) {
        const Expr& boxed_side = binary.lhs().type().is_nullable_scalar()
                                     ? binary.lhs() : binary.rhs();
        const tir::Value box = lower_expression(boxed_side, function);
        tir::Value present = function.allocate_value(Type::bool_type());
        tir::Op extract;
        extract.kind = tir::OpKind::AggregateExtract;
        extract.location = binary.location();
        extract.operand = box;
        extract.field_index = 0;
        extract.result = present;
        function.add_operation(std::move(extract));

        tir::Value absent = function.allocate_value(Type::bool_type());
        tir::Op zero;
        zero.kind = tir::OpKind::ConstantInt;
        zero.location = binary.location();
        zero.result = absent;
        zero.integer_value = 0;
        function.add_operation(std::move(zero));

        tir::Value result = function.allocate_value(Type::bool_type());
        tir::Op compare;
        compare.kind = tir::OpKind::Binary;
        compare.location = binary.location();
        compare.binary_op = map_binary_op(binary.op());
        compare.lhs = present;
        compare.rhs = absent;
        compare.result = result;
        function.add_operation(std::move(compare));
        return result;
      }

      if (binary.op() == BinaryOp::LogicalAnd || binary.op() == BinaryOp::LogicalOr) {
        tir::Value slot = function.allocate_value(Type::bool_type());
        tir::Op alloca;
        alloca.kind = tir::OpKind::Alloca;
        alloca.location = binary.location();
        alloca.result = slot;
        alloca.slot_name = "$short_circuit";
        function.add_operation(std::move(alloca));

        tir::Value lhs = lower_expression(binary.lhs(), function);
        tir::Op store_lhs;
        store_lhs.kind = tir::OpKind::Store;
        store_lhs.location = binary.location();
        store_lhs.lhs = slot;
        store_lhs.operand = lhs;
        store_lhs.result = slot;
        function.add_operation(std::move(store_lhs));

        int rhs_label = function.allocate_label();
        int merge_label = function.allocate_label();

        tir::Op br_cond;
        br_cond.kind = tir::OpKind::BranchCond;
        br_cond.location = binary.location();
        br_cond.operand = lhs;
        if (binary.op() == BinaryOp::LogicalAnd) {
          br_cond.true_label = rhs_label;
          br_cond.false_label = merge_label;
        } else {
          br_cond.true_label = merge_label;
          br_cond.false_label = rhs_label;
        }
        function.add_operation(std::move(br_cond));

        tir::Op rhs_lbl;
        rhs_lbl.kind = tir::OpKind::Label;
        rhs_lbl.label_id = rhs_label;
        function.add_operation(std::move(rhs_lbl));

        tir::Value rhs;
        {
          ConditionalRegion rhs_region(conditional_depth_);
          rhs = lower_expression(binary.rhs(), function);
        }
        tir::Op store_rhs;
        store_rhs.kind = tir::OpKind::Store;
        store_rhs.location = binary.location();
        store_rhs.lhs = slot;
        store_rhs.operand = rhs;
        store_rhs.result = slot;
        function.add_operation(std::move(store_rhs));

        tir::Op br_merge;
        br_merge.kind = tir::OpKind::Branch;
        br_merge.label_id = merge_label;
        function.add_operation(std::move(br_merge));

        tir::Op merge_lbl;
        merge_lbl.kind = tir::OpKind::Label;
        merge_lbl.label_id = merge_label;
        function.add_operation(std::move(merge_lbl));

        tir::Value final_val = function.allocate_value(Type::bool_type());
        tir::Op load_res;
        load_res.kind = tir::OpKind::Load;
        load_res.location = binary.location();
        load_res.lhs = slot;
        load_res.result = final_val;
        function.add_operation(std::move(load_res));
        return final_val;
      }

      // Text is a byte buffer, so no operator on it is an arithmetic instruction:
      // `+` builds a concatenated buffer and `==`/`!=` compare content. Both are
      // runtime calls, and the call carries the freshness of the result.
      if (binary.lhs().type().is_string() && binary.rhs().type().is_string() &&
          (binary.op() == BinaryOp::Add || binary.op() == BinaryOp::Equal ||
           binary.op() == BinaryOp::NotEqual)) {
        // An operand that builds its own buffer - a nested concatenation or a
        // constructor call - has no binding to release it, so this operation, the
        // only consumer it has, releases it once the bytes are copied. Without
        // that, `a + b + c` would leave the `a + b` buffer live forever.
        const bool release_left = builds_owned_text_temporary(binary.lhs());
        const bool release_right = builds_owned_text_temporary(binary.rhs());
        const tir::Value left = lower_expression(binary.lhs(), function);
        const tir::Value right = lower_expression(binary.rhs(), function);
        const bool joins = binary.op() == BinaryOp::Add;
        tir::Value result = function.allocate_value(
            binary.type().is_valid() ? binary.type() : Type::owned_string_type());
        tir::Op call;
        call.kind = tir::OpKind::Call;
        call.location = binary.location();
        call.callee = joins ? "string.concat" : "string.equals";
        call.arguments = {left, right};
        call.result = result;
        function.add_operation(std::move(call));
        if (release_left) emit_owned_text_release(function, binary.location(), left);
        if (release_right) emit_owned_text_release(function, binary.location(), right);
        if (joins) return result;
        if (binary.op() == BinaryOp::Equal) return result;
        // The runtime answers equality, so the negated form is a second op over
        // the same call rather than a second entry point.
        tir::Op negate;
        negate.kind = tir::OpKind::Unary;
        negate.location = binary.location();
        negate.unary_op = tir::UnaryOp::LogicalNot;
        negate.operand = result;
        negate.result = function.allocate_value(Type::bool_type());
        function.add_operation(std::move(negate));
        return negate.result;
      }

      const tir::Value lhs = lower_expression(binary.lhs(), function);
      const tir::Value rhs = lower_expression(binary.rhs(), function);
      tir::BinaryOp op_kind = map_binary_op(binary.op());

      Type res_type = binary.type().is_valid() ? binary.type() : lhs.type;
      tir::Value result = function.allocate_value(res_type);
      tir::Op op;
      op.kind = tir::OpKind::Binary;
      op.location = binary.location();
      op.result = result;
      op.lhs = lhs;
      op.rhs = rhs;
      op.binary_op = op_kind;
      function.add_operation(std::move(op));
      return result;
    }
    case Expr::Kind::Readonly:
      return lower_expression(static_cast<const ReadonlyExpr&>(expr).operand(),
                              function);
    case Expr::Kind::Old:
      // Specifications are not evaluated at runtime; `old(...)` only carries
      // its operand for verifier analysis.
      return lower_expression(static_cast<const OldExpr&>(expr).operand(),
                              function);
    case Expr::Kind::Result:
      return tir::Value{};
    case Expr::Kind::Call: {
      const auto& call = static_cast<const CallExpr&>(expr);
      if (call.is_readonly_call())
        return lower_readonly_working_call(call, function);
      if (call.is_indirect_call() && call.callee_expr() != nullptr) {
        borrow_scopes_.emplace_back();
        const tir::Value callee_val = lower_expression(*call.callee_expr(), function);
        std::vector<tir::Value> arg_vals;
        arg_vals.reserve(call.arguments().size());
        for (const ExprPtr& arg : call.arguments()) {
          arg_vals.push_back(lower_expression(*arg, function));
        }
        tir::Value result;
        if (call.type().is_valid() && !call.type().is_void()) {
          result = function.allocate_value(call.type(), call.ownership(),
                                           call.arena_id(), call.arena_kind());
        }
        tir::Op op;
        op.kind = tir::OpKind::CallIndirect;
        op.location = call.location();
        op.operand = callee_val;
        op.arguments = std::move(arg_vals);
        op.result = result;
        function.add_operation(std::move(op));
        emit_end_borrows(function);
        borrow_scopes_.pop_back();
        return result;
      }
      // `static_assert` was decided during semantic analysis; no run-time
      // instruction remains.
      if (call.callee() == "static_assert") return tir::Value{};
      // Platform builtins were folded to a literal by Sema; lowering emits the
      // constant directly instead of calling anything.
      if (call.folded_constant().is_valid())
        return lower_folded_constant(call.folded_constant(), call.type(),
                                     call.location(), function);
      // Type-introspection builtins are constants by construction: the checker
      // resolved the type, so lowering folds the answer into the instruction
      // stream instead of calling anything.
      if (call.has_generic_argument()) {
        const std::string& callee = call.callee();
        const Type measured = call.generic_argument();
        if (callee == "sizeof" || callee == "alignof") {
          tir::Value result = function.allocate_value(Type::int_type());
          tir::Op op;
          op.kind = tir::OpKind::ConstantInt;
          op.location = call.location();
          op.result = result;
          op.integer_value = static_cast<long long>(
              callee == "sizeof" ? nirq::type_size(measured)
                                 : nirq::type_alignment(measured));
          function.add_operation(std::move(op));
          return result;
        }
        if (callee == "type_name") {
          tir::Value result = function.allocate_value(Type::string_type());
          tir::Op op;
          op.kind = tir::OpKind::ConstantString;
          op.location = call.location();
          op.result = result;
          op.string_value = measured.to_string();
          function.add_operation(std::move(op));
          return result;
        }
        bool predicate = false;
        bool recognised = true;
        if (callee == "is_integer_type") {
          predicate = measured.is_integer() && !measured.is_enum();
        } else if (callee == "is_float_type") {
          predicate = measured.is_float();
        } else if (callee == "is_bool_type") {
          predicate = measured.is_bool();
        } else if (callee == "is_pointer_type") {
          predicate = measured.is_pointer() || measured.is_managed_pointer();
        } else if (callee == "is_array_type") {
          predicate = measured.is_array();
        } else if (callee == "is_struct_type") {
          predicate = measured.is_struct();
        } else if (callee == "is_enum_type") {
          predicate = measured.is_enum() || measured.is_adt();
        } else if (callee == "is_unsigned_type") {
          predicate = measured.is_unsigned_integer();
        } else {
          recognised = false;
        }
        if (recognised) {
          tir::Value result = function.allocate_value(Type::bool_type());
          tir::Op op;
          op.kind = tir::OpKind::ConstantInt;
          op.location = call.location();
          op.result = result;
          op.integer_value = predicate ? 1 : 0;
          function.add_operation(std::move(op));
          return result;
        }
      }
      // `drop.in_place<T>(&value)`: full in-place teardown on storage the
      // caller keeps. Runs `T`'s user `Drop::drop` (if any), walks owned
      // resources and nested `Drop` fields via `aggregate.owned_drop`, and
      // zeroes the slot. Trivial types without destructors or owned resources
      // lower to a no-op so generic teardown loops stay zero-cost.
      if (call.callee() == "drop.in_place" && call.has_generic_argument()) {
        if (call.arguments().empty()) return tir::Value{};
        const Type element = call.generic_argument();
        const std::string destructor = destructor_symbol_for(element);
        const bool has_resource_walk =
            contains_owned_resource_tir(element) ||
            has_nested_destructor(element);
        if (destructor.empty() && !has_resource_walk) return tir::Value{};
        borrow_scopes_.emplace_back();
        const tir::Value address =
            lower_expression(*call.arguments().front(), function);
        if (!address.is_valid()) {
          emit_end_borrows(function);
          borrow_scopes_.pop_back();
          return tir::Value{};
        }
        if (!destructor.empty()) {
          tir::Op call_op;
          call_op.kind = tir::OpKind::Call;
          call_op.location = call.location();
          call_op.callee = destructor;
          call_op.arguments.push_back(address);
          function.add_operation(std::move(call_op));
        }
        tir::Value zero = function.allocate_value(Type::int_type());
        {
          tir::Op zero_op;
          zero_op.kind = tir::OpKind::ConstantInt;
          zero_op.location = call.location();
          zero_op.integer_value = 0;
          zero_op.result = zero;
          function.add_operation(std::move(zero_op));
        }
        tir::Value elem_slot = function.allocate_value(element);
        {
          tir::Op gep;
          gep.kind = tir::OpKind::GetElementPtr;
          gep.location = call.location();
          gep.lhs = address;
          gep.operand = zero;
          gep.field_index = -1;
          gep.result = elem_slot;
          function.add_operation(std::move(gep));
        }
        if (has_resource_walk) {
          tir::Value value = function.allocate_value(element);
          {
            tir::Op ld;
            ld.kind = tir::OpKind::Load;
            ld.location = call.location();
            ld.lhs = elem_slot;
            ld.result = value;
            function.add_operation(std::move(ld));
          }
          std::string release_callee;
          if (element.is_owned_string()) release_callee = "file.free_text";
          else if (element.is_dynamic_array()) release_callee = "nrq_array_free";
          else if (element.is_owned_array()) release_callee = "array.owned_release";
          else if (element.is_soa()) release_callee = "soa.owned_release";
          else if (element.is_shared_pointer()) release_callee = "memory.shared_release";
          else if (element.is_owned_pointer()) {
            release_callee = element.is_resource_pointer()
                                 ? cleanup_for_resource_domain(element.resource_domain())
                                 : std::string("memory.deallocate");
          } else {
            release_callee = "aggregate.owned_drop";
          }
          tir::Op drop_op;
          drop_op.kind = tir::OpKind::Call;
          drop_op.location = call.location();
          drop_op.callee = release_callee;
          drop_op.arguments.push_back(value);
          function.add_operation(std::move(drop_op));
        }
        tir::Value null_value = function.allocate_value(element);
        {
          tir::Op null_op;
          null_op.kind = tir::OpKind::ConstantNull;
          null_op.location = call.location();
          null_op.result = null_value;
          function.add_operation(std::move(null_op));
        }
        {
          tir::Op clear;
          clear.kind = tir::OpKind::Store;
          clear.location = call.location();
          clear.lhs = elem_slot;
          clear.operand = null_value;
          clear.result = elem_slot;
          function.add_operation(std::move(clear));
        }
        emit_end_borrows(function);
        borrow_scopes_.pop_back();
        return tir::Value{};
      }
      if (call.callee() == "print") {
        if (call.arguments().size() != 1) return tir::Value{};
        const Expr& argument = *call.arguments().front();
        if (argument.kind() == Expr::Kind::StringLiteral) {
          tir::Op op;
          op.kind = tir::OpKind::PrintString;
          op.location = call.location();
          op.string_value = static_cast<const StringLiteralExpr&>(argument).value();
          function.add_operation(std::move(op));
          return tir::Value{};
        }

        const tir::Value arg_val = lower_expression(argument, function);
        tir::Op op;
        op.kind = tir::OpKind::Print;
        op.location = call.location();
        op.operand = arg_val;
        function.add_operation(std::move(op));
        // The stream only reads the bytes, so a buffer the argument built itself
        // is released here rather than left to no one.
        if (builds_owned_text_temporary(argument))
          emit_owned_text_release(function, call.location(), arg_val);
        return tir::Value{};
      }

      if (call.callee() == "unreachable") {
        tir::Op op;
        op.kind = tir::OpKind::Unreachable;
        op.location = call.location();
        function.add_operation(std::move(op));
        return tir::Value{};
      }

      // `assert` is control flow, not a call: the condition is evaluated here and
      // a false one branches to a block that reports the failure and ends the
      // function. Keeping it in the builder means the failure path is an ordinary
      // basic block, so blocks after the assertion see the same dominators they
      // saw before it.
      if (call.callee() == "assert" && !call.arguments().empty()) {
        const tir::Value condition = lower_expression(*call.arguments()[0], function);
        tir::Value message;
        if (call.arguments().size() > 1) {
          message = lower_expression(*call.arguments()[1], function);
        } else {
          // An assertion without a message still names the failure, so the empty
          // text is passed rather than a null the runtime would have to explain.
          message = function.allocate_value(Type::string_type());
          tir::Op empty;
          empty.kind = tir::OpKind::ConstantString;
          empty.location = call.location();
          empty.result = message;
          empty.string_value = "";
          function.add_operation(std::move(empty));
        }

        const int failure_label = function.allocate_label();
        const int continue_label = function.allocate_label();
        tir::Op branch;
        branch.kind = tir::OpKind::BranchCond;
        branch.location = call.location();
        branch.operand = condition;
        branch.true_label = continue_label;
        branch.false_label = failure_label;
        function.add_operation(std::move(branch));

        tir::Op failure;
        failure.kind = tir::OpKind::Label;
        failure.label_id = failure_label;
        function.add_operation(std::move(failure));

        tir::Op report;
        report.kind = tir::OpKind::Call;
        report.location = call.location();
        report.callee = "runtime.assert_failed";
        report.arguments = {message};
        function.add_operation(std::move(report));

        tir::Op unreachable;
        unreachable.kind = tir::OpKind::Unreachable;
        unreachable.location = call.location();
        function.add_operation(std::move(unreachable));

        tir::Op resume;
        resume.kind = tir::OpKind::Label;
        resume.label_id = continue_label;
        function.add_operation(std::move(resume));
        return tir::Value{};
      }

      // `result.ok(value)` / `result.err(error)` build the canonical enum. The
      // call is the same construction `Result.Ok(value)` writes, so the value has
      // one representation and one teardown wherever it came from.
      if ((call.callee() == "result.ok" || call.callee() == "result.err") &&
          call.arguments().size() == 1 && call.type().is_result()) {
        const bool ok = call.callee() == "result.ok";
        const Type adt_type = call.type();
        int tag = ok ? 0 : 1;
        for (const AdtVariant& variant : adt_type.adt_variants()) {
          if (variant.name == (ok ? "Ok" : "Err")) tag = variant.tag;
        }
        const Expr& argument = *call.arguments()[0];
        const tir::Value payload = lower_expression(argument, function);
        // The payload becomes the enum's field, so the binding it came from stops
        // owning it here.
        if (argument.transfers_ownership() &&
            argument.kind() == Expr::Kind::Name) {
          const tir::Value slot = lookup_slot(
              static_cast<const NameExpr&>(argument).name());
          if (slot.is_valid() && conditional_depth_ == 0)
            suppress_automatic_cleanup(slot);
        }
        tir::Value built = function.allocate_value(adt_type);
        tir::Op construct;
        construct.kind = tir::OpKind::AdtConstruct;
        construct.location = call.location();
        construct.integer_value = tag;
        construct.aggregate_elements = {payload};
        construct.result = built;
        function.add_operation(std::move(construct));
        return built;
      }

      // `value?` is the one place an early return is not a `return`: the error
      // leaves through the caller's return path, and every scope's teardown runs
      // first, in the same LIFO order a plain `return` would produce.
      if (call.callee() == "result.propagate" && call.arguments().size() == 1 &&
          current_function_ != nullptr) {
        const Type boxed = call.arguments()[0]->type();
        const Type enclosing = current_function_->return_type();
        if (boxed.is_result() && enclosing.is_result()) {
          const tir::Value result =
              lower_expression(*call.arguments()[0], function);
          // A binding is consumed by the propagation: the error or the payload
          // leaves the enum for the caller, so the binding's own teardown stands
          // down rather than releasing a buffer that just left.
          if (call.arguments()[0]->kind() == Expr::Kind::Name)
            suppress_automatic_cleanup(lookup_slot(
                static_cast<const NameExpr&>(*call.arguments()[0]).name()));
          const int ok_tag = result_variant_tag(boxed, "Ok", 0);
          const int err_tag = result_variant_tag(boxed, "Err", 1);

          const tir::Value observed = function.allocate_value(Type::i32_type());
          tir::Op tag_op;
          tag_op.kind = tir::OpKind::AdtTag;
          tag_op.location = call.location();
          tag_op.operand = result;
          tag_op.result = observed;
          function.add_operation(std::move(tag_op));

          tir::Value expected_ok = function.allocate_value(Type::i32_type());
          tir::Op ok_constant;
          ok_constant.kind = tir::OpKind::ConstantInt;
          ok_constant.location = call.location();
          ok_constant.integer_value = ok_tag;
          ok_constant.result = expected_ok;
          function.add_operation(std::move(ok_constant));

          tir::Value matches = function.allocate_value(Type::bool_type());
          tir::Op compare;
          compare.kind = tir::OpKind::Binary;
          compare.location = call.location();
          compare.binary_op = tir::BinaryOp::Equal;
          compare.lhs = observed;
          compare.rhs = expected_ok;
          compare.result = matches;
          function.add_operation(std::move(compare));

          const int ok_label = function.allocate_label();
          const int err_label = function.allocate_label();
          tir::Op branch;
          branch.kind = tir::OpKind::BranchCond;
          branch.location = call.location();
          branch.operand = matches;
          branch.true_label = ok_label;
          branch.false_label = err_label;
          function.add_operation(std::move(branch));

          tir::Op failure;
          failure.kind = tir::OpKind::Label;
          failure.label_id = err_label;
          function.add_operation(std::move(failure));

          // Nothing may outlive this frame, so the deferred calls, the automatic
          // releases and the CDMM region exits all run before the error leaves.
          emit_deferred_from(0, function);

          tir::Value extracted = function.allocate_value(boxed.result_error_type());
          tir::Op project_error;
          project_error.kind = tir::OpKind::AdtProject;
          project_error.location = call.location();
          project_error.operand = result;
          project_error.integer_value = err_tag;
          project_error.field_index = 0;
          project_error.result = extracted;
          function.add_operation(std::move(project_error));

          tir::Value out = function.allocate_value(enclosing);
          tir::Op construct;
          construct.kind = tir::OpKind::AdtConstruct;
          construct.location = call.location();
          construct.integer_value = result_variant_tag(enclosing, "Err", 1);
          construct.aggregate_elements = {extracted};
          construct.result = out;
          function.add_operation(std::move(construct));

          tir::Op leave;
          leave.kind = tir::OpKind::Return;
          leave.location = call.location();
          leave.operand = out;
          function.add_operation(std::move(leave));

          tir::Op resume;
          resume.kind = tir::OpKind::Label;
          resume.label_id = ok_label;
          function.add_operation(std::move(resume));

          tir::Value payload = function.allocate_value(boxed.result_value_type());
          tir::Op project_payload;
          project_payload.kind = tir::OpKind::AdtProject;
          project_payload.location = call.location();
          project_payload.operand = result;
          project_payload.integer_value = ok_tag;
          project_payload.field_index = 0;
          project_payload.result = payload;
          function.add_operation(std::move(project_payload));
          return payload;
        }
      }

      if (call.is_adt_constructor()) {
        std::vector<tir::Value> payload_vals;
        payload_vals.reserve(call.arguments().size());
        for (const ExprPtr& arg : call.arguments()) {
          TransferContextGuard guard(transfer_context_, tir::TransferKind::Field);
          const tir::Value v = lower_expression(*arg, function);
          const bool moves_resource =
              arg->transfers_ownership() || arg->type().is_owned_string() ||
              arg->type().is_dynamic_array() || contains_owned_array(arg->type());
          if (moves_resource && arg->kind() == Expr::Kind::Name) {
            const tir::Value slot =
                lookup_slot(static_cast<const NameExpr&>(*arg).name());
            if (slot.is_valid()) {
              if (conditional_depth_ == 0) suppress_automatic_cleanup(slot);
              if (!arg->transfers_ownership()) {
                tir::Value null_value = function.allocate_value(slot.type);
                tir::Op null_op;
                null_op.kind = tir::OpKind::ConstantNull;
                null_op.location = arg->location();
                null_op.result = null_value;
                function.add_operation(std::move(null_op));
                tir::Op clear;
                clear.kind = tir::OpKind::Store;
                clear.location = arg->location();
                clear.lhs = slot;
                clear.operand = null_value;
                clear.result = slot;
                function.add_operation(std::move(clear));
              }
            }
          }
          payload_vals.push_back(v);
        }
        const Type adt_ty = call.adt_type();
        tir::Value result = function.allocate_value(
            adt_ty,
            contains_owned_array(adt_ty) ? ValueOwnership::Owned
                                         : ValueOwnership::Trivial);
        tir::Op op;
        op.kind = tir::OpKind::AdtConstruct;
        op.location = call.location();
        op.integer_value = call.adt_variant_tag();
        op.aggregate_elements = std::move(payload_vals);
        op.result = result;
        function.add_operation(std::move(op));
        return result;
      }

      if (call.is_adt_builtin_method()) {
        return lower_adt_method_call(call, function);
      }

      // `r.is_ok()`, `r.is_err()`, `r.unwrap()` and `r.unwrap_err()` read the box
      // in place. The last two abort through the panic path when the half they
      // want is not the live one, which is why they need no error handling of
      // their own.
      if (call.arguments().empty()) {
        const std::size_t dot = call.callee().rfind('.');
        if (dot != std::string::npos) {
          const std::string member = call.callee().substr(dot + 1);
          const bool inspection = member == "is_ok" || member == "is_err" ||
                                  member == "unwrap" || member == "unwrap_err";
          if (inspection) {
            const tir::Value slot = lookup_slot(call.callee().substr(0, dot));
            const tir::Value box =
                slot.is_valid() ? load_value(function, call.location(), slot) : slot;
            if (box.is_valid() && box.type.is_result()) {
              tir::Value payload = lower_result_operation(call, box, function);
              // `unwrap` and `unwrap_err` consume the box: the payload leaves it
              // and becomes the caller's value, so the scope's cleanup must not
              // release it a second time. The box is emptied in place, exactly
              // like every other move out of a binding.
              if (payload.is_valid() &&
                  (member == "unwrap" || member == "unwrap_err") &&
                  slot.is_valid() && conditional_depth_ == 0) {
                suppress_automatic_cleanup(slot);
                tir::Value empty = function.allocate_value(slot.type);
                tir::Op clear_op;
                clear_op.kind = tir::OpKind::ConstantNull;
                clear_op.location = call.location();
                clear_op.result = empty;
                function.add_operation(std::move(clear_op));
                tir::Op store;
                store.kind = tir::OpKind::Store;
                store.location = call.location();
                store.lhs = slot;
                store.operand = empty;
                store.result = slot;
                function.add_operation(std::move(store));
              }
              return payload;
            }
          }
        }
      }

      // The same four operations written after a value instead of a binding:
      // `divide(10, 0).is_err()` inspects the Result the call just produced.
      if (call.receiver() != nullptr && call.arguments().empty()) {
        const std::string& member = call.callee();
        if (member == "is_ok" || member == "is_err" || member == "unwrap" ||
            member == "unwrap_err") {
          const tir::Value box = lower_expression(*call.receiver(), function);
          if (box.is_valid() && box.type.is_result())
            return lower_result_operation(call, box, function);
        }
      }

      // `memory.array_append(values, element)` grows the array held in the
      // binding's slot. The first argument names the binding, so it is not
      // lowered as a value: the operation writes the grown header into that
      // slot, which is the storage the destructor reads at scope exit.
      if (call.callee() == "memory.array_append" &&
          call.arguments().size() == 2 &&
          call.arguments()[0]->kind() == Expr::Kind::Name) {
        const tir::Value slot = lookup_slot(
            static_cast<const NameExpr&>(*call.arguments()[0]).name());
        if (!slot.is_valid() || !slot.type.is_dynamic_array()) {
          diagnostics_.error(kUnresolvedSymbol, call.location(),
                             "internal: append target has no dynamic array slot");
          return tir::Value{};
        }
        const tir::Value element =
            lower_expression(*call.arguments()[1], function);
        // An owned element belongs to the array now, so this scope's automatic
        // cleanup for the source stands down: the array's destructor is what
        // releases the element, element by element.
        if (call.arguments()[1]->transfers_ownership() &&
            call.arguments()[1]->kind() == Expr::Kind::Name)
          suppress_automatic_cleanup(
              lookup_slot(static_cast<const NameExpr&>(*call.arguments()[1])
                              .name()));
        tir::Value result = function.allocate_value(
            call.type().is_valid() ? call.type() : Type::int_type());
        tir::Op append;
        append.kind = tir::OpKind::ArrayAppend;
        append.location = call.location();
        append.lhs = slot;
        append.operand = element;
        append.result = result;
        function.add_operation(std::move(append));
        return result;
      }

      std::vector<tir::Value> arg_vals;
      // `instance.method(...)` is `Class_method(&instance, ...)`: the instance is
      // the implicit first argument, addressed rather than copied so the method
      // acts on the object the caller owns.
      if (call.is_method_call() && call.receiver() != nullptr &&
          is_interface_object(call.receiver()->type())) {
        return lower_interface_method_call(call, function);
      }
      if (call.is_method_call() && call.receiver() != nullptr) {
        // A pointer receiver already is the instance's address; a value receiver is
        // addressed by the slot that holds it.
        const tir::Value self_ptr =
            call.receiver()->type().is_pointer()
                ? lower_expression(*call.receiver(), function)
                : resolve_lvalue_ptr(*call.receiver(), function);
        if (!self_ptr.is_valid()) return tir::Value{};
        arg_vals.push_back(self_ptr);
      }
      // Temporary borrows created for call arguments (such as `&list` passed to
      // `list_push`) end as soon as the call finishes unless the call returns a
      // borrow/view tied to an argument. Ending them here lets the caller move
      // the borrowed binding immediately on the next statement.
      const bool scoped_call_borrows =
          call.ownership() != ValueOwnership::Borrowed &&
          call.ownership() != ValueOwnership::MutableBorrowed &&
          !call.type().is_array_view();
      struct CallBorrowScopeGuard {
        TirBuilder* builder;
        tir::Function* fn;
        bool active;
        ~CallBorrowScopeGuard() {
          if (active) {
            builder->emit_end_borrows(*fn);
            builder->borrow_scopes_.pop_back();
          }
        }
      };
      if (scoped_call_borrows) borrow_scopes_.emplace_back();
      CallBorrowScopeGuard call_borrow_guard{this, &function, scoped_call_borrows};

      const bool release_call = is_release_callee(
          call.has_resolved_symbol() ? call.resolved_symbol() : call.callee());
      const bool previous_release_argument = lowering_release_argument_;
      lowering_release_argument_ = release_call;
      for (std::size_t argument_index = 0; argument_index < call.arguments().size();
           ++argument_index) {
        const ExprPtr& argument = call.arguments()[argument_index];
        TransferContextGuard guard(transfer_context_, tir::TransferKind::Argument);
        const tir::Value value = lower_coerced(
            *argument, call_argument_type(call, argument_index), function);
        // A transferred owner belongs to the callee now: its cleanup runs there,
        // so this scope's automatic cleanup for that slot must stand down or the
        // buffer is released twice.
        if (argument->transfers_ownership() &&
            argument->kind() == Expr::Kind::Name) {
          const tir::Value slot = lookup_slot(
              static_cast<const NameExpr&>(*argument).name());
          if (slot.is_valid()) {
            for (auto& scope : deferred_expressions_)
              for (auto& pending : scope)
                if (pending.automatic && pending.active &&
                    pending.owner_slot.is_valid() &&
                    pending.owner_slot.id == slot.id)
                  pending.active = false;
            if (current_function_ != nullptr)
              if (tir::DestructionObligation* obligation =
                      current_function_->pending_obligation_for_owner(slot))
                obligation->discharged = true;
          }
        }
        arg_vals.push_back(value);
      }
      lowering_release_argument_ = previous_release_argument;

      // An `out` aggregate crosses the boundary as the address of the caller's
      // binding: C fills the header in place, so there is no value to pass. The
      // buffer it installs belongs to the foreign allocator, so this binding's
      // release is retargeted to the FFI deallocator - both the pending cleanup
      // and the obligation that verification compares it against.
      if (call.is_external_call()) {
        for (size_t index = 0; index < arg_vals.size(); ++index) {
          if (!call.is_external_out_parameter(index)) continue;
          const Expr& argument = *call.arguments()[index];
          if (argument.kind() != Expr::Kind::Name) continue;
          const tir::Value slot =
              lookup_slot(static_cast<const NameExpr&>(argument).name());
          if (!slot.is_valid()) continue;
          arg_vals[index] = slot;
          for (auto& scope : deferred_expressions_)
            for (auto& pending : scope)
              if (pending.automatic && pending.active &&
                  pending.owner_slot.is_valid() &&
                  pending.owner_slot.id == slot.id)
                pending.callee = "nrq_ffi_free";
          if (current_function_ != nullptr)
            if (tir::DestructionObligation* obligation =
                    current_function_->pending_obligation_for_owner(slot))
              obligation->release = "nrq_ffi_free";
        }
      }

      // `task.__await_prepare_stmt(expr)` evaluates any operand for side effects;
      // if it is not a `Task<T>` handle, return 0 so plain Phase 10 awaits stay
      // scheduler-free when driven manually via `.resume()`.
      if (call.callee() == "task.__await_prepare_stmt" &&
          call.arguments().size() == 1 &&
          !call.arguments()[0]->type().is_task()) {
        tir::Value zero = function.allocate_value(Type::int_type());
        tir::Op c0;
        c0.kind = tir::OpKind::ConstantInt;
        c0.location = call.location();
        c0.result = zero;
        c0.integer_value = 0;
        function.add_operation(std::move(c0));
        return zero;
      }

      // `length(value)` is the call spelling of the `.length` property.
      if (call.callee() == "length" && arg_vals.size() == 1) {
        tir::Value result = function.allocate_value(
            call.type().is_valid() ? call.type() : Type::int_type());
        tir::Op length;
        length.kind = tir::OpKind::Length;
        length.location = call.location();
        length.operand = arg_vals.front();
        length.result = result;
        function.add_operation(std::move(length));
        if (!denotes_existing_storage(*call.arguments().front()))
          release_owned_value(arg_vals.front().type, arg_vals.front(),
                              call.location(), function);
        return result;
      }

      tir::Value result;
      if (call.type().is_valid() && !call.type().is_void()) {
        result = function.allocate_value(call.type(), call.ownership(),
                                        call.arena_id(), call.arena_kind());
      }

      // A buffer an argument built for this call is borrowed by the callee for
      // the duration of the call, so the caller still owns it and releases it
      // afterwards - an argument is never the callee's destruction duty. A
      // method call prepends the receiver to `arg_vals`, so the written argument
      // at index `i` lives at `i + argument_offset`, not at `i`.
      const std::size_t argument_offset =
          arg_vals.size() - call.arguments().size();
      std::vector<tir::Value> released_arguments;
      for (std::size_t index = 0;
           index < call.arguments().size() && index + argument_offset < arg_vals.size();
           ++index) {
        if (builds_owned_text_temporary(*call.arguments()[index]) &&
            !call.arguments()[index]->transfers_ownership())
          released_arguments.push_back(arg_vals[index + argument_offset]);
      }

      tir::Op op;
      op.kind = tir::OpKind::Call;
      op.location = call.location();
      // Prefer the symbol semantic analysis resolved; builtins keep their
      // spelling because they lower to runtime entry points directly.
      op.callee = call.has_resolved_symbol() ? call.resolved_symbol() : call.callee();
      op.arguments = std::move(arg_vals);
      op.result = result;
      if (call.is_external_call()) {
        op.external_call = true;
        op.external_parameter_types = call.external_parameter_types();
        op.external_variadic = call.is_external_variadic();
        op.external_fixed_parameter_count = call.external_fixed_parameter_count();
        op.external_calling_convention = call.external_calling_convention();
      }
      function.add_operation(std::move(op));
      emit_call_site_verification_markers(call, function);
      for (const tir::Value& temporary : released_arguments)
        emit_owned_text_release(function, call.location(), temporary);
      return result;
    }
    case Expr::Kind::ArrayLiteral: {
      const auto& arr = static_cast<const ArrayLiteralExpr&>(expr);
      const Type arr_type = expr.type().is_valid() ? expr.type()
          : (arr.elements().empty() ? Type::error()
             : Type::array_type(arr.elements()[0]->type(), arr.elements().size()));

      // Alloca for the entire array on the stack.
      tir::Value arr_slot = function.allocate_value(arr_type);
      {
        tir::Op alloca;
        alloca.kind = tir::OpKind::ArrayAlloca;
        alloca.location = arr.location();
        alloca.result = arr_slot;
        alloca.slot_name = "$array_lit";
        alloca.integer_value = static_cast<long long>(arr.elements().size());
        function.add_operation(std::move(alloca));
      }

      // For each element, compute a GEP and store.
      const Type elem_target = arr_type.is_array() ? arr_type.element_type() : Type{};
      for (std::size_t i = 0; i < arr.elements().size(); ++i) {
        const tir::Value elem_val =
            elem_target.is_valid()
                ? lower_coerced(*arr.elements()[i], elem_target, function)
                : lower_expression(*arr.elements()[i], function);

        // Index constant for GEP.
        tir::Value idx_val = function.allocate_value(Type::int_type());
        {
          tir::Op idx_op;
          idx_op.kind = tir::OpKind::ConstantInt;
          idx_op.location = arr.location();
          idx_op.result = idx_val;
          idx_op.integer_value = static_cast<long long>(i);
          function.add_operation(std::move(idx_op));
        }

        const Type elem_type = arr_type.is_array() ? arr_type.element_type() : Type::error();
        if (elem_type.is_bit_packed_element()) {
          tir::Op packed;
          packed.kind = tir::OpKind::PackedArrayStore;
          packed.location = arr.location();
          packed.lhs = arr_slot;
          packed.operand = idx_val;
          packed.rhs = elem_val;
          packed.result = arr_slot;
          packed.packed_bit_width = elem_type.packed_bit_width();
          packed.packed_signed = elem_type.is_signed_integer() ? 1 : 0;
          function.add_operation(std::move(packed));
          continue;
        }

        // GEP to element pointer.
        tir::Value elem_ptr = function.allocate_value(elem_type);
        {
          tir::Op gep;
          gep.kind = tir::OpKind::GetElementPtr;
          gep.location = arr.location();
          gep.lhs = arr_slot;
          gep.operand = idx_val;
          gep.field_index = static_cast<int>(i);
          gep.result = elem_ptr;
          function.add_operation(std::move(gep));
        }

        // Store element.
        {
          tir::Op store;
          store.kind = tir::OpKind::Store;
          store.location = arr.location();
          store.lhs = elem_ptr;
          store.operand = elem_val;
          store.result = elem_ptr;
          function.add_operation(std::move(store));
        }
      }

      // Load the whole array value from the slot.
      tir::Value loaded = function.allocate_value(arr_type);
      {
        tir::Op load;
        load.kind = tir::OpKind::Load;
        load.location = arr.location();
        load.lhs = arr_slot;
        load.result = loaded;
        function.add_operation(std::move(load));
      }
      return loaded;
    }
    case Expr::Kind::TupleLiteral: {
      const auto& tup = static_cast<const TupleLiteralExpr&>(expr);
      const Type tup_type = expr.type().is_valid() ? expr.type() : Type::error();

      // Lower each element and pack into AggregatePack.
      std::vector<tir::Value> elem_vals;
      elem_vals.reserve(tup.elements().size());
      for (const ExprPtr& elem : tup.elements()) {
        elem_vals.push_back(lower_expression(*elem, function));
      }

      tir::Value result = function.allocate_value(tup_type);
      tir::Op pack;
      pack.kind = tir::OpKind::AggregatePack;
      pack.location = tup.location();
      pack.aggregate_elements = std::move(elem_vals);
      pack.result = result;
      // An owning element becomes the tuple's responsibility the same way a
      // struct field does: the pack carries the release its position needs, so
      // destroying the tuple frees what it holds and a reassignment drops the
      // value it replaces.
      if (tup_type.is_tuple()) {
        const std::vector<Type> element_types = tup_type.tuple_elements();
        for (std::size_t i = 0;
             i < tup.elements().size() && i < pack.aggregate_elements.size();
             ++i) {
          const Type element_type = i < element_types.size()
                                        ? element_types[i]
                                        : pack.aggregate_elements[i].type;
          std::string release;
          if (!managed_field_release(element_type, function,
                                     pack.aggregate_elements[i], release))
            continue;
          // A named owner moves into the element: its own cleanup stands down so
          // the tuple's teardown is the only one that releases it.
          const Expr& element = *tup.elements()[i];
          if (element.kind() == Expr::Kind::Name) {
            const tir::Value source =
                lookup_slot(static_cast<const NameExpr&>(element).name());
            if (source.is_valid()) suppress_automatic_cleanup(source);
          }
          pack.release_fields.push_back(static_cast<int>(i));
          pack.release_callees.push_back(std::move(release));
        }
      }
      function.add_operation(std::move(pack));
      return result;
    }
    case Expr::Kind::Index: {
      const auto& idx_expr = static_cast<const IndexExpr&>(expr);
      const Expr& base_expr = idx_expr.base();
      const Type base_type = base_expr.type();
      const Type result_type = expr.type().is_valid() ? expr.type() : Type::error();

      // A dynamic array owns its storage, so its elements are fetched through
      // the runtime instead of a stack GEP.
      if (base_type.is_dynamic_array() || base_type.is_owned_array() ||
          base_type.is_array_view()) {
        const tir::Value array = lower_expression(base_expr, function);
        const tir::Value index_val = lower_expression(idx_expr.index(), function);

        tir::Value element = function.allocate_value(result_type);
        tir::Op index;
        index.kind = tir::OpKind::DynamicIndex;
        index.location = idx_expr.location();
        index.lhs = array;
        index.operand = index_val;
        index.result = element;
        function.add_operation(std::move(index));
        // Indexing an owned buffer produced by an expression has no binding to
        // release it, so the temporary base ends after the element read.
        if (!denotes_existing_storage(base_expr))
          release_owned_value(base_type, array, idx_expr.location(), function);
        return element;
      }

      // A string is a byte buffer, and its `char` element is a 32-bit code unit,
      // so indexing it cannot be a load of the element type: that would read four
      // bytes where one was meant. The runtime reads the single byte and widens
      // it, which also gives an out-of-range index a defined answer.
      if (base_type.is_string()) {
        const tir::Value text = lower_expression(base_expr, function);
        const tir::Value position = lower_expression(idx_expr.index(), function);
        tir::Value byte = function.allocate_value(
            result_type.is_valid() ? result_type : Type::char_type());
        tir::Op read;
        read.kind = tir::OpKind::Call;
        read.location = idx_expr.location();
        read.callee = "string.byte_at";
        read.arguments = {text, position};
        read.result = byte;
        function.add_operation(std::move(read));
        // The byte is a plain char, so an owned text temporary used as the
        // base is released once the byte has been read.
        if (!denotes_existing_storage(base_expr))
          release_owned_value(base_type, text, idx_expr.location(), function);
        return byte;
      }

      // A sub-byte element is packed: two `int4`/`uint4` per byte and four
      // `t1` per byte, so the element is a bit field inside a byte rather than
      // a whole byte. The read shifts and masks it out.
      if (base_type.is_array() &&
          base_type.element_type().is_bit_packed_element()) {
        tir::Value base_ptr = resolve_lvalue_ptr(base_expr, function);
        if (!base_ptr.is_valid()) {
          const tir::Value array_value = lower_expression(base_expr, function);
          base_ptr = function.allocate_value(array_value.type);
          tir::Op alloca;
          alloca.kind = tir::OpKind::Alloca;
          alloca.location = base_expr.location();
          alloca.result = base_ptr;
          alloca.slot_name = "$packed_base";
          function.add_operation(std::move(alloca));
          tir::Op store;
          store.kind = tir::OpKind::Store;
          store.location = base_expr.location();
          store.lhs = base_ptr;
          store.operand = array_value;
          store.result = base_ptr;
          function.add_operation(std::move(store));
        }
        const tir::Value position =
            lower_expression(idx_expr.index(), function);
        emit_memory_obligation_at(idx_expr.location(), function,
                                  tir::Value{}, position);
        tir::Value loaded = function.allocate_value(result_type);
        tir::Op read;
        read.kind = tir::OpKind::PackedArrayLoad;
        read.location = idx_expr.location();
        read.lhs = base_ptr;
        read.operand = position;
        read.result = loaded;
        read.packed_bit_width =
            base_type.element_type().packed_bit_width();
        read.packed_signed =
            base_type.element_type().is_signed_integer() ? 1 : 0;
        function.add_operation(std::move(read));
        return loaded;
      }

      // A fixed array lives in storage, so it is indexed through its address.
      // GEP on the loaded array value itself would be invalid IR.
      tir::Value base_val;
      if (base_type.is_array()) {
        base_val = resolve_lvalue_ptr(base_expr, function);
        if (!base_val.is_valid()) {
          // Not an lvalue (for example an array literal): give it a slot first.
          const tir::Value array_value = lower_expression(base_expr, function);
          base_val = function.allocate_value(array_value.type);

          tir::Op alloca;
          alloca.kind = tir::OpKind::Alloca;
          alloca.location = base_expr.location();
          alloca.result = base_val;
          alloca.slot_name = "$index_base";
          function.add_operation(std::move(alloca));

          tir::Op store;
          store.kind = tir::OpKind::Store;
          store.location = base_expr.location();
          store.lhs = base_val;
          store.operand = array_value;
          store.result = base_val;
          function.add_operation(std::move(store));
        }
      } else {
        base_val = lower_expression(base_expr, function);
      }

      const tir::Value index_val = lower_expression(idx_expr.index(), function);
      emit_memory_obligation_at(
          idx_expr.location(), function,
          base_type.is_pointer() ? base_val : tir::Value{}, index_val);

      // GEP to the element pointer.
      tir::Value elem_ptr = function.allocate_value(
          result_type, ValueOwnership::Trivial, base_val.arena_id,
          base_val.arena_kind);
      {
        tir::Op gep;
        gep.kind = tir::OpKind::GetElementPtr;
        gep.location = idx_expr.location();
        gep.lhs = base_val;
        gep.operand = index_val;
        gep.field_index = -1;  // dynamic index
        gep.result = elem_ptr;
        function.add_operation(std::move(gep));
      }

      // Load value from pointer.
      tir::Value loaded = function.allocate_value(
          result_type, expr.transfers_ownership() ? expr.ownership()
                                                  : ValueOwnership::Trivial);
      {
        tir::Op load;
        load.kind = tir::OpKind::Load;
        load.location = idx_expr.location();
        load.lhs = elem_ptr;
        load.result = loaded;
        function.add_operation(std::move(load));
      }
      if (expr.transfers_ownership() && !lowering_deferred_argument_) {
        if (base_type.is_array()) {
          tir::Value empty = function.allocate_value(result_type);
          tir::Op clear_value;
          clear_value.kind = tir::OpKind::ConstantNull;
          clear_value.location = idx_expr.location();
          clear_value.result = empty;
          function.add_operation(std::move(clear_value));
          tir::Op clear_slot;
          clear_slot.kind = tir::OpKind::Store;
          clear_slot.location = idx_expr.location();
          clear_slot.lhs = elem_ptr;
          clear_slot.operand = empty;
          clear_slot.result = elem_ptr;
          function.add_operation(std::move(clear_slot));
          apply_drop_guards(idx_expr, false, function, idx_expr.location());
        }
        if (loaded.ownership == ValueOwnership::Owned ||
            loaded.ownership == ValueOwnership::Shared) {
          tir::Value moved;
          TransferContextGuard guard(transfer_context_,
                                     tir::TransferKind::Field);
          emit_move(loaded, function, idx_expr.location(), moved);
          loaded = moved;
        }
      }
      return loaded;
    }
    case Expr::Kind::MemberAccess: {
      const auto& mem = static_cast<const MemberAccessExpr&>(expr);
      // `Color.Red` is a constant: the checker resolved the variant, so no base is
      // evaluated and no field is addressed.
      if (mem.is_enum_variant()) {
        tir::Value constant = function.allocate_value(expr.type());
        tir::Op op;
        op.kind = tir::OpKind::ConstantInt;
        op.location = mem.location();
        op.integer_value = mem.enum_value();
        op.result = constant;
        function.add_operation(std::move(op));
        return constant;
      }
      if (mem.is_adt_unit_variant()) {
        const Type adt_ty = mem.adt_type();
        tir::Value constructed = function.allocate_value(adt_ty, mem.ownership());
        tir::Op op;
        op.kind = tir::OpKind::AdtConstruct;
        op.location = mem.location();
        op.integer_value = mem.adt_variant_tag();
        op.result = constructed;
        function.add_operation(std::move(op));
        return constructed;
      }
      if (mem.folded_constant().is_valid()) {
        const FoldedConstant& fc = mem.folded_constant();
        Type const_type = expr.type().is_valid() ? expr.type() : Type::int_type();
        return lower_folded_constant(fc, const_type, mem.location(), function);
      }
      // `ps[i].field` addresses one column element: the column base is scaled by the
      // element count, which only the lowering can read, so the pair is one op.
      if (mem.base().kind() == Expr::Kind::Index) {
        const auto& row = static_cast<const IndexExpr&>(mem.base());
        if (row.base().type().is_soa()) {
          const Type column_type = expr.type().is_valid() ? expr.type() : Type::error();
          int column = -1;
          const auto& fields = row.base().type().soa_element().struct_fields();
          for (std::size_t field = 0; field < fields.size(); ++field)
            if (fields[field].first == mem.member()) { column = static_cast<int>(field); break; }
          if (column < 0) return tir::Value{};
          tir::Value container = lower_expression(row.base(), function);
          tir::Value row_index = lower_expression(row.index(), function);
          if (!container.is_valid() || !row_index.is_valid()) return tir::Value{};
          tir::Value column_ptr = function.allocate_value(column_type);
          tir::Op address;
          address.kind = tir::OpKind::SoaColumnPtr;
          address.location = mem.location();
          address.lhs = container;
          address.operand = row_index;
          address.field_index = column;
          address.string_value = mem.member();
          address.result = column_ptr;
          function.add_operation(std::move(address));
          tir::Value loaded = function.allocate_value(column_type);
          tir::Op load;
          load.kind = tir::OpKind::Load;
          load.location = mem.location();
          load.lhs = column_ptr;
          load.result = loaded;
          function.add_operation(std::move(load));
          return loaded;
        }
      }
      const Type result_type = expr.type().is_valid() ? expr.type() : Type::error();
      const bool is_builtin_length_query =
          (mem.member() == "length" || mem.member() == "capacity") &&
          (mem.base().type().is_dynamic_array() || mem.base().type().is_string() ||
           mem.base().type().is_owned_array() || mem.base().type().is_array_view());
      // When moving an owned field out of a non-pointer lvalue (such as
      // `s.field`, `(*get_ptr()).field`, or `arr[next_idx()].field`), resolve
      // the field address once and load+null through it directly rather than
      // lowering `mem.base()` twice (once for AggregateExtract and a second
      // time inside `resolve_lvalue_ptr`).
      if (expr.transfers_ownership() && !lowering_deferred_argument_ &&
          !mem.base().type().is_pointer() && !is_builtin_length_query) {
        const tir::Value field_ptr = resolve_lvalue_ptr(mem, function);
        if (field_ptr.is_valid()) {
          tir::Value result =
              function.allocate_value(result_type, expr.ownership());
          {
            tir::Op load;
            load.kind = tir::OpKind::Load;
            load.location = mem.location();
            load.lhs = field_ptr;
            load.result = result;
            function.add_operation(std::move(load));
          }
          {
            tir::Value empty = function.allocate_value(result_type);
            tir::Op clear_value;
            clear_value.kind = tir::OpKind::ConstantNull;
            clear_value.location = mem.location();
            clear_value.result = empty;
            function.add_operation(std::move(clear_value));
            tir::Op clear_field;
            clear_field.kind = tir::OpKind::Store;
            clear_field.location = mem.location();
            clear_field.lhs = field_ptr;
            clear_field.operand = empty;
            clear_field.result = field_ptr;
            function.add_operation(std::move(clear_field));
          }
          apply_drop_guards(mem, false, function, mem.location());
          if (result.ownership == ValueOwnership::Owned ||
              result.ownership == ValueOwnership::Shared) {
            tir::Value moved;
            TransferContextGuard guard(transfer_context_, tir::TransferKind::Field);
            emit_move(result, function, mem.location(), moved);
            result = moved;
          }
          return result;
        }
      }
      tir::Value base_val = lower_expression(mem.base(), function);
      // A field read through a pointer - `self.x` inside a method - addresses the
      // field inside the pointee and loads it: the one dereference the source did
      // not spell, and the reason the read is a GEP rather than an extract.
      if (base_val.is_valid() && base_val.type.is_pointer() &&
          base_val.type.element_type().is_struct()) {
        emit_memory_obligation_at(mem.location(), function, base_val,
                                  tir::Value{});
        const Type pointee = base_val.type.element_type();
        const Type field_type = expr.type().is_valid() ? expr.type() : Type::error();
        int member_index = -1;
        for (size_t index = 0; index < pointee.struct_fields().size(); ++index) {
          if (pointee.struct_fields()[index].first == mem.member()) {
            member_index = static_cast<int>(index);
            break;
          }
        }
        tir::Value field_ptr = function.allocate_value(field_type);
        tir::Op gep;
        gep.kind = tir::OpKind::GetElementPtr;
        gep.location = mem.location();
        gep.lhs = base_val;
        gep.field_index = member_index;
        gep.string_value = mem.member();
        gep.result = field_ptr;
        function.add_operation(std::move(gep));
        const bool temporary_owned_pointer =
            base_val.type.is_owned_pointer() &&
            !denotes_existing_storage(mem.base());
        const bool field_has_resources =
            contains_owned_resource_tir(field_type) ||
            has_nested_destructor(field_type) ||
            !destructor_symbol_for(field_type).empty();
        const bool temporary_field_owner = temporary_owned_pointer &&
            field_has_resources && expr.ownership() == ValueOwnership::Owned;
        const ValueOwnership loaded_ownership =
            (expr.transfers_ownership() || temporary_field_owner ||
             (temporary_owned_pointer &&
              expr.ownership() == ValueOwnership::Shared))
                ? expr.ownership() : ValueOwnership::Trivial;
        tir::Value loaded = function.allocate_value(field_type, loaded_ownership);
        tir::Op load;
        load.kind = tir::OpKind::Load;
        load.location = mem.location();
        load.lhs = field_ptr;
        load.result = loaded;
        function.add_operation(std::move(load));
        const bool transfer_field = expr.transfers_ownership() &&
            (!lowering_deferred_argument_ || temporary_owned_pointer);
        const bool clear_temporary_field =
            temporary_field_owner ||
            (temporary_owned_pointer && expr.transfers_ownership());
        if (transfer_field || clear_temporary_field) {
          tir::Value empty = function.allocate_value(field_type);
          tir::Op clear_value;
          clear_value.kind = tir::OpKind::ConstantNull;
          clear_value.location = mem.location();
          clear_value.result = empty;
          function.add_operation(std::move(clear_value));
          tir::Op clear_field;
          clear_field.kind = tir::OpKind::Store;
          clear_field.location = mem.location();
          clear_field.lhs = field_ptr;
          clear_field.operand = empty;
          clear_field.result = field_ptr;
          function.add_operation(std::move(clear_field));
          apply_drop_guards(mem, false, function, mem.location());
          // Moving a capture out of a closure environment makes that field
          // dead for the environment's own destructor. The field's liveness
          // word lives beside the captures in the synthesized env struct.
          if (pointee.struct_name().rfind("ClosureEnv_", 0) == 0 &&
              member_index >= 0) {
            const std::string alive_name =
                "__nrq_alive_" + std::to_string(member_index);
            int alive_index = -1;
            for (size_t index = 0; index < pointee.struct_fields().size();
                 ++index) {
              if (pointee.struct_fields()[index].first == alive_name) {
                alive_index = static_cast<int>(index);
                break;
              }
            }
            if (alive_index >= 0) {
              tir::Value alive_ptr = function.allocate_value(Type::bool_type());
              tir::Op alive_gep;
              alive_gep.kind = tir::OpKind::GetElementPtr;
              alive_gep.location = mem.location();
              alive_gep.lhs = base_val;
              alive_gep.field_index = alive_index;
              alive_gep.string_value = alive_name;
              alive_gep.result = alive_ptr;
              function.add_operation(std::move(alive_gep));
              tir::Value dead = function.allocate_value(Type::bool_type());
              tir::Op dead_const;
              dead_const.kind = tir::OpKind::ConstantInt;
              dead_const.location = mem.location();
              dead_const.result = dead;
              dead_const.integer_value = 0;
              function.add_operation(std::move(dead_const));
              tir::Op clear_alive;
              clear_alive.kind = tir::OpKind::Store;
              clear_alive.location = mem.location();
              clear_alive.lhs = alive_ptr;
              clear_alive.operand = dead;
              clear_alive.result = alive_ptr;
              function.add_operation(std::move(clear_alive));
            }
          }
          if (loaded.ownership == ValueOwnership::Owned ||
              (transfer_field && loaded.ownership == ValueOwnership::Shared)) {
            tir::Value moved;
            TransferContextGuard guard(transfer_context_, tir::TransferKind::Field);
            emit_move(loaded, function, mem.location(), moved);
            loaded = moved;
          }
          // A field moved out of an owned pointer temporary is now independent.
          // Clear it above, then release the temporary pointee and any remaining
          // managed fields. Named pointers remain owned by their binding.
        }
        // A pointer temporary owns the pointee for this access only. Transfer
        // owned fields above before destroying the remainder; scalar and
        // borrowed reads need no field mutation, but still end the temporary's
        // pointee lifetime here. A named pointer is left to its binding.
        if (temporary_owned_pointer) {
          const bool must_preserve_borrow =
              expr.ownership() == ValueOwnership::Borrowed ||
              expr.ownership() == ValueOwnership::MutableBorrowed ||
              expr.ownership() == ValueOwnership::Shared ||
              lowering_deferred_argument_;
          if (!clear_temporary_field && must_preserve_borrow) {
            // The loaded field may be a borrow into the pointee. Keep its owner
            // alive until the enclosing call/defer and other uses in this scope
            // finish; releasing it here would hand a dangling argument onward.
            DeferredCall cleanup;
            cleanup.callee = base_val.type.is_resource_pointer()
                ? cleanup_for_resource_domain(base_val.type.resource_domain())
                : "memory.deallocate";
            cleanup.location = mem.location();
            cleanup.arguments.push_back(base_val);
            deferred_expressions_.back().push_back(std::move(cleanup));
          } else {
            release_owned_value(base_val.type, base_val, mem.location(), function);
          }
        }
        return loaded;
      }
      const int field_idx = mem.is_tuple_access() ? mem.tuple_index() : -1;

      // A field read out of an rvalue aggregate (a call result, literal or match
      // value) has no binding to outlive the access. Spill the produced
      // aggregate, take the field as an owned value, null the field when it owns
      // storage, then release what remains: the extracted value is the only
      // owner left and the temporary's other fields are not orphaned.
      if (base_val.is_valid() && !base_val.type.is_pointer() &&
          !is_builtin_length_query && !denotes_existing_storage(mem.base()) &&
          (base_val.type.is_struct() || base_val.type.is_tuple()) &&
          (contains_owned_resource_tir(base_val.type) ||
           has_nested_destructor(base_val.type) ||
           !destructor_symbol_for(base_val.type).empty())) {
        int field_index = mem.is_tuple_access() ? mem.tuple_index() : -1;
        if (!mem.is_tuple_access() && base_val.type.is_struct()) {
          const auto& fields = base_val.type.struct_fields();
          for (std::size_t index = 0; index < fields.size(); ++index) {
            if (fields[index].first == mem.member()) {
              field_index = static_cast<int>(index);
              break;
            }
          }
        }
        if (field_index >= 0) {
          tir::Value slot = function.allocate_value(base_val.type);
          {
            tir::Op alloca_op;
            alloca_op.kind = tir::OpKind::Alloca;
            alloca_op.location = mem.location();
            alloca_op.result = slot;
            alloca_op.slot_name = "$rvalue_aggregate";
            function.add_operation(std::move(alloca_op));
          }
          {
            tir::Op store;
            store.kind = tir::OpKind::Store;
            store.location = mem.location();
            store.lhs = slot;
            store.operand = base_val;
            store.result = slot;
            function.add_operation(std::move(store));
          }
          tir::Value field_ptr = function.allocate_value(result_type);
          {
            tir::Op gep;
            gep.kind = tir::OpKind::GetElementPtr;
            gep.location = mem.location();
            gep.lhs = slot;
            gep.field_index = field_index;
            gep.string_value = mem.member();
            gep.result = field_ptr;
            function.add_operation(std::move(gep));
          }
          const ValueOwnership field_ownership =
              expr.ownership() != ValueOwnership::Trivial ||
                      !contains_owned_resource_tir(result_type)
                  ? expr.ownership()
                  : ValueOwnership::Owned;
          tir::Value result =
              function.allocate_value(result_type, field_ownership);
          {
            tir::Op load;
            load.kind = tir::OpKind::Load;
            load.location = mem.location();
            load.lhs = field_ptr;
            load.result = result;
            function.add_operation(std::move(load));
          }
          const bool field_has_destructor =
              contains_owned_resource_tir(result_type) ||
              !destructor_symbol_for(result_type).empty() ||
              has_nested_destructor(result_type);
          if (field_has_destructor) {
            tir::Value empty = function.allocate_value(result_type);
            tir::Op clear_value;
            clear_value.kind = tir::OpKind::ConstantNull;
            clear_value.location = mem.location();
            clear_value.result = empty;
            function.add_operation(std::move(clear_value));
            tir::Op clear_field;
            clear_field.kind = tir::OpKind::Store;
            clear_field.location = mem.location();
            clear_field.lhs = field_ptr;
            clear_field.operand = empty;
            clear_field.result = field_ptr;
            function.add_operation(std::move(clear_field));
          }
          tir::Value remainder = load_value(function, mem.location(), slot);
          const std::vector<int> suppressed_path{field_index};
          release_owned_value(base_val.type, remainder, mem.location(), function,
                               &suppressed_path);
          if (expr.transfers_ownership() &&
              (result.ownership == ValueOwnership::Owned ||
               result.ownership == ValueOwnership::Shared)) {
            tir::Value moved;
            TransferContextGuard guard(transfer_context_,
                                      tir::TransferKind::Field);
            emit_move(result, function, mem.location(), moved);
            result = moved;
          }
          return result;
        }
      }

      // A dynamic array's length and capacity are its second and third words, so
      // the property read is a field extraction of the value the program
      // already holds, never a runtime query. An rvalue array produced for the
      // query has no binding, so it is released once the count is read.
      if (base_val.type.is_dynamic_array() &&
          (mem.member() == "length" || mem.member() == "capacity")) {
        tir::Value result = function.allocate_value(result_type);
        tir::Op extract;
        extract.kind = tir::OpKind::AggregateExtract;
        extract.location = mem.location();
        extract.operand = base_val;
        extract.field_index = mem.member() == "length" ? 1 : 2;
        extract.string_value = mem.member();
        extract.result = result;
        function.add_operation(std::move(extract));
        if (!denotes_existing_storage(mem.base()))
          release_owned_value(base_val.type, base_val, mem.location(), function);
        return result;
      }

      // `value.length` on a string or an owned array is a length query, not a
      // field of an aggregate. A temporary base is released after the read.
      if (mem.member() == "length" &&
          (base_val.type.is_string() || base_val.type.is_owned_array() ||
           base_val.type.is_array_view())) {
        tir::Value result = function.allocate_value(result_type);
        tir::Op length;
        length.kind = tir::OpKind::Length;
        length.location = mem.location();
        length.operand = base_val;
        length.result = result;
        function.add_operation(std::move(length));
        if (!denotes_existing_storage(mem.base()))
          release_owned_value(base_val.type, base_val, mem.location(), function);
        return result;
      }

      // For struct member: we need to look up the field index.
      int computed_field_idx = field_idx;
      if (!mem.is_tuple_access() && base_val.type.is_struct()) {
        const auto& fields = base_val.type.struct_fields();
        for (std::size_t index = 0; index < fields.size(); ++index) {
          if (fields[index].first == mem.member()) {
            computed_field_idx = static_cast<int>(index);
            break;
          }
        }
        // We can't look up the struct catalog from Builder, so we embed -1
        // and let MLIR lowering resolve by field name. For now use field_index
        // from the string_value (we'll use slot_name to carry the field name).
      }

      // A transferred field is itself an owner after extraction. Recording the
      // ownership on the extracted value is what makes the following move
      // verifiable; a plain read keeps the trivial category. (Lvalue bases with
      // transfers_ownership were already handled above via a single base
      // evaluation; reaching here means the base is a non-lvalue rvalue.)
      tir::Value result = function.allocate_value(
          result_type, expr.transfers_ownership() ? expr.ownership()
                                                  : ValueOwnership::Trivial);
      tir::Op extract;
      extract.kind = tir::OpKind::AggregateExtract;
      extract.location = mem.location();
      extract.operand = base_val;
      extract.field_index = computed_field_idx;
      extract.string_value = mem.member();  // carry field name for struct lowering
      extract.result = result;
      function.add_operation(std::move(extract));
      return result;
    }
    case Expr::Kind::StructInit: {
      const auto& si = static_cast<const StructInitExpr&>(expr);
      const Type struct_type = expr.type().is_valid() ? expr.type()
                                : Type::struct_type(si.struct_name());

      if (si.is_uninitialized()) {
        // Zero the slot so untouched fields are null and destruction is a no-op.
        tir::Value result = function.allocate_value(struct_type);
        tir::Op zero;
        zero.kind = tir::OpKind::ConstantNull;
        zero.location = si.location();
        zero.result = result;
        function.add_operation(std::move(zero));
        return result;
      }

      std::vector<tir::Value> field_vals;
      // The pack is addressed by declaration index, but a named initializer may
      // be written in any order. Lower every initializer in written order (so
      // side effects keep their order) and place each value at its declared
      // position. `field_exprs` mirrors the placement so release collection
      // reads the expression that produced each slot.
      std::vector<const Expr*> field_exprs;
      const std::vector<std::pair<std::string, Type>> declared_fields =
          struct_type.struct_fields();
      if (si.is_positional()) {
        field_vals.reserve(si.positional_inits().size());
        for (std::size_t i = 0; i < si.positional_inits().size(); ++i) {
          const ExprPtr& e = si.positional_inits()[i];
          const tir::Value lowered =
              i < declared_fields.size()
                  ? lower_coerced(*e, declared_fields[i].second, function)
                  : lower_expression(*e, function);
          field_vals.push_back(lowered);
          field_exprs.push_back(e.get());
        }
      } else {
        const std::vector<std::pair<std::string, ExprPtr>>& inits =
            si.field_inits();
        // Only reorder when every written name names a declared field; if the
        // type carries no fields or a name is unknown, keep written order.
        std::vector<std::size_t> target_positions;
        bool ordered = !declared_fields.empty();
        if (ordered) {
          target_positions.reserve(inits.size());
          for (const auto& kv : inits) {
            std::size_t position = declared_fields.size();
            for (std::size_t j = 0; j < declared_fields.size(); ++j) {
              if (declared_fields[j].first == kv.first) {
                position = j;
                break;
              }
            }
            if (position == declared_fields.size()) {
              ordered = false;
              break;
            }
            target_positions.push_back(position);
          }
        }
        if (ordered) {
          field_vals.resize(declared_fields.size());
          field_exprs.assign(declared_fields.size(), nullptr);
          for (std::size_t i = 0; i < inits.size(); ++i) {
            field_vals[target_positions[i]] = lower_coerced(
                *inits[i].second, declared_fields[target_positions[i]].second,
                function);
            field_exprs[target_positions[i]] = inits[i].second.get();
          }
        } else {
          field_vals.reserve(inits.size());
          for (const auto& kv : inits) {
            field_vals.push_back(lower_expression(*kv.second, function));
            field_exprs.push_back(kv.second.get());
          }
        }
      }

      tir::Value result = function.allocate_value(struct_type);
      tir::Op pack;
      pack.kind = tir::OpKind::AggregatePack;
      pack.location = si.location();
      pack.aggregate_elements = std::move(field_vals);
      pack.slot_name = si.struct_name();
      pack.result = result;
      // A payload whose type implements `Drop` carries its destructor with it, so
      // a storage registry that cannot see the AST still knows what to call.
      pack.drop_callee = destructor_symbol_for(struct_type);
      // A field that owns storage brings its release with it: the aggregate is
      // now that storage's owner, so whoever destroys the aggregate destroys the
      // field. The release is the one the producing value needed, which is why an
      // extern result keeps the foreign deallocator.
      // The pack position is the field index the lowering reads, so a literal
      // whose type names only the struct still records every managed field in the
      // slot the lowering will address. The element's own type decides whether it
      // owns anything.
      auto collect_release = [&](std::size_t position, const Expr& element,
                                 const tir::Value& value) {
        if (!value.is_valid()) return;
        // The field's declared type decides what it owns: a move hands over a bare
        // handle whose value type no longer carries the resource domain, and the
        // declared type is what names the destructor.
        const Type field_type =
            position < declared_fields.size() ? declared_fields[position].second
                                              : value.type;
        std::string release;
        if (!managed_field_release(field_type, function, value, release)) {
          // A named `Drop` or nested-`Drop` value moved into a struct field
          // transfers its destructor responsibility to the enclosing struct.
          if (element.kind() == Expr::Kind::Name &&
              (!destructor_symbol_for(field_type).empty() ||
               has_nested_destructor(field_type))) {
            const tir::Value source =
                lookup_slot(static_cast<const NameExpr&>(element).name());
            if (source.is_valid()) {
              set_drop_live_flag(source, false, function, si.location());
              if (conditional_depth_ == 0) suppress_automatic_cleanup(source);
            }
          }
          return;
        }
        // A named owner moves into the field: the binding it left no longer owns
        // it, so its own cleanup stands down and the field's takes over.
        if (element.kind() == Expr::Kind::Name) {
          const tir::Value source =
              lookup_slot(static_cast<const NameExpr&>(element).name());
          if (source.is_valid()) suppress_automatic_cleanup(source);
        }
        pack.release_fields.push_back(static_cast<int>(position));
        pack.release_callees.push_back(std::move(release));
      };
      for (std::size_t i = 0;
           i < pack.aggregate_elements.size() && i < field_exprs.size(); ++i) {
        if (field_exprs[i] != nullptr)
          collect_release(i, *field_exprs[i], pack.aggregate_elements[i]);
      }
      function.add_operation(std::move(pack));
      return result;
    }
    case Expr::Kind::Closure: {
      const auto& closure = static_cast<const ClosureExpr&>(expr);
      if (closure.degrades_to_c_fn_ptr()) {
        tir::Value result = function.allocate_value(closure.type());
        tir::Op op;
        op.kind = tir::OpKind::FunctionRef;
        op.location = closure.location();
        op.callee = closure.c_function_symbol();
        op.result = result;
        function.add_operation(std::move(op));
        return result;
      }
      if (closure.captures().empty()) {
        tir::Value result = function.allocate_value(closure.type());
        tir::Op op;
        op.kind = tir::OpKind::ClosureNew;
        op.location = closure.location();
        op.callee = closure.generated_symbol();
        op.result = result;
        function.add_operation(std::move(op));
        return result;
      }

      const Type env_struct = closure.env_struct_type();
      const Type env_ptr_type = Type::pointer_type(env_struct);
      const auto struct_field_index = [](const Type& type,
                                         const std::string& name) -> int {
        const auto& fields = type.struct_fields();
        for (std::size_t i = 0; i < fields.size(); ++i)
          if (fields[i].first == name) return static_cast<int>(i);
        return -1;
      };
      tir::Value sz_val = function.allocate_value(Type::u64_type());
      {
        tir::Op sz_op;
        sz_op.kind = tir::OpKind::ConstantInt;
        sz_op.location = closure.location();
        sz_op.result = sz_val;
        sz_op.integer_value = static_cast<long long>(
            std::max<uint64_t>(1, nirq::type_size(env_struct)));
        function.add_operation(std::move(sz_op));
      }
      tir::Value env_ptr = function.allocate_value(env_ptr_type);
      {
        tir::Op alloc_op;
        alloc_op.kind = tir::OpKind::Call;
        alloc_op.location = closure.location();
        alloc_op.callee = "closure.alloc_env";
        alloc_op.arguments.push_back(sz_val);
        alloc_op.result = env_ptr;
        function.add_operation(std::move(alloc_op));
      }

      const auto& captures = closure.captures();
      bool needs_env_drop = false;
      for (std::size_t i = 0; i < captures.size(); ++i) {
        const auto& cap = captures[i];
        const Type stored_type = cap.by_cell ? Type::pointer_type(cap.type) : cap.type;
        tir::Value captured_val;
        tir::Value source_slot;
        tir::Value outer_env_value;
        int outer_capture_index = -1;
        const tir::Value local_slot = lookup_slot(cap.name);
        const ValueOwnership cap_ownership =
            (!cap.by_cell && cap.retains_shared)
                ? ValueOwnership::Shared
                : (!cap.by_cell && cap.transfers_ownership)
                      ? ValueOwnership::Owned
                      : ValueOwnership::Trivial;
        if (local_slot.is_valid()) {
          source_slot = local_slot;
          // If cap.by_cell, local_slot holds `ptr T` (in boxed_slots_) so loading
          // it directly yields the shared cell pointer; otherwise it holds `T`.
          captured_val = function.allocate_value(stored_type, cap_ownership);
          tir::Op load;
          load.kind = tir::OpKind::Load;
          load.location = closure.location();
          load.lhs = local_slot;
          load.result = captured_val;
          function.add_operation(std::move(load));
        } else {
          // Nested closure capturing a variable from an enclosing closure's `__env`.
          const tir::Value outer_env_slot = lookup_slot("__env");
          if (outer_env_slot.is_valid() && outer_env_slot.type.is_pointer() &&
              outer_env_slot.type.element_type().is_struct()) {
            tir::Value outer_env = function.allocate_value(outer_env_slot.type);
            {
              tir::Op load_env;
              load_env.kind = tir::OpKind::Load;
              load_env.location = closure.location();
              load_env.lhs = outer_env_slot;
              load_env.result = outer_env;
              function.add_operation(std::move(load_env));
            }
            outer_env_value = outer_env;
            const auto& outer_fields =
                outer_env_slot.type.element_type().struct_fields();
            int outer_idx = -1;
            for (std::size_t f = 0; f < outer_fields.size(); ++f) {
              if (outer_fields[f].first == cap.field_name) {
                outer_idx = static_cast<int>(f);
                break;
              }
            }
            if (outer_idx >= 0) {
              outer_capture_index = outer_idx;
              tir::Value outer_field_ptr = function.allocate_value(stored_type);
              {
                tir::Op gep;
                gep.kind = tir::OpKind::GetElementPtr;
                gep.location = closure.location();
                gep.lhs = outer_env;
                gep.field_index = outer_idx;
                gep.string_value = cap.field_name;
                gep.result = outer_field_ptr;
                function.add_operation(std::move(gep));
              }
              source_slot = outer_field_ptr;
              captured_val = function.allocate_value(stored_type, cap_ownership);
              {
                tir::Op load_val;
                load_val.kind = tir::OpKind::Load;
                load_val.location = closure.location();
                load_val.lhs = outer_field_ptr;
                load_val.result = captured_val;
                function.add_operation(std::move(load_val));
              }
            }
          }
        }
        if (!captured_val.is_valid()) continue;

        if (!cap.by_cell && cap.retains_shared) {
          needs_env_drop = true;
          tir::Op retain;
          retain.kind = tir::OpKind::Call;
          retain.location = closure.location();
          retain.arguments.push_back(captured_val);
          if (cap.type.is_pointer()) {
            retain.callee = "memory.shared_retain";
            tir::Value retained =
                function.allocate_value(stored_type, ValueOwnership::Shared);
            retain.result = retained;
            function.add_operation(std::move(retain));
            captured_val = retained;
          } else {
            retain.callee = "aggregate.shared_retain";
            function.add_operation(std::move(retain));
          }
        } else if (!cap.by_cell && cap.transfers_ownership) {
          needs_env_drop = true;
          if (source_slot.is_valid()) {
            tir::Value null_val = function.allocate_value(stored_type);
            {
              tir::Op null_op;
              null_op.kind = tir::OpKind::ConstantNull;
              null_op.location = closure.location();
              null_op.result = null_val;
              function.add_operation(std::move(null_op));
            }
            {
              tir::Op clear_op;
              clear_op.kind = tir::OpKind::Store;
              clear_op.location = closure.location();
              clear_op.lhs = source_slot;
              clear_op.operand = null_val;
              clear_op.result = source_slot;
              function.add_operation(std::move(clear_op));
            }
          }
          if (local_slot.is_valid()) {
            set_drop_live_flag(local_slot, false, function, closure.location());
            if (conditional_depth_ == 0) suppress_automatic_cleanup(local_slot);
          }
          if (outer_env_value.is_valid() && outer_capture_index >= 0) {
            const int outer_alive_idx = struct_field_index(
                outer_env_value.type.element_type(),
                "__nrq_alive_" + std::to_string(outer_capture_index));
            if (outer_alive_idx >= 0) {
              tir::Value alive_ptr = function.allocate_value(Type::bool_type());
              {
                tir::Op gep;
                gep.kind = tir::OpKind::GetElementPtr;
                gep.location = closure.location();
                gep.lhs = outer_env_value;
                gep.field_index = outer_alive_idx;
                gep.result = alive_ptr;
                function.add_operation(std::move(gep));
              }
              tir::Value dead = function.allocate_value(Type::bool_type());
              {
                tir::Op c;
                c.kind = tir::OpKind::ConstantInt;
                c.location = closure.location();
                c.result = dead;
                c.integer_value = 0;
                function.add_operation(std::move(c));
              }
              {
                tir::Op st;
                st.kind = tir::OpKind::Store;
                st.location = closure.location();
                st.lhs = alive_ptr;
                st.operand = dead;
                st.result = alive_ptr;
                function.add_operation(std::move(st));
              }
            }
          }
        }

        tir::Value field_ptr = function.allocate_value(stored_type);
        {
          tir::Op gep;
          gep.kind = tir::OpKind::GetElementPtr;
          gep.location = closure.location();
          gep.lhs = env_ptr;
          gep.field_index = static_cast<int>(i);
          gep.string_value = cap.field_name;
          gep.result = field_ptr;
          function.add_operation(std::move(gep));
        }
        {
          tir::Op store;
          store.kind = tir::OpKind::Store;
          store.location = closure.location();
          store.lhs = field_ptr;
          store.operand = captured_val;
          store.result = field_ptr;
          function.add_operation(std::move(store));
        }
        const int alive_idx = struct_field_index(
            env_struct, "__nrq_alive_" + std::to_string(i));
        if (alive_idx >= 0) {
          tir::Value alive_ptr = function.allocate_value(Type::bool_type());
          {
            tir::Op gep;
            gep.kind = tir::OpKind::GetElementPtr;
            gep.location = closure.location();
            gep.lhs = env_ptr;
            gep.field_index = alive_idx;
            gep.result = alive_ptr;
            function.add_operation(std::move(gep));
          }
          tir::Value live = function.allocate_value(Type::bool_type());
          {
            tir::Op c;
            c.kind = tir::OpKind::ConstantInt;
            c.location = closure.location();
            c.result = live;
            c.integer_value = 1;
            function.add_operation(std::move(c));
          }
          {
            tir::Op st;
            st.kind = tir::OpKind::Store;
            st.location = closure.location();
            st.lhs = alive_ptr;
            st.operand = live;
            st.result = alive_ptr;
            function.add_operation(std::move(st));
          }
        }
      }

      if (needs_env_drop && current_module_ != nullptr) {
        const std::string env_drop_sym =
            qualified_symbol("__nrq_drop_" + env_struct.struct_name());
        if (drop_functions_.insert(env_drop_sym).second) {
          auto drop_fn =
              std::make_unique<tir::Function>(env_drop_sym, Type::void_type());
          drop_fn->set_compiler_generated(true);
          if (current_function_ != nullptr &&
              current_function_->location().is_valid()) {
            drop_fn->set_location(current_function_->location());
          }
          tir::Value self = drop_fn->allocate_value(env_ptr_type);
          drop_fn->add_parameter("self", env_ptr_type, self);
          for (std::size_t idx = captures.size(); idx-- > 0;) {
            const auto& cap = captures[idx];
            if (cap.by_cell ||
                (!cap.transfers_ownership && !cap.retains_shared)) {
              continue;
            }
            const int alive_idx = struct_field_index(
                env_struct, "__nrq_alive_" + std::to_string(idx));
            int drop_label = -1;
            int skip_label = -1;
            if (alive_idx >= 0) {
              tir::Value alive_ptr = drop_fn->allocate_value(Type::bool_type());
              {
                tir::Op gep;
                gep.kind = tir::OpKind::GetElementPtr;
                gep.location = closure.location();
                gep.lhs = self;
                gep.field_index = alive_idx;
                gep.result = alive_ptr;
                drop_fn->add_operation(std::move(gep));
              }
              tir::Value alive = drop_fn->allocate_value(Type::bool_type());
              {
                tir::Op ld;
                ld.kind = tir::OpKind::Load;
                ld.location = closure.location();
                ld.lhs = alive_ptr;
                ld.result = alive;
                drop_fn->add_operation(std::move(ld));
              }
              drop_label = drop_fn->allocate_label();
              skip_label = drop_fn->allocate_label();
              {
                tir::Op br;
                br.kind = tir::OpKind::BranchCond;
                br.location = closure.location();
                br.operand = alive;
                br.true_label = drop_label;
                br.false_label = skip_label;
                drop_fn->add_operation(std::move(br));
              }
              {
                tir::Op lbl;
                lbl.kind = tir::OpKind::Label;
                lbl.label_id = drop_label;
                drop_fn->add_operation(std::move(lbl));
              }
            }
            tir::Value fptr = drop_fn->allocate_value(cap.type);
            {
              tir::Op gep;
              gep.kind = tir::OpKind::GetElementPtr;
              gep.location = closure.location();
              gep.lhs = self;
              gep.field_index = static_cast<int>(idx);
              gep.string_value = cap.field_name;
              gep.result = fptr;
              drop_fn->add_operation(std::move(gep));
            }
            const ValueOwnership field_ownership =
                cap.retains_shared ? ValueOwnership::Shared
                                   : ValueOwnership::Owned;
            tir::Value fval = drop_fn->allocate_value(cap.type, field_ownership);
            {
              tir::Op ld;
              ld.kind = tir::OpKind::Load;
              ld.location = closure.location();
              ld.lhs = fptr;
              ld.result = fval;
              drop_fn->add_operation(std::move(ld));
            }
            if (cap.retains_shared) {
              tir::Op rel;
              rel.kind = tir::OpKind::Call;
              rel.location = closure.location();
              rel.callee = cap.type.is_pointer() ? "memory.shared_release"
                                                 : "aggregate.owned_drop";
              rel.arguments.push_back(fval);
              drop_fn->add_operation(std::move(rel));
              if (skip_label >= 0) {
                tir::Op lbl;
                lbl.kind = tir::OpKind::Label;
                lbl.label_id = skip_label;
                drop_fn->add_operation(std::move(lbl));
              }
              continue;
            }
            const std::string user_drop = destructor_symbol_for(cap.type);
            if (!user_drop.empty()) {
              tir::Value tmp = drop_fn->allocate_value(cap.type);
              {
                tir::Op alloca_op;
                alloca_op.kind = tir::OpKind::Alloca;
                alloca_op.location = closure.location();
                alloca_op.result = tmp;
                alloca_op.slot_name = "$env_drop_" + cap.field_name;
                drop_fn->add_operation(std::move(alloca_op));
              }
              {
                tir::Op st;
                st.kind = tir::OpKind::Store;
                st.location = closure.location();
                st.lhs = tmp;
                st.operand = fval;
                st.result = tmp;
                drop_fn->add_operation(std::move(st));
              }
              tir::Value addr =
                  drop_fn->allocate_value(Type::pointer_type(cap.type));
              {
                tir::Op addr_op;
                addr_op.kind = tir::OpKind::AddressOf;
                addr_op.location = closure.location();
                addr_op.operand = tmp;
                addr_op.result = addr;
                drop_fn->add_operation(std::move(addr_op));
              }
              {
                tir::Op dcall;
                dcall.kind = tir::OpKind::Call;
                dcall.location = closure.location();
                dcall.callee = user_drop;
                dcall.arguments.push_back(addr);
                drop_fn->add_operation(std::move(dcall));
              }
              if (contains_owned_resource_tir(cap.type) ||
                  has_nested_destructor(cap.type)) {
                tir::Value after = drop_fn->allocate_value(cap.type);
                {
                  tir::Op ld_after;
                  ld_after.kind = tir::OpKind::Load;
                  ld_after.location = closure.location();
                  ld_after.lhs = tmp;
                  ld_after.result = after;
                  drop_fn->add_operation(std::move(ld_after));
                }
                tir::Op drop_fields;
                drop_fields.kind = tir::OpKind::Call;
                drop_fields.location = closure.location();
                drop_fields.callee = "aggregate.owned_drop";
                drop_fields.arguments.push_back(after);
                drop_fn->add_operation(std::move(drop_fields));
              }
            } else if (!cap.cleanup_callee.empty()) {
              tir::Op rel;
              rel.kind = tir::OpKind::Call;
              rel.location = closure.location();
              rel.callee = cap.cleanup_callee;
              rel.arguments.push_back(fval);
              drop_fn->add_operation(std::move(rel));
            } else if (contains_owned_resource_tir(cap.type) ||
                       has_nested_destructor(cap.type)) {
              tir::Op drop_fields;
              drop_fields.kind = tir::OpKind::Call;
              drop_fields.location = closure.location();
              drop_fields.callee = "aggregate.owned_drop";
              drop_fields.arguments.push_back(fval);
              drop_fn->add_operation(std::move(drop_fields));
            }
            if (skip_label >= 0) {
              tir::Op lbl;
              lbl.kind = tir::OpKind::Label;
              lbl.label_id = skip_label;
              drop_fn->add_operation(std::move(lbl));
            }
          }
          tir::Op ret;
          ret.kind = tir::OpKind::Return;
          ret.location = closure.location();
          drop_fn->add_operation(std::move(ret));
          current_module_->add_function(std::move(drop_fn));
          current_module_->register_destructor(env_struct.struct_name(),
                                               env_drop_sym);
        }
      }

      tir::Value result = function.allocate_value(closure.type());
      {
        tir::Op pack;
        pack.kind = tir::OpKind::ClosureNew;
        pack.location = closure.location();
        pack.callee = closure.generated_symbol();
        pack.operand = env_ptr;
        pack.result = result;
        function.add_operation(std::move(pack));
      }
      return result;
    }
  }
  return tir::Value{};
}

tir::Value TirBuilder::lookup_slot(const std::string& name) const {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    const auto found = scope->find(name);
    if (found != scope->end()) return found->second;
  }
  return tir::Value{};
}

namespace {
const NameExpr* readonly_root_name(const Expr& target) {
  const Expr* current = &target;
  while (current != nullptr) {
    if (current->kind() == Expr::Kind::Name)
      return &static_cast<const NameExpr&>(*current);
    if (current->kind() == Expr::Kind::MemberAccess)
      current = &static_cast<const MemberAccessExpr&>(*current).base();
    else if (current->kind() == Expr::Kind::Index)
      current = &static_cast<const IndexExpr&>(*current).base();
    else
      return nullptr;
  }
  return nullptr;
}
}  // namespace

void TirBuilder::bump_readonly_source_version(const Expr& target,
                                              tir::Function& function) {
  const NameExpr* root = readonly_root_name(target);
  if (root == nullptr) return;
  const tir::Value source_slot = lookup_slot(root->name());
  if (!source_slot.is_valid()) return;
  const auto tracked = readonly_source_versions_.find(source_slot.id);
  if (tracked == readonly_source_versions_.end()) return;
  const tir::Value version_slot = tracked->second;
  tir::Value current = load_value(function, root->location(), version_slot);
  tir::Value one = function.allocate_value(Type::u64_type());
  tir::Op one_op;
  one_op.kind = tir::OpKind::ConstantInt;
  one_op.location = root->location();
  one_op.result = one;
  one_op.integer_value = 1;
  function.add_operation(std::move(one_op));
  tir::Value next = function.allocate_value(Type::u64_type());
  tir::Op add;
  add.kind = tir::OpKind::Binary;
  add.location = root->location();
  add.binary_op = tir::BinaryOp::Add;
  add.lhs = current;
  add.rhs = one;
  add.result = next;
  function.add_operation(std::move(add));
  tir::Op store;
  store.kind = tir::OpKind::Store;
  store.location = root->location();
  store.lhs = version_slot;
  store.operand = next;
  store.result = version_slot;
  function.add_operation(std::move(store));
}

tir::Value TirBuilder::lower_readonly_working_call(const CallExpr& call,
                                                   tir::Function& function) {
  if (call.receiver() == nullptr ||
      call.receiver()->kind() != Expr::Kind::Name) {
    diagnostics_.error(kUnresolvedSymbol, call.location(),
                       "internal: tracked working call has no receiver binding");
    return tir::Value{};
  }
  const std::string& receiver_name =
      static_cast<const NameExpr&>(*call.receiver()).name();
  const tir::Value handle_slot = lookup_slot(receiver_name);
  const auto working = readonly_working_slots_.find(handle_slot.id);
  if (!handle_slot.is_valid() || working == readonly_working_slots_.end()) {
    diagnostics_.error(kUnresolvedSymbol, call.location(),
                       "internal: tracked working '" + receiver_name +
                           "' has no TIR handle slot");
    return tir::Value{};
  }
  const tir::Value handle = load_value(function, call.location(), handle_slot);
  const std::string& method = call.readonly_method();
  if (method == "detach") {
    const Type element_type = working->second;
    tir::Value out_slot = function.allocate_value(element_type);
    tir::Op out_alloca;
    out_alloca.kind = tir::OpKind::Alloca;
    out_alloca.location = call.location();
    out_alloca.result = out_slot;
    out_alloca.slot_name = "$ro_detach";
    function.add_operation(std::move(out_alloca));
    tir::Value detach_bytes = function.allocate_value(Type::u64_type());
    tir::Op detach_size;
    detach_size.kind = tir::OpKind::ConstantInt;
    detach_size.location = call.location();
    detach_size.result = detach_bytes;
    detach_size.integer_value = static_cast<long long>(
        std::max<uint64_t>(1, nirq::type_size(element_type)));
    function.add_operation(std::move(detach_size));
    tir::Op detach;
    detach.kind = tir::OpKind::Call;
    detach.location = call.location();
    detach.callee = "readonly.detach";
    detach.arguments = {handle, out_slot, detach_bytes};
    function.add_operation(std::move(detach));
    tir::Value null_handle =
        function.allocate_value(Type::pointer_type(Type::u8_type()));
    tir::Op null_op;
    null_op.kind = tir::OpKind::ConstantNull;
    null_op.location = call.location();
    null_op.result = null_handle;
    function.add_operation(std::move(null_op));
    tir::Op clear;
    clear.kind = tir::OpKind::Store;
    clear.location = call.location();
    clear.lhs = handle_slot;
    clear.operand = null_handle;
    clear.result = handle_slot;
    function.add_operation(std::move(clear));
    tir::Value result =
        function.allocate_value(call.type().is_valid() ? call.type()
                                                       : element_type);
    tir::Op load;
    load.kind = tir::OpKind::Load;
    load.location = call.location();
    load.lhs = out_slot;
    load.result = result;
    function.add_operation(std::move(load));
    return result;
  }
  const char* runtime_method = nullptr;
  if (method == "hasChanges")
    runtime_method = "readonly.has_changes";
  else if (method == "updated")
    runtime_method = "readonly.updated";
  else if (method == "update" || method == "refresh")
    runtime_method = "readonly.refresh";
  else if (method == "commit")
    runtime_method = "readonly.commit";
  if (runtime_method == nullptr) {
    diagnostics_.error(kUnresolvedSymbol, call.location(),
                       "internal: unknown tracked working method '" + method +
                           "'");
    return tir::Value{};
  }
  tir::Value result = function.allocate_value(
      call.type().is_valid() ? call.type() : Type::bool_type());
  tir::Op invoke;
  invoke.kind = tir::OpKind::Call;
  invoke.location = call.location();
  invoke.callee = runtime_method;
  invoke.arguments = {handle};
  invoke.result = result;
  function.add_operation(std::move(invoke));
  return result;
}

tir::Value TirBuilder::resolve_lvalue_ptr(const Expr& target, tir::Function& function,
                                          bool for_write) {
  if (target.kind() == Expr::Kind::Name) {
    const auto& name_expr = static_cast<const NameExpr&>(target);
    const tir::Value slot = lookup_slot(name_expr.name());
    if (slot.is_valid()) {
      if (const auto working = readonly_working_slots_.find(slot.id);
          working != readonly_working_slots_.end()) {
        const tir::Value handle = load_value(function, name_expr.location(), slot);
        tir::Value reference = function.allocate_value(
            working->second, ValueOwnership::Trivial);
        tir::Op access;
        access.kind = tir::OpKind::Call;
        access.location = name_expr.location();
        access.callee =
            for_write ? "readonly.write_ptr" : "readonly.read_ptr";
        access.arguments = {handle};
        access.result = reference;
        function.add_operation(std::move(access));
        return reference;
      }
    }
    if (slot.is_valid() && boxed_slots_.count(slot.id) != 0) {
      tir::Value cell_ptr = function.allocate_value(slot.type);
      {
        tir::Op load_ptr;
        load_ptr.kind = tir::OpKind::Load;
        load_ptr.location = name_expr.location();
        load_ptr.lhs = slot;
        load_ptr.result = cell_ptr;
        function.add_operation(std::move(load_ptr));
      }
      tir::Value zero = function.allocate_value(Type::u64_type());
      {
        tir::Op z;
        z.kind = tir::OpKind::ConstantInt;
        z.location = name_expr.location();
        z.result = zero;
        z.integer_value = 0;
        function.add_operation(std::move(z));
      }
      const Type elem_type = slot.type.element_type();
      tir::Value elem_ptr = function.allocate_value(elem_type);
      {
        tir::Op gep;
        gep.kind = tir::OpKind::GetElementPtr;
        gep.location = name_expr.location();
        gep.lhs = cell_ptr;
        gep.operand = zero;
        gep.field_index = -1;
        gep.result = elem_ptr;
        function.add_operation(std::move(gep));
      }
      return elem_ptr;
    }
    return slot;
  }
  if (target.kind() == Expr::Kind::Index) {
    const auto& idx_expr = static_cast<const IndexExpr&>(target);
    tir::Value base_ptr;
    tir::Value owned_array_value;
    const bool descriptor_backed =
        idx_expr.base().type().is_owned_array() ||
        idx_expr.base().type().is_array_view() ||
        idx_expr.base().type().is_dynamic_array();
    if (descriptor_backed) {
      owned_array_value = lower_expression(idx_expr.base(), function);
      base_ptr = function.allocate_value(
          Type::pointer_type(idx_expr.base().type().element_type()));
      tir::Op data;
      data.kind = tir::OpKind::AggregateExtract;
      data.location = idx_expr.base().location();
      data.operand = owned_array_value;
      data.field_index = 0;
      data.result = base_ptr;
      function.add_operation(std::move(data));
    } else {
      base_ptr = (idx_expr.base().type().is_pointer() ||
                  idx_expr.base().type().is_managed_pointer())
          ? lower_expression(idx_expr.base(), function)
          : resolve_lvalue_ptr(idx_expr.base(), function, for_write);
    }
    if (!base_ptr.is_valid()) return tir::Value{};
    tir::Value idx_val = lower_expression(idx_expr.index(), function);
    emit_memory_obligation_at(
        idx_expr.location(), function,
        idx_expr.base().type().is_pointer() ? base_ptr : tir::Value{}, idx_val);
    if (descriptor_backed) {
      tir::Value length = function.allocate_value(Type::u64_type());
      tir::Op length_extract;
      length_extract.kind = tir::OpKind::AggregateExtract;
      length_extract.location = idx_expr.base().location();
      length_extract.operand = owned_array_value;
      length_extract.field_index = 1;
      length_extract.result = length;
      function.add_operation(std::move(length_extract));
      tir::Op check;
      check.kind = tir::OpKind::Call;
      check.location = idx_expr.location();
      check.callee = "memory.array_bounds_check";
      check.arguments = {idx_val, length};
      function.add_operation(std::move(check));
    }
    Type elem_type = idx_expr.type().is_valid() ? idx_expr.type() : base_ptr.type.element_type();
    tir::Value elem_ptr = function.allocate_value(
        elem_type, ValueOwnership::Trivial, base_ptr.arena_id,
        base_ptr.arena_kind);
    tir::Op gep;
    gep.kind = tir::OpKind::GetElementPtr;
    gep.location = idx_expr.location();
    gep.lhs = base_ptr;
    gep.operand = idx_val;
    gep.result = elem_ptr;
    function.add_operation(std::move(gep));
    return elem_ptr;
  }
  if (target.kind() == Expr::Kind::Unary) {
    // `*p = v` names the object at p, so the lvalue is p's element pointer.
    const auto& unary = static_cast<const UnaryExpr&>(target);
    if (unary.op() == UnaryOp::Dereference) {
      const tir::Value pointer = lower_expression(unary.operand(), function);
      if (!pointer.is_valid()) return tir::Value{};
      emit_memory_obligation_at(unary.location(), function, pointer,
                                tir::Value{});
      const Type elem_type =
          unary.type().is_valid() ? unary.type() : pointer.type.element_type();
      tir::Value zero = function.allocate_value(Type::u64_type());
      tir::Op zero_op;
      zero_op.kind = tir::OpKind::ConstantInt;
      zero_op.location = unary.location();
      zero_op.integer_value = 0;
      zero_op.result = zero;
      function.add_operation(std::move(zero_op));
      tir::Value elem_ptr = function.allocate_value(
          elem_type, ValueOwnership::Trivial, pointer.arena_id,
          pointer.arena_kind);
      tir::Op gep;
      gep.kind = tir::OpKind::GetElementPtr;
      gep.location = unary.location();
      gep.lhs = pointer;
      gep.operand = zero;
      gep.field_index = -1;
      gep.result = elem_ptr;
      function.add_operation(std::move(gep));
      return elem_ptr;
    }
    return tir::Value{};
  }
  if (target.kind() == Expr::Kind::MemberAccess) {
    const auto& mem_expr = static_cast<const MemberAccessExpr&>(target);
    // A writable column element: the same address the read path computes, returned as
    // an lvalue instead of being loaded.
    if (mem_expr.base().kind() == Expr::Kind::Index) {
      const auto& row = static_cast<const IndexExpr&>(mem_expr.base());
      if (row.base().type().is_soa()) {
        const Type column_type = mem_expr.type().is_valid() ? mem_expr.type() : Type::error();
        int column = -1;
        const auto& fields = row.base().type().soa_element().struct_fields();
        for (std::size_t field = 0; field < fields.size(); ++field)
          if (fields[field].first == mem_expr.member()) { column = static_cast<int>(field); break; }
        if (column < 0) return tir::Value{};
        tir::Value container = lower_expression(row.base(), function);
        tir::Value row_index = lower_expression(row.index(), function);
        if (!container.is_valid() || !row_index.is_valid()) return tir::Value{};
        tir::Value column_ptr = function.allocate_value(column_type);
        tir::Op address;
        address.kind = tir::OpKind::SoaColumnPtr;
        address.location = mem_expr.location();
        address.lhs = container;
        address.operand = row_index;
        address.field_index = column;
        address.string_value = mem_expr.member();
        address.result = column_ptr;
        function.add_operation(std::move(address));
        return column_ptr;
      }
    }
    // A pointer base names the instance itself, so it is already the address to
    // reach through; a value base is addressed by the slot that holds it.
    tir::Value base_ptr =
        mem_expr.base().type().is_pointer()
            ? lower_expression(mem_expr.base(), function)
            : resolve_lvalue_ptr(mem_expr.base(), function, for_write);
    if (!base_ptr.is_valid()) return tir::Value{};
    if (mem_expr.base().type().is_pointer())
      emit_memory_obligation_at(mem_expr.location(), function, base_ptr,
                                tir::Value{});
    Type field_type = mem_expr.type().is_valid() ? mem_expr.type() : Type::error();
    tir::Value field_ptr = function.allocate_value(
        field_type, ValueOwnership::Trivial, base_ptr.arena_id,
        base_ptr.arena_kind);
    tir::Op gep;
    gep.kind = tir::OpKind::GetElementPtr;
    gep.location = mem_expr.location();
    gep.lhs = base_ptr;
    gep.field_index = mem_expr.is_tuple_access() ? mem_expr.tuple_index() : -1;
    const Type addressed =
        base_ptr.type.is_pointer() ? base_ptr.type.element_type() : base_ptr.type;
    if (!mem_expr.is_tuple_access() && addressed.is_struct()) {
      const auto& fields = addressed.struct_fields();
      for (std::size_t index = 0; index < fields.size(); ++index) {
        if (fields[index].first == mem_expr.member()) {
          gep.field_index = static_cast<int>(index);
          break;
        }
      }
    }
    gep.string_value = mem_expr.member();
    gep.result = field_ptr;
    function.add_operation(std::move(gep));
    return field_ptr;
  }
  return tir::Value{};
}

// ---------------------------------------------------------------- interfaces
bool TirBuilder::is_interface_object(const Type& type) {
  return type.is_struct() && type.struct_name().rfind("__iface_", 0) == 0;
}

std::string TirBuilder::interface_name_of(const Type& type) {
  if (!is_interface_object(type)) return {};
  return type.struct_name().substr(std::string("__iface_").size());
}

void TirBuilder::register_interface_catalog(const Program& program) {
  for (const auto& function : program.functions()) {
    if (!function) continue;
    const std::string qname = qualified_symbol(function->name());
    functions_by_name_[qname] = function.get();
    if (symbol_prefix_.empty()) {
      functions_by_name_[function->name()] = function.get();
    } else {
      functions_by_name_.emplace(function->name(), function.get());
    }
  }
  // Interface composition flattens superinterface methods first, matching the
  // order Sema lays out, so a subinterface vtable is a prefix-compatible
  // extension of each superinterface's vtable.
  // Traits and interfaces both declare method tables and lower through the
  // same interface objects, so the catalog records both kinds.
  struct InterfaceCatalogEntry {
    std::string name;
    std::vector<std::string> methods;
    std::vector<InterfaceRequirement> superinterfaces;
  };
  std::unordered_map<std::string, InterfaceCatalogEntry> interface_decls;
  for (const auto& decl : program.interfaces()) {
    if (!decl) continue;
    InterfaceCatalogEntry entry;
    entry.name = decl->name();
    for (const auto& method : decl->methods())
      if (method) entry.methods.push_back(method->name());
    entry.superinterfaces = decl->superinterfaces();
    interface_decls.emplace(entry.name, std::move(entry));
  }
  for (const auto& decl : program.traits()) {
    if (!decl) continue;
    InterfaceCatalogEntry entry;
    entry.name = decl->name();
    for (const auto& method : decl->methods())
      if (method) entry.methods.push_back(method->name());
    interface_decls.emplace(entry.name, std::move(entry));
  }
  auto interface_key = [&](const std::string& written) -> std::string {
    auto exact = interface_decls.find(written);
    if (exact != interface_decls.end()) return exact->second.name;
    std::string base = written;
    const std::size_t lt = base.find('<');
    if (lt != std::string::npos) base = base.substr(0, lt);
    auto found = interface_decls.find(base);
    if (found != interface_decls.end()) return found->second.name;
    const std::size_t dot = base.rfind('.');
    if (dot != std::string::npos) {
      auto tail = interface_decls.find(base.substr(dot + 1));
      if (tail != interface_decls.end()) return tail->second.name;
    }
    return base;
  };
  std::unordered_map<std::string, std::vector<std::string>> interface_supers;
  std::unordered_map<std::string,
                     std::vector<std::pair<std::string, std::string>>>
      flatten_cache;
  std::unordered_set<std::string> flatten_visiting;
  std::function<std::vector<std::pair<std::string, std::string>>(
      const std::string&)>
      flatten_origins = [&](const std::string& written)
      -> std::vector<std::pair<std::string, std::string>> {
    const std::string key = interface_key(written);
    const auto decl = interface_decls.find(key);
    if (decl == interface_decls.end()) return {};
    const auto cached = flatten_cache.find(key);
    if (cached != flatten_cache.end()) return cached->second;
    if (!flatten_visiting.insert(key).second) return {};
    std::vector<std::pair<std::string, std::string>> order;
    const auto append = [&](const std::string& method,
                            const std::string& origin) {
      for (const auto& entry : order)
        if (entry.first == method) return;
      order.emplace_back(method, origin);
    };
    for (const InterfaceRequirement& sup : decl->second.superinterfaces) {
      interface_supers[key].push_back(sup.name);
      for (const auto& inherited : flatten_origins(sup.name))
        append(inherited.first, inherited.second);
    }
    for (const std::string& method : decl->second.methods)
      if (!method.empty()) append(method, key);
    flatten_visiting.erase(key);
    flatten_cache[key] = order;
    return order;
  };
  interface_method_slots_.clear();
  interface_method_slot_count_ = 0;
  std::unordered_map<std::string, std::size_t> origin_slots;
  const auto register_interface_methods = [&](const std::string& name) {
    auto flattened = flatten_origins(name);
    std::vector<std::string> methods;
    for (const auto& entry : flattened) {
      methods.push_back(entry.first);
      const std::string slot_key = entry.second + "\x1f" + entry.first;
      auto inserted =
          origin_slots.emplace(slot_key, interface_method_slot_count_);
      if (inserted.second) ++interface_method_slot_count_;
      interface_method_slots_[name][entry.first] = inserted.first->second;
    }
    interface_methods_[name] = std::move(methods);
  };
  for (const auto& decl : program.interfaces())
    register_interface_methods(decl->name());
  for (const auto& decl : program.traits())
    register_interface_methods(decl->name());
  const auto collect_super_interfaces =
      [&](const std::string& written) -> std::vector<std::string> {
    std::vector<std::string> result;
    std::vector<std::string> queue{interface_key(written)};
    std::unordered_set<std::string> seen;
    seen.insert(queue.front());
    while (!queue.empty()) {
      const std::string current = queue.front();
      queue.erase(queue.begin());
      const auto supers = interface_supers.find(current);
      if (supers == interface_supers.end()) continue;
      for (const std::string& sup : supers->second) {
        const std::string key = interface_key(sup);
        if (!seen.insert(key).second) continue;
        result.push_back(sup);
        queue.push_back(key);
      }
    }
    return result;
  };
  const auto register_prefix_vtables =
      [&](const std::string& written_interface, const std::string& target_name,
          const std::vector<std::string>& method_order,
          const std::vector<std::string>& symbols) {
        std::unordered_map<std::string, std::string> symbol_of;
        for (std::size_t i = 0; i < method_order.size() && i < symbols.size(); ++i)
          symbol_of[method_order[i]] = symbols[i];
        auto install = [&](const std::string& iface_key,
                           const std::vector<std::string>& super_order) {
          std::vector<std::string> super_symbols;
          super_symbols.reserve(super_order.size());
          for (const std::string& method : super_order) {
            const auto found = symbol_of.find(method);
            super_symbols.push_back(found != symbol_of.end() ? found->second : "");
          }
          if (!symbol_prefix_.empty() && target_name.find('.') == std::string::npos) {
            impl_vtables_.emplace(
                iface_key + " for " + symbol_prefix_ + "." + target_name,
                super_symbols);
          }
          impl_vtables_.emplace(iface_key + " for " + target_name, super_symbols);
        };
        for (const std::string& sup : collect_super_interfaces(written_interface)) {
          const std::string key = interface_key(sup);
          const auto order = interface_methods_.find(key);
          if (order == interface_methods_.end()) continue;
          install(sup, order->second);
          if (key != sup) install(key, order->second);
        }
      };
  // Each implementation's table lists the symbols in the interface's own order,
  // so the index a call uses is the index the interface declared.
  for (const auto& impl : program.impls()) {
    // `impl Into<int> for Meters` instantiates the `Into` template; the method
    // order the table follows is the template's.
    auto order = interface_methods_.find(impl->interface_name());
    if (order == interface_methods_.end()) {
      const std::string& written = impl->interface_name();
      const std::size_t lt = written.find('<');
      if (lt != std::string::npos)
        order = interface_methods_.find(written.substr(0, lt));
    }
    if (order == interface_methods_.end()) continue;
    std::vector<std::string> symbols;
    for (const std::string& method : order->second) {
      std::string symbol;
      for (const Program::ImplMethodLink& link : program.impl_methods()) {
        if (link.interface_name == impl->interface_name() &&
            link.target_name == impl->target_name() &&
            link.method_name == method && link.declaration != nullptr) {
          symbol = link.declaration->has_link_symbol()
                       ? link.declaration->link_symbol()
                       : qualified_symbol(link.declaration->name());
          break;
        }
      }
      symbols.push_back(std::move(symbol));
    }
    register_prefix_vtables(impl->interface_name(), impl->target_name(),
                            order->second, symbols);
    if (!symbol_prefix_.empty() && impl->target_name().find('.') == std::string::npos) {
      impl_vtables_[impl->interface_name() + " for " + symbol_prefix_ + "." +
                    impl->target_name()] = symbols;
    }
    impl_vtables_[impl->interface_name() + " for " + impl->target_name()] =
        std::move(symbols);
  }
  // Clones of generic impl blocks (`impl<T> Sized for Box<T>`) have no ImplDecl
  // of their own: Sema records each clone as an ImplMethodLink once the concrete
  // target exists. Every group the AST loop did not already register gets a
  // vtable too, so an instance can still be used through an interface value.
  struct CloneImplGroup {
    std::string interface_name;
    std::string target_name;
    std::unordered_map<std::string, std::string> symbols;
  };
  std::vector<std::string> clone_order;
  std::unordered_map<std::string, CloneImplGroup> clone_groups;
  for (const Program::ImplMethodLink& link : program.impl_methods()) {
    if (link.declaration == nullptr) continue;
    const std::string key = link.interface_name + " for " + link.target_name;
    if (impl_vtables_.count(key) != 0) continue;
    auto inserted = clone_groups.emplace(
        key, CloneImplGroup{link.interface_name, link.target_name, {}});
    if (inserted.second) clone_order.push_back(key);
    inserted.first->second.symbols[link.method_name] =
        link.declaration->has_link_symbol()
            ? link.declaration->link_symbol()
            : qualified_symbol(link.declaration->name());
  }
  for (const std::string& key : clone_order) {
    const CloneImplGroup& group = clone_groups[key];
    auto order = interface_methods_.find(group.interface_name);
    if (order == interface_methods_.end()) {
      const std::size_t lt = group.interface_name.find('<');
      if (lt != std::string::npos)
        order = interface_methods_.find(group.interface_name.substr(0, lt));
    }
    std::vector<std::string> method_names;
    if (order != interface_methods_.end()) {
      method_names = order->second;
    } else {
      for (const auto& entry : group.symbols)
        method_names.push_back(entry.first);
      std::sort(method_names.begin(), method_names.end());
    }
    std::vector<std::string> symbols;
    for (const std::string& method : method_names) {
      const auto found = group.symbols.find(method);
      symbols.push_back(found != group.symbols.end() ? found->second : "");
    }
    register_prefix_vtables(group.interface_name, group.target_name,
                            method_names, symbols);
    impl_vtables_[key] = symbols;
    if (!symbol_prefix_.empty() && group.target_name.find('.') == std::string::npos) {
      impl_vtables_[group.interface_name + " for " + symbol_prefix_ + "." +
                    group.target_name] = std::move(symbols);
    }
  }
  // `impl Drop for T` is the only route to a user destructor. The symbol a type's
  // binding runs is recorded as the module that declared the body emits it, so a
  // value in another module calls the same function.
  for (const Program::ImplMethodLink& link : program.impl_methods()) {
    if (link.declaration == nullptr || !link.declaration->is_destructor()) continue;
    const std::string& interface = link.interface_name;
    const bool drop_interface =
        interface == "Drop" ||
        (interface.size() > 5 &&
         interface.compare(interface.size() - 5, 5, ".Drop") == 0);
    if (!drop_interface) continue;
    const std::string symbol =
        link.declaration->has_link_symbol()
            ? link.declaration->link_symbol()
            : qualified_symbol(link.declaration->name());
    destructor_symbols_[link.target_name] = symbol;
    if (current_module_ != nullptr)
      current_module_->register_destructor(link.target_name, symbol);
    if (!symbol_prefix_.empty() && link.target_name.find('.') == std::string::npos) {
      const std::string qualified_target = symbol_prefix_ + "." + link.target_name;
      destructor_symbols_[qualified_target] = symbol;
      if (current_module_ != nullptr)
        current_module_->register_destructor(qualified_target, symbol);
    }
  }
}

Type TirBuilder::call_argument_type(const CallExpr& call, std::size_t index) const {
  std::string name = call.has_resolved_symbol() ? call.resolved_symbol() : call.callee();
  auto found = functions_by_name_.find(name);
  if (found == functions_by_name_.end() && !symbol_prefix_.empty()) {
    const std::string prefix = symbol_prefix_ + ".";
    if (name.rfind(prefix, 0) == 0)
      found = functions_by_name_.find(name.substr(prefix.size()));
  }
  if (found == functions_by_name_.end() || found->second == nullptr) return Type{};
  const auto& parameters = found->second->parameters();
  const std::size_t offset = (call.is_method_call() ? 1 : 0) + index;
  if (offset >= parameters.size()) return Type{};
  return parameters[offset].type;
}

tir::Value TirBuilder::lower_coerced(const Expr& expression, const Type& target,
                                     tir::Function& function) {
  const tir::Value value = lower_expression(expression, function);
  if (!value.is_valid() || !is_interface_object(target)) return value;
  if (is_interface_object(expression.type())) return value;
  return lower_interface_value(value, expression.type(), target, function,
                               expression.location());
}

tir::Value TirBuilder::lower_interface_value(const tir::Value& concrete,
                                             const Type& concrete_type,
                                             const Type& interface_type,
                                             tir::Function& function,
                                             const SourceLocation& location) {
  const std::string interface_name = interface_name_of(interface_type);
  // A pointer to the aggregate is the object's address, so the implementation is
  // the element type's and the pointer is used as the data half unchanged.
  Type entity_type = concrete_type;
  if (entity_type.is_pointer() && !entity_type.is_c_function_pointer() &&
      true && entity_type.element_type().is_struct())
    entity_type = entity_type.element_type();
  const std::string target_name =
      entity_type.is_struct() ? entity_type.struct_name() : entity_type.to_string();
  const auto table = impl_vtables_.find(interface_name + " for " + target_name);
  if (table == impl_vtables_.end()) {
    diagnostics_.error(diag::kTypeMismatch, location,
                       "'" + target_name + "' does not implement '" + interface_name + "'");
    return tir::Value{};
  }

  const Type object_pointer = Type::pointer_type(Type::void_type());

  // The object's address. A pointer already is that address; a value is boxed
  // in collector-managed storage (`interface.box`) rather than a stack Alloca
  // so an interface fat pointer that escapes its defining scope or function
  // never dangles.
  tir::Value data_pointer;
  if (concrete_type.is_pointer()) {
    data_pointer = concrete;
  } else {
    const Type boxed_ptr_type = Type::pointer_type(concrete_type);
    tir::Value sz_val = function.allocate_value(Type::u64_type());
    {
      tir::Op sz_op;
      sz_op.kind = tir::OpKind::ConstantInt;
      sz_op.location = location;
      sz_op.result = sz_val;
      sz_op.integer_value = static_cast<long long>(
          std::max<uint64_t>(1, nirq::type_size(concrete_type)));
      function.add_operation(std::move(sz_op));
    }
    tir::Value boxed = function.allocate_value(boxed_ptr_type);
    {
      tir::Op alloc_op;
      alloc_op.kind = tir::OpKind::Call;
      alloc_op.location = location;
      alloc_op.callee = "interface.box";
      alloc_op.arguments.push_back(sz_val);
      alloc_op.result = boxed;
      function.add_operation(std::move(alloc_op));
    }
    {
      tir::Op store;
      store.kind = tir::OpKind::Store;
      store.location = location;
      store.lhs = boxed;
      store.operand = concrete;
      store.result = boxed;
      function.add_operation(std::move(store));
    }
    data_pointer = function.allocate_value(object_pointer);
    {
      tir::Op cast;
      cast.kind = tir::OpKind::Cast;
      cast.location = location;
      cast.operand = boxed;
      cast.result = data_pointer;
      function.add_operation(std::move(cast));
    }
  }

  // The table is a compile-time global: slot 0 is the concrete type's drop entry
  // and the remaining slots use program-wide method slots, so the same table
  // serves every interface the concrete type implements. The coercion takes its
  // address, so nothing is built while the program runs.
  std::string order_name = interface_name;
  auto order = interface_methods_.find(order_name);
  if (order == interface_methods_.end()) {
    const std::size_t lt = order_name.find('<');
    if (lt != std::string::npos) {
      order_name = order_name.substr(0, lt);
      order = interface_methods_.find(order_name);
    }
  }
  auto slot_table = interface_method_slots_.find(order_name);
  std::vector<std::string> entries;
  entries.push_back(ensure_drop_function(entity_type));
  const std::string drop_entry = entries.front();
  if (slot_table != interface_method_slots_.end() &&
      order != interface_methods_.end() && interface_method_slot_count_ > 0) {
    entries.resize(1 + interface_method_slot_count_, drop_entry);
    for (std::size_t i = 0;
         i < order->second.size() && i < table->second.size(); ++i) {
      if (table->second[i].empty()) continue;
      const auto slot = slot_table->second.find(order->second[i]);
      if (slot == slot_table->second.end()) continue;
      entries[1 + slot->second] = qualified_symbol(table->second[i]);
    }
  } else {
    for (const std::string& method : table->second) {
      entries.push_back(method.empty() ? drop_entry
                                       : qualified_symbol(method));
    }
  }
  tir::Value table_pointer = function.allocate_value(object_pointer);
  {
    tir::Op reference;
    reference.kind = tir::OpKind::VtableRef;
    reference.location = location;
    reference.callee =
        qualified_symbol("__nrq_vtable_" + interface_name + "_" + target_name);
    reference.release_callees = std::move(entries);
    reference.result = table_pointer;
    function.add_operation(std::move(reference));
  }

  tir::Value object = function.allocate_value(interface_type);
  tir::Op pack;
  pack.kind = tir::OpKind::AggregatePack;
  pack.location = location;
  pack.result = object;
  pack.aggregate_elements.push_back(data_pointer);
  pack.aggregate_elements.push_back(table_pointer);
  function.add_operation(std::move(pack));
  return object;
}

tir::Value TirBuilder::lower_interface_method_call(const CallExpr& call,
                                                   tir::Function& function) {
  const Type receiver_type = call.receiver()->type();
  std::string interface_name = interface_name_of(receiver_type);
  auto order = interface_methods_.find(interface_name);
  // `Into<int>` is an instance of the `Into` template; the method order is the
  // template's, which is what the catalog records.
  if (order == interface_methods_.end()) {
    const std::size_t lt = interface_name.find('<');
    if (lt != std::string::npos) {
      interface_name = interface_name.substr(0, lt);
      order = interface_methods_.find(interface_name);
    }
  }
  if (order == interface_methods_.end()) {
    diagnostics_.error(kUnresolvedSymbol, call.location(),
                       "internal: no interface named '" + interface_name + "'");
    return tir::Value{};
  }
  std::string member_name = call.callee();
  if (const std::size_t dot = member_name.rfind('.'); dot != std::string::npos)
    member_name = member_name.substr(dot + 1);
  std::size_t index = order->second.size();
  for (std::size_t i = 0; i < order->second.size(); ++i) {
    if (order->second[i] == member_name) {
      index = i;
      break;
    }
  }
  if (index == order->second.size()) {
    diagnostics_.error(kUnresolvedSymbol, call.location(),
                       "interface '" + interface_name + "' has no method '" +
                           member_name + "'");
    return tir::Value{};
  }
  std::size_t slot = index;
  if (const auto slots = interface_method_slots_.find(interface_name);
      slots != interface_method_slots_.end()) {
    const auto found = slots->second.find(member_name);
    if (found != slots->second.end()) slot = found->second;
  }

  tir::Value object = lower_expression(*call.receiver(), function);
  if (!object.is_valid()) return tir::Value{};
  const Type object_pointer = Type::pointer_type(Type::void_type());

  tir::Value data_pointer = function.allocate_value(object_pointer);
  {
    tir::Op extract;
    extract.kind = tir::OpKind::AggregateExtract;
    extract.location = call.location();
    extract.operand = object;
    extract.field_index = 0;
    extract.result = data_pointer;
    function.add_operation(std::move(extract));
  }
  tir::Value table_pointer = function.allocate_value(object_pointer);
  {
    tir::Op extract;
    extract.kind = tir::OpKind::AggregateExtract;
    extract.location = call.location();
    extract.operand = object;
    extract.field_index = 1;
    extract.result = table_pointer;
    function.add_operation(std::move(extract));
  }
  tir::Value index_value = function.allocate_value(Type::int_type());
  {
    tir::Op constant;
    constant.kind = tir::OpKind::ConstantInt;
    constant.location = call.location();
    constant.result = index_value;
    // Slot 0 is the drop entry; method slots follow it program-wide.
    constant.integer_value = static_cast<long long>(slot + 1);
    function.add_operation(std::move(constant));
  }
  // The entry is read as a callable pointer: its slot carries that type so the
  // load and the slot agree, while the table itself stores bare addresses.
  const Type callable_pointer = Type::pointer_type(Type::any_function_type());
  tir::Value entry_pointer = function.allocate_value(callable_pointer);
  {
    tir::Op gep;
    gep.kind = tir::OpKind::GetElementPtr;
    gep.location = call.location();
    gep.lhs = table_pointer;
    gep.operand = index_value;
    gep.field_index = -1;
    gep.result = entry_pointer;
    function.add_operation(std::move(gep));
  }
  tir::Value callee = function.allocate_value(callable_pointer);
  {
    tir::Op load;
    load.kind = tir::OpKind::Load;
    load.location = call.location();
    load.lhs = entry_pointer;
    load.result = callee;
    function.add_operation(std::move(load));
  }

  std::vector<tir::Value> arguments;
  arguments.push_back(data_pointer);
  for (const ExprPtr& argument : call.arguments()) {
    const tir::Value value = lower_expression(*argument, function);
    if (!value.is_valid()) return tir::Value{};
    arguments.push_back(value);
  }

  tir::Value result;
  const Type result_type = call.type();
  if (result_type.is_valid() && !result_type.is_void())
    result = function.allocate_value(result_type);
  tir::Op invoke;
  invoke.kind = tir::OpKind::CallIndirect;
  invoke.location = call.location();
  invoke.operand = callee;
  invoke.arguments = std::move(arguments);
  invoke.result = result;
  function.add_operation(std::move(invoke));
  return result;
}


std::string TirBuilder::qualified_symbol(const std::string& name) const {
  return symbol_prefix_.empty() ? name : symbol_prefix_ + "." + name;
}

std::string TirBuilder::destructor_symbol_for(const Type& type) const {
  if (!type.is_struct()) return {};
  if (is_interface_object(type)) return {};
  const auto found = destructor_symbols_.find(type.struct_name());
  return found != destructor_symbols_.end() ? found->second : std::string{};
}

bool TirBuilder::type_contains_destructor(
    const Type& type, std::unordered_set<std::string>& active) const {
  if (type.is_array()) return type_contains_destructor(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (type_contains_destructor(element, active)) return true;
    return false;
  }
  if (type.is_struct()) {
    if (!destructor_symbol_for(type).empty()) return true;
    if (type.struct_fields().empty()) return false;
    if (!active.insert(type.struct_name()).second) return false;
    bool found = false;
    for (const auto& field : type.struct_fields()) {
      if (type_contains_destructor(field.second, active)) {
        found = true;
        break;
      }
    }
    active.erase(type.struct_name());
    return found;
  }
  return false;
}

bool TirBuilder::has_nested_destructor(const Type& type) const {
  std::unordered_set<std::string> active;
  if (type.is_array()) return type_contains_destructor(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (type_contains_destructor(element, active)) return true;
    return false;
  }
  if (type.is_struct() && !type.struct_fields().empty()) {
    active.insert(type.struct_name());
    for (const auto& field : type.struct_fields()) {
      if (type_contains_destructor(field.second, active)) return true;
    }
  }
  return false;
}

std::string TirBuilder::ensure_drop_function(const Type& entity_type) {
  const std::string target = entity_type.is_struct() ? entity_type.struct_name()
                                                     : entity_type.to_string();
  const std::string symbol = qualified_symbol("__nrq_drop_" + target);
  if (current_module_ == nullptr || !drop_functions_.insert(symbol).second)
    return symbol;
  // The concrete type's teardown: the fields it owns are released, then the
  // object's own storage. The pointer is typed by the aggregate so the field walk
  // knows what it is releasing. It is a real function in the module so the table
  // can hold its address, and every table the type appears in shares it.
  auto body = std::make_unique<tir::Function>(symbol, Type::void_type());
  body->set_compiler_generated(true);
  if (current_function_ != nullptr && current_function_->location().is_valid()) {
    body->set_location(current_function_->location());
  }
  const Type typed_pointer =
      Type::pointer_type(entity_type.is_struct() ? entity_type
                                                 : Type::void_type());
  tir::Value self = body->allocate_value(typed_pointer);
  body->add_parameter("self", typed_pointer, self);
  // The program's destructor runs while the object is still readable: the table
  // entry is the last owner, so it is the last chance to call it.
  const std::string object_drop = destructor_symbol_for(entity_type);
  if (!object_drop.empty()) {
    tir::Op call;
    call.kind = tir::OpKind::Call;
    call.location = SourceLocation{};
    call.callee = object_drop;
    call.arguments.push_back(self);
    body->add_operation(std::move(call));
  }
  // Recursively drop owned and `Drop`-implementing fields of the concrete
  // struct after its own `Drop::drop` (if any) and before freeing its block.
  if (entity_type.is_struct() &&
      (contains_owned_resource_tir(entity_type) ||
       has_nested_destructor(entity_type))) {
    tir::Value zero = body->allocate_value(Type::u64_type());
    {
      tir::Op z;
      z.kind = tir::OpKind::ConstantInt;
      z.location = SourceLocation{};
      z.result = zero;
      z.integer_value = 0;
      body->add_operation(std::move(z));
    }
    tir::Value elem_ptr = body->allocate_value(entity_type);
    {
      tir::Op gep;
      gep.kind = tir::OpKind::GetElementPtr;
      gep.location = SourceLocation{};
      gep.lhs = self;
      gep.operand = zero;
      gep.field_index = -1;
      gep.result = elem_ptr;
      body->add_operation(std::move(gep));
    }
    tir::Value payload =
        body->allocate_value(entity_type, ValueOwnership::Owned);
    {
      tir::Op load;
      load.kind = tir::OpKind::Load;
      load.location = SourceLocation{};
      load.lhs = elem_ptr;
      load.result = payload;
      body->add_operation(std::move(load));
    }
    tir::Op drop_fields;
    drop_fields.kind = tir::OpKind::Call;
    drop_fields.location = SourceLocation{};
    drop_fields.callee = "aggregate.owned_drop";
    drop_fields.arguments.push_back(payload);
    body->add_operation(std::move(drop_fields));
  }
  // The object's storage is what the interface owns; the type's own field walk
  // runs wherever the object has a binding, and the table entry releases the block.
  {
    tir::Op release;
    release.kind = tir::OpKind::Call;
    release.callee = "memory.deallocate";
    release.arguments.push_back(self);
    body->add_operation(std::move(release));
  }
  tir::Op finish;
  finish.kind = tir::OpKind::Return;
  body->add_operation(std::move(finish));
  current_module_->add_function(std::move(body));
  return symbol;
}

std::string TirBuilder::ensure_cell_drop_function(
    const Type& payload_type, const std::string& cleanup_callee,
    const SourceLocation& location) {
  if (current_module_ == nullptr || !payload_type.is_valid()) return {};
  const std::string user_drop = destructor_symbol_for(payload_type);
  const bool owns_resources = contains_owned_resource_tir(payload_type);
  const bool nested_drop = has_nested_destructor(payload_type);
  if (user_drop.empty() && !owns_resources && !nested_drop &&
      cleanup_callee.empty())
    return {};
  std::string target = payload_type.is_struct() ? payload_type.struct_name()
                                                : payload_type.to_string();
  for (char& ch : target) {
    const bool safe = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                      (ch >= '0' && ch <= '9') || ch == '_';
    if (!safe) ch = '_';
  }
  const bool type_release_handles_payload =
      !user_drop.empty() || owns_resources || nested_drop;
  // The type itself owns the teardown when it has a destructor, owned fields or
  // nested destructors; otherwise the capture's cleanup callee is the only
  // teardown and two different domains over the same payload need distinct
  // helpers.
  if (!type_release_handles_payload && !cleanup_callee.empty()) {
    target += "__";
    for (char ch : cleanup_callee) {
      const bool safe = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '_';
      target.push_back(safe ? ch : '_');
    }
  }
  const std::string symbol = qualified_symbol("__nrq_drop_cell_" + target);
  if (!drop_functions_.insert(symbol).second) return symbol;
  auto drop_fn = std::make_unique<tir::Function>(symbol, Type::void_type());
  drop_fn->set_compiler_generated(true);
  drop_fn->set_location(location);
  const Type self_type = Type::pointer_type(payload_type);
  tir::Value self =
      drop_fn->allocate_value(self_type, ValueOwnership::MutableBorrowed);
  drop_fn->add_parameter("self", self_type, self);
  // The cell allocation hands us a pointer to the payload; address the payload
  // through a zero-index GEP before loading it by value, matching the layout the
  // allocator and every other cell access use.
  tir::Value zero = drop_fn->allocate_value(Type::u64_type());
  {
    tir::Op z;
    z.kind = tir::OpKind::ConstantInt;
    z.location = location;
    z.result = zero;
    z.integer_value = 0;
    drop_fn->add_operation(std::move(z));
  }
  tir::Value elem_ptr = drop_fn->allocate_value(payload_type);
  {
    tir::Op gep;
    gep.kind = tir::OpKind::GetElementPtr;
    gep.location = location;
    gep.lhs = self;
    gep.operand = zero;
    gep.field_index = -1;
    gep.result = elem_ptr;
    drop_fn->add_operation(std::move(gep));
  }
  tir::Value value = drop_fn->allocate_value(payload_type, ValueOwnership::Owned);
  {
    tir::Op load;
    load.kind = tir::OpKind::Load;
    load.location = location;
    load.lhs = elem_ptr;
    load.result = value;
    drop_fn->add_operation(std::move(load));
  }
  if (type_release_handles_payload) {
    release_owned_value(payload_type, value, location, *drop_fn);
  } else {
    tir::Op call;
    call.kind = tir::OpKind::Call;
    call.location = location;
    call.callee = cleanup_callee;
    value.ownership = ownership_for_release(cleanup_callee);
    call.arguments.push_back(value);
    drop_fn->add_operation(std::move(call));
  }
  tir::Op ret;
  ret.kind = tir::OpKind::Return;
  ret.location = location;
  drop_fn->add_operation(std::move(ret));
  current_module_->add_function(std::move(drop_fn));
  return symbol;
}

void TirBuilder::emit_interface_drop(const DeferredCall& deferred,
                                     tir::Function& function) {
  if (!deferred.owner_slot.is_valid()) return;
  tir::Function::LocationScope cleanup_loc(function, deferred.location,
                                           /*generated=*/true);
  const Type object_pointer = Type::pointer_type(Type::void_type());
  tir::Value object = load_value(function, deferred.location, deferred.owner_slot);
  if (!object.is_valid()) return;

  tir::Value table = function.allocate_value(object_pointer);
  {
    tir::Op extract;
    extract.kind = tir::OpKind::AggregateExtract;
    extract.location = deferred.location;
    extract.operand = object;
    extract.field_index = 1;
    extract.result = table;
    function.add_operation(std::move(extract));
  }
  tir::Value data = function.allocate_value(object_pointer);
  {
    tir::Op extract;
    extract.kind = tir::OpKind::AggregateExtract;
    extract.location = deferred.location;
    extract.operand = object;
    extract.field_index = 0;
    extract.result = data;
    function.add_operation(std::move(extract));
  }
  tir::Value index = function.allocate_value(Type::int_type());
  {
    tir::Op constant;
    constant.kind = tir::OpKind::ConstantInt;
    constant.location = deferred.location;
    constant.result = index;
    constant.integer_value = 0;
    function.add_operation(std::move(constant));
  }
  const Type callable = Type::pointer_type(Type::any_function_type());
  tir::Value entry = function.allocate_value(callable);
  {
    tir::Op gep;
    gep.kind = tir::OpKind::GetElementPtr;
    gep.location = deferred.location;
    gep.lhs = table;
    gep.operand = index;
    gep.field_index = -1;
    gep.result = entry;
    function.add_operation(std::move(gep));
  }
  tir::Value teardown = function.allocate_value(callable);
  {
    tir::Op load;
    load.kind = tir::OpKind::Load;
    load.location = deferred.location;
    load.lhs = entry;
    load.result = teardown;
    function.add_operation(std::move(load));
  }
  tir::Op invoke;
  invoke.kind = tir::OpKind::CallIndirect;
  invoke.location = deferred.location;
  invoke.operand = teardown;
  invoke.arguments.push_back(data);
  function.add_operation(std::move(invoke));
}

}  // namespace nirq

