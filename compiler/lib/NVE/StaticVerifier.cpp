#include "nirqoba/NVE/StaticVerifier.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include "nirqoba/NVE/IntegerDomain.h"

namespace nirq {

namespace nve {

namespace {

// ----------------------------------------------------------------- helpers

bool type_is_int_like(const Type& type) {
  return type.is_integer() || type.is_char();
}

IntType int_type_for(const Type& type) {
  if (type.is_char()) return IntType{false, 32};
  if (type.is_enum()) return IntType{true, 64};
  if (type.is_integer()) {
    unsigned bits = static_cast<unsigned>(type.bit_width());
    if (bits == 0 || bits > 64) bits = 64;
    return IntType{type.is_signed_integer(), bits};
  }
  return IntType{true, 64};
}

std::string collapse_whitespace(const std::string& text) {
  std::string out;
  bool pending_space = false;
  for (char c : text) {
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      if (!out.empty()) pending_space = true;
      continue;
    }
    if (pending_space) out.push_back(' ');
    pending_space = false;
    out.push_back(c);
  }
  return out;
}

std::string format_signed(std::uint64_t raw, IntType type) {
  if (type.is_signed) return std::to_string(signed_bits(raw, type.bits));
  return std::to_string(wrap_bits(raw, type.bits));
}

std::string format_int_range(const IntRange& range) {
  if (range.kind == IntRange::Kind::Top) return "unknown";
  if (range.kind == IntRange::Kind::Bottom) return "unreachable";
  if (range.is_singleton()) return format_signed(range.lo, range.type);
  return "[" + format_signed(range.lo, range.type) + ", " +
         format_signed(range.hi, range.type) + "]";
}

struct Value {
  enum class Kind { Unknown, Bool, Int, Pointer };
  Kind kind = Kind::Unknown;
  bool bool_known = false;
  bool bool_value = false;
  IntRange range;
  bool pointer_known = false;
  bool pointer_null = false;

  static Value unknown() { return Value{}; }
  static Value boolean(bool value) {
    Value v;
    v.kind = Kind::Bool;
    v.bool_known = true;
    v.bool_value = value;
    return v;
  }
  static Value bool_unknown() {
    Value v;
    v.kind = Kind::Bool;
    v.bool_known = false;
    return v;
  }
  static Value integer(const IntRange& range) {
    Value v;
    v.kind = Kind::Int;
    v.range = range;
    return v;
  }
  static Value integer_top(IntType type) {
    return Value::integer(IntRange::top(type));
  }
  static Value pointer(bool known, bool is_null) {
    Value v;
    v.kind = Kind::Pointer;
    v.pointer_known = known;
    v.pointer_null = is_null;
    return v;
  }
};

std::string format_value(const Value& value) {
  switch (value.kind) {
    case Value::Kind::Unknown: return "unknown";
    case Value::Kind::Bool:
      return value.bool_known ? (value.bool_value ? "true" : "false")
                              : "unknown";
    case Value::Kind::Int: return format_int_range(value.range);
    case Value::Kind::Pointer:
      if (!value.pointer_known) return "unknown";
      return value.pointer_null ? "null" : "non-null";
  }
  return "unknown";
}

bool same_value(const Value& a, const Value& b) {
  if (a.kind != b.kind) return false;
  switch (a.kind) {
    case Value::Kind::Unknown: return true;
    case Value::Kind::Bool:
      return a.bool_known == b.bool_known &&
             (!a.bool_known || a.bool_value == b.bool_value);
    case Value::Kind::Int:
      if (a.range.type != b.range.type) return false;
      if (a.range.kind != b.range.kind) return false;
      if (a.range.kind == IntRange::Kind::Range)
        return a.range.lo == b.range.lo && a.range.hi == b.range.hi;
      return true;
    case Value::Kind::Pointer:
      return a.pointer_known == b.pointer_known &&
             (!a.pointer_known || a.pointer_null == b.pointer_null);
  }
  return false;
}

// Structural fingerprint used by the summary cache. The fingerprint covers the
// declaration shape and the parts of the body that define a scalar function's
// behaviour; a change to any of them invalidates cached summaries.
std::uint64_t hash_mix(std::uint64_t hash, std::uint64_t value) {
  hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
  return hash;
}

std::uint64_t hash_text(std::uint64_t hash, const std::string& text) {
  for (unsigned char c : text) hash = hash_mix(hash, static_cast<std::uint64_t>(c));
  return hash_mix(hash, text.size());
}

bool is_null_literal(const Expr& expr) {
  return expr.kind() == Expr::Kind::IntegerLiteral &&
         static_cast<const IntegerLiteralExpr&>(expr).is_null_pointer();
}

// ----------------------------------------------------------------- data

struct EvalResult {
  Value value;
  bool unsupported = false;
  std::string unsupported_category;
  std::string unsupported_reason;
  bool overflow = false;
  bool div_by_zero = false;
  bool truncated = false;
  std::set<std::uint64_t> deps;
  bool constant_only = true;
  bool used_summary = false;
  bool used_nullability = false;
  std::string note;

  static EvalResult unsupported_result(const std::string& category,
                                       const std::string& reason) {
    EvalResult result;
    result.unsupported = true;
    result.unsupported_category = category;
    result.unsupported_reason = reason;
    result.value = Value::unknown();
    result.constant_only = false;
    return result;
  }
};

struct VarState {
  Type type;
  bool initialized = true;
  bool address_taken = false;
  bool nullable_pointer = false;
  bool mutable_binding = true;
  Value value;
  std::set<std::uint64_t> deps;
  bool overflow = false;
  bool div_by_zero = false;
  // Set when the binding was produced by an expression outside the supported
  // verification subset (for example an extern call). Reading such a variable
  // reports Unsupported rather than plain Unproven, because no amount of range
  // narrowing can analyse the expression that produced it.
  bool unsupported = false;
  std::string unsupported_category;
  std::string unsupported_reason;
  std::string note;
};

struct State {
  std::unordered_map<std::string, VarState> vars;
  bool reachable = true;
};

struct SummaryState {
  bool unusable = false;
  std::string unusable_reason;
  std::set<std::string> dependencies;
  std::vector<EvalResult> returns;
};

struct ProofOutcome {
  ProofState state = ProofState::Unproven;
  std::string category;
  std::string rule;
  std::string inferred;
  std::string explanation;
  std::string guidance;
  std::set<std::uint64_t> deps;

  static int severity(ProofState value) {
    switch (value) {
      case ProofState::Proven: return 0;
      case ProofState::Unproven: return 1;
      case ProofState::Unsupported: return 2;
      case ProofState::Contradicted: return 3;
      case ProofState::RuntimeEnforced: return 1;
    }
    return 1;
  }

  // Precedence for aggregating the outcome of one clause across paths:
  // Contradicted > Unsupported > Unproven > Proven.
  static ProofOutcome merge(const ProofOutcome& a, const ProofOutcome& b) {
    const int sa = severity(a.state);
    const int sb = severity(b.state);
    ProofOutcome merged = sb > sa ? b : a;
    merged.deps.insert(a.deps.begin(), a.deps.end());
    merged.deps.insert(b.deps.begin(), b.deps.end());
    return merged;
  }
};

// Contract clauses of one function in source order with reserved obligation ids
// and the contract roles that are not checked at their statement position.
struct FunctionContracts {
  std::unordered_map<const VerifyClause*, std::uint64_t> ids;
  std::vector<const VerifyClause*> preconditions;
  std::vector<const VerifyClause*> postconditions;
  std::vector<const VerifyClause*> object_invariants;
  std::uint64_t next_clause_id = 1;
  bool has_loop_invariants = false;
};

struct DeferredRecord {
  const VerifyClause* clause = nullptr;
  bool checked = false;
  ProofOutcome outcome;
};

struct ScopedInvariantEntry {
  const VerifyClause* clause = nullptr;
  std::string path;
  bool checked = false;
  ProofOutcome outcome;
};

struct ScopedFrame {
  std::vector<ScopedInvariantEntry> entries;
};

struct LoopInvariantRuntime {
  const VerifyClause* clause = nullptr;
  std::string path;
  bool checked = false;
  ProofOutcome outcome;
};

struct LoopTarget {
  std::vector<State> breaks;
  std::vector<State> continues;
  std::size_t scoped_frame_base = 0;
  std::vector<LoopInvariantRuntime>* loop_invariants = nullptr;
};

struct FunctionAnalysisRuntime {
  FunctionContracts contracts;
  std::vector<DeferredRecord> deferred;
  bool unsupported_control_flow = false;
  std::unordered_set<std::uint64_t> assumed_obligation_ids;
  std::set<std::pair<const CallExpr*, const VerifyClause*>>
      call_site_obligations;
};

struct ModifiedSet {
  std::set<std::string> names;
  bool has_call = false;
  bool unknown_effect = false;
};

struct SummaryEntry {
  std::string symbol;
  bool usable = false;
  std::string reason;
  EvalResult result;
  std::uint64_t definition_fingerprint = 0;
  std::vector<std::pair<std::string, std::uint64_t>> dependencies;
};

// ----------------------------------------------------------------- walkers

void collect_expr_names(const Expr& expr, std::set<std::string>& names);

void collect_pattern_names(const Pattern* pattern, std::set<std::string>& names) {
  if (!pattern) return;
  if (pattern->kind == PatternKind::Binding && !pattern->binding.name.empty())
    names.insert(pattern->binding.name);
  if (pattern->literal_expr) collect_expr_names(*pattern->literal_expr, names);
  if (pattern->subpattern) collect_pattern_names(pattern->subpattern.get(), names);
  for (const auto& element : pattern->elements)
    collect_pattern_names(element.get(), names);
  for (const auto& field : pattern->fields)
    collect_pattern_names(field.pattern.get(), names);
  collect_pattern_names(pattern->range_lower.get(), names);
  collect_pattern_names(pattern->range_upper.get(), names);
}

void collect_expr_names(const Expr& expr, std::set<std::string>& names) {
  switch (expr.kind()) {
    case Expr::Kind::Name: {
      const auto& name = static_cast<const NameExpr&>(expr);
      if (!name.is_function_ref()) names.insert(name.name());
      return;
    }
    case Expr::Kind::Unary:
      collect_expr_names(static_cast<const UnaryExpr&>(expr).operand(), names);
      return;
    case Expr::Kind::Binary: {
      const auto& binary = static_cast<const BinaryExpr&>(expr);
      collect_expr_names(binary.lhs(), names);
      collect_expr_names(binary.rhs(), names);
      return;
    }
    case Expr::Kind::Cast:
      collect_expr_names(static_cast<const CastExpr&>(expr).operand(), names);
      return;
    case Expr::Kind::Conditional: {
      const auto& conditional = static_cast<const ConditionalExpr&>(expr);
      collect_expr_names(conditional.condition(), names);
      collect_expr_names(conditional.then_value(), names);
      collect_expr_names(conditional.else_value(), names);
      return;
    }
    case Expr::Kind::Call: {
      const auto& call = static_cast<const CallExpr&>(expr);
      if (call.receiver()) collect_expr_names(*call.receiver(), names);
      if (call.callee_expr()) collect_expr_names(*call.callee_expr(), names);
      for (const ExprPtr& argument : call.arguments())
        if (argument) collect_expr_names(*argument, names);
      return;
    }
    case Expr::Kind::MemberAccess:
      collect_expr_names(static_cast<const MemberAccessExpr&>(expr).base(), names);
      return;
    case Expr::Kind::Index: {
      const auto& index = static_cast<const IndexExpr&>(expr);
      collect_expr_names(index.base(), names);
      collect_expr_names(index.index(), names);
      return;
    }
    case Expr::Kind::ArrayLiteral:
      for (const ExprPtr& element :
           static_cast<const ArrayLiteralExpr&>(expr).elements())
        if (element) collect_expr_names(*element, names);
      return;
    case Expr::Kind::TupleLiteral:
      for (const ExprPtr& element :
           static_cast<const TupleLiteralExpr&>(expr).elements())
        if (element) collect_expr_names(*element, names);
      return;
    case Expr::Kind::StructInit: {
      const auto& init = static_cast<const StructInitExpr&>(expr);
      for (const auto& field : init.field_inits())
        if (field.second) collect_expr_names(*field.second, names);
      for (const ExprPtr& field : init.positional_inits())
        if (field) collect_expr_names(*field, names);
      return;
    }
    case Expr::Kind::Is:
      collect_expr_names(static_cast<const IsExpr&>(expr).subject(), names);
      return;
    case Expr::Kind::Readonly:
      collect_expr_names(static_cast<const ReadonlyExpr&>(expr).operand(), names);
      return;
    case Expr::Kind::Old:
      collect_expr_names(static_cast<const OldExpr&>(expr).operand(), names);
      return;
    case Expr::Kind::Result:
      return;
    case Expr::Kind::Await:
      collect_expr_names(static_cast<const AwaitExpr&>(expr).operand(), names);
      return;
    case Expr::Kind::Propagate:
      collect_expr_names(static_cast<const PropagateExpr&>(expr).operand(), names);
      return;
    default:
      return;
  }
}

void collect_root_lvalue_name(const Expr& expr, std::set<std::string>& names) {
  switch (expr.kind()) {
    case Expr::Kind::Name:
      names.insert(static_cast<const NameExpr&>(expr).name());
      return;
    case Expr::Kind::MemberAccess:
      collect_root_lvalue_name(static_cast<const MemberAccessExpr&>(expr).base(),
                               names);
      return;
    case Expr::Kind::Index:
      collect_root_lvalue_name(static_cast<const IndexExpr&>(expr).base(), names);
      return;
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      if (unary.op() == UnaryOp::Dereference)
        collect_root_lvalue_name(unary.operand(), names);
      return;
    }
    default:
      return;
  }
}

void collect_address_taken_expr(const Expr& expr, std::set<std::string>& names);

void collect_address_taken_expr(const Expr& expr, std::set<std::string>& names) {
  switch (expr.kind()) {
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      if (unary.op() == UnaryOp::AddressOf)
        collect_root_lvalue_name(unary.operand(), names);
      collect_address_taken_expr(unary.operand(), names);
      return;
    }
    case Expr::Kind::Binary: {
      const auto& binary = static_cast<const BinaryExpr&>(expr);
      collect_address_taken_expr(binary.lhs(), names);
      collect_address_taken_expr(binary.rhs(), names);
      return;
    }
    case Expr::Kind::Cast:
      collect_address_taken_expr(static_cast<const CastExpr&>(expr).operand(),
                                 names);
      return;
    case Expr::Kind::Conditional: {
      const auto& conditional = static_cast<const ConditionalExpr&>(expr);
      collect_address_taken_expr(conditional.condition(), names);
      collect_address_taken_expr(conditional.then_value(), names);
      collect_address_taken_expr(conditional.else_value(), names);
      return;
    }
    case Expr::Kind::Call: {
      const auto& call = static_cast<const CallExpr&>(expr);
      if (call.receiver()) collect_address_taken_expr(*call.receiver(), names);
      if (call.callee_expr())
        collect_address_taken_expr(*call.callee_expr(), names);
      for (const ExprPtr& argument : call.arguments())
        if (argument) collect_address_taken_expr(*argument, names);
      return;
    }
    case Expr::Kind::MemberAccess:
      collect_address_taken_expr(
          static_cast<const MemberAccessExpr&>(expr).base(), names);
      return;
    case Expr::Kind::Index: {
      const auto& index = static_cast<const IndexExpr&>(expr);
      collect_address_taken_expr(index.base(), names);
      collect_address_taken_expr(index.index(), names);
      return;
    }
    case Expr::Kind::ArrayLiteral:
      for (const ExprPtr& element :
           static_cast<const ArrayLiteralExpr&>(expr).elements())
        if (element) collect_address_taken_expr(*element, names);
      return;
    case Expr::Kind::TupleLiteral:
      for (const ExprPtr& element :
           static_cast<const TupleLiteralExpr&>(expr).elements())
        if (element) collect_address_taken_expr(*element, names);
      return;
    case Expr::Kind::StructInit: {
      const auto& init = static_cast<const StructInitExpr&>(expr);
      for (const auto& field : init.field_inits())
        if (field.second) collect_address_taken_expr(*field.second, names);
      for (const ExprPtr& field : init.positional_inits())
        if (field) collect_address_taken_expr(*field, names);
      return;
    }
    case Expr::Kind::Readonly:
      collect_address_taken_expr(
          static_cast<const ReadonlyExpr&>(expr).operand(), names);
      return;
    case Expr::Kind::Old:
      collect_address_taken_expr(
          static_cast<const OldExpr&>(expr).operand(), names);
      return;
    case Expr::Kind::Result:
      return;
    default:
      return;
  }
}

void collect_address_taken(const Stmt& stmt, std::set<std::string>& names);

void collect_address_taken_block(const BlockStmt& block,
                                 std::set<std::string>& names) {
  for (const StmtPtr& child : block.statements())
    if (child) collect_address_taken(*child, names);
}

void collect_address_taken(const Stmt& stmt, std::set<std::string>& names) {
  switch (stmt.kind()) {
    case Stmt::Kind::Block:
      collect_address_taken_block(static_cast<const BlockStmt&>(stmt), names);
      return;
    case Stmt::Kind::VariableDeclaration:
      collect_address_taken_expr(
          static_cast<const VariableDeclarationStmt&>(stmt).initializer(), names);
      return;
    case Stmt::Kind::Seal:
      return;
    case Stmt::Kind::Destructuring:
      collect_address_taken_expr(
          static_cast<const DestructuringStmt&>(stmt).value(), names);
      return;
    case Stmt::Kind::Assignment: {
      const auto& assignment = static_cast<const AssignmentStmt&>(stmt);
      collect_address_taken_expr(assignment.target(), names);
      collect_address_taken_expr(assignment.value(), names);
      return;
    }
    case Stmt::Kind::CompoundAssignment: {
      const auto& assignment = static_cast<const CompoundAssignmentStmt&>(stmt);
      collect_address_taken_expr(assignment.target(), names);
      collect_address_taken_expr(assignment.value(), names);
      return;
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(stmt);
      collect_address_taken_expr(branch.condition(), names);
      collect_address_taken_block(branch.then_branch(), names);
      if (branch.has_else()) collect_address_taken(*branch.else_branch(), names);
      return;
    }
    case Stmt::Kind::While: {
      const auto& loop = static_cast<const WhileStmt&>(stmt);
      collect_address_taken_expr(loop.condition(), names);
      collect_address_taken_block(loop.body(), names);
      return;
    }
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(stmt);
      if (loop.has_initializer()) collect_address_taken(*loop.initializer(), names);
      if (loop.has_condition()) collect_address_taken_expr(*loop.condition(), names);
      if (loop.has_step()) collect_address_taken(*loop.step(), names);
      collect_address_taken_block(loop.body(), names);
      return;
    }
    case Stmt::Kind::ForIn: {
      const auto& loop = static_cast<const ForInStmt&>(stmt);
      collect_address_taken_expr(loop.container(), names);
      collect_address_taken_block(loop.body(), names);
      return;
    }
    case Stmt::Kind::Switch: {
      const auto& sw = static_cast<const SwitchStmt&>(stmt);
      collect_address_taken_expr(sw.subject(), names);
      for (const SwitchCase& arm : sw.cases()) {
        if (arm.guard) collect_address_taken_expr(*arm.guard, names);
        if (arm.body) collect_address_taken_block(*arm.body, names);
      }
      return;
    }
    case Stmt::Kind::Match: {
      const auto& match = static_cast<const MatchStmt&>(stmt);
      collect_address_taken_expr(match.subject(), names);
      for (const MatchStmtArm& arm : match.arms()) {
        if (arm.guard) collect_address_taken_expr(*arm.guard, names);
        if (arm.body) collect_address_taken_block(*arm.body, names);
      }
      return;
    }
    case Stmt::Kind::DoWhile: {
      const auto& loop = static_cast<const DoWhileStmt&>(stmt);
      collect_address_taken_block(loop.body(), names);
      collect_address_taken_expr(loop.condition(), names);
      return;
    }
    case Stmt::Kind::Label:
      if (static_cast<const LabelStmt&>(stmt).body())
        collect_address_taken(*static_cast<const LabelStmt&>(stmt).body(), names);
      return;
    case Stmt::Kind::Return: {
      const auto& ret = static_cast<const ReturnStmt&>(stmt);
      if (ret.has_value()) collect_address_taken_expr(*ret.value(), names);
      return;
    }
    case Stmt::Kind::DeferredCleanup:
      collect_address_taken_expr(
          static_cast<const DeferredCleanupStmt&>(stmt).expression(), names);
      return;
    case Stmt::Kind::TaskScope:
      collect_address_taken_block(static_cast<const TaskScopeStmt&>(stmt).body(),
                                  names);
      return;
    case Stmt::Kind::StreamFor:
      collect_address_taken_block(static_cast<const StreamForStmt&>(stmt).body(),
                                  names);
      return;
    case Stmt::Kind::Timeout: {
      const auto& region = static_cast<const TimeoutStmt&>(stmt);
      collect_address_taken_expr(region.duration(), names);
      collect_address_taken_block(region.body(), names);
      return;
    }
    case Stmt::Kind::Expression:
      collect_address_taken_expr(static_cast<const ExprStmt&>(stmt).expr(),
                                 names);
      return;
    case Stmt::Kind::Resolve:
      collect_address_taken_expr(static_cast<const ResolveStmt&>(stmt).value(),
                                 names);
      return;
    case Stmt::Kind::Fallback:
      collect_address_taken_expr(static_cast<const FallbackStmt&>(stmt).value(),
                                 names);
      return;
    case Stmt::Kind::Verify:
      for (const VerifyClause& clause :
           static_cast<const VerifyStmt&>(stmt).clauses())
        if (clause.condition)
          collect_address_taken_expr(*clause.condition, names);
      return;
    default:
      return;
  }
}

// Statement fingerprint for summary cache validation.
std::uint64_t hash_statement(std::uint64_t hash, const Stmt& stmt);
std::uint64_t hash_block_stmts(std::uint64_t hash, const BlockStmt& block) {
  for (const StmtPtr& child : block.statements()) {
    if (!child) continue;
    hash = hash_statement(hash, *child);
  }
  return hash_mix(hash, block.statements().size());
}

std::uint64_t hash_expression(std::uint64_t hash, const Expr& expr);

std::uint64_t hash_pattern(std::uint64_t hash, const Pattern* pattern) {
  if (!pattern) return hash_mix(hash, 0);
  hash = hash_mix(hash, static_cast<std::uint64_t>(pattern->kind));
  if (pattern->literal_expr)
    hash = hash_expression(hash, *pattern->literal_expr);
  if (pattern->subpattern) hash = hash_pattern(hash, pattern->subpattern.get());
  for (const auto& element : pattern->elements)
    hash = hash_pattern(hash, element.get());
  for (const auto& field : pattern->fields)
    hash = hash_pattern(hash, field.pattern.get());
  return hash;
}

std::uint64_t hash_expression(std::uint64_t hash, const Expr& expr) {
  hash = hash_mix(hash, static_cast<std::uint64_t>(expr.kind()));
  switch (expr.kind()) {
    case Expr::Kind::Name:
      return hash_text(hash, static_cast<const NameExpr&>(expr).name());
    case Expr::Kind::IntegerLiteral: {
      const auto& literal = static_cast<const IntegerLiteralExpr&>(expr);
      hash = hash_mix(hash, static_cast<std::uint64_t>(literal.value()));
      hash = hash_mix(hash, literal.is_null_pointer() ? 1 : 0);
      return hash_text(hash, literal.suffix());
    }
    case Expr::Kind::BoolLiteral:
      return hash_mix(hash, static_cast<const BoolLiteralExpr&>(expr).value() ? 1 : 0);
    case Expr::Kind::CharLiteral:
      return hash_mix(hash, static_cast<const CharLiteralExpr&>(expr).value());
    case Expr::Kind::StringLiteral:
      return hash_text(hash, static_cast<const StringLiteralExpr&>(expr).value());
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      hash = hash_mix(hash, static_cast<std::uint64_t>(unary.op()));
      return hash_expression(hash, unary.operand());
    }
    case Expr::Kind::Binary: {
      const auto& binary = static_cast<const BinaryExpr&>(expr);
      hash = hash_mix(hash, static_cast<std::uint64_t>(binary.op()));
      hash = hash_expression(hash, binary.lhs());
      return hash_expression(hash, binary.rhs());
    }
    case Expr::Kind::Cast: {
      const auto& cast = static_cast<const CastExpr&>(expr);
      hash = hash_text(hash, cast.target_type().to_string());
      return hash_expression(hash, cast.operand());
    }
    case Expr::Kind::Conditional: {
      const auto& conditional = static_cast<const ConditionalExpr&>(expr);
      hash = hash_expression(hash, conditional.condition());
      hash = hash_expression(hash, conditional.then_value());
      return hash_expression(hash, conditional.else_value());
    }
    case Expr::Kind::Call: {
      const auto& call = static_cast<const CallExpr&>(expr);
      hash = hash_text(hash, call.callee());
      for (const ExprPtr& argument : call.arguments())
        if (argument) hash = hash_expression(hash, *argument);
      return hash;
    }
    case Expr::Kind::MemberAccess: {
      const auto& member = static_cast<const MemberAccessExpr&>(expr);
      hash = hash_expression(hash, member.base());
      return hash_text(hash, member.member());
    }
    case Expr::Kind::Index: {
      const auto& index = static_cast<const IndexExpr&>(expr);
      hash = hash_expression(hash, index.base());
      return hash_expression(hash, index.index());
    }
    case Expr::Kind::ArrayLiteral:
      for (const ExprPtr& element :
           static_cast<const ArrayLiteralExpr&>(expr).elements())
        if (element) hash = hash_expression(hash, *element);
      return hash;
    case Expr::Kind::TupleLiteral:
      for (const ExprPtr& element :
           static_cast<const TupleLiteralExpr&>(expr).elements())
        if (element) hash = hash_expression(hash, *element);
      return hash;
    case Expr::Kind::Readonly:
      return hash_expression(
          hash, static_cast<const ReadonlyExpr&>(expr).operand());
    case Expr::Kind::Old:
      hash = hash_mix(hash, 0x01dULL);
      return hash_expression(hash, static_cast<const OldExpr&>(expr).operand());
    case Expr::Kind::Result:
      return hash_mix(hash, 0x01eULL);
    case Expr::Kind::Await:
      return hash_expression(hash,
                             static_cast<const AwaitExpr&>(expr).operand());
    case Expr::Kind::Propagate:
      return hash_expression(hash,
                             static_cast<const PropagateExpr&>(expr).operand());
    default:
      return hash;
  }
}

std::uint64_t hash_statement(std::uint64_t hash, const Stmt& stmt) {
  hash = hash_mix(hash, static_cast<std::uint64_t>(stmt.kind()));
  switch (stmt.kind()) {
    case Stmt::Kind::Block:
      return hash_block_stmts(hash, static_cast<const BlockStmt&>(stmt));
    case Stmt::Kind::VariableDeclaration: {
      const auto& declaration =
          static_cast<const VariableDeclarationStmt&>(stmt);
      hash = hash_text(hash, declaration.name());
      hash = hash_mix(hash, static_cast<std::uint64_t>(declaration.binding()));
      hash = hash_mix(hash, declaration.is_sealed() ? 1 : 0);
      hash = hash_mix(hash, declaration.is_nullable() ? 1 : 0);
      if (declaration.has_annotation())
        hash = hash_text(hash, declaration.annotation().to_string());
      return hash_expression(hash, declaration.initializer());
    }
    case Stmt::Kind::Seal: {
      return hash_text(hash, static_cast<const SealStmt&>(stmt).name());
    }
    case Stmt::Kind::Assignment: {
      const auto& assignment = static_cast<const AssignmentStmt&>(stmt);
      hash = hash_expression(hash, assignment.target());
      return hash_expression(hash, assignment.value());
    }
    case Stmt::Kind::CompoundAssignment: {
      const auto& assignment =
          static_cast<const CompoundAssignmentStmt&>(stmt);
      hash = hash_mix(hash, static_cast<std::uint64_t>(assignment.op()));
      hash = hash_expression(hash, assignment.target());
      return hash_expression(hash, assignment.value());
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(stmt);
      hash = hash_expression(hash, branch.condition());
      hash = hash_block_stmts(hash, branch.then_branch());
      if (branch.has_else()) hash = hash_statement(hash, *branch.else_branch());
      return hash;
    }
    case Stmt::Kind::While: {
      const auto& loop = static_cast<const WhileStmt&>(stmt);
      hash = hash_expression(hash, loop.condition());
      return hash_block_stmts(hash, loop.body());
    }
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(stmt);
      if (loop.has_initializer()) hash = hash_statement(hash, *loop.initializer());
      if (loop.has_condition()) hash = hash_expression(hash, *loop.condition());
      if (loop.has_step()) hash = hash_statement(hash, *loop.step());
      return hash_block_stmts(hash, loop.body());
    }
    case Stmt::Kind::DoWhile: {
      const auto& loop = static_cast<const DoWhileStmt&>(stmt);
      hash = hash_block_stmts(hash, loop.body());
      return hash_expression(hash, loop.condition());
    }
    case Stmt::Kind::Return: {
      const auto& ret = static_cast<const ReturnStmt&>(stmt);
      if (ret.has_value()) hash = hash_expression(hash, *ret.value());
      return hash;
    }
    case Stmt::Kind::Break:
    case Stmt::Kind::Continue:
    case Stmt::Kind::Goto:
      return hash;
    case Stmt::Kind::Expression:
      return hash_expression(hash, static_cast<const ExprStmt&>(stmt).expr());
    case Stmt::Kind::Verify: {
      const auto& verify_stmt = static_cast<const VerifyStmt&>(stmt);
      hash = hash_mix(hash,
                      static_cast<std::uint64_t>(verify_stmt.mode()));
      for (const VerifyClause& clause : verify_stmt.clauses()) {
        if (!clause.condition) continue;
        hash = hash_mix(hash, static_cast<std::uint64_t>(clause.kind));
        hash = hash_mix(hash, static_cast<std::uint64_t>(clause.scope));
        hash = hash_text(hash, clause.source_text);
        hash = hash_text(hash, clause.location.file);
        hash = hash_mix(hash, static_cast<std::uint64_t>(clause.location.line));
        hash = hash_mix(hash, static_cast<std::uint64_t>(clause.location.column));
        hash = hash_mix(hash, static_cast<std::uint64_t>(clause.location.offset));
        hash = hash_expression(hash, *clause.condition);
      }
      return hash;
    }
    case Stmt::Kind::Destructuring: {
      const auto& destructure = static_cast<const DestructuringStmt&>(stmt);
      for (const std::string& name : destructure.names())
        hash = hash_text(hash, name);
      hash = hash_pattern(hash, destructure.pattern_ptr());
      return hash_expression(hash, destructure.value());
    }
    case Stmt::Kind::Match: {
      const auto& match = static_cast<const MatchStmt&>(stmt);
      hash = hash_expression(hash, match.subject());
      for (const MatchStmtArm& arm : match.arms()) {
        hash = hash_pattern(hash, arm.pattern.get());
        if (arm.guard) hash = hash_expression(hash, *arm.guard);
        if (arm.body) hash = hash_block_stmts(hash, *arm.body);
      }
      return hash;
    }
    default:
      return hash;
  }
}

std::uint64_t definition_fingerprint(const FunctionDecl& function) {
  std::uint64_t hash = 1469598103934665603ULL;
  hash = hash_text(hash, function.name());
  hash = hash_text(hash, function.return_type().to_string());
  for (const Parameter& parameter : function.parameters()) {
    hash = hash_text(hash, parameter.name);
    hash = hash_text(hash, parameter.type.to_string());
    hash = hash_mix(hash, parameter.borrowed ? 1 : 0);
    hash = hash_mix(hash, parameter.mutable_borrow ? 1 : 0);
  }
  if (function.has_body()) hash = hash_block_stmts(hash, function.body());
  return hash;
}

// Pre-scan every statement (including control flow the verifier rejects) so
// contract clauses receive stable source-order obligation ids and the driver
// knows which clauses are deferred to a function exit or loop invariant.
void collect_contracts_in_statement(const Stmt& statement,
                                    FunctionContracts& contracts) {
  auto visit_verify = [&](const VerifyStmt& verify) {
    for (const VerifyClause& clause : verify.clauses()) {
      if (!clause.condition) continue;
      contracts.ids.emplace(&clause, contracts.next_clause_id++);
      if (clause.kind == VerifyClauseKind::Require &&
          clause.scope == VerifyClauseScope::FunctionScope) {
        contracts.preconditions.push_back(&clause);
      } else if (clause.kind == VerifyClauseKind::Ensure &&
                 clause.scope == VerifyClauseScope::FunctionScope) {
        contracts.postconditions.push_back(&clause);
      } else if (clause.kind == VerifyClauseKind::Invariant &&
                 clause.scope == VerifyClauseScope::ObjectState) {
        contracts.object_invariants.push_back(&clause);
      } else if (clause.kind == VerifyClauseKind::Invariant &&
                 clause.scope == VerifyClauseScope::Loop) {
        contracts.has_loop_invariants = true;
      }
    }
  };
  if (statement.kind() == Stmt::Kind::Verify) {
    const auto& verify = static_cast<const VerifyStmt&>(statement);
    if (verify.mode() != VerifyMode::Static) {
      // Runtime/hybrid clauses are clause-point guards, not call-site
      // preconditions or deferred postconditions. Reserve their stable ids so
      // lowering can match them, but never let a runtime guard become a
      // static contract assumption.
      for (const VerifyClause& clause : verify.clauses())
        contracts.ids.emplace(&clause, contracts.next_clause_id++);
      return;
    }
    visit_verify(verify);
    return;
  }
  switch (statement.kind()) {
    case Stmt::Kind::Block:
      for (const StmtPtr& child :
           static_cast<const BlockStmt&>(statement).statements())
        if (child) collect_contracts_in_statement(*child, contracts);
      return;
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(statement);
      collect_contracts_in_statement(branch.then_branch(), contracts);
      if (branch.has_else())
        collect_contracts_in_statement(*branch.else_branch(), contracts);
      return;
    }
    case Stmt::Kind::While:
      collect_contracts_in_statement(
          static_cast<const WhileStmt&>(statement).body(), contracts);
      return;
    case Stmt::Kind::DoWhile:
      collect_contracts_in_statement(
          static_cast<const DoWhileStmt&>(statement).body(), contracts);
      return;
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(statement);
      if (loop.has_initializer())
        collect_contracts_in_statement(*loop.initializer(), contracts);
      collect_contracts_in_statement(loop.body(), contracts);
      if (loop.has_step())
        collect_contracts_in_statement(*loop.step(), contracts);
      return;
    }
    case Stmt::Kind::ForIn:
      collect_contracts_in_statement(
          static_cast<const ForInStmt&>(statement).body(), contracts);
      return;
    case Stmt::Kind::Switch: {
      for (const SwitchCase& arm :
           static_cast<const SwitchStmt&>(statement).cases())
        if (arm.body) collect_contracts_in_statement(*arm.body, contracts);
      return;
    }
    case Stmt::Kind::Match: {
      for (const MatchStmtArm& arm :
           static_cast<const MatchStmt&>(statement).arms())
        if (arm.body) collect_contracts_in_statement(*arm.body, contracts);
      return;
    }
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      if (label.body()) collect_contracts_in_statement(*label.body(), contracts);
      return;
    }
    case Stmt::Kind::TaskScope:
      collect_contracts_in_statement(
          static_cast<const TaskScopeStmt&>(statement).body(), contracts);
      return;
    case Stmt::Kind::StreamFor:
      collect_contracts_in_statement(
          static_cast<const StreamForStmt&>(statement).body(), contracts);
      return;
    case Stmt::Kind::Timeout:
      collect_contracts_in_statement(
          static_cast<const TimeoutStmt&>(statement).body(), contracts);
      return;
    default:
      return;
  }
}

}  // namespace

// ----------------------------------------------------------------- Impl

struct StaticVerifier::Impl {
  DiagnosticEngine& diagnostics;
  std::unordered_map<std::string, const FunctionDecl*> symbols;
  std::unordered_map<const FunctionDecl*, std::string> declaration_symbols;

  std::unordered_map<std::string, SummaryEntry> summary_cache;
  std::set<std::string> active_summary_symbols;
  std::unordered_map<const FunctionDecl*, std::vector<const VerifyClause*>>
      precondition_cache;
  std::size_t cache_hits = 0;
  std::size_t cache_misses = 0;
  std::size_t summaries_computed = 0;
  std::size_t invalidations = 0;

  struct AnalysisContext {
    Impl* impl = nullptr;
    Program* program = nullptr;
    const FunctionDecl* function = nullptr;
    std::string symbol;
    std::string name;
    std::string path = "entry";
    bool record = true;
    bool dry = false;
    // False while evaluating contract conditions, whose calls are not part of
    // the lowered runtime program and must not create call-site obligations.
    bool call_site_checks = true;
    SummaryState* summary_state = nullptr;
    std::vector<LoopTarget>* loop_stack = nullptr;
    std::set<std::string>* address_taken = nullptr;
    // Immutable entry snapshot backing `old(...)`. It holds only the abstract
    // value map (no AST objects and no aggregate copies), so taking it is a
    // cheap shallow copy of the analysis state; preconditions and assumed
    // object invariants refine it because they describe the entry state.
    State* old_state = nullptr;
    // Active return value backing `result` while a postcondition is checked.
    bool result_active = false;
    EvalResult active_result;
    // Per-function contract state shared by copies of this context (branches,
    // loop passes): reserved ids, deferred postconditions and scoped frames.
    FunctionAnalysisRuntime* runtime = nullptr;
    std::vector<ScopedFrame>* scoped_frames = nullptr;
  };

  struct PathInfo {
    bool supported = false;
    bool untracked_root = false;
    std::string key;
    Type type;
    std::string root;
    std::string reason;
  };

  Impl(DiagnosticEngine& diagnostics_in,
       std::unordered_map<std::string, const FunctionDecl*> symbols_in,
       std::unordered_map<const FunctionDecl*, std::string>
           declaration_symbols_in)
      : diagnostics(diagnostics_in),
        symbols(std::move(symbols_in)),
        declaration_symbols(std::move(declaration_symbols_in)) {}

  // ---- state paths

  static bool path_is_within(const std::string& key, const std::string& prefix) {
    if (key == prefix) return true;
    if (key.size() <= prefix.size()) return false;
    if (key.compare(0, prefix.size(), prefix) != 0) return false;
    const char next = key[prefix.size()];
    return next == '.' || next == '[';
  }

  static void clear_subtree(State& state, const std::string& key) {
    for (auto it = state.vars.begin(); it != state.vars.end();) {
      if (it->first != key && path_is_within(it->first, key))
        it = state.vars.erase(it);
      else
        ++it;
    }
  }

  static void erase_subtree(State& state, const std::string& key) {
    for (auto it = state.vars.begin(); it != state.vars.end();) {
      if (path_is_within(it->first, key))
        it = state.vars.erase(it);
      else
        ++it;
    }
  }

  static void restore_subtree(State& state, const State& before,
                              const std::string& key) {
    erase_subtree(state, key);
    for (const auto& entry : before.vars) {
      if (path_is_within(entry.first, key))
        state.vars.emplace(entry.first, entry.second);
    }
  }

  static Type member_field_type(const Type& struct_type,
                                const std::string& member) {
    for (const auto& field : struct_type.struct_fields()) {
      if (field.first == member) return field.second;
    }
    return Type::error();
  }

  static bool index_literal_value(const Expr& expr, long long& value) {
    if (expr.kind() != Expr::Kind::IntegerLiteral) return false;
    const auto& literal = static_cast<const IntegerLiteralExpr&>(expr);
    if (literal.is_null_pointer() || literal.exceeds_signed_range()) return false;
    value = literal.value();
    return true;
  }

  PathInfo resolve_path(const Expr& expr, const State& state) const {
    switch (expr.kind()) {
      case Expr::Kind::Name: {
        const auto& name = static_cast<const NameExpr&>(expr);
        PathInfo info;
        if (name.is_function_ref()) {
          info.reason = "function values are not supported in verification obligations";
          return info;
        }
        const auto found = state.vars.find(name.name());
        if (found == state.vars.end()) {
          info.untracked_root = true;
          info.reason = "name '" + name.name() +
                        "' is not a tracked local binding";
          return info;
        }
        info.supported = true;
        info.key = name.name();
        info.type = name.type().is_valid()
                        ? name.type()
                        : (found->second.type.is_valid() ? found->second.type
                                                         : Type::i64_type());
        info.root = name.name();
        return info;
      }
      case Expr::Kind::MemberAccess: {
        const auto& member = static_cast<const MemberAccessExpr&>(expr);
        PathInfo info;
        if (member.is_enum_variant() || member.member() == "length") {
          info.reason = "field access '" + member.member() +
                        "' is not a state path";
          return info;
        }
        if (member.is_tuple_access()) {
          info.reason =
              "tuple field access is not supported in verification obligations";
          return info;
        }
        const Expr& base = member.base();
        if (member.is_deref_access()) {
          // Only the implicit `self` receiver has a tracked pointee. Other
          // pointer field accesses depend on arbitrary alias information that
          // the engine does not model.
          if (base.kind() != Expr::Kind::Name ||
              static_cast<const NameExpr&>(base).name() != "self") {
            info.reason = "pointer field access '" + member.member() +
                          "' is not supported in verification obligations; "
                          "only the 'self' receiver's fields are tracked";
            return info;
          }
        }
        PathInfo base_path = resolve_path(base, state);
        if (!base_path.supported) {
          info.untracked_root = base_path.untracked_root;
          info.reason = base_path.reason;
          return info;
        }
        Type field_type;
        if (member.is_deref_access()) {
          if (!base_path.type.is_pointer()) {
            info.reason = "field access '" + member.member() +
                          "' has a non-pointer receiver";
            return info;
          }
          const Type pointee = base_path.type.element_type();
          if (!pointee.is_struct()) {
            info.reason = "field access '" + member.member() +
                          "' is not supported on this pointer type";
            return info;
          }
          field_type = member_field_type(pointee, member.member());
          if (!field_type.is_valid()) {
            info.reason = "unknown field '" + member.member() + "' on '" +
                          pointee.struct_name() + "'";
            return info;
          }
        } else {
          if (!base_path.type.is_struct()) {
            info.reason = "field access '" + member.member() +
                          "' is not supported in verification obligations";
            return info;
          }
          field_type = member_field_type(base_path.type, member.member());
          if (!field_type.is_valid()) {
            info.reason = "unknown field '" + member.member() + "' on '" +
                          base_path.type.struct_name() + "'";
            return info;
          }
        }
        info.supported = true;
        info.key = base_path.key + "." + member.member();
        info.type = member.type().is_valid() ? member.type() : field_type;
        info.root = base_path.root;
        return info;
      }
      case Expr::Kind::Index: {
        const auto& index = static_cast<const IndexExpr&>(expr);
        PathInfo info;
        PathInfo base_path = resolve_path(index.base(), state);
        if (!base_path.supported) {
          info.untracked_root = base_path.untracked_root;
          info.reason = base_path.reason;
          return info;
        }
        if (base_path.type.is_pointer()) {
          info.reason =
              "pointer indexing is not supported in verification obligations; "
              "only fixed-size array elements with a constant in-bounds index "
              "are tracked";
          return info;
        }
        if (!base_path.type.is_array()) {
          info.reason =
              "indexing is not supported on a non-array value in verification "
              "obligations";
          return info;
        }
        if (!base_path.type.array_length_symbol().empty() ||
            base_path.type.array_length() == 0) {
          info.reason =
              "indexing an array without a statically fixed length is not "
              "supported in verification obligations";
          return info;
        }
        long long constant_index = 0;
        if (!index_literal_value(index.index(), constant_index)) {
          info.reason =
              "array index in a verification obligation must be a "
              "non-negative integer literal";
          return info;
        }
        if (constant_index < 0 ||
            static_cast<std::size_t>(constant_index) >=
                base_path.type.array_length()) {
          info.reason = "array index " + std::to_string(constant_index) +
                        " is out of bounds for an array of length " +
                        std::to_string(base_path.type.array_length());
          return info;
        }
        info.supported = true;
        info.key = base_path.key + "[" + std::to_string(constant_index) + "]";
        info.type = base_path.type.element_type();
        info.root = base_path.root;
        return info;
      }
      default: {
        PathInfo info;
        info.reason = "expression is not a trackable state path";
        return info;
      }
    }
  }

  // ---- value/state utilities

  static void set_int_unknown(VarState& var, const std::string& note) {
    var.value = Value::integer_top(int_type_for(var.type));
    var.deps.clear();
    var.overflow = false;
    var.div_by_zero = false;
    var.unsupported = false;
    var.unsupported_category.clear();
    var.unsupported_reason.clear();
    var.note = note;
  }

  static void set_var_unknown(VarState& var, const std::string& note,
                              const std::string& category) {
    var.unsupported = false;
    var.unsupported_category.clear();
    var.unsupported_reason.clear();
    if (type_is_int_like(var.type)) {
      set_int_unknown(var, note);
    } else if (var.type.is_bool()) {
      var.value = Value::bool_unknown();
      var.deps.clear();
      var.note = note;
    } else if (var.type.is_pointer()) {
      if (var.nullable_pointer) {
        var.value = Value::pointer(false, false);
      } else {
        // A non-nullable pointer type is a Sema guarantee that survives any
        // assignment or call: the program cannot store null in it.
        var.value = Value::pointer(true, false);
      }
      var.deps.clear();
      var.note = note;
    } else {
      var.value = Value::unknown();
      var.deps.clear();
      var.note = note;
    }
    (void)category;
  }

  void invalidate_address_taken(State& state, const std::string& note) const {
    std::set<std::string> roots;
    for (const auto& entry : state.vars) {
      if (entry.second.address_taken &&
          entry.first.find('.') == std::string::npos &&
          entry.first.find('[') == std::string::npos)
        roots.insert(entry.first);
    }
    if (roots.empty()) return;
    for (auto& entry : state.vars) {
      for (const std::string& root : roots) {
        if (path_is_within(entry.first, root)) {
          set_var_unknown(entry.second, note, "unverified_call");
          break;
        }
      }
    }
  }

  void invalidate_all_values(State& state, const std::string& note) const {
    for (auto& entry : state.vars)
      set_var_unknown(entry.second, note, note);
  }

  static State merge_states(const State& a, const State& b) {
    if (!a.reachable) return b;
    if (!b.reachable) return a;
    State out;
    out.reachable = true;
    for (const auto& entry : a.vars) {
      const auto found = b.vars.find(entry.first);
      if (found == b.vars.end()) continue;
      const VarState& left = entry.second;
      const VarState& right = found->second;
      VarState joined;
      joined.type = left.type;
      joined.initialized = left.initialized && right.initialized;
      joined.address_taken = left.address_taken || right.address_taken;
      joined.nullable_pointer = left.nullable_pointer;
      joined.mutable_binding = left.mutable_binding;
      joined.value = join_values(left.value, right.value);
      joined.unsupported = left.unsupported || right.unsupported;
      if (left.unsupported && right.unsupported) {
        joined.unsupported_category =
            left.unsupported_category == right.unsupported_category
                ? left.unsupported_category
                : "";
        joined.unsupported_reason =
            left.unsupported_reason == right.unsupported_reason
                ? left.unsupported_reason
                : "a possible value comes from an expression outside the "
                  "supported verification subset";
      } else if (left.unsupported) {
        joined.unsupported_category = left.unsupported_category;
        joined.unsupported_reason = left.unsupported_reason;
      } else if (right.unsupported) {
        joined.unsupported_category = right.unsupported_category;
        joined.unsupported_reason = right.unsupported_reason;
      }
      const bool left_same = same_value(joined.value, left.value);
      const bool right_same = same_value(joined.value, right.value);
      if (left_same && right_same) {
        joined.deps = left.deps;
        joined.deps.insert(right.deps.begin(), right.deps.end());
        joined.overflow = left.overflow || right.overflow;
        joined.div_by_zero = left.div_by_zero || right.div_by_zero;
        joined.note = left.note == right.note ? left.note : "";
      } else if (left_same) {
        joined.deps = left.deps;
        joined.overflow = left.overflow;
        joined.div_by_zero = left.div_by_zero;
        joined.note = left.note;
      } else if (right_same) {
        joined.deps = right.deps;
        joined.overflow = right.overflow;
        joined.div_by_zero = right.div_by_zero;
        joined.note = right.note;
      } else {
        joined.overflow = left.overflow || right.overflow;
        joined.div_by_zero = left.div_by_zero || right.div_by_zero;
        joined.note = left.note == right.note ? left.note : "";
      }
      out.vars.emplace(entry.first, std::move(joined));
    }
    return out;
  }

  static Value join_values(const Value& a, const Value& b) {
    if (a.kind != b.kind) return Value::unknown();
    switch (a.kind) {
      case Value::Kind::Unknown: return Value::unknown();
      case Value::Kind::Bool:
        if (a.bool_known && b.bool_known && a.bool_value == b.bool_value)
          return Value::boolean(a.bool_value);
        return Value::bool_unknown();
      case Value::Kind::Int: {
        if (a.range.type != b.range.type) return Value::unknown();
        return Value::integer(join_ranges(a.range, b.range));
      }
      case Value::Kind::Pointer:
        if (a.pointer_known && b.pointer_known &&
            a.pointer_null == b.pointer_null)
          return Value::pointer(true, a.pointer_null);
        return Value::pointer(false, false);
    }
    return Value::unknown();
  }

  static bool same_state_shape(const State& a, const State& b) {
    if (a.reachable != b.reachable) return false;
    if (a.vars.size() != b.vars.size()) return false;
    for (const auto& entry : a.vars) {
      const auto found = b.vars.find(entry.first);
      if (found == b.vars.end()) return false;
      if (!same_value(entry.second.value, found->second.value)) return false;
      if (entry.second.initialized != found->second.initialized) return false;
    }
    return true;
  }

  static void apply_eval_to_var(VarState& var, const EvalResult& result) {
    var.deps = result.deps;
    var.note = result.note;
    var.overflow = result.overflow;
    var.div_by_zero = result.div_by_zero;
    var.unsupported = result.unsupported;
    var.unsupported_category = result.unsupported ? result.unsupported_category : "";
    var.unsupported_reason = result.unsupported ? result.unsupported_reason : "";
    if (type_is_int_like(var.type)) {
      const IntType target = int_type_for(var.type);
      if (!result.unsupported && result.value.kind == Value::Kind::Int) {
        IntRange range = result.value.range;
        if (!(range.type == target)) {
          bool truncated = false;
          range = cast_range(range, target, truncated);
        }
        var.value = Value::integer(range);
        if (result.truncated) {
          var.note = var.note.empty() ? "integer conversion truncates"
                                      : var.note + "; integer conversion truncates";
        }
      } else {
        var.value = Value::integer_top(target);
      }
    } else if (var.type.is_bool()) {
      if (!result.unsupported && result.value.kind == Value::Kind::Bool &&
          result.value.bool_known)
        var.value = Value::boolean(result.value.bool_value);
      else
        var.value = Value::bool_unknown();
    } else if (var.type.is_pointer()) {
      if (!var.nullable_pointer) {
        // Non-nullable pointer types cannot hold nullptr; Sema enforces this
        // on initializers and assignments.
        var.value = Value::pointer(true, false);
      } else if (!result.unsupported && result.value.kind == Value::Kind::Pointer &&
                 result.value.pointer_known) {
        var.value = Value::pointer(true, result.value.pointer_null);
      } else {
        var.value = Value::pointer(false, false);
      }
    } else {
      var.value = Value::unknown();
    }
  }

  static VarState make_root_var(const Type& type, bool nullable_pointer,
                                bool address_taken) {
    VarState var;
    var.type = type;
    var.initialized = true;
    var.address_taken = address_taken;
    var.nullable_pointer = nullable_pointer && type.is_pointer();
    var.mutable_binding = true;
    if (type_is_int_like(type))
      var.value = Value::integer_top(int_type_for(type));
    else if (type.is_bool())
      var.value = Value::bool_unknown();
    else if (type.is_pointer())
      var.value = var.nullable_pointer ? Value::pointer(false, false)
                                       : Value::pointer(true, false);
    else
      var.value = Value::unknown();
    return var;
  }

  static VarState& ensure_state_var(State& state, const std::string& key,
                                    const Type& type) {
    const auto found = state.vars.find(key);
    if (found != state.vars.end()) return found->second;
    const bool is_subpath = key.find('.') != std::string::npos ||
                            key.find('[') != std::string::npos;
    VarState var = make_root_var(type, is_subpath && type.is_pointer(), false);
    return state.vars.emplace(key, std::move(var)).first->second;
  }

  struct PendingPathWrite {
    std::string key;
    Type type;
    EvalResult value;
  };

  static EvalResult eval_result_from_var(const VarState& var) {
    EvalResult result;
    result.constant_only = false;
    result.value = var.value;
    result.deps = var.deps;
    result.overflow = var.overflow;
    result.div_by_zero = var.div_by_zero;
    result.note = var.note;
    if (var.unsupported) {
      result.unsupported = true;
      result.unsupported_category = var.unsupported_category;
      result.unsupported_reason = var.unsupported_reason;
    }
    return result;
  }

  void copy_aggregate_path(const State& state, const std::string& source_key,
                           const std::string& dest_key,
                           std::vector<PendingPathWrite>& writes) const {
    for (const auto& entry : state.vars) {
      if (entry.first == source_key) continue;
      if (!path_is_within(entry.first, source_key)) continue;
      PendingPathWrite write;
      write.key = dest_key + entry.first.substr(source_key.size());
      write.type = entry.second.type;
      write.value = eval_result_from_var(entry.second);
      writes.push_back(std::move(write));
    }
  }

  void collect_aggregate_initializer(const std::string& key, const Type& type,
                                     const Expr& initializer,
                                     const State& state, AnalysisContext& ctx,
                                     std::vector<PendingPathWrite>& writes) {
    if (type.is_struct()) {
      if (initializer.kind() != Expr::Kind::StructInit) {
        PathInfo source = resolve_path(initializer, state);
        if (source.supported && source.type.is_struct() &&
            source.type.struct_name() == type.struct_name()) {
          copy_aggregate_path(state, source.key, key, writes);
        }
        return;
      }
      const auto& init = static_cast<const StructInitExpr&>(initializer);
      if (init.is_uninitialized()) return;
      const auto& fields = type.struct_fields();
      std::vector<std::pair<std::string, const Expr*>> entries;
      if (init.is_positional()) {
        const auto& positional = init.positional_inits();
        for (std::size_t i = 0; i < positional.size() && i < fields.size();
             ++i) {
          if (positional[i]) entries.emplace_back(fields[i].first, positional[i].get());
        }
      } else {
        for (const auto& field : init.field_inits()) {
          if (field.second) entries.emplace_back(field.first, field.second.get());
        }
      }
      for (const auto& field : entries) {
        const Type field_type = member_field_type(type, field.first);
        if (!field_type.is_valid()) continue;
        const std::string child = key + "." + field.first;
        if (field_type.is_struct() || field_type.is_array()) {
          collect_aggregate_initializer(child, field_type, *field.second, state,
                                        ctx, writes);
        } else {
          PendingPathWrite write;
          write.key = child;
          write.type = field_type;
          write.value = eval_expr(*field.second, state, ctx);
          writes.push_back(std::move(write));
        }
      }
      return;
    }
    if (type.is_array()) {
      if (initializer.kind() != Expr::Kind::ArrayLiteral) {
        PathInfo source = resolve_path(initializer, state);
        if (source.supported && source.type.is_array() &&
            source.type.array_length() == type.array_length() &&
            source.type.element_type() == type.element_type()) {
          copy_aggregate_path(state, source.key, key, writes);
        }
        return;
      }
      const auto& literal = static_cast<const ArrayLiteralExpr&>(initializer);
      const Type element_type = type.element_type();
      const std::size_t count =
          std::min(literal.elements().size(), type.array_length());
      for (std::size_t i = 0; i < count; ++i) {
        if (!literal.elements()[i]) continue;
        const std::string child = key + "[" + std::to_string(i) + "]";
        if (element_type.is_struct() || element_type.is_array()) {
          collect_aggregate_initializer(child, element_type,
                                        *literal.elements()[i], state, ctx,
                                        writes);
        } else {
          PendingPathWrite write;
          write.key = child;
          write.type = element_type;
          write.value = eval_expr(*literal.elements()[i], state, ctx);
          writes.push_back(std::move(write));
        }
      }
    }
  }

  void assign_aggregate(const std::string& key, const Type& type,
                        const Expr& initializer, State& state,
                        AnalysisContext& ctx) {
    std::vector<PendingPathWrite> writes;
    collect_aggregate_initializer(key, type, initializer, state, ctx, writes);
    clear_subtree(state, key);
    VarState& root = ensure_state_var(state, key, type);
    root.value = Value::unknown();
    root.initialized = true;
    for (PendingPathWrite& write : writes) {
      VarState& var = ensure_state_var(state, write.key, write.type);
      apply_eval_to_var(var, write.value);
      var.initialized = true;
    }
  }

  EvalResult eval_tracked_var(const VarState& var, const std::string& label) {
    EvalResult result;
    result.constant_only = false;
    if (!var.initialized) {
      result.value = Value::unknown();
      result.note = "variable '" + label + "' is not definitely initialized";
      return result;
    }
    if (var.unsupported) {
      EvalResult unsupported = EvalResult::unsupported_result(
          var.unsupported_category.empty() ? "unsupported_expression"
                                           : var.unsupported_category,
          var.unsupported_reason.empty()
              ? "variable '" + label +
                    "' is produced by an expression outside the supported "
                    "verification subset"
              : var.unsupported_reason);
      unsupported.deps = var.deps;
      unsupported.constant_only = false;
      return unsupported;
    }
    result.value = var.value;
    result.deps = var.deps;
    result.overflow = var.overflow;
    result.div_by_zero = var.div_by_zero;
    result.note = var.note;
    if (var.type.is_pointer()) result.used_nullability = true;
    if (var.value.kind == Value::Kind::Pointer && var.value.pointer_known)
      result.used_nullability = true;
    return result;
  }

  EvalResult eval_resolved_path(const Expr& expr, const State& state) {
    PathInfo info = resolve_path(expr, state);
    if (!info.supported) {
      if (info.untracked_root) {
        EvalResult result;
        result.constant_only = false;
        const Type expr_type = expr.type().is_valid() ? expr.type() : Type::i64_type();
        result.value = result_value_for_type(expr_type);
        if (expr_type.is_pointer()) result.used_nullability = true;
        result.note = info.reason;
        return result;
      }
      return EvalResult::unsupported_result("unsupported_expression", info.reason);
    }
    const auto found = state.vars.find(info.key);
    if (found == state.vars.end()) {
      EvalResult result;
      result.constant_only = false;
      result.value = result_value_for_type(info.type);
      if (info.type.is_pointer()) {
        result.value = Value::pointer(false, false);
        result.used_nullability = true;
      }
      result.note =
          "state path '" + info.key + "' is not tracked at this program point";
      return result;
    }
    return eval_tracked_var(found->second, info.key);
  }

  // ---- expression evaluation

  EvalResult eval_expr(const Expr& expr, const State& state,
                       AnalysisContext& ctx) {
    switch (expr.kind()) {
      case Expr::Kind::IntegerLiteral: {
        const auto& literal = static_cast<const IntegerLiteralExpr&>(expr);
        EvalResult result;
        if (literal.is_null_pointer()) {
          result.value = Value::pointer(true, true);
          result.used_nullability = true;
          result.constant_only = true;
          return result;
        }
        if (!type_is_int_like(expr.type())) {
          result.unsupported = true;
          result.unsupported_category = "unsupported_type";
          result.unsupported_reason =
              "integer literal has non-integer type '" +
              expr.type().to_string() + "'";
          return result;
        }
        const IntType type = int_type_for(expr.type());
        result.value = Value::integer(IntRange::constant(
            type, static_cast<std::uint64_t>(literal.value())));
        return result;
      }
      case Expr::Kind::CharLiteral: {
        const auto& literal = static_cast<const CharLiteralExpr&>(expr);
        EvalResult result;
        const IntType type{false, 32};
        result.value = Value::integer(
            IntRange::constant(type, static_cast<std::uint64_t>(literal.value())));
        return result;
      }
      case Expr::Kind::BoolLiteral: {
        EvalResult result;
        result.value =
            Value::boolean(static_cast<const BoolLiteralExpr&>(expr).value());
        return result;
      }
      case Expr::Kind::FloatLiteral: {
        return EvalResult::unsupported_result(
            "unsupported_type", "floating-point expressions are not supported");
      }
      case Expr::Kind::Name:
        return eval_name(static_cast<const NameExpr&>(expr), state, ctx);
      case Expr::Kind::Unary:
        return eval_unary(static_cast<const UnaryExpr&>(expr), state, ctx);
      case Expr::Kind::Binary:
        return eval_binary(static_cast<const BinaryExpr&>(expr), state, ctx);
      case Expr::Kind::Cast:
        return eval_cast(static_cast<const CastExpr&>(expr), state, ctx);
      case Expr::Kind::Conditional: {
        const auto& conditional = static_cast<const ConditionalExpr&>(expr);
        EvalResult condition = eval_expr(conditional.condition(), state, ctx);
        if (condition.unsupported) return condition;
        if (condition.value.kind == Value::Kind::Bool &&
            condition.value.bool_known) {
          EvalResult chosen = condition.value.bool_value
                                  ? eval_expr(conditional.then_value(), state, ctx)
                                  : eval_expr(conditional.else_value(), state, ctx);
          chosen.deps.insert(condition.deps.begin(), condition.deps.end());
          return chosen;
        }
        EvalResult then_result = eval_expr(conditional.then_value(), state, ctx);
        if (then_result.unsupported) return then_result;
        EvalResult else_result = eval_expr(conditional.else_value(), state, ctx);
        if (else_result.unsupported) return else_result;
        EvalResult result;
        result.value = join_values(then_result.value, else_result.value);
        result.deps = then_result.deps;
        result.deps.insert(else_result.deps.begin(), else_result.deps.end());
        result.deps.insert(condition.deps.begin(), condition.deps.end());
        result.overflow = then_result.overflow || else_result.overflow ||
                          condition.overflow;
        result.div_by_zero = then_result.div_by_zero ||
                             else_result.div_by_zero || condition.div_by_zero;
        result.constant_only = condition.constant_only &&
                               then_result.constant_only &&
                               else_result.constant_only;
        result.used_summary =
            then_result.used_summary || else_result.used_summary ||
            condition.used_summary;
        result.used_nullability = then_result.used_nullability ||
                                  else_result.used_nullability ||
                                  condition.used_nullability;
        if (result.note.empty()) result.note = then_result.note;
        return result;
      }
      case Expr::Kind::MemberAccess:
        return eval_member_access(static_cast<const MemberAccessExpr&>(expr),
                                  state, ctx);
      case Expr::Kind::Call:
        return eval_call(static_cast<const CallExpr&>(expr), state, ctx);
      case Expr::Kind::Readonly:
        return eval_expr(static_cast<const ReadonlyExpr&>(expr).operand(),
                         state, ctx);
      case Expr::Kind::Old: {
        const auto& old = static_cast<const OldExpr&>(expr);
        if (ctx.old_state == nullptr) {
          return EvalResult::unsupported_result(
              "unsupported_expression",
              "'old(...)' is only available in an 'ensure' postcondition or "
              "object-state 'invariant'");
        }
        // The operand names pre-execution state. A path whose root binding
        // does not exist at function entry (for example a local declared in
        // the function body) has no old value and is rejected precisely.
        PathInfo old_path = resolve_path(old.operand(), *ctx.old_state);
        if (!old_path.supported) {
          return EvalResult::unsupported_result(
              "unsupported_expression",
              "'old(...)' refers to state that does not exist at function "
              "entry: " + old_path.reason);
        }
        // Evaluate against the immutable entry snapshot. The snapshot only
        // holds abstract scalar/path values, so no aggregate object is copied.
        AnalysisContext old_ctx = ctx;
        old_ctx.old_state = nullptr;
        old_ctx.result_active = false;
        return eval_expr(old.operand(), *ctx.old_state, old_ctx);
      }
      case Expr::Kind::Result: {
        if (!ctx.result_active) {
          return EvalResult::unsupported_result(
              "unsupported_expression",
              "'result' is only available while checking an 'ensure' "
              "postcondition at a successful return");
        }
        return ctx.active_result;
      }
      case Expr::Kind::Is:
        return EvalResult::unsupported_result(
            "unsupported_expression",
            "pattern 'is' tests are not supported in verification obligations");
      case Expr::Kind::Index:
        return eval_resolved_path(expr, state);
      case Expr::Kind::StructInit:
      case Expr::Kind::TupleLiteral:
      case Expr::Kind::ArrayLiteral:
        return EvalResult::unsupported_result(
            "unsupported_expression",
            "aggregate construction is not supported in verification "
            "obligations");
      case Expr::Kind::StringLiteral:
        return EvalResult::unsupported_result(
            "unsupported_type", "string values are not supported in verification "
            "obligations");
      case Expr::Kind::Await:
      case Expr::Kind::Propagate:
      case Expr::Kind::Launch:
      case Expr::Kind::Closure:
      case Expr::Kind::Attempt:
      case Expr::Kind::Match:
        return EvalResult::unsupported_result(
            "unsupported_expression",
            "this expression form is outside the supported verification subset");
    }
    return EvalResult::unsupported_result("unsupported_expression",
                                          "unsupported expression");
  }

  EvalResult eval_name(const NameExpr& name, const State& state,
                       AnalysisContext& ctx) {
    const FoldedConstant& folded = name.folded_constant();
    if (folded.is_valid()) {
      EvalResult result;
      if (expr_type_is_bool(name)) {
        if (folded.kind == FoldedConstant::Kind::Bool) {
          result.value = Value::boolean(folded.bool_value);
          return result;
        }
      }
      if (type_is_int_like(name.type())) {
        const IntType type = int_type_for(name.type());
        if (folded.kind == FoldedConstant::Kind::Int) {
          result.value = Value::integer(IntRange::constant(
              type, static_cast<std::uint64_t>(folded.int_value)));
          return result;
        }
        if (folded.kind == FoldedConstant::Kind::Char) {
          result.value = Value::integer(IntRange::constant(
              type, static_cast<std::uint64_t>(folded.char_value)));
          return result;
        }
      }
    }
    if (name.is_function_ref()) {
      return EvalResult::unsupported_result(
          "unsupported_expression",
          "function values are not supported in verification obligations");
    }
    const auto found = state.vars.find(name.name());
    if (found == state.vars.end()) {
      // Not a tracked local: a global, a destructured binding, or a name from a
      // construct the engine does not model. Its value is unknown, not proof.
      EvalResult result;
      result.constant_only = false;
      if (expr_type_is_bool(name)) {
        result.value = Value::bool_unknown();
      } else if (type_is_int_like(name.type())) {
        result.value = Value::integer_top(int_type_for(name.type()));
      } else if (name.type().is_pointer()) {
        result.value = Value::pointer(false, false);
        result.used_nullability = true;
      } else {
        result.value = Value::unknown();
      }
      result.note = "name '" + name.name() +
                    "' is not a tracked local binding";
      return result;
    }
    return eval_tracked_var(found->second, name.name());
  }

  static bool expr_type_is_bool(const Expr& expr) {
    return expr.type().is_bool();
  }

  EvalResult eval_unary(const UnaryExpr& unary, const State& state,
                        AnalysisContext& ctx) {
    if (unary.op() == UnaryOp::AddressOf) {
      EvalResult result;
      result.value = Value::pointer(true, false);
      result.constant_only = false;
      result.used_nullability = true;
      result.note = "address-of a live object is non-null";
      return result;
    }
    if (unary.op() == UnaryOp::PreIncrement ||
        unary.op() == UnaryOp::PostIncrement ||
        unary.op() == UnaryOp::PreDecrement ||
        unary.op() == UnaryOp::PostDecrement) {
      return EvalResult::unsupported_result(
          "unsupported_expression",
          "increment/decrement in a verification expression is not supported; "
          "verification conditions are specifications and are never evaluated at "
          "runtime");
    }
    if (unary.op() == UnaryOp::Dereference) {
      return EvalResult::unsupported_result(
          "unsupported_expression",
          "pointer dereference in a verification expression is not supported");
    }
    EvalResult operand = eval_expr(unary.operand(), state, ctx);
    if (operand.unsupported) return operand;
    switch (unary.op()) {
      case UnaryOp::Plus:
        return operand;
      case UnaryOp::LogicalNot: {
        if (operand.value.kind != Value::Kind::Bool) {
          return EvalResult::unsupported_result(
              "unsupported_type",
              "logical '!' operand is not boolean in the analyzed expression");
        }
        EvalResult result = operand;
        if (operand.value.bool_known)
          result.value = Value::boolean(!operand.value.bool_value);
        else
          result.value = Value::bool_unknown();
        return result;
      }
      case UnaryOp::Negate: {
        if (operand.value.kind != Value::Kind::Int) {
          return EvalResult::unsupported_result(
              "unsupported_type",
              "unary '-' operand is not an integer");
        }
        EvalResult result = operand;
        ArithResult arithmetic = negate_range(operand.value.range);
        result.value = Value::integer(arithmetic.range);
        if (arithmetic.wrapped) {
          result.overflow = true;
          if (!arithmetic.reason.empty()) result.note = arithmetic.reason;
        }
        if (arithmetic.unsupported) {
          return EvalResult::unsupported_result("unsupported_expression",
                                                arithmetic.reason);
        }
        return result;
      }
      case UnaryOp::BitwiseNot: {
        if (operand.value.kind != Value::Kind::Int) {
          return EvalResult::unsupported_result(
              "unsupported_type",
              "bitwise '~' operand is not an integer");
        }
        EvalResult result = operand;
        ArithResult arithmetic = bitwise_not_range(operand.value.range);
        result.value = Value::integer(arithmetic.range);
        if (arithmetic.range.is_top())
          result.note = "bitwise complement of a non-constant value is unknown";
        return result;
      }
      default:
        return EvalResult::unsupported_result(
            "unsupported_expression", "unsupported unary operation");
    }
  }

  static int comparison_code(BinaryOp op) {
    switch (op) {
      case BinaryOp::Equal: return 0;
      case BinaryOp::NotEqual: return 1;
      case BinaryOp::Less: return 2;
      case BinaryOp::LessEqual: return 3;
      case BinaryOp::Greater: return 4;
      case BinaryOp::GreaterEqual: return 5;
      default: return -1;
    }
  }

  EvalResult apply_int_arithmetic(BinaryOp op, const EvalResult& lhs,
                                  const EvalResult& rhs, const Type& result_type) {
    EvalResult result;
    result.deps = lhs.deps;
    result.deps.insert(rhs.deps.begin(), rhs.deps.end());
    result.constant_only = lhs.constant_only && rhs.constant_only;
    result.overflow = lhs.overflow || rhs.overflow;
    result.div_by_zero = lhs.div_by_zero || rhs.div_by_zero;
    result.used_summary = lhs.used_summary || rhs.used_summary;
    result.used_nullability = lhs.used_nullability || rhs.used_nullability;
    if (lhs.value.kind != Value::Kind::Int ||
        rhs.value.kind != Value::Kind::Int) {
      result.unsupported = true;
      result.unsupported_category = "unsupported_type";
      result.unsupported_reason =
          "integer operator applied to a non-integer verification operand";
      result.value = Value::unknown();
      return result;
    }
    const IntType target = type_is_int_like(result_type)
                               ? int_type_for(result_type)
                               : lhs.value.range.type;
    bool trunc_left = false;
    bool trunc_right = false;
    IntRange left_range = lhs.value.range.type == target
                              ? lhs.value.range
                              : cast_range(lhs.value.range, target, trunc_left);
    IntRange right_range = rhs.value.range.type == target
                               ? rhs.value.range
                               : cast_range(rhs.value.range, target, trunc_right);
    if (trunc_left || trunc_right) result.truncated = true;
    ArithResult arithmetic;
    switch (op) {
      case BinaryOp::Add: arithmetic = add_ranges(left_range, right_range); break;
      case BinaryOp::Subtract:
        arithmetic = sub_ranges(left_range, right_range);
        break;
      case BinaryOp::Multiply:
        arithmetic = mul_ranges(left_range, right_range);
        break;
      case BinaryOp::Divide:
        arithmetic = div_ranges(left_range, right_range);
        break;
      case BinaryOp::Remainder:
        arithmetic = rem_ranges(left_range, right_range);
        break;
      case BinaryOp::Exponentiate: {
        arithmetic.range = IntRange::top(target);
        if (left_range.is_singleton() && right_range.is_singleton()) {
          const std::int64_t exponent =
              signed_bits(right_range.lo, right_range.type.bits);
          if (right_range.type.is_signed && exponent < 0) {
            arithmetic.unsupported = true;
            arithmetic.reason =
                "negative integer exponent is not supported in verification";
          } else {
            const std::uint64_t count = wrap_bits(
                right_range.lo, right_range.type.bits);
            if (count > 63) {
              arithmetic.reason =
                  "exponent is too large for bounded constant evaluation";
            } else {
              IntRange accumulator = IntRange::constant(target, 1);
              bool wrapped = false;
              for (std::uint64_t i = 0; i < count; ++i) {
                ArithResult step = mul_ranges(accumulator, left_range);
                if (step.wrapped || step.range.is_top()) {
                  wrapped = step.wrapped;
                  break;
                }
                accumulator = step.range;
              }
              arithmetic.range = accumulator;
              arithmetic.wrapped = wrapped;
              if (wrapped) arithmetic.reason = "exponentiation overflows";
            }
          }
        } else {
          arithmetic.reason = "exponentiation requires constant operands";
        }
        break;
      }
      case BinaryOp::BitwiseAnd:
      case BinaryOp::BitwiseOr:
      case BinaryOp::BitwiseXor: {
        const int kind = op == BinaryOp::BitwiseAnd
                             ? 0
                             : (op == BinaryOp::BitwiseOr ? 1 : 2);
        arithmetic = bitwise_binary_ranges(left_range, right_range, kind);
        if (arithmetic.range.is_top())
          arithmetic.reason = "bitwise operation on a non-constant value";
        break;
      }
      case BinaryOp::ShiftLeft:
        arithmetic = shift_ranges(left_range, right_range, true, false);
        break;
      case BinaryOp::ShiftRight:
        arithmetic =
            shift_ranges(left_range, right_range, false, target.is_signed);
        break;
      default:
        arithmetic.range = IntRange::top(target);
        break;
    }
    if (arithmetic.unsupported) {
      result.unsupported = true;
      result.unsupported_category = "unsupported_expression";
      result.unsupported_reason = arithmetic.reason.empty()
                                      ? "unsupported integer operation"
                                      : arithmetic.reason;
      result.value = Value::unknown();
      return result;
    }
    result.value = Value::integer(arithmetic.range);
    if (arithmetic.wrapped) result.overflow = true;
    if (arithmetic.div_by_zero) result.div_by_zero = true;
    if (!arithmetic.reason.empty()) {
      if (result.note.empty()) result.note = arithmetic.reason;
    }
    return result;
  }

  EvalResult eval_binary(const BinaryExpr& binary, const State& state,
                         AnalysisContext& ctx) {
    const BinaryOp op = binary.op();
    if (op == BinaryOp::LogicalAnd || op == BinaryOp::LogicalOr) {
      EvalResult left = eval_expr(binary.lhs(), state, ctx);
      if (left.unsupported) return left;
      if (left.value.kind != Value::Kind::Bool) {
        return EvalResult::unsupported_result(
            "unsupported_type", "logical operator operand is not boolean");
      }
      // Short-circuit: a determined left operand decides the result without
      // referencing the right operand.
      if (left.value.bool_known) {
        if (op == BinaryOp::LogicalAnd && !left.value.bool_value)
          return left;
        if (op == BinaryOp::LogicalOr && left.value.bool_value) return left;
      }
      EvalResult right = eval_expr(binary.rhs(), state, ctx);
      if (right.unsupported) return right;
      if (right.value.kind != Value::Kind::Bool) {
        return EvalResult::unsupported_result(
            "unsupported_type", "logical operator operand is not boolean");
      }
      EvalResult result;
      const Truth l = left.value.bool_known
                          ? (left.value.bool_value ? Truth::True : Truth::False)
                          : Truth::Unknown;
      const Truth r = right.value.bool_known
                          ? (right.value.bool_value ? Truth::True : Truth::False)
                          : Truth::Unknown;
      const Truth combined = op == BinaryOp::LogicalAnd ? truth_and(l, r)
                                                        : truth_or(l, r);
      if (combined == Truth::Unknown) {
        result.value = Value::bool_unknown();
      } else {
        result.value = Value::boolean(combined == Truth::True);
      }
      result.deps = left.deps;
      result.deps.insert(right.deps.begin(), right.deps.end());
      result.overflow = left.overflow || right.overflow;
      result.div_by_zero = left.div_by_zero || right.div_by_zero;
      result.constant_only = left.constant_only && right.constant_only;
      result.used_summary = left.used_summary || right.used_summary;
      result.used_nullability =
          left.used_nullability || right.used_nullability;
      if (result.note.empty())
        result.note = left.note.empty() ? right.note : left.note;
      return result;
    }

    const int comp = comparison_code(op);
    if (comp >= 0) {
      EvalResult left = eval_expr(binary.lhs(), state, ctx);
      if (left.unsupported) return left;
      EvalResult right = eval_expr(binary.rhs(), state, ctx);
      if (right.unsupported) return right;

      EvalResult result;
      result.deps = left.deps;
      result.deps.insert(right.deps.begin(), right.deps.end());
      result.overflow = left.overflow || right.overflow;
      result.div_by_zero = left.div_by_zero || right.div_by_zero;
      result.constant_only = left.constant_only && right.constant_only;
      result.used_summary = left.used_summary || right.used_summary;
      result.used_nullability =
          left.used_nullability || right.used_nullability;
      if (result.note.empty())
        result.note = left.note.empty() ? right.note : left.note;

      const bool left_int = left.value.kind == Value::Kind::Int;
      const bool right_int = right.value.kind == Value::Kind::Int;
      if (left_int && right_int) {
        IntType common = left.value.range.type;
        if (!(common == right.value.range.type)) {
          const IntType a = left.value.range.type;
          const IntType b = right.value.range.type;
          const bool is_signed = a.is_signed && b.is_signed;
          common = IntType{is_signed, std::max(a.bits, b.bits)};
        }
        bool trunc_a = false;
        bool trunc_b = false;
        IntRange a = left.value.range.type == common
                         ? left.value.range
                         : cast_range(left.value.range, common, trunc_a);
        IntRange b = right.value.range.type == common
                         ? right.value.range
                         : cast_range(right.value.range, common, trunc_b);
        const Truth truth = compare_ranges(comp, a, b, common);
        if (truth == Truth::Unknown)
          result.value = Value::bool_unknown();
        else
          result.value = Value::boolean(truth == Truth::True);
        return result;
      }

      const bool left_ptr = left.value.kind == Value::Kind::Pointer;
      const bool right_ptr = right.value.kind == Value::Kind::Pointer;
      if (left_ptr || right_ptr) {
        if (op != BinaryOp::Equal && op != BinaryOp::NotEqual) {
          return EvalResult::unsupported_result(
              "unsupported_expression",
              "pointer ordering comparisons are not supported in verification "
              "obligations");
        }
        result.used_nullability = true;
        if (left_ptr && right_ptr && left.value.pointer_known &&
            right.value.pointer_known) {
          bool equal = left.value.pointer_null == right.value.pointer_null;
          if (op == BinaryOp::NotEqual) equal = !equal;
          result.value = Value::boolean(equal);
        } else {
          result.value = Value::bool_unknown();
          if (result.note.empty())
            result.note = "pointer nullness is not established here";
        }
        return result;
      }

      if (left.value.kind == Value::Kind::Bool &&
          right.value.kind == Value::Kind::Bool) {
        if (op != BinaryOp::Equal && op != BinaryOp::NotEqual) {
          return EvalResult::unsupported_result(
              "unsupported_expression",
              "ordering comparison of booleans is not supported");
        }
        if (left.value.bool_known && right.value.bool_known) {
          bool equal = left.value.bool_value == right.value.bool_value;
          if (op == BinaryOp::NotEqual) equal = !equal;
          result.value = Value::boolean(equal);
        } else {
          result.value = Value::bool_unknown();
        }
        return result;
      }

      return EvalResult::unsupported_result(
          "unsupported_type",
          "comparison operands are outside the supported integer/boolean/"
          "nullability subset");
    }

    // Arithmetic, bitwise, and shift operators.
    EvalResult left = eval_expr(binary.lhs(), state, ctx);
    if (left.unsupported) return left;
    EvalResult right = eval_expr(binary.rhs(), state, ctx);
    if (right.unsupported) return right;
    return apply_int_arithmetic(op, left, right, binary.type());
  }

  EvalResult eval_cast(const CastExpr& cast, const State& state,
                       AnalysisContext& ctx) {
    EvalResult operand = eval_expr(cast.operand(), state, ctx);
    if (operand.unsupported) return operand;
    const Type target_type = cast.target_type().is_valid() ? cast.target_type()
                                                           : cast.type();
    if (!type_is_int_like(target_type) ||
        operand.value.kind != Value::Kind::Int) {
      return EvalResult::unsupported_result(
          "unsupported_expression",
          "only integer-to-integer casts are supported in verification "
          "expressions");
    }
    EvalResult result = operand;
    const IntType target = int_type_for(target_type);
    bool truncated = false;
    result.value =
        Value::integer(cast_range(operand.value.range, target, truncated));
    if (truncated) {
      result.truncated = true;
      result.note = "narrowing cast can truncate the value";
    }
    result.constant_only = operand.constant_only;
    return result;
  }

  EvalResult eval_member_access(const MemberAccessExpr& member,
                                const State& state, AnalysisContext& ctx) {
    if (member.is_enum_variant()) {
      EvalResult result;
      const Type type = member.type().is_valid() ? member.type()
                                                 : member.base().type();
      if (!type_is_int_like(type)) {
        return EvalResult::unsupported_result(
            "unsupported_type", "enum variant value is not integer-like");
      }
      result.value = Value::integer(IntRange::constant(
          int_type_for(type), static_cast<std::uint64_t>(member.enum_value())));
      return result;
    }
    if (member.member() == "length") {
      const Type& base_type = member.base().type();
      const Type result_type =
          member.type().is_valid() ? member.type() : Type::u64_type();
      const IntType integer_type =
          type_is_int_like(result_type) ? int_type_for(result_type)
                                        : IntType{false, 64};
      EvalResult result;
      result.constant_only = false;
      if (member.base().kind() == Expr::Kind::StringLiteral) {
        const auto& literal =
            static_cast<const StringLiteralExpr&>(member.base());
        result.value = Value::integer(IntRange::constant(
            integer_type, static_cast<std::uint64_t>(literal.value().size())));
        result.used_nullability = false;
        return result;
      }
      if (base_type.is_array() && base_type.array_length_symbol().empty() &&
          base_type.array_length() > 0) {
        result.value = Value::integer(IntRange::constant(
            integer_type,
            static_cast<std::uint64_t>(base_type.array_length())));
        return result;
      }
      // A fixed-array name whose type was recorded in state.
      if (member.base().kind() == Expr::Kind::Name) {
        const std::string& base_name =
            static_cast<const NameExpr&>(member.base()).name();
        const auto found = state.vars.find(base_name);
        if (found != state.vars.end() && found->second.type.is_array() &&
            found->second.type.array_length_symbol().empty() &&
            found->second.type.array_length() > 0) {
          result.value = Value::integer(IntRange::constant(
              integer_type, static_cast<std::uint64_t>(
                                found->second.type.array_length())));
          return result;
        }
      }
      result.value = Value::integer_top(integer_type);
      result.note = "'.length' is not a statically fixed array/string length";
      return result;
    }
    return eval_resolved_path(member, state);
  }

  // ---- function summaries

  std::string symbol_for_declaration(const FunctionDecl& function) const {
    const auto mapped = declaration_symbols.find(&function);
    if (mapped != declaration_symbols.end() && !mapped->second.empty())
      return mapped->second;
    if (function.has_link_symbol()) return function.link_symbol();
    const auto found = symbols.find(function.name());
    if (found != symbols.end() && found->second == &function)
      return function.name();
    for (const auto& entry : symbols) {
      if (entry.second == &function) return entry.first;
    }
    return function.name();
  }

  std::uint64_t current_definition_fingerprint(const std::string& symbol) const {
    const auto found = symbols.find(symbol);
    if (found == symbols.end() || found->second == nullptr ||
        !found->second->has_body())
      return 0;
    return definition_fingerprint(*found->second);
  }

  bool summary_dependencies_valid(const SummaryEntry& entry) const {
    for (const auto& dependency : entry.dependencies) {
      if (current_definition_fingerprint(dependency.first) != dependency.second)
        return false;
    }
    return true;
  }

  static std::string value_key(const Value& value) {
    switch (value.kind) {
      case Value::Kind::Unknown: return "u";
      case Value::Kind::Bool:
        if (!value.bool_known) return "b?";
        return value.bool_value ? "b1" : "b0";
      case Value::Kind::Int: {
        std::ostringstream out;
        out << (value.range.type.is_signed ? "i" : "u")
            << value.range.type.bits << ":";
        if (value.range.kind == IntRange::Kind::Top) {
          out << "*";
        } else if (value.range.kind == IntRange::Kind::Bottom) {
          out << "!";
        } else {
          out << value.range.lo << "-" << value.range.hi;
        }
        return out.str();
      }
      case Value::Kind::Pointer:
        if (!value.pointer_known) return "p?";
        return value.pointer_null ? "p0" : "p1";
    }
    return "?";
  }

  SummaryEntry get_or_analyze_summary(const FunctionDecl& declaration,
                                      const std::string& symbol,
                                      const std::vector<Value>& arguments,
                                      AnalysisContext& caller) {
    std::string argument_key;
    for (const Value& argument : arguments) {
      argument_key += value_key(argument);
      argument_key += ",";
    }
    const std::string key = symbol + "|" + argument_key;
    const std::uint64_t fingerprint = definition_fingerprint(declaration);
    const auto cached = summary_cache.find(key);
    if (cached != summary_cache.end()) {
      if (cached->second.definition_fingerprint == fingerprint &&
          summary_dependencies_valid(cached->second)) {
        ++cache_hits;
        return cached->second;
      }
      summary_cache.erase(cached);
      ++invalidations;
    }
    ++cache_misses;

    SummaryEntry entry;
    entry.symbol = symbol;
    entry.definition_fingerprint = fingerprint;

    if (active_summary_symbols.count(symbol) != 0) {
      // Recursive call: conservative unknown result, still treated as pure so
      // an obligation using it is Unproven rather than Unsupported.
      entry.usable = true;
      entry.result.value = result_value_for_type(declaration.return_type());
      entry.result.note = "recursive call; the summary result is unknown";
      entry.result.constant_only = false;
      entry.result.used_summary = true;
      entry.dependencies.emplace_back(symbol, fingerprint);
      return entry;
    }

    active_summary_symbols.insert(symbol);
    ++summaries_computed;

    State state;
    for (std::size_t i = 0; i < declaration.parameters().size() &&
                            i < arguments.size();
         ++i) {
      const Parameter& parameter = declaration.parameters()[i];
      VarState var;
      var.type = parameter.type;
      var.initialized = true;
      var.mutable_binding = true;
      var.nullable_pointer = false;
      const Value& argument = arguments[i];
      if (type_is_int_like(var.type) && argument.kind == Value::Kind::Int) {
        IntRange range = argument.range;
        const IntType target = int_type_for(var.type);
        if (!(range.type == target)) {
          bool truncated = false;
          range = cast_range(range, target, truncated);
        }
        var.value = Value::integer(range);
      } else if (var.type.is_bool() && argument.kind == Value::Kind::Bool) {
        var.value = argument;
      } else {
        var.value = result_value_for_type(var.type);
      }
      state.vars.emplace(parameter.name, std::move(var));
    }

    SummaryState summary_state;
    std::vector<LoopTarget> loops;
    std::set<std::string> taken;
    collect_address_taken(declaration.body(), taken);
    for (auto& item : state.vars) {
      if (taken.count(item.first) != 0) {
        // A summarized function takes no address of its parameters; if it does,
        // the summary is not usable as a pure scalar summary.
        summary_state.unusable = true;
        summary_state.unusable_reason =
            "function takes the address of a parameter";
      }
    }
    FunctionAnalysisRuntime runtime;
    collect_contracts_in_statement(declaration.body(), runtime.contracts);
    const bool has_clauses = !runtime.contracts.ids.empty();
    if (!runtime.contracts.postconditions.empty() ||
        !runtime.contracts.object_invariants.empty()) {
      for (const VerifyClause* clause : runtime.contracts.postconditions) {
        DeferredRecord record;
        record.clause = clause;
        runtime.deferred.push_back(record);
      }
      for (const VerifyClause* clause : runtime.contracts.object_invariants) {
        DeferredRecord record;
        record.clause = clause;
        runtime.deferred.push_back(record);
      }
    }
    std::vector<ScopedFrame> frames;
    State old_state;
    const bool old_needed = !runtime.deferred.empty();
    if (old_needed) old_state = state;

    AnalysisContext sub;
    sub.impl = this;
    sub.program = caller.program;
    sub.function = &declaration;
    sub.symbol = symbol;
    sub.name = declaration.name();
    sub.path = "summary";
    sub.record = false;
    sub.dry = false;
    sub.summary_state = &summary_state;
    sub.loop_stack = &loops;
    sub.address_taken = &taken;
    sub.runtime = &runtime;
    sub.scoped_frames = has_clauses ? &frames : nullptr;
    sub.old_state = old_needed ? &old_state : nullptr;
    for (const VerifyClause* clause : runtime.contracts.object_invariants) {
      if (clause == nullptr || !clause->condition) continue;
      assume_condition_into_state(*clause->condition, state, sub);
      if (old_needed) {
        AnalysisContext old_ctx = sub;
        old_ctx.dry = true;
        old_ctx.summary_state = nullptr;
        old_ctx.old_state = &old_state;
        assume_condition_into_state(*clause->condition, old_state, old_ctx);
      }
    }

    analyze_block(declaration.body(), state, sub);
    if (state.reachable) {
      check_deferred_at_return(sub, state, false, EvalResult{});
    }
    active_summary_symbols.erase(symbol);

    if (!summary_state.unusable) {
      if (summary_state.returns.empty()) {
        entry.usable = true;
        entry.result.value = result_value_for_type(declaration.return_type());
        entry.result.note = "function has no analyzed return value";
        entry.result.constant_only = false;
        entry.result.used_summary = true;
      } else {
        entry.usable = true;
        EvalResult merged = summary_state.returns.front();
        for (std::size_t i = 1; i < summary_state.returns.size(); ++i) {
          const EvalResult& next = summary_state.returns[i];
          merged.value = join_values(merged.value, next.value);
          merged.overflow = merged.overflow || next.overflow;
          merged.div_by_zero = merged.div_by_zero || next.div_by_zero;
          merged.truncated = merged.truncated || next.truncated;
          merged.deps.insert(next.deps.begin(), next.deps.end());
          if (merged.note.empty()) merged.note = next.note;
        }
        merged.constant_only = false;
        merged.used_summary = true;
        merged.deps.clear();
        entry.result = merged;
      }
    } else {
      entry.usable = false;
      entry.reason = summary_state.unusable_reason.empty()
                         ? "function uses operations outside the verified pure subset"
                         : summary_state.unusable_reason;
    }
    for (const std::string& dependency : summary_state.dependencies) {
      entry.dependencies.emplace_back(
          dependency, current_definition_fingerprint(dependency));
    }
    if (entry.usable || !entry.reason.empty()) {
      summary_cache[key] = entry;
    }
    return entry;
  }

  static Value result_value_for_type(const Type& type) {
    if (type.is_bool()) return Value::bool_unknown();
    if (type_is_int_like(type)) return Value::integer_top(int_type_for(type));
    if (type.is_pointer()) return Value::pointer(false, false);
    return Value::unknown();
  }

  // Function-scope preconditions of a callee, computed once per declaration.
  // Calls to clause-free functions take only this cache lookup.
  const std::vector<const VerifyClause*>& callee_preconditions(
      const FunctionDecl& declaration) {
    const auto cached = precondition_cache.find(&declaration);
    if (cached != precondition_cache.end()) return cached->second;
    FunctionContracts contracts;
    if (declaration.has_body())
      collect_contracts_in_statement(declaration.body(), contracts);
    auto inserted = precondition_cache.emplace(
        &declaration, std::move(contracts.preconditions));
    return inserted.first->second;
  }

  // Discharge the callee's function-scope preconditions at a call site by
  // binding its parameters to the caller's abstract argument values. Nothing
  // is assumed at the call site: an unmet precondition is reported on the
  // caller, and a summary that cannot prove it becomes unusable.
  void check_call_preconditions(
      const CallExpr& call, const FunctionDecl& declaration,
      const std::string& callee_symbol,
      const std::vector<const VerifyClause*>& clauses, const State& caller_state,
      AnalysisContext& ctx) {
    if (clauses.empty()) return;
    const bool summary_mode = ctx.summary_state != nullptr && !ctx.dry;
    const bool record_mode =
        ctx.record && !ctx.dry && ctx.summary_state == nullptr;
    if (!summary_mode && !record_mode) return;

    State callee_state;
    bool arguments_known = true;
    std::string argument_reason;
    if (call.arguments().size() != declaration.parameters().size()) {
      arguments_known = false;
      argument_reason = "call argument count does not match the declaration";
    } else {
      for (std::size_t i = 0; i < declaration.parameters().size(); ++i) {
        const Parameter& parameter = declaration.parameters()[i];
        VarState var;
        var.type = parameter.type;
        var.initialized = true;
        var.mutable_binding = true;
        var.nullable_pointer = false;
        var.address_taken = false;
        if (type_is_int_like(var.type)) {
          var.value = Value::integer_top(int_type_for(var.type));
        } else if (var.type.is_bool()) {
          var.value = Value::bool_unknown();
        } else if (var.type.is_pointer()) {
          var.value = Value::pointer(true, false);
        } else {
          var.value = Value::unknown();
        }
        if ((type_is_int_like(var.type) || var.type.is_bool()) &&
            call.arguments()[i]) {
          EvalResult argument =
              eval_expr(*call.arguments()[i], caller_state, ctx);
          if (argument.unsupported) {
            arguments_known = false;
            if (argument_reason.empty())
              argument_reason =
                  "call argument " + std::to_string(i + 1) +
                  " could not be evaluated statically: " +
                  (argument.unsupported_reason.empty()
                       ? "unsupported expression"
                       : argument.unsupported_reason);
          } else if (type_is_int_like(var.type)) {
            if (argument.value.kind != Value::Kind::Int) {
              arguments_known = false;
              if (argument_reason.empty())
                argument_reason =
                    "call argument " + std::to_string(i + 1) +
                    " is not an integer in the verification analysis";
            } else {
              IntRange range = argument.value.range;
              const IntType target = int_type_for(var.type);
              if (!(range.type == target)) {
                bool truncated = false;
                range = cast_range(range, target, truncated);
              }
              var.value = Value::integer(range);
              var.deps.insert(argument.deps.begin(), argument.deps.end());
            }
          } else if (argument.value.kind != Value::Kind::Bool) {
            arguments_known = false;
            if (argument_reason.empty())
              argument_reason =
                  "call argument " + std::to_string(i + 1) +
                  " is not a boolean in the verification analysis";
          } else {
            var.value = argument.value;
            var.deps.insert(argument.deps.begin(), argument.deps.end());
          }
        } else if (!var.type.is_pointer() &&
                   (var.type.is_struct() || var.type.is_array()) &&
                   call.arguments()[i]) {
          // Passing an aggregate by value copies the tracked state paths into
          // the callee parameter so the precondition sees the caller's facts.
          // The callee copy never aliases the caller's mutable binding.
          std::vector<PendingPathWrite> writes;
          collect_aggregate_initializer(parameter.name, var.type,
                                        *call.arguments()[i], caller_state,
                                        ctx, writes);
          ensure_state_var(callee_state, parameter.name, parameter.type);
          for (PendingPathWrite& write : writes) {
            VarState& dest = ensure_state_var(callee_state, write.key,
                                              write.type);
            apply_eval_to_var(dest, write.value);
            dest.initialized = true;
          }
        }
        callee_state.vars[parameter.name] = std::move(var);
      }
    }

    for (const VerifyClause* clause : clauses) {
      if (clause == nullptr || !clause->condition) continue;
      // A function-scope precondition that mentions a callee-local binding is
      // not a contract over call arguments: it is checked (or assumed) at its
      // declaration point inside the callee, so callers cannot discharge it.
      std::set<std::string> referenced;
      collect_expr_names(*clause->condition, referenced);
      bool references_callee_local = false;
      for (const std::string& name : referenced) {
        if (callee_state.vars.find(name) == callee_state.vars.end()) {
          references_callee_local = true;
          break;
        }
      }
      if (references_callee_local) continue;
      if (record_mode && ctx.runtime != nullptr &&
          !ctx.runtime->call_site_obligations.insert({&call, clause}).second)
        continue;

      AnalysisContext clause_ctx = ctx;
      clause_ctx.function = &declaration;
      clause_ctx.symbol = callee_symbol;
      clause_ctx.name = declaration.name();
      clause_ctx.path = "call-site";
      clause_ctx.record = false;
      clause_ctx.summary_state = nullptr;
      clause_ctx.loop_stack = nullptr;
      clause_ctx.runtime = nullptr;
      clause_ctx.scoped_frames = nullptr;
      clause_ctx.old_state = nullptr;
      clause_ctx.result_active = false;
      clause_ctx.active_result = EvalResult{};
      clause_ctx.address_taken = nullptr;
      clause_ctx.call_site_checks = false;

      ProofOutcome outcome;
      if (!arguments_known) {
        outcome.state = ProofState::Unsupported;
        outcome.category = "unverified_call";
        outcome.rule = "call_site_argument";
        outcome.inferred = "not analyzed";
        outcome.explanation =
            argument_reason + "; the precondition of '" + declaration.name() +
            "' cannot be discharged at this call site";
        outcome.guidance =
            "pass scalar arguments the static analysis can evaluate, or "
            "strengthen the caller's state before this call";
      } else {
        outcome = prove_condition(*clause->condition, callee_state, clause_ctx);
        if (!outcome.explanation.empty()) {
          outcome.explanation =
              "precondition of '" + declaration.name() +
              "' at this call site: " + outcome.explanation;
        }
      }

      if (summary_mode) {
        if (outcome.state != ProofState::Proven)
          mark_summary_unusable(
              ctx, "precondition of '" + declaration.name() +
                       "' is not proven for the call arguments in this "
                       "summary");
        continue;
      }

      FunctionVerification& verification =
          ctx.program->verification_for_or_create(ctx.symbol, ctx.name);
      Obligation obligation;
      obligation.id = verification.next_obligation_id++;
      obligation.kind = ObligationKind::Require;
      obligation.function_symbol = ctx.symbol;
      obligation.function_name = ctx.name;
      // Call-site obligations are positioned at the call expression so the
      // TIR lowerer can attach the marker to the matching call operation.
      obligation.location = call.location();
      obligation.source_text = clause->source_text.empty()
                                   ? "<expression>"
                                   : clause->source_text;
      obligation.type_info =
          clause->condition->type().is_valid()
              ? clause->condition->type().to_string()
              : "bool";
      obligation.control_flow_context = ctx.path;
      obligation.contract_scope = "call-site";
      const SourceLocation clause_location =
          clause->condition_location.is_valid() ? clause->condition_location
                                                : clause->location;
      // The contract identity names the callee's precondition clause, so the
      // caller's call-site obligation traces back to the callee contract.
      obligation.contract_id = contract_identity(
          callee_symbol, "require", "function", clause_location,
          clause->source_text.empty() ? "<expression>" : clause->source_text);
      fill_obligation_from_outcome(obligation, outcome, true, &ctx);
      verification.obligations.push_back(obligation);
      if (outcome.state != ProofState::Proven) report_failure(obligation);
    }
  }

  EvalResult eval_call(const CallExpr& call, const State& state,
                       AnalysisContext& ctx) {
    if (call.receiver() != nullptr || call.callee_expr() != nullptr ||
        call.is_indirect_call()) {
      EvalResult result = EvalResult::unsupported_result(
          "unsupported_call",
          "method, closure and indirect calls are not supported in verification "
          "obligations");
      note_summary_eval(ctx, result);
      return result;
    }
    if (!call.has_resolved_symbol()) {
      EvalResult result = EvalResult::unsupported_result(
          "unverified_call",
          "call to '" + call.callee() +
              "' is not a verified user function; builtins and external calls "
              "are unverified");
      note_summary_eval(ctx, result);
      return result;
    }
    const std::string& symbol = call.resolved_symbol();
    const auto found = symbols.find(symbol);
    if (found == symbols.end() || found->second == nullptr) {
      EvalResult result = EvalResult::unsupported_result(
          "unverified_call",
          "callee symbol '" + symbol + "' has no declaration in this compilation");
      note_summary_eval(ctx, result);
      return result;
    }
    const FunctionDecl& declaration = *found->second;
    if (ctx.summary_state && !ctx.dry) {
      ctx.summary_state->dependencies.insert(symbol);
    }
    if (!declaration.has_body()) {
      EvalResult result = EvalResult::unsupported_result(
          "unverified_call",
          "function '" + call.callee() +
              "' has no body; external functions are unverified");
      note_summary_eval(ctx, result);
      return result;
    }
    if (declaration.is_comptime()) {
      EvalResult result = EvalResult::unsupported_result(
          "unverified_call",
          "compile-time function '" + call.callee() +
              "' cannot be summarized for a runtime obligation");
      note_summary_eval(ctx, result);
      return result;
    }
    if (ctx.call_site_checks && !ctx.dry && !declaration.is_generic() &&
        (ctx.function == nullptr || !ctx.function->is_comptime())) {
      const std::vector<const VerifyClause*>& preconditions =
          callee_preconditions(declaration);
      if (!preconditions.empty()) {
        check_call_preconditions(call, declaration, symbol, preconditions,
                                 state, ctx);
      }
    }
    // Only scalar parameters are summarized. A pointer or aggregate parameter
    // would require alias/ownership reasoning the summary does not claim.
    for (const Parameter& parameter : declaration.parameters()) {
      if (!type_is_int_like(parameter.type) && !parameter.type.is_bool()) {
        EvalResult result = EvalResult::unsupported_result(
            "unverified_call",
            "function '" + call.callee() +
                "' has a non-scalar or pointer parameter; its summary is not "
                "usable in an obligation");
        note_summary_eval(ctx, result);
        return result;
      }
    }
    if (!type_is_int_like(declaration.return_type()) &&
        !declaration.return_type().is_bool()) {
      EvalResult result = EvalResult::unsupported_result(
          "unverified_call",
          "function '" + call.callee() +
              "' returns a non-scalar value; its summary cannot prove a scalar "
              "obligation");
      note_summary_eval(ctx, result);
      return result;
    }
    if (call.arguments().size() != declaration.parameters().size()) {
      EvalResult result = EvalResult::unsupported_result(
          "unverified_call",
          "call argument count does not match the declaration");
      note_summary_eval(ctx, result);
      return result;
    }

    std::vector<Value> argument_values;
    EvalResult merged_arguments;
    for (std::size_t i = 0; i < call.arguments().size(); ++i) {
      if (!call.arguments()[i]) continue;
      EvalResult argument = eval_expr(*call.arguments()[i], state, ctx);
      if (argument.unsupported) {
        note_summary_eval(ctx, argument);
        return argument;
      }
      const Type& parameter_type = declaration.parameters()[i].type;
      if (type_is_int_like(parameter_type)) {
        if (argument.value.kind != Value::Kind::Int) {
          EvalResult bad = EvalResult::unsupported_result(
              "unverified_call",
              "argument " + std::to_string(i + 1) + " of '" + call.callee() +
                  "' is not an integer in the verification analysis");
          note_summary_eval(ctx, bad);
          return bad;
        }
        const IntType target = int_type_for(parameter_type);
        if (!(argument.value.range.type == target)) {
          bool truncated = false;
          argument.value.range =
              cast_range(argument.value.range, target, truncated);
        }
      } else if (parameter_type.is_bool()) {
        if (argument.value.kind != Value::Kind::Bool) {
          EvalResult bad = EvalResult::unsupported_result(
              "unverified_call",
              "argument " + std::to_string(i + 1) + " of '" + call.callee() +
                  "' is not a boolean in the verification analysis");
          note_summary_eval(ctx, bad);
          return bad;
        }
      }
      merged_arguments.deps.insert(argument.deps.begin(), argument.deps.end());
      merged_arguments.overflow = merged_arguments.overflow || argument.overflow;
      merged_arguments.div_by_zero =
          merged_arguments.div_by_zero || argument.div_by_zero;
      merged_arguments.constant_only =
          merged_arguments.constant_only && argument.constant_only;
      argument_values.push_back(argument.value);
    }

    SummaryEntry summary =
        get_or_analyze_summary(declaration, symbol, argument_values, ctx);
    if (!summary.usable) {
      EvalResult result = EvalResult::unsupported_result(
          "unverified_call",
          "function '" + call.callee() + "' is not pure/analyzable: " +
              summary.reason);
      note_summary_eval(ctx, result);
      return result;
    }
    EvalResult result = summary.result;
    result.deps.insert(merged_arguments.deps.begin(),
                       merged_arguments.deps.end());
    result.overflow = result.overflow || merged_arguments.overflow;
    result.div_by_zero = result.div_by_zero || merged_arguments.div_by_zero;
    result.constant_only = false;
    result.used_summary = true;
    if (type_is_int_like(call.type()) && result.value.kind == Value::Kind::Int) {
      const IntType target = int_type_for(call.type());
      if (!(result.value.range.type == target)) {
        bool truncated = false;
        result.value.range = cast_range(result.value.range, target, truncated);
      }
    }
    if (call.type().is_bool() && result.value.kind != Value::Kind::Bool) {
      result.value = Value::bool_unknown();
    }
    return result;
  }

  void note_summary_eval(AnalysisContext& ctx, const EvalResult& result) {
    if (ctx.summary_state != nullptr && !ctx.dry && result.unsupported) {
      ctx.summary_state->unusable = true;
      if (ctx.summary_state->unusable_reason.empty()) {
        ctx.summary_state->unusable_reason =
            result.unsupported_reason.empty()
                ? "uses an operation outside the verified pure subset"
                : result.unsupported_reason;
      }
    }
  }

  // ---- condition refinement

  static std::optional<std::uint64_t> next_int(std::uint64_t raw, IntType type) {
    if (compare_int(raw, max_bits(type), type) >= 0) return std::nullopt;
    return wrap_bits(raw + 1ULL, type.bits);
  }

  static std::optional<std::uint64_t> prev_int(std::uint64_t raw, IntType type) {
    if (compare_int(raw, min_bits(type), type) <= 0) return std::nullopt;
    return wrap_bits(raw - 1ULL, type.bits);
  }

  static void constrain_int_var(State& state, const std::string& name,
                                const IntRange& constraint) {
    auto found = state.vars.find(name);
    if (found == state.vars.end()) return;
    VarState& var = found->second;
    if (!type_is_int_like(var.type)) return;
    const IntType type = int_type_for(var.type);
    IntRange current = var.value.kind == Value::Kind::Int
                           ? var.value.range
                           : IntRange::top(type);
    IntRange constrained = constraint.type == type
                               ? constraint
                               : IntRange::top(type);
    if (constraint.kind == IntRange::Kind::Range && !(constraint.type == type)) {
      bool truncated = false;
      constrained = cast_range(constraint, type, truncated);
    }
    if (!(current.type == type)) {
      bool truncated = false;
      current = current.kind == IntRange::Kind::Top
                    ? IntRange::top(type)
                    : cast_range(current, type, truncated);
    }
    if (current.kind == IntRange::Kind::Top) {
      if (constrained.kind == IntRange::Kind::Top) return;
      var.value = Value::integer(constrained);
    } else if (constrained.kind == IntRange::Kind::Range) {
      IntRange intersected = intersect_ranges(current, constrained);
      if (intersected.kind == IntRange::Kind::Bottom) {
        state.reachable = false;
        return;
      }
      var.value = Value::integer(intersected);
    }
  }

  static void constrain_upper(State& state, const std::string& name,
                              const std::optional<std::uint64_t>& upper,
                              IntType type) {
    if (!upper.has_value()) {
      // No value of this type satisfies the bound.
      state.reachable = false;
      return;
    }
    constrain_int_var(state, name,
                      IntRange::range(type, min_bits(type), *upper));
  }

  static void constrain_lower(State& state, const std::string& name,
                              const std::optional<std::uint64_t>& lower,
                              IntType type) {
    if (!lower.has_value()) {
      state.reachable = false;
      return;
    }
    constrain_int_var(state, name,
                      IntRange::range(type, *lower, max_bits(type)));
  }

  void constrain_ne_constant(State& state, const std::string& name,
                             std::uint64_t constant, IntType type) {
    auto found = state.vars.find(name);
    if (found == state.vars.end()) return;
    VarState& var = found->second;
    if (!type_is_int_like(var.type)) return;
    const IntType target = int_type_for(var.type);
    if (!(type == target)) {
      if (target.bits != type.bits) return;
    }
    IntRange current = var.value.kind == Value::Kind::Int
                           ? var.value.range
                           : IntRange::top(target);
    if (current.kind != IntRange::Kind::Range) return;
    const std::uint64_t raw = wrap_bits(constant, target.bits);
    if (!current.contains(raw)) return;
    if (current.is_singleton()) {
      state.reachable = false;
      return;
    }
    if (current.lo == raw) {
      const auto next = next_int(raw, target);
      if (!next.has_value()) {
        state.reachable = false;
        return;
      }
      var.value = Value::integer(IntRange::range(target, *next, current.hi));
    } else if (current.hi == raw) {
      const auto prev = prev_int(raw, target);
      if (!prev.has_value()) {
        state.reachable = false;
        return;
      }
      var.value = Value::integer(IntRange::range(target, current.lo, *prev));
    }
    // A hole strictly inside the interval cannot be represented by one range;
    // leaving the range unchanged is conservative (still sound).
  }

  static BinaryOp negate_comparison(BinaryOp op) {
    switch (op) {
      case BinaryOp::Equal: return BinaryOp::NotEqual;
      case BinaryOp::NotEqual: return BinaryOp::Equal;
      case BinaryOp::Less: return BinaryOp::GreaterEqual;
      case BinaryOp::LessEqual: return BinaryOp::Greater;
      case BinaryOp::Greater: return BinaryOp::LessEqual;
      case BinaryOp::GreaterEqual: return BinaryOp::Less;
      default: return op;
    }
  }

  static BinaryOp flip_comparison(BinaryOp op) {
    switch (op) {
      case BinaryOp::Less: return BinaryOp::Greater;
      case BinaryOp::LessEqual: return BinaryOp::GreaterEqual;
      case BinaryOp::Greater: return BinaryOp::Less;
      case BinaryOp::GreaterEqual: return BinaryOp::LessEqual;
      default: return op;
    }
  }

  void refine_condition(const Expr& condition, bool truth, State& state,
                        AnalysisContext& ctx) {
    if (!state.reachable) return;
    switch (condition.kind()) {
      case Expr::Kind::BoolLiteral: {
        const bool value = static_cast<const BoolLiteralExpr&>(condition).value();
        if (value != truth) state.reachable = false;
        return;
      }
      case Expr::Kind::Unary: {
        const auto& unary = static_cast<const UnaryExpr&>(condition);
        if (unary.op() == UnaryOp::LogicalNot) {
          refine_condition(unary.operand(), !truth, state, ctx);
          return;
        }
        break;
      }
      case Expr::Kind::Binary: {
        const auto& binary = static_cast<const BinaryExpr&>(condition);
        if (binary.op() == BinaryOp::LogicalAnd) {
          if (truth) {
            refine_condition(binary.lhs(), true, state, ctx);
            refine_condition(binary.rhs(), true, state, ctx);
          } else {
            State left_state = state;
            State right_state = state;
            refine_condition(binary.lhs(), false, left_state, ctx);
            refine_condition(binary.rhs(), false, right_state, ctx);
            state = merge_states(left_state, right_state);
          }
          return;
        }
        if (binary.op() == BinaryOp::LogicalOr) {
          if (!truth) {
            refine_condition(binary.lhs(), false, state, ctx);
            refine_condition(binary.rhs(), false, state, ctx);
          } else {
            State left_state = state;
            State right_state = state;
            refine_condition(binary.lhs(), true, left_state, ctx);
            refine_condition(binary.rhs(), true, right_state, ctx);
            state = merge_states(left_state, right_state);
          }
          return;
        }
        refine_comparison(binary, truth, state, ctx);
        return;
      }
      case Expr::Kind::Name:
      case Expr::Kind::MemberAccess:
      case Expr::Kind::Index: {
        PathInfo path = resolve_path(condition, state);
        if (path.supported && path.type.is_bool()) {
          VarState& var = ensure_state_var(state, path.key, path.type);
          if (var.value.kind == Value::Kind::Bool &&
              var.value.bool_known) {
            if (var.value.bool_value != truth)
              state.reachable = false;
          } else {
            var.value = Value::boolean(truth);
          }
          return;
        }
        break;
      }
      default:
        break;
    }
    // Fallback: evaluate the expression; if it is a known boolean inconsistent
    // with the assumed truth, this branch is unreachable.
    EvalResult evaluated = eval_expr(condition, state, ctx);
    if (!evaluated.unsupported && evaluated.value.kind == Value::Kind::Bool &&
        evaluated.value.bool_known && evaluated.value.bool_value != truth) {
      state.reachable = false;
    }
  }

  void apply_int_comparison_refinement(const Expr& lhs_expr, const Expr& rhs_expr,
                                       BinaryOp op, const EvalResult& left,
                                       const EvalResult& right, State& state) {
    if (op == BinaryOp::Equal || op == BinaryOp::NotEqual) {
      auto refine_equal = [&](const Expr& path_expr, const Value& other) {
        if (other.kind != Value::Kind::Int) return;
        PathInfo path = resolve_path(path_expr, state);
        if (!path.supported || !type_is_int_like(path.type)) return;
        ensure_state_var(state, path.key, path.type);
        const IntType target = int_type_for(path.type);
        if (op == BinaryOp::Equal) {
          constrain_int_var(state, path.key, other.range);
        } else if (other.range.is_singleton()) {
          constrain_ne_constant(state, path.key, other.range.lo, target);
        }
      };
      if (left.value.kind == Value::Kind::Int)
        refine_equal(lhs_expr, right.value);
      if (right.value.kind == Value::Kind::Int)
        refine_equal(rhs_expr, left.value);
      return;
    }
    auto refine_ordered = [&](const Expr& path_expr, const Value& path_side,
                              const Value& other, bool path_is_left) {
      if (path_side.kind != Value::Kind::Int ||
          other.kind != Value::Kind::Int)
        return;
      PathInfo path = resolve_path(path_expr, state);
      if (!path.supported || !type_is_int_like(path.type)) return;
      ensure_state_var(state, path.key, path.type);
      const IntType type = path_side.range.type;
      const IntRange other_effective =
          other.range.kind == IntRange::Kind::Top
              ? IntRange::full(other.range.type)
              : other.range;
      if (!(other.range.type == type)) return;
      switch (op) {
        case BinaryOp::Less:
          if (path_is_left)
            constrain_upper(state, path.key, prev_int(other_effective.hi, type),
                            type);
          else
            constrain_lower(state, path.key, next_int(other_effective.lo, type),
                            type);
          break;
        case BinaryOp::LessEqual:
          if (path_is_left)
            constrain_upper(state, path.key, other_effective.hi, type);
          else
            constrain_lower(state, path.key, other_effective.lo, type);
          break;
        case BinaryOp::Greater:
          if (path_is_left)
            constrain_lower(state, path.key, next_int(other_effective.lo, type),
                            type);
          else
            constrain_upper(state, path.key, prev_int(other_effective.hi, type),
                            type);
          break;
        case BinaryOp::GreaterEqual:
          if (path_is_left)
            constrain_lower(state, path.key, other_effective.lo, type);
          else
            constrain_upper(state, path.key, other_effective.hi, type);
          break;
        default:
          break;
      }
    };
    if (left.value.kind == Value::Kind::Int &&
        right.value.kind == Value::Kind::Int) {
      refine_ordered(lhs_expr, left.value, right.value, true);
      if (!state.reachable) return;
      refine_ordered(rhs_expr, right.value, left.value, false);
    }
  }

  void refine_comparison(const BinaryExpr& binary, bool truth, State& state,
                         AnalysisContext& ctx) {
    BinaryOp op = binary.op();
    const int code = comparison_code(op);
    if (code < 0) {
      EvalResult evaluated = eval_expr(binary, state, ctx);
      if (!evaluated.unsupported && evaluated.value.kind == Value::Kind::Bool &&
          evaluated.value.bool_known && evaluated.value.bool_value != truth)
        state.reachable = false;
      return;
    }
    if (!truth) op = negate_comparison(op);

    EvalResult left = eval_expr(binary.lhs(), state, ctx);
    EvalResult right = eval_expr(binary.rhs(), state, ctx);
    if (left.unsupported || right.unsupported) return;

    const bool left_pointer = left.value.kind == Value::Kind::Pointer;
    const bool right_pointer = right.value.kind == Value::Kind::Pointer;
    if (left_pointer || right_pointer) {
      if (op != BinaryOp::Equal && op != BinaryOp::NotEqual) return;
      const bool want_equal = op == BinaryOp::Equal;
      if (left_pointer && right_pointer && left.value.pointer_known &&
          right.value.pointer_known) {
        const bool actual_equal = left.value.pointer_null == right.value.pointer_null;
        if (actual_equal != want_equal) state.reachable = false;
        return;
      }
      auto refine_pointer_name = [&](const Expr& expr, const Value& other) {
        if (!other.pointer_known) return;
        PathInfo path = resolve_path(expr, state);
        if (!path.supported || !path.type.is_pointer()) return;
        VarState& var = ensure_state_var(state, path.key, path.type);
        if (!var.type.is_pointer() || !var.nullable_pointer) return;
        const bool required_null =
            want_equal ? other.pointer_null : !other.pointer_null;
        if (var.value.kind == Value::Kind::Pointer && var.value.pointer_known &&
            var.value.pointer_null != required_null) {
          state.reachable = false;
          return;
        }
        var.value = Value::pointer(true, required_null);
      };
      refine_pointer_name(binary.lhs(), right.value);
      refine_pointer_name(binary.rhs(), left.value);
      return;
    }

    const bool left_bool = left.value.kind == Value::Kind::Bool;
    const bool right_bool = right.value.kind == Value::Kind::Bool;
    if (left_bool || right_bool) {
      if (op != BinaryOp::Equal && op != BinaryOp::NotEqual) return;
      const bool want_equal = op == BinaryOp::Equal;
      if (left_bool && right_bool && left.value.bool_known &&
          right.value.bool_known) {
        const bool actual_equal = left.value.bool_value == right.value.bool_value;
        if (actual_equal != want_equal) state.reachable = false;
        return;
      }
      auto refine_bool_name = [&](const Expr& expr, const Value& other) {
        if (other.kind != Value::Kind::Bool || !other.bool_known) return;
        PathInfo path = resolve_path(expr, state);
        if (!path.supported || !path.type.is_bool()) return;
        VarState& var = ensure_state_var(state, path.key, path.type);
        if (!var.type.is_bool()) return;
        const bool required = want_equal ? other.bool_value : !other.bool_value;
        if (var.value.kind == Value::Kind::Bool && var.value.bool_known &&
            var.value.bool_value != required) {
          state.reachable = false;
          return;
        }
        var.value = Value::boolean(required);
      };
      refine_bool_name(binary.lhs(), right.value);
      refine_bool_name(binary.rhs(), left.value);
      return;
    }

    if (left.value.kind == Value::Kind::Int &&
        right.value.kind == Value::Kind::Int) {
      apply_int_comparison_refinement(binary.lhs(), binary.rhs(), op, left,
                                      right, state);
      if (!state.reachable) return;
      // Detect a constant contradiction using the refined state.
      EvalResult evaluated = eval_expr(binary, state, ctx);
      if (!evaluated.unsupported && evaluated.value.kind == Value::Kind::Bool &&
          evaluated.value.bool_known && evaluated.value.bool_value != truth)
        state.reachable = false;
      return;
    }

    EvalResult evaluated = eval_expr(binary, state, ctx);
    if (!evaluated.unsupported && evaluated.value.kind == Value::Kind::Bool &&
        evaluated.value.bool_known && evaluated.value.bool_value != truth)
      state.reachable = false;
  }

  // ---- obligation recording and proof

  std::string describe_state(const Expr& condition, const State& state) const {
    std::set<std::string> names;
    collect_expr_names(condition, names);
    std::ostringstream out;
    bool first = true;
    for (const std::string& name : names) {
      const auto found = state.vars.find(name);
      if (found == state.vars.end()) continue;
      const VarState& var = found->second;
      if (!first) out << "; ";
      first = false;
      out << name << " = " << format_value(var.value);
      if (var.value.kind == Value::Kind::Int &&
          var.value.range.kind == IntRange::Kind::Range &&
          !var.value.range.is_singleton()) {
        out << " (" << var.type.to_string() << ")";
      }
    }
    if (first) return "no tracked program variables referenced";
    return out.str();
  }

  ProofOutcome prove_condition(const Expr& condition, const State& state,
                               AnalysisContext& ctx) {
    ProofOutcome outcome;
    AnalysisContext condition_ctx = ctx;
    condition_ctx.call_site_checks = false;
    EvalResult evaluated = eval_expr(condition, state, condition_ctx);
    outcome.deps = evaluated.deps;
    outcome.inferred = describe_state(condition, state);
    if (evaluated.unsupported) {
      outcome.state = ProofState::Unsupported;
      outcome.category = evaluated.unsupported_category.empty()
                             ? "unsupported_expression"
                             : evaluated.unsupported_category;
      outcome.rule = "unsupported_expression";
      outcome.explanation = evaluated.unsupported_reason.empty()
                                ? "the condition uses an expression outside the "
                                  "supported verification subset"
                                : evaluated.unsupported_reason;
      outcome.guidance =
          "rewrite the obligation using supported scalar integer, boolean, "
          "nullability, fixed-array length, or pure scalar function "
          "expressions; NVE 1.171-beta never assumes an unsupported condition";
      return outcome;
    }
    if (evaluated.value.kind == Value::Kind::Bool &&
        evaluated.value.bool_known) {
      outcome.rule = evaluated.used_summary
                         ? "function_summary"
                         : (evaluated.used_nullability
                                ? "nullability_analysis"
                                : (evaluated.constant_only
                                       ? "constant_folding"
                                       : "range_analysis"));
      if (evaluated.value.bool_value) {
        outcome.state = ProofState::Proven;
        outcome.explanation =
            "static evaluation establishes that the condition is true at this "
            "program point";
        if (evaluated.used_nullability) {
          outcome.explanation +=
              "; nullability evidence comes from the declared pointer type or "
              "the enclosing nullability refinement";
        }
      } else {
        outcome.state = ProofState::Contradicted;
        outcome.category = "contradicted";
        outcome.explanation =
            "valid static analysis establishes that the condition evaluates to "
            "false at this program point";
        outcome.guidance =
            "fix the program or the specification; a contradicted obligation "
            "cannot be discharged by adding assumptions or runtime checks in "
            "NVE 1.171-beta";
      }
      return outcome;
    }
    outcome.state = ProofState::Unproven;
    outcome.rule = evaluated.used_summary ? "function_summary"
                                          : "abstract_interpretation";
    if (evaluated.div_by_zero) {
      outcome.category = "division_by_zero";
      outcome.explanation =
          "the divisor may be zero at this program point, so the arithmetic "
          "relation cannot be established";
      outcome.guidance =
          "establish that the divisor is non-zero before this obligation, for "
          "example inside an 'if (divisor != 0)' branch or with an earlier "
          "proven 'require'";
    } else if (evaluated.overflow) {
      outcome.category = "overflow";
      outcome.explanation =
          "integer arithmetic may wrap (overflow or underflow) at this program "
          "point, so the relation cannot be established without wrap-around "
          "reasoning";
      outcome.guidance =
          "add a guard that bounds the operands so the arithmetic cannot wrap, "
          "or use a type/range where the relation is exact";
    } else {
      outcome.category = "insufficient_information";
      outcome.explanation =
          evaluated.note.empty()
              ? "the available static analysis cannot establish that the "
                "condition is true or false"
              : evaluated.note +
                    "; the available static analysis cannot establish that the "
                    "condition is true or false";
      outcome.guidance =
          "narrow the operands with a proven guard or an earlier proven "
          "'require' at this point; NVE 1.171-beta never converts an unproven "
          "condition into an assumption";
    }
    if (!evaluated.note.empty() && evaluated.div_by_zero == false &&
        evaluated.overflow == false) {
      // already included above
    } else if (!evaluated.note.empty()) {
      outcome.explanation += "; " + evaluated.note;
    }
    return outcome;
  }

  // Convert a normal predicate proof into the outcome of a rejection policy.
  // A rejection forbids the predicate P, so the obligation is discharged only
  // when P is proven false. A proven true P is a policy contradiction, and an
  // unknown or unsupported P fails closed with its original category.
  static ProofOutcome reject_outcome_for(ProofOutcome outcome) {
    switch (outcome.state) {
      case ProofState::Proven:
        outcome.state = ProofState::Contradicted;
        outcome.category = "forbidden_state";
        outcome.explanation =
            "static evaluation establishes that the forbidden-state predicate "
            "is true at this program point, so this rejection policy rejects "
            "the program";
        outcome.guidance =
            "fix the program so the forbidden state cannot occur at this "
            "point, or remove or adjust the rejection policy; NVE 1.171-beta "
            "never treats a forbidden state as a warning";
        return outcome;
      case ProofState::Contradicted:
        outcome.state = ProofState::Proven;
        outcome.category.clear();
        outcome.explanation =
            "static evaluation establishes that the forbidden-state predicate "
            "is false at this program point, so the prohibited state cannot "
            "occur here";
        outcome.guidance.clear();
        return outcome;
      case ProofState::Unproven:
        outcome.explanation =
            "the available static analysis cannot prove that the forbidden-"
            "state predicate is false; " + outcome.explanation;
        outcome.guidance =
            "narrow the operands with a proven guard or an earlier proven "
            "'require' so the forbidden state is provably impossible at this "
            "point; NVE 1.171-beta fails closed rather than accepting an "
            "unproven rejection policy";
        return outcome;
      case ProofState::RuntimeEnforced:
        return outcome;
      case ProofState::Unsupported:
        outcome.explanation =
            "NVE cannot analyze the forbidden-state predicate: " +
            outcome.explanation;
        outcome.guidance =
            "rewrite the rejection predicate using supported scalar integer, "
            "boolean, nullability, fixed-array length, or pure scalar function "
            "expressions; NVE 1.171-beta fails closed on unsupported rejection "
            "predicates";
        return outcome;
    }
    return outcome;
  }

  ProofOutcome prove_clause_condition(const VerifyClause& clause,
                                      const Expr& condition, const State& state,
                                      AnalysisContext& ctx) {
    ProofOutcome outcome = prove_condition(condition, state, ctx);
    if (clause.kind == VerifyClauseKind::Reject)
      return reject_outcome_for(std::move(outcome));
    return outcome;
  }

  static ObligationKind obligation_kind_for(VerifyClauseKind kind) {
    switch (kind) {
      case VerifyClauseKind::Require: return ObligationKind::Require;
      case VerifyClauseKind::Ensure: return ObligationKind::Ensure;
      case VerifyClauseKind::Invariant: return ObligationKind::Invariant;
      case VerifyClauseKind::Reject: return ObligationKind::Reject;
      case VerifyClauseKind::Assert: break;
    }
    return ObligationKind::Assert;
  }

  static std::string clause_scope_name(VerifyClauseScope scope) {
    switch (scope) {
      case VerifyClauseScope::FunctionScope: return "function";
      case VerifyClauseScope::ScopedBlock: return "scoped";
      case VerifyClauseScope::Loop: return "loop";
      case VerifyClauseScope::ObjectState: return "object";
      case VerifyClauseScope::CallSite: return "call-site";
    }
    return "function";
  }

  static std::string contract_identity(const std::string& function_symbol,
                                       const std::string& kind,
                                       const std::string& scope,
                                       const SourceLocation& location,
                                       const std::string& source) {
    std::ostringstream text;
    text << function_symbol << "|" << kind << "|" << scope << "|"
         << location.file << "|" << location.line << ":" << location.column
         << "@" << location.offset << "|" << source;
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%016llx",
                  static_cast<unsigned long long>(fnv1a64(text.str())));
    return std::string("nve-") + buffer;
  }

  std::string runtime_failure_category(const VerifyClause& clause) const {
    std::string source;
    source.reserve(clause.source_text.size());
    for (char c : clause.source_text) {
      if (c != ' ' && c != '\t' && c != '\n' && c != '\r') source.push_back(c);
    }
    auto is_identifier_char = [](char c) {
      return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
             (c >= '0' && c <= '9') || c == '_';
    };
    // Match a complete call name rather than a substring, so a user function
    // such as `my_capability(...)` or `policy_check(...)` is not misclassified.
    auto calls = [&](const char* name) {
      const std::string token(name);
      const std::string call = token + "(";
      std::size_t position = 0;
      while ((position = source.find(call, position)) != std::string::npos) {
        const bool qualified = token.find('.') != std::string::npos;
        const bool left_ok =
            position == 0 ||
            (!is_identifier_char(source[position - 1]) &&
             (qualified || source[position - 1] != '.'));
        if (left_ok) return true;
        ++position;
      }
      return false;
    };
    auto any_calls = [&](std::initializer_list<const char*> names) {
      for (const char* name : names)
        if (calls(name)) return true;
      return false;
    };
    if (any_calls({"nve.capability", "capability", "nrq_nve_capability"}))
      return "capability";
    if (any_calls({"nve.provenance", "provenance", "nrq_nve_provenance"}))
      return "provenance";
    if (any_calls({"nve.policy", "policy", "nrq_nve_policy"}))
      return "policy";
    if (any_calls({"nve.trust_boundary", "trust_boundary",
                   "nrq_nve_trust_boundary"}))
      return "trust_boundary";
    if (any_calls({"nve.deadline_ok", "deadline_ok", "nrq_nve_deadline_ok",
                   "nve.guard_budget_ok", "guard_budget_ok",
                   "nrq_nve_guard_budget_ok", "nve.remaining_guards",
                   "remaining_guards", "nrq_nve_remaining_guards",
                   "nve.remaining_ms", "remaining_ms",
                   "nrq_nve_remaining_ms"}))
      return "resource_limit";
    return "runtime_guard";
  }

  Obligation make_obligation(AnalysisContext& ctx, const VerifyClause& clause) {
    FunctionVerification& verification =
        ctx.program->verification_for_or_create(ctx.symbol, ctx.name);
    Obligation obligation;
    const VerifyClause* clause_ptr = &clause;
    if (ctx.runtime != nullptr) {
      const auto reserved =
          ctx.runtime->contracts.ids.find(clause_ptr);
      if (reserved != ctx.runtime->contracts.ids.end()) {
        obligation.id = reserved->second;
        obligation.kind = obligation_kind_for(clause.kind);
      } else {
        obligation.id = verification.next_obligation_id++;
        obligation.kind = obligation_kind_for(clause.kind);
      }
    } else {
      obligation.id = verification.next_obligation_id++;
      obligation.kind = obligation_kind_for(clause.kind);
    }
    obligation.function_symbol = ctx.symbol;
    obligation.function_name = ctx.name;
    obligation.location =
        clause.condition_location.is_valid() ? clause.condition_location
                                             : clause.location;
    obligation.source_text = clause.source_text.empty() ? "<expression>"
                                                        : clause.source_text;
    obligation.type_info =
        clause.condition && clause.condition->type().is_valid()
            ? clause.condition->type().to_string()
            : "bool";
    obligation.control_flow_context = ctx.path;
    obligation.contract_scope = clause_scope_name(clause.scope);
    obligation.contract_id = contract_identity(
        ctx.symbol, obligation_kind_name(obligation.kind),
        obligation.contract_scope, obligation.location, obligation.source_text);
    obligation.trust = TrustClassification::Verified;
    return obligation;
  }

  void record_vacuous_obligation(AnalysisContext& ctx, const VerifyClause& clause) {
    Obligation obligation = make_obligation(ctx, clause);
    obligation.state = ProofState::Proven;
    obligation.failure_category.clear();
    obligation.rule = "unreachable_path";
    obligation.inferred = "unreachable";
    obligation.explanation =
        "control flow cannot reach this clause, so the obligation holds "
        "vacuously";
    obligation.guidance.clear();
    obligation.reachable = false;
    ctx.program->verification_for_or_create(ctx.symbol, ctx.name)
        .obligations.push_back(std::move(obligation));
  }

  void record_unsupported_obligation(AnalysisContext& ctx,
                                     const VerifyClause& clause,
                                     const std::string& construct) {
    Obligation obligation = make_obligation(ctx, clause);
    if (clause.mode != VerifyMode::Static) {
      obligation.state = ProofState::RuntimeEnforced;
      obligation.failure_category = runtime_failure_category(clause);
      obligation.rule = "runtime_guard";
      obligation.inferred = "not statically analyzed";
      obligation.explanation =
          "static analysis does not model the enclosing '" + construct +
          "' construct; the runtime/hybrid clause is enforced by a mandatory "
          "runtime guard at its clause point";
      obligation.guidance =
          "the guard fails closed with NRQ3061 at execution; move the clause "
          "into analyzed control flow to eliminate the runtime check";
      obligation.reachable = true;
      ctx.program->verification_for_or_create(ctx.symbol, ctx.name)
          .obligations.push_back(std::move(obligation));
      return;
    }
    obligation.state = ProofState::Unsupported;
    obligation.failure_category = "unsupported_statement";
    obligation.rule = "unsupported_context";
    obligation.inferred = "not analyzed";
    obligation.explanation =
        "the obligation is nested inside an unsupported '" + construct +
        "' statement; NVE 1.171-beta cannot establish control flow through that "
        "construct";
    obligation.guidance =
        "move the verify block into straight-line code, branches, early "
        "returns, or while/for/do-while loops, or remove the enclosing '" +
        construct + "' construct";
    obligation.reachable = true;
    ctx.program->verification_for_or_create(ctx.symbol, ctx.name)
        .obligations.push_back(std::move(obligation));
    report_failure(obligation);
  }

  void report_failure(const Obligation& obligation) {
    const std::string status = proof_state_name(obligation.state);
    const std::string kind = obligation_kind_name(obligation.kind);
    const std::string expression = collapse_whitespace(obligation.source_text);
    const std::string message = kind + " obligation '" + expression + "' is " +
                                status + " [failure category: " +
                                obligation.failure_category + "]";
    const std::string help = "proof status: " + status +
                             "; failure category: " + obligation.failure_category +
                             "; rule: " + obligation.rule + "; inferred: " +
                             obligation.inferred + "; explanation: " +
                             obligation.explanation;
    const std::string code = obligation.state == ProofState::Contradicted
                                 ? "NRQ3051"
                                 : (obligation.state == ProofState::Unproven
                                        ? "NRQ3050"
                                        : "NRQ3052");
    diagnostics.error_with_fix(code, obligation.location, message, help,
                               obligation.guidance);
  }

  void fill_obligation_from_outcome(Obligation& obligation,
                                    const ProofOutcome& outcome,
                                    bool reachable,
                                    AnalysisContext* ctx = nullptr) {
    obligation.dependencies.assign(outcome.deps.begin(), outcome.deps.end());
    obligation.state = outcome.state;
    obligation.failure_category =
        outcome.state == ProofState::Proven ? "" : outcome.category;
    obligation.rule = outcome.rule;
    obligation.inferred = outcome.inferred;
    obligation.explanation = outcome.explanation;
    obligation.guidance = outcome.guidance;
    obligation.reachable = reachable;
    if (outcome.state == ProofState::Proven) {
      obligation.trust = TrustClassification::Verified;
      if (ctx != nullptr && ctx->runtime != nullptr &&
          !ctx->runtime->assumed_obligation_ids.empty()) {
        for (std::uint64_t dependency : outcome.deps) {
          if (ctx->runtime->assumed_obligation_ids.count(dependency) != 0) {
            obligation.trust = TrustClassification::Assumed;
            break;
          }
        }
      }
    }
  }

  void mark_summary_unusable(AnalysisContext& ctx, const std::string& reason) {
    if (ctx.summary_state == nullptr) return;
    ctx.summary_state->unusable = true;
    if (ctx.summary_state->unusable_reason.empty())
      ctx.summary_state->unusable_reason = reason;
  }

  // Refine a state with a condition assumed true. If the assumption contradicts
  // already-known facts we keep the original state rather than marking the
  // path unreachable: real execution still reaches it, and the obligation that
  // produced the contradictory assumption is reported separately.
  void assume_condition_into_state(const Expr& condition, State& state,
                                   AnalysisContext& ctx) {
    if (!state.reachable) return;
    State assumed = state;
    refine_contract_condition(condition, true, assumed, ctx);
    if (assumed.reachable) state = std::move(assumed);
  }

  // Contract conditions are compile-time specifications: evaluating them must
  // not record call-site obligations for calls the lowering never emits.
  void refine_contract_condition(const Expr& condition, bool truth, State& state,
                                 AnalysisContext& ctx) {
    AnalysisContext refine_ctx = ctx;
    refine_ctx.call_site_checks = false;
    refine_condition(condition, truth, state, refine_ctx);
  }

  void handle_scoped_invariant_declaration(const VerifyClause& clause,
                                           State& state,
                                           AnalysisContext& ctx) {
    if (!state.reachable) {
      if (ctx.record && !ctx.dry) record_vacuous_obligation(ctx, clause);
      return;
    }
    if (ctx.dry) return;
    if (ctx.summary_state != nullptr) {
      ProofOutcome outcome = prove_condition(*clause.condition, state, ctx);
      if (outcome.state != ProofState::Proven) {
        mark_summary_unusable(ctx,
                              "scoped invariant is not proven in the summary "
                              "argument state");
      } else {
        refine_contract_condition(*clause.condition, true, state, ctx);
      }
      if (ctx.scoped_frames != nullptr && !ctx.scoped_frames->empty()) {
        ScopedInvariantEntry entry;
        entry.clause = &clause;
        entry.path = ctx.path;
        entry.checked = false;
        ctx.scoped_frames->back().entries.push_back(std::move(entry));
      }
      return;
    }
    if (!ctx.record) return;
    ProofOutcome outcome = prove_condition(*clause.condition, state, ctx);
    if (ctx.scoped_frames == nullptr || ctx.scoped_frames->empty()) {
      // Defensive fallback: without an enclosing block frame the clause is
      // still a mandatory obligation at this point.
      Obligation obligation = make_obligation(ctx, clause);
      fill_obligation_from_outcome(obligation, outcome, true, &ctx);
      ctx.program->verification_for_or_create(ctx.symbol, ctx.name)
          .obligations.push_back(obligation);
      if (outcome.state != ProofState::Proven) report_failure(obligation);
      return;
    }
    ScopedInvariantEntry entry;
    entry.clause = &clause;
    entry.path = ctx.path;
    entry.checked = true;
    entry.outcome = outcome;
    ctx.scoped_frames->back().entries.push_back(std::move(entry));
    if (outcome.state == ProofState::Proven)
      refine_contract_condition(*clause.condition, true, state, ctx);
  }

  LoopInvariantRuntime* find_loop_invariant(AnalysisContext& ctx,
                                            const VerifyClause& clause) {
    if (ctx.loop_stack == nullptr || ctx.loop_stack->empty()) return nullptr;
    std::vector<LoopInvariantRuntime>* entries =
        ctx.loop_stack->back().loop_invariants;
    if (entries == nullptr) return nullptr;
    for (LoopInvariantRuntime& entry : *entries) {
      if (entry.clause == &clause) return &entry;
    }
    return nullptr;
  }

  void handle_loop_invariant_declaration(const VerifyClause& clause,
                                         State& state,
                                         AnalysisContext& ctx) {
    if (!state.reachable) {
      if (ctx.dry) return;
      // Loop-hook invariants are finalized once by the loop driver with the
      // base/preservation outcomes; only an un-hooked clause records here.
      if (find_loop_invariant(ctx, clause) != nullptr) return;
      if (ctx.record) record_vacuous_obligation(ctx, clause);
      return;
    }
    if (ctx.dry) return;
    ProofOutcome outcome = prove_condition(*clause.condition, state, ctx);
    LoopInvariantRuntime* entry = find_loop_invariant(ctx, clause);
    if (entry != nullptr) {
      if (!entry->checked) {
        entry->checked = true;
        entry->outcome = outcome;
      } else {
        entry->outcome = ProofOutcome::merge(entry->outcome, outcome);
      }
    }
    if (ctx.summary_state != nullptr) {
      if (outcome.state != ProofState::Proven) {
        mark_summary_unusable(
            ctx, "loop invariant is not proven at its declaration point");
      } else {
        refine_contract_condition(*clause.condition, true, state, ctx);
      }
      return;
    }
    if (!ctx.record) return;
    if (entry == nullptr) {
      // A loop-scope invariant outside our loop hook is still checked inline
      // so it can never be silently ignored.
      Obligation obligation = make_obligation(ctx, clause);
      fill_obligation_from_outcome(obligation, outcome, true, &ctx);
      ctx.program->verification_for_or_create(ctx.symbol, ctx.name)
          .obligations.push_back(obligation);
      if (outcome.state != ProofState::Proven) report_failure(obligation);
      return;
    }
    if (outcome.state == ProofState::Proven)
      refine_contract_condition(*clause.condition, true, state, ctx);
  }

  std::vector<const VerifyClause*> direct_loop_invariants(
      const BlockStmt& body) const {
    std::vector<const VerifyClause*> clauses;
    for (const StmtPtr& child : body.statements()) {
      if (!child || child->kind() != Stmt::Kind::Verify) continue;
      for (const VerifyClause& clause :
           static_cast<const VerifyStmt&>(*child).clauses()) {
        if (!clause.condition) continue;
        if (clause.kind == VerifyClauseKind::Invariant &&
            clause.scope == VerifyClauseScope::Loop)
          clauses.push_back(&clause);
      }
    }
    return clauses;
  }

  std::vector<LoopInvariantRuntime> make_loop_invariant_entries(
      const std::vector<const VerifyClause*>& clauses,
      AnalysisContext& ctx) const {
    std::vector<LoopInvariantRuntime> entries;
    entries.reserve(clauses.size());
    for (const VerifyClause* clause : clauses) {
      LoopInvariantRuntime entry;
      entry.clause = clause;
      entry.path = ctx.path + " > loop-invariant";
      entries.push_back(std::move(entry));
    }
    return entries;
  }

  void assume_loop_invariants(
      const std::vector<LoopInvariantRuntime>& entries, State& state,
      AnalysisContext& ctx) {
    for (const LoopInvariantRuntime& entry : entries) {
      if (entry.clause == nullptr || !entry.clause->condition) continue;
      assume_condition_into_state(*entry.clause->condition, state, ctx);
    }
  }

  void check_loop_invariants_state(
      std::vector<LoopInvariantRuntime>& entries, const State& state,
      AnalysisContext& ctx) {
    if (!state.reachable || ctx.dry) return;
    for (LoopInvariantRuntime& entry : entries) {
      if (entry.clause == nullptr || !entry.clause->condition) continue;
      ProofOutcome outcome = prove_condition(*entry.clause->condition, state, ctx);
      if (!entry.checked) {
        entry.checked = true;
        entry.outcome = outcome;
      } else {
        entry.outcome = ProofOutcome::merge(entry.outcome, outcome);
      }
    }
  }

  void finalize_loop_invariants(std::vector<LoopInvariantRuntime>& entries,
                                State* exit_state, AnalysisContext& ctx) {
    if (entries.empty() || ctx.dry) return;
    for (LoopInvariantRuntime& entry : entries) {
      if (entry.clause == nullptr || !entry.clause->condition) continue;
      if (ctx.summary_state != nullptr) {
        if (!entry.checked || entry.outcome.state != ProofState::Proven) {
          mark_summary_unusable(ctx, "loop invariant is not proven");
        } else if (exit_state != nullptr && exit_state->reachable) {
          refine_contract_condition(*entry.clause->condition, true, *exit_state,
                                    ctx);
        }
        continue;
      }
      if (!ctx.record) continue;
      if (!entry.checked) {
        AnalysisContext vacuous_ctx = ctx;
        vacuous_ctx.path = entry.path;
        record_vacuous_obligation(vacuous_ctx, *entry.clause);
        continue;
      }
      AnalysisContext entry_ctx = ctx;
      entry_ctx.path = entry.path;
      Obligation obligation = make_obligation(entry_ctx, *entry.clause);
      fill_obligation_from_outcome(obligation, entry.outcome, true, &ctx);
      ctx.program->verification_for_or_create(ctx.symbol, ctx.name)
          .obligations.push_back(obligation);
      if (entry.outcome.state == ProofState::Proven) {
        if (exit_state != nullptr && exit_state->reachable)
          refine_contract_condition(*entry.clause->condition, true, *exit_state,
                                    ctx);
      } else {
        report_failure(obligation);
      }
    }
  }

  void analyze_verify(const VerifyStmt& verify, State& state,
                      AnalysisContext& ctx) {
    for (const VerifyClause& clause : verify.clauses()) {
      if (!clause.condition) continue;
      // Deferred postconditions and object-state invariants are checked at
      // every successful return by the function driver.
      if (clause.kind == VerifyClauseKind::Ensure &&
          clause.scope == VerifyClauseScope::FunctionScope)
        continue;
      if (clause.kind == VerifyClauseKind::Invariant &&
          clause.scope == VerifyClauseScope::ObjectState)
        continue;
      if (clause.kind == VerifyClauseKind::Invariant &&
          clause.scope == VerifyClauseScope::Loop) {
        handle_loop_invariant_declaration(clause, state, ctx);
        continue;
      }
      if (clause.kind == VerifyClauseKind::Invariant &&
          clause.scope == VerifyClauseScope::ScopedBlock) {
        handle_scoped_invariant_declaration(clause, state, ctx);
        continue;
      }
      const bool top_level_precondition =
          clause.kind == VerifyClauseKind::Require &&
          clause.scope == VerifyClauseScope::FunctionScope;
      if (!state.reachable) {
        if (ctx.record && !ctx.dry) record_vacuous_obligation(ctx, clause);
        continue;
      }
      if (ctx.summary_state != nullptr && !ctx.dry) {
        ProofOutcome outcome =
            prove_clause_condition(clause, *clause.condition, state, ctx);
        if (top_level_precondition) {
          if (outcome.state == ProofState::Proven) {
            refine_contract_condition(*clause.condition, true, state, ctx);
          } else {
            mark_summary_unusable(
                ctx, "function precondition is not proven for the summary "
                     "argument ranges");
          }
        } else if (outcome.state != ProofState::Proven) {
          mark_summary_unusable(
              ctx, "obligation is not proven in the summary argument state");
        } else if (clause.kind == VerifyClauseKind::Require) {
          refine_contract_condition(*clause.condition, true, state, ctx);
        } else if (clause.kind == VerifyClauseKind::Reject) {
          refine_contract_condition(*clause.condition, false, state, ctx);
        }
        continue;
      }
      if (!ctx.record || ctx.dry) continue;
      ProofOutcome outcome =
          prove_clause_condition(clause, *clause.condition, state, ctx);
      bool assumed_precondition = false;
      if (clause.mode == VerifyMode::Static && top_level_precondition &&
          outcome.state == ProofState::Unproven) {
        assumed_precondition = true;
        const std::string detail = outcome.explanation;
        outcome.category = "assumed_precondition";
        outcome.rule = "precondition_assumed";
        outcome.explanation =
            "precondition is assumed at function entry because the analysis "
            "cannot establish it statically; every call site must discharge "
            "it (original analysis: " + detail + ")";
        outcome.guidance =
            "prove this precondition at every call site or strengthen the "
            "function's entry assumptions; NVE never counts an assumption as "
            "a proof";
      }
      if (clause.mode != VerifyMode::Static &&
          (outcome.state == ProofState::Unproven ||
           outcome.state == ProofState::Unsupported)) {
        const std::string static_category = outcome.category.empty()
                                                ? proof_state_name(outcome.state)
                                                : outcome.category;
        outcome.state = ProofState::RuntimeEnforced;
        outcome.category = runtime_failure_category(clause);
        outcome.rule = "runtime_guard";
        outcome.inferred = "static proof unavailable";
        outcome.explanation =
            "static analysis did not establish this clause (" +
            static_category +
            "); the runtime/hybrid mode emits a mandatory guard at this "
            "clause point that fails closed with NRQ3061";
        outcome.guidance =
            "the guard remains mandatory at execution; strengthen static "
            "facts or remove side-effecting policy calls to eliminate it";
      }
      Obligation obligation = make_obligation(ctx, clause);
      fill_obligation_from_outcome(obligation, outcome, true, &ctx);
      if (assumed_precondition) {
        obligation.trust = TrustClassification::Assumed;
        if (ctx.runtime != nullptr)
          ctx.runtime->assumed_obligation_ids.insert(obligation.id);
      }
      FunctionVerification& verification =
          ctx.program->verification_for_or_create(ctx.symbol, ctx.name);
      verification.obligations.push_back(obligation);
      if (outcome.state == ProofState::Proven || assumed_precondition ||
          outcome.state == ProofState::RuntimeEnforced) {
        refine_contract_condition(
            *clause.condition, clause.kind != VerifyClauseKind::Reject, state,
            ctx);
        if (top_level_precondition && ctx.old_state != nullptr) {
          AnalysisContext old_ctx = ctx;
          old_ctx.record = false;
          old_ctx.dry = true;
          old_ctx.summary_state = nullptr;
          old_ctx.old_state = nullptr;
          refine_contract_condition(*clause.condition, true, *ctx.old_state,
                                    old_ctx);
        }
        if (clause.kind == VerifyClauseKind::Require) {
          std::set<std::string> names;
          collect_expr_names(*clause.condition, names);
          for (const std::string& name : names) {
            auto found = state.vars.find(name);
            if (found != state.vars.end())
              found->second.deps.insert(obligation.id);
            // The entry snapshot is refined by the same assumed clause, so
            // old(...) results derived from it inherit the dependency too.
            if (ctx.old_state != nullptr) {
              auto old_found = ctx.old_state->vars.find(name);
              if (old_found != ctx.old_state->vars.end())
                old_found->second.deps.insert(obligation.id);
            }
          }
        }
      }
      if (outcome.state != ProofState::Proven &&
          outcome.state != ProofState::RuntimeEnforced && !assumed_precondition)
        report_failure(obligation);
    }
  }

  void check_deferred_at_return(AnalysisContext& ctx, const State& state,
                                bool has_result,
                                const EvalResult& result) {
    if (ctx.dry || ctx.runtime == nullptr) return;
    if (ctx.summary_state != nullptr) {
      for (DeferredRecord& record : ctx.runtime->deferred) {
        if (record.clause == nullptr || !record.clause->condition) continue;
        AnalysisContext clause_ctx = ctx;
        if (record.clause->kind == VerifyClauseKind::Ensure && has_result) {
          clause_ctx.result_active = true;
          clause_ctx.active_result = result;
        } else {
          clause_ctx.result_active = false;
        }
        ProofOutcome outcome =
            prove_condition(*record.clause->condition, state, clause_ctx);
        if (outcome.state != ProofState::Proven)
          mark_summary_unusable(
              ctx, "contract is not proven on every return of the summary");
      }
      return;
    }
    if (!ctx.record) return;
    for (DeferredRecord& record : ctx.runtime->deferred) {
      if (record.clause == nullptr || !record.clause->condition) continue;
      AnalysisContext clause_ctx = ctx;
      if (record.clause->kind == VerifyClauseKind::Ensure && has_result) {
        clause_ctx.result_active = true;
        clause_ctx.active_result = result;
      } else {
        clause_ctx.result_active = false;
      }
      ProofOutcome outcome =
          prove_condition(*record.clause->condition, state, clause_ctx);
      if (!record.checked) {
        record.checked = true;
        record.outcome = outcome;
      } else {
        record.outcome = ProofOutcome::merge(record.outcome, outcome);
      }
    }
  }

  void check_scoped_frames_abrupt(AnalysisContext& ctx, const State& state,
                                  std::size_t first_frame) {
    if (ctx.scoped_frames == nullptr || ctx.dry) return;
    if (state.reachable == false) return;
    for (std::size_t index = first_frame;
         index < ctx.scoped_frames->size(); ++index) {
      for (ScopedInvariantEntry& entry :
           (*ctx.scoped_frames)[index].entries) {
        if (entry.clause == nullptr || !entry.clause->condition) continue;
        if (ctx.summary_state != nullptr) {
          ProofOutcome outcome =
              prove_condition(*entry.clause->condition, state, ctx);
          if (outcome.state != ProofState::Proven)
            mark_summary_unusable(
                ctx, "scoped invariant is not proven on an abrupt exit");
          continue;
        }
        if (!ctx.record) continue;
        ProofOutcome outcome =
            prove_condition(*entry.clause->condition, state, ctx);
        if (!entry.checked) {
          entry.checked = true;
          entry.outcome = outcome;
        } else {
          entry.outcome = ProofOutcome::merge(entry.outcome, outcome);
        }
      }
    }
  }

  void finalize_scoped_frame(AnalysisContext& ctx, State& state,
                             ScopedFrame&& frame) {
    if (frame.entries.empty()) return;
    for (ScopedInvariantEntry& entry : frame.entries) {
      if (entry.clause == nullptr || !entry.clause->condition) continue;
      if (ctx.summary_state != nullptr && !ctx.dry) {
        if (!state.reachable) continue;
        ProofOutcome outcome =
            prove_condition(*entry.clause->condition, state, ctx);
        if (outcome.state != ProofState::Proven)
          mark_summary_unusable(
              ctx, "scoped invariant is not proven at block exit");
        continue;
      }
      if (!ctx.record || ctx.dry) continue;
      if (state.reachable) {
        ProofOutcome outcome =
            prove_condition(*entry.clause->condition, state, ctx);
        if (!entry.checked) {
          entry.checked = true;
          entry.outcome = outcome;
        } else {
          entry.outcome = ProofOutcome::merge(entry.outcome, outcome);
        }
      }
      if (!entry.checked) {
        AnalysisContext entry_ctx = ctx;
        entry_ctx.path = entry.path;
        record_vacuous_obligation(entry_ctx, *entry.clause);
        continue;
      }
      AnalysisContext entry_ctx = ctx;
      entry_ctx.path = entry.path;
      Obligation obligation = make_obligation(entry_ctx, *entry.clause);
      fill_obligation_from_outcome(obligation, entry.outcome, true, &ctx);
      ctx.program->verification_for_or_create(ctx.symbol, ctx.name)
          .obligations.push_back(obligation);
      if (entry.outcome.state == ProofState::Proven) {
        if (state.reachable)
          refine_contract_condition(*entry.clause->condition, true, state, ctx);
      } else {
        report_failure(obligation);
      }
    }
  }

  void finalize_deferred(FunctionAnalysisRuntime& runtime,
                         AnalysisContext& ctx) {
    for (DeferredRecord& record : runtime.deferred) {
      if (record.clause == nullptr || !record.clause->condition) continue;
      ProofOutcome outcome;
      bool reachable = record.checked;
      if (record.checked) {
        outcome = record.outcome;
      } else {
        outcome.state = ProofState::Proven;
        outcome.rule = "unreachable_path";
        outcome.inferred = "unreachable";
        outcome.explanation =
            "control flow cannot reach a successful return of this function, "
            "so the clause holds vacuously";
        outcome.guidance.clear();
      }
      if (runtime.unsupported_control_flow &&
          outcome.state != ProofState::Contradicted &&
          outcome.state != ProofState::Unsupported) {
        outcome.state = ProofState::Unsupported;
        outcome.category = "unsupported_statement";
        outcome.rule = "unsupported_context";
        outcome.inferred = "not analyzed";
        outcome.explanation =
            "a reachable control-flow construct outside the supported "
            "verification subset may bypass this clause; NVE never accepts an "
            "unverified return path";
        outcome.guidance =
            "remove the unsupported control-flow construct or keep the "
            "contract on analyzed control flow";
      }
      if (runtime.unsupported_control_flow &&
          outcome.state == ProofState::Unsupported)
        reachable = true;
      Obligation obligation = make_obligation(ctx, *record.clause);
      fill_obligation_from_outcome(obligation, outcome, reachable, &ctx);
      FunctionVerification& verification =
          ctx.program->verification_for_or_create(ctx.symbol, ctx.name);
      verification.obligations.push_back(obligation);
      if (outcome.state != ProofState::Proven) report_failure(obligation);
    }
  }

  // ---- statement analysis

  void analyze_block(const BlockStmt& block, State& state,
                     AnalysisContext& ctx) {
    State before = state;
    const bool track_scoped =
        ctx.scoped_frames != nullptr && !ctx.dry;
    if (track_scoped) ctx.scoped_frames->emplace_back();
    std::set<std::string> declared;
    for (const StmtPtr& child : block.statements()) {
      if (!child) continue;
      if (child->kind() == Stmt::Kind::VariableDeclaration) {
        declared.insert(
            static_cast<const VariableDeclarationStmt&>(*child).name());
      }
      analyze_statement(*child, state, ctx);
    }
    if (track_scoped && !ctx.scoped_frames->empty()) {
      ScopedFrame frame = std::move(ctx.scoped_frames->back());
      ctx.scoped_frames->pop_back();
      finalize_scoped_frame(ctx, state, std::move(frame));
    }
    for (const std::string& name : declared)
      restore_subtree(state, before, name);
  }

  void analyze_variable_declaration(const VariableDeclarationStmt& declaration,
                                    State& state, AnalysisContext& ctx) {
    Type var_type = declaration.has_annotation()
                        ? declaration.annotation()
                        : declaration.initializer().type();
    if (!var_type.is_valid()) var_type = declaration.initializer().type();
    const bool aggregate = var_type.is_struct() || var_type.is_array();
    const bool address_taken = ctx.address_taken != nullptr &&
                               ctx.address_taken->count(declaration.name()) != 0;
    VarState var = make_root_var(var_type, declaration.is_nullable(),
                                 address_taken);
    var.mutable_binding = declaration.binding() == BindingKind::Var;
    var.initialized = true;
    clear_subtree(state, declaration.name());
    state.vars[declaration.name()] = std::move(var);
    if (!state.reachable) return;
    if (aggregate) {
      assign_aggregate(declaration.name(), var_type, declaration.initializer(),
                       state, ctx);
      return;
    }
    EvalResult initializer = eval_expr(declaration.initializer(), state, ctx);
    note_summary_eval(ctx, initializer);
    apply_eval_to_var(state.vars[declaration.name()], initializer);
  }

  void assign_variable(VarState& var, const EvalResult& value) {
    apply_eval_to_var(var, value);
  }

  // A write through a path the engine cannot resolve precisely may modify any
  // element of the base aggregate and any local whose address was taken.
  void invalidate_indirect_write(const Expr& target, State& state) const {
    if (target.kind() == Expr::Kind::Index) {
      const auto& index = static_cast<const IndexExpr&>(target);
      PathInfo base = resolve_path(index.base(), state);
      if (base.supported && base.type.is_array())
        clear_subtree(state, base.key);
    } else if (target.kind() == Expr::Kind::MemberAccess) {
      const auto& member = static_cast<const MemberAccessExpr&>(target);
      PathInfo base = resolve_path(member.base(), state);
      if (base.supported && base.type.is_struct())
        clear_subtree(state, base.key);
    }
    invalidate_address_taken(state, "mutation_invalidated");
  }

  void write_path(const PathInfo& path, const EvalResult& value, State& state,
                  AnalysisContext& ctx) {
    if (path.type.is_struct() || path.type.is_array()) {
      clear_subtree(state, path.key);
      for (auto it = state.vars.begin(); it != state.vars.end();) {
        if (it->first != path.key && path_is_within(it->first, path.key))
          it = state.vars.erase(it);
        else
          ++it;
      }
      return;
    }
    clear_subtree(state, path.key);
    VarState& var = ensure_state_var(state, path.key, path.type);
    apply_eval_to_var(var, value);
    var.initialized = true;
    (void)ctx;
  }

  void analyze_assignment(const AssignmentStmt& assignment, State& state,
                          AnalysisContext& ctx) {
    if (!state.reachable) return;
    EvalResult value = eval_expr(assignment.value(), state, ctx);
    note_summary_eval(ctx, value);
    const Expr& target = assignment.target();
    PathInfo path = resolve_path(target, state);
    if (path.supported) {
      if (path.type.is_struct() || path.type.is_array()) {
        assign_aggregate(path.key, path.type, assignment.value(), state, ctx);
        return;
      }
      write_path(path, value, state, ctx);
      return;
    }
    invalidate_indirect_write(target, state);
  }

  void analyze_compound_assignment(const CompoundAssignmentStmt& assignment,
                                   State& state, AnalysisContext& ctx) {
    if (!state.reachable) return;
    EvalResult rhs = eval_expr(assignment.value(), state, ctx);
    note_summary_eval(ctx, rhs);
    const Expr& target = assignment.target();
    PathInfo path = resolve_path(target, state);
    if (!path.supported) {
      invalidate_indirect_write(target, state);
      return;
    }
    if (!type_is_int_like(path.type)) {
      clear_subtree(state, path.key);
      VarState& var = ensure_state_var(state, path.key, path.type);
      var.value = Value::unknown();
      var.deps.clear();
      var.unsupported = false;
      var.unsupported_category.clear();
      var.unsupported_reason.clear();
      return;
    }
    EvalResult current = eval_resolved_path(target, state);
    EvalResult result =
        apply_int_arithmetic(assignment.op(), current, rhs, path.type);
    clear_subtree(state, path.key);
    VarState& var = ensure_state_var(state, path.key, path.type);
    apply_eval_to_var(var, result);
    var.initialized = true;
  }

  void handle_increment(const UnaryExpr& unary, State& state,
                        AnalysisContext& ctx) {
    if (!state.reachable) return;
    const Expr& operand = unary.operand();
    PathInfo path = resolve_path(operand, state);
    if (!path.supported) {
      invalidate_indirect_write(operand, state);
      return;
    }
    if (!type_is_int_like(path.type)) return;
    const IntType type = int_type_for(path.type);
    EvalResult current = eval_resolved_path(operand, state);
    EvalResult one;
    one.value = Value::integer(IntRange::constant(type, 1));
    const bool increment = unary.op() == UnaryOp::PreIncrement ||
                           unary.op() == UnaryOp::PostIncrement;
    EvalResult result = apply_int_arithmetic(
        increment ? BinaryOp::Add : BinaryOp::Subtract, current, one,
        path.type);
    clear_subtree(state, path.key);
    VarState& var = ensure_state_var(state, path.key, path.type);
    apply_eval_to_var(var, result);
    var.initialized = true;
    (void)ctx;
  }

  void analyze_if(const IfStmt& branch, State& state, AnalysisContext& ctx) {
    if (ctx.summary_state != nullptr && !ctx.dry) {
      EvalResult condition_eval = eval_expr(branch.condition(), state, ctx);
      note_summary_eval(ctx, condition_eval);
    }
    State then_state = state;
    refine_condition(branch.condition(), true, then_state, ctx);
    State else_state = state;
    refine_condition(branch.condition(), false, else_state, ctx);

    AnalysisContext then_ctx = ctx;
    then_ctx.path = ctx.path + " > if-then";
    analyze_block(branch.then_branch(), then_state, then_ctx);

    AnalysisContext else_ctx = ctx;
    else_ctx.path = ctx.path + " > if-else";
    if (branch.has_else()) {
      analyze_statement(*branch.else_branch(), else_state, else_ctx);
    }
    state = merge_states(then_state, else_state);
  }

  ModifiedSet collect_modified(const BlockStmt& body, const Expr* condition,
                               const Stmt* step) {
    ModifiedSet result;
    if (condition) collect_modified_expr(*condition, result);
    if (step) collect_modified_statement(*step, result);
    for (const StmtPtr& child : body.statements())
      if (child) collect_modified_statement(*child, result);
    return result;
  }

  void collect_modified_expr(const Expr& expr, ModifiedSet& result) {
    switch (expr.kind()) {
      case Expr::Kind::Unary: {
        const auto& unary = static_cast<const UnaryExpr&>(expr);
        if (unary.op() == UnaryOp::PreIncrement ||
            unary.op() == UnaryOp::PostIncrement ||
            unary.op() == UnaryOp::PreDecrement ||
            unary.op() == UnaryOp::PostDecrement ||
            unary.op() == UnaryOp::Dereference) {
          collect_root_lvalue_name(unary.operand(), result.names);
        }
        collect_modified_expr(unary.operand(), result);
        return;
      }
      case Expr::Kind::Binary: {
        const auto& binary = static_cast<const BinaryExpr&>(expr);
        collect_modified_expr(binary.lhs(), result);
        collect_modified_expr(binary.rhs(), result);
        return;
      }
      case Expr::Kind::Call: {
        result.has_call = true;
        const auto& call = static_cast<const CallExpr&>(expr);
        if (call.receiver()) collect_modified_expr(*call.receiver(), result);
        if (call.callee_expr()) collect_modified_expr(*call.callee_expr(), result);
        for (const ExprPtr& argument : call.arguments())
          if (argument) collect_modified_expr(*argument, result);
        return;
      }
      case Expr::Kind::Conditional: {
        const auto& conditional = static_cast<const ConditionalExpr&>(expr);
        collect_modified_expr(conditional.condition(), result);
        collect_modified_expr(conditional.then_value(), result);
        collect_modified_expr(conditional.else_value(), result);
        return;
      }
      case Expr::Kind::Cast:
        collect_modified_expr(static_cast<const CastExpr&>(expr).operand(),
                              result);
        return;
      case Expr::Kind::MemberAccess:
        collect_modified_expr(static_cast<const MemberAccessExpr&>(expr).base(),
                              result);
        return;
      case Expr::Kind::Index: {
        const auto& index = static_cast<const IndexExpr&>(expr);
        collect_modified_expr(index.base(), result);
        collect_modified_expr(index.index(), result);
        return;
      }
      default:
        return;
    }
  }

  void collect_modified_statement(const Stmt& stmt, ModifiedSet& result) {
    switch (stmt.kind()) {
      case Stmt::Kind::Block:
        for (const StmtPtr& child :
             static_cast<const BlockStmt&>(stmt).statements())
          if (child) collect_modified_statement(*child, result);
        return;
      case Stmt::Kind::Seal:
        return;
      case Stmt::Kind::VariableDeclaration:
        result.names.insert(
            static_cast<const VariableDeclarationStmt&>(stmt).name());
        collect_modified_expr(
            static_cast<const VariableDeclarationStmt&>(stmt).initializer(),
            result);
        return;
      case Stmt::Kind::Assignment: {
        const auto& assignment = static_cast<const AssignmentStmt&>(stmt);
        collect_root_lvalue_name(assignment.target(), result.names);
        collect_modified_expr(assignment.value(), result);
        return;
      }
      case Stmt::Kind::CompoundAssignment: {
        const auto& assignment =
            static_cast<const CompoundAssignmentStmt&>(stmt);
        collect_root_lvalue_name(assignment.target(), result.names);
        collect_modified_expr(assignment.value(), result);
        return;
      }
      case Stmt::Kind::If: {
        const auto& branch = static_cast<const IfStmt&>(stmt);
        collect_modified_expr(branch.condition(), result);
        for (const StmtPtr& child : branch.then_branch().statements())
          if (child) collect_modified_statement(*child, result);
        if (branch.has_else())
          collect_modified_statement(*branch.else_branch(), result);
        return;
      }
      case Stmt::Kind::While: {
        const auto& loop = static_cast<const WhileStmt&>(stmt);
        collect_modified_expr(loop.condition(), result);
        for (const StmtPtr& child : loop.body().statements())
          if (child) collect_modified_statement(*child, result);
        return;
      }
      case Stmt::Kind::For: {
        const auto& loop = static_cast<const ForStmt&>(stmt);
        if (loop.has_initializer())
          collect_modified_statement(*loop.initializer(), result);
        if (loop.has_condition()) collect_modified_expr(*loop.condition(), result);
        if (loop.has_step()) collect_modified_statement(*loop.step(), result);
        for (const StmtPtr& child : loop.body().statements())
          if (child) collect_modified_statement(*child, result);
        return;
      }
      case Stmt::Kind::DoWhile: {
        const auto& loop = static_cast<const DoWhileStmt&>(stmt);
        collect_modified_expr(loop.condition(), result);
        for (const StmtPtr& child : loop.body().statements())
          if (child) collect_modified_statement(*child, result);
        return;
      }
      case Stmt::Kind::Expression: {
        const auto& expr_stmt = static_cast<const ExprStmt&>(stmt);
        const Expr& expr = expr_stmt.expr();
        if (expr.kind() == Expr::Kind::Call) {
          result.has_call = true;
        }
        collect_modified_expr(expr, result);
        return;
      }
      case Stmt::Kind::Return: {
        const auto& ret = static_cast<const ReturnStmt&>(stmt);
        if (ret.has_value()) collect_modified_expr(*ret.value(), result);
        return;
      }
      case Stmt::Kind::Verify:
        for (const VerifyClause& clause :
             static_cast<const VerifyStmt&>(stmt).clauses())
          if (clause.condition) collect_modified_expr(*clause.condition, result);
        return;
      case Stmt::Kind::ForIn:
      case Stmt::Kind::Switch:
      case Stmt::Kind::Match:
      case Stmt::Kind::Goto:
      case Stmt::Kind::Label:
      case Stmt::Kind::TaskScope:
      case Stmt::Kind::StreamFor:
      case Stmt::Kind::Timeout:
      case Stmt::Kind::Destructuring:
        result.unknown_effect = true;
        return;
      case Stmt::Kind::DeferredCleanup:
        result.has_call = true;
        return;
      default:
        return;
    }
  }

  State widen_for_loop(const State& pre, const ModifiedSet& modified) const {
    State widened = pre;
    for (auto& entry : widened.vars) {
      const bool assigned = modified.names.count(entry.first) != 0;
      const bool call_alias =
          modified.has_call && entry.second.address_taken;
      if (modified.unknown_effect || assigned || call_alias) {
        set_var_unknown(entry.second,
                        "loop iteration may change this value", "loop_widening");
      }
    }
    return widened;
  }

  void analyze_while(const WhileStmt& loop, State& state,
                     AnalysisContext& ctx) {
    std::vector<const VerifyClause*> invariant_clauses;
    if (!ctx.dry && ctx.runtime != nullptr &&
        ctx.runtime->contracts.has_loop_invariants)
      invariant_clauses = direct_loop_invariants(loop.body());
    std::vector<LoopInvariantRuntime> loop_invariants =
        make_loop_invariant_entries(invariant_clauses, ctx);
    if (!state.reachable) {
      State unreachable = state;
      AnalysisContext inner = ctx;
      inner.path = ctx.path + " > while-body";
      std::vector<LoopTarget> local_loops;
      inner.loop_stack = &local_loops;
      analyze_block(loop.body(), unreachable, inner);
      state = unreachable;
      return;
    }
    const State pre = state;
    check_loop_invariants_state(loop_invariants, pre, ctx);
    ModifiedSet modified = collect_modified(loop.body(), &loop.condition(), nullptr);

    State header = pre;
    bool converged = false;
    constexpr int kMaxIterations = 10;
    const std::size_t frame_base =
        ctx.scoped_frames != nullptr ? ctx.scoped_frames->size() : 0;
    for (int iteration = 0; iteration < kMaxIterations; ++iteration) {
      State body_in = header;
      refine_condition(loop.condition(), true, body_in, ctx);
      assume_loop_invariants(loop_invariants, body_in, ctx);
      std::vector<LoopTarget> dry_loops;
      AnalysisContext dry = ctx;
      dry.record = false;
      dry.dry = true;
      dry.summary_state = nullptr;
      dry.path = ctx.path + " > while-body";
      dry.loop_stack = &dry_loops;
      dry_loops.emplace_back();
      dry_loops.back().scoped_frame_base = frame_base;
      State body_state = body_in;
      analyze_block(loop.body(), body_state, dry);
      State back = body_state;
      for (const State& continued : dry_loops.back().continues)
        back = merge_states(back, continued);
      State joined = merge_states(pre, back);
      if (same_state_shape(header, joined)) {
        header = joined;
        converged = true;
        break;
      }
      header = joined;
    }
    if (!converged) header = widen_for_loop(pre, modified);

    State body_in = header;
    refine_condition(loop.condition(), true, body_in, ctx);
    assume_loop_invariants(loop_invariants, body_in, ctx);
    AnalysisContext pass2 = ctx;
    pass2.path = ctx.path + " > while-body";
    std::vector<LoopTarget> pass2_loops;
    pass2.loop_stack = &pass2_loops;
    pass2_loops.emplace_back();
    pass2_loops.back().scoped_frame_base = frame_base;
    pass2_loops.back().loop_invariants =
        loop_invariants.empty() ? nullptr : &loop_invariants;
    State body_state = body_in;
    analyze_block(loop.body(), body_state, pass2);
    LoopTarget& target = pass2_loops.back();
    State back = body_state;
    for (const State& continued : target.continues)
      back = merge_states(back, continued);
    check_loop_invariants_state(loop_invariants, back, ctx);
    for (const State& broken : target.breaks)
      check_loop_invariants_state(loop_invariants, broken, ctx);
    State exit = header;
    refine_condition(loop.condition(), false, exit, ctx);
    State result = exit;
    for (const State& broken : target.breaks)
      result = merge_states(result, broken);
    state = result;
    finalize_loop_invariants(loop_invariants, &state, ctx);
  }

  void analyze_do_while(const DoWhileStmt& loop, State& state,
                        AnalysisContext& ctx) {
    std::vector<const VerifyClause*> invariant_clauses;
    if (!ctx.dry && ctx.runtime != nullptr &&
        ctx.runtime->contracts.has_loop_invariants)
      invariant_clauses = direct_loop_invariants(loop.body());
    std::vector<LoopInvariantRuntime> loop_invariants =
        make_loop_invariant_entries(invariant_clauses, ctx);
    if (!state.reachable) {
      State unreachable = state;
      AnalysisContext inner = ctx;
      inner.path = ctx.path + " > do-body";
      std::vector<LoopTarget> local_loops;
      inner.loop_stack = &local_loops;
      analyze_block(loop.body(), unreachable, inner);
      state = unreachable;
      return;
    }
    const State pre = state;
    check_loop_invariants_state(loop_invariants, pre, ctx);
    ModifiedSet modified = collect_modified(loop.body(), &loop.condition(), nullptr);
    const std::size_t frame_base =
        ctx.scoped_frames != nullptr ? ctx.scoped_frames->size() : 0;
    State header = pre;
    bool converged = false;
    constexpr int kMaxIterations = 10;
    for (int iteration = 0; iteration < kMaxIterations; ++iteration) {
      State body_state = header;
      assume_loop_invariants(loop_invariants, body_state, ctx);
      std::vector<LoopTarget> dry_loops;
      AnalysisContext dry = ctx;
      dry.record = false;
      dry.dry = true;
      dry.summary_state = nullptr;
      dry.path = ctx.path + " > do-body";
      dry.loop_stack = &dry_loops;
      dry_loops.emplace_back();
      dry_loops.back().scoped_frame_base = frame_base;
      analyze_block(loop.body(), body_state, dry);
      State arrived = body_state;
      for (const State& continued : dry_loops.back().continues)
        arrived = merge_states(arrived, continued);
      refine_condition(loop.condition(), true, arrived, ctx);
      State joined = merge_states(pre, arrived);
      if (same_state_shape(header, joined)) {
        header = joined;
        converged = true;
        break;
      }
      header = joined;
    }
    if (!converged) header = widen_for_loop(pre, modified);

    AnalysisContext pass2 = ctx;
    pass2.path = ctx.path + " > do-body";
    std::vector<LoopTarget> pass2_loops;
    pass2.loop_stack = &pass2_loops;
    pass2_loops.emplace_back();
    pass2_loops.back().scoped_frame_base = frame_base;
    pass2_loops.back().loop_invariants =
        loop_invariants.empty() ? nullptr : &loop_invariants;
    State body_state = header;
    assume_loop_invariants(loop_invariants, body_state, ctx);
    analyze_block(loop.body(), body_state, pass2);
    LoopTarget& target = pass2_loops.back();
    State arrived = body_state;
    for (const State& continued : target.continues)
      arrived = merge_states(arrived, continued);
    refine_condition(loop.condition(), true, arrived, ctx);
    check_loop_invariants_state(loop_invariants, arrived, ctx);
    for (const State& broken : target.breaks)
      check_loop_invariants_state(loop_invariants, broken, ctx);
    State exit = arrived;
    refine_condition(loop.condition(), false, exit, ctx);
    State result = exit;
    for (const State& broken : target.breaks)
      result = merge_states(result, broken);
    state = result;
    finalize_loop_invariants(loop_invariants, &state, ctx);
  }

  void analyze_for(const ForStmt& loop, State& state, AnalysisContext& ctx) {
    State before_init = state;
    std::string initializer_name;
    if (loop.has_initializer()) {
      if (loop.initializer()->kind() == Stmt::Kind::VariableDeclaration) {
        initializer_name =
            static_cast<const VariableDeclarationStmt&>(*loop.initializer())
                .name();
      }
      analyze_statement(*loop.initializer(), state, ctx);
    }
    std::vector<const VerifyClause*> invariant_clauses;
    if (!ctx.dry && ctx.runtime != nullptr &&
        ctx.runtime->contracts.has_loop_invariants)
      invariant_clauses = direct_loop_invariants(loop.body());
    std::vector<LoopInvariantRuntime> loop_invariants =
        make_loop_invariant_entries(invariant_clauses, ctx);
    if (!state.reachable) {
      State unreachable = state;
      AnalysisContext inner = ctx;
      inner.path = ctx.path + " > for-body";
      std::vector<LoopTarget> local_loops;
      inner.loop_stack = &local_loops;
      analyze_block(loop.body(), unreachable, inner);
      state = unreachable;
      if (!initializer_name.empty()) {
        const auto saved = before_init.vars.find(initializer_name);
        if (saved == before_init.vars.end())
          state.vars.erase(initializer_name);
        else
          state.vars[initializer_name] = saved->second;
      }
      return;
    }
    const State pre = state;
    check_loop_invariants_state(loop_invariants, pre, ctx);
    ModifiedSet modified = collect_modified(
        loop.body(), loop.has_condition() ? loop.condition() : nullptr,
        loop.has_step() ? loop.step() : nullptr);
    auto condition_holds = [&](bool truth, State& target,
                               AnalysisContext& c) {
      if (loop.has_condition()) {
        refine_condition(*loop.condition(), truth, target, c);
      } else if (!truth) {
        target.reachable = false;
      }
    };
    const std::size_t frame_base =
        ctx.scoped_frames != nullptr ? ctx.scoped_frames->size() : 0;

    State header = pre;
    bool converged = false;
    constexpr int kMaxIterations = 10;
    for (int iteration = 0; iteration < kMaxIterations; ++iteration) {
      State body_in = header;
      condition_holds(true, body_in, ctx);
      assume_loop_invariants(loop_invariants, body_in, ctx);
      std::vector<LoopTarget> dry_loops;
      AnalysisContext dry = ctx;
      dry.record = false;
      dry.dry = true;
      dry.summary_state = nullptr;
      dry.path = ctx.path + " > for-body";
      dry.loop_stack = &dry_loops;
      dry_loops.emplace_back();
      dry_loops.back().scoped_frame_base = frame_base;
      State body_state = body_in;
      analyze_block(loop.body(), body_state, dry);
      State after_body = body_state;
      for (const State& continued : dry_loops.back().continues)
        after_body = merge_states(after_body, continued);
      if (loop.has_step()) analyze_statement(*loop.step(), after_body, dry);
      State joined = merge_states(pre, after_body);
      if (same_state_shape(header, joined)) {
        header = joined;
        converged = true;
        break;
      }
      header = joined;
    }
    if (!converged) header = widen_for_loop(pre, modified);

    State body_in = header;
    condition_holds(true, body_in, ctx);
    assume_loop_invariants(loop_invariants, body_in, ctx);
    AnalysisContext pass2 = ctx;
    pass2.path = ctx.path + " > for-body";
    std::vector<LoopTarget> pass2_loops;
    pass2.loop_stack = &pass2_loops;
    pass2_loops.emplace_back();
    pass2_loops.back().scoped_frame_base = frame_base;
    pass2_loops.back().loop_invariants =
        loop_invariants.empty() ? nullptr : &loop_invariants;
    State body_state = body_in;
    analyze_block(loop.body(), body_state, pass2);
    LoopTarget& target = pass2_loops.back();
    State after_body = body_state;
    for (const State& continued : target.continues)
      after_body = merge_states(after_body, continued);
    if (loop.has_step()) {
      AnalysisContext step_ctx = ctx;
      step_ctx.path = ctx.path + " > for-step";
      analyze_statement(*loop.step(), after_body, step_ctx);
    }
    check_loop_invariants_state(loop_invariants, after_body, ctx);
    for (const State& broken : target.breaks)
      check_loop_invariants_state(loop_invariants, broken, ctx);
    State exit = header;
    condition_holds(false, exit, ctx);
    State result = exit;
    for (const State& broken : target.breaks)
      result = merge_states(result, broken);
    state = result;
    finalize_loop_invariants(loop_invariants, &state, ctx);
    if (!initializer_name.empty()) {
      const auto saved = before_init.vars.find(initializer_name);
      if (saved == before_init.vars.end())
        state.vars.erase(initializer_name);
      else
        state.vars[initializer_name] = saved->second;
    }
  }

  void record_nested_obligations(const Stmt& statement, AnalysisContext& ctx,
                                 bool reachable) {
    if (statement.kind() == Stmt::Kind::Verify) {
      const auto& verify = static_cast<const VerifyStmt&>(statement);
      for (const VerifyClause& clause : verify.clauses()) {
        if (!clause.condition) continue;
        if (reachable)
          record_unsupported_obligation(ctx, clause,
                                        ctx.path.empty() ? "unsupported"
                                                         : "unsupported");
        else
          record_vacuous_obligation(ctx, clause);
      }
      return;
    }
    switch (statement.kind()) {
      case Stmt::Kind::Block:
        for (const StmtPtr& child :
             static_cast<const BlockStmt&>(statement).statements())
          if (child) record_nested_obligations(*child, ctx, reachable);
        return;
      case Stmt::Kind::If: {
        const auto& branch = static_cast<const IfStmt&>(statement);
        record_nested_obligations(branch.then_branch(), ctx, reachable);
        if (branch.has_else())
          record_nested_obligations(*branch.else_branch(), ctx, reachable);
        return;
      }
      case Stmt::Kind::While:
        record_nested_obligations(
            static_cast<const WhileStmt&>(statement).body(), ctx, reachable);
        return;
      case Stmt::Kind::For: {
        const auto& loop = static_cast<const ForStmt&>(statement);
        if (loop.has_initializer())
          record_nested_obligations(*loop.initializer(), ctx, reachable);
        if (loop.has_step()) record_nested_obligations(*loop.step(), ctx, reachable);
        record_nested_obligations(loop.body(), ctx, reachable);
        return;
      }
      case Stmt::Kind::ForIn:
        record_nested_obligations(
            static_cast<const ForInStmt&>(statement).body(), ctx, reachable);
        return;
      case Stmt::Kind::Switch: {
        for (const SwitchCase& arm :
             static_cast<const SwitchStmt&>(statement).cases())
          if (arm.body) record_nested_obligations(*arm.body, ctx, reachable);
        return;
      }
      case Stmt::Kind::Match: {
        for (const MatchStmtArm& arm :
             static_cast<const MatchStmt&>(statement).arms())
          if (arm.body) record_nested_obligations(*arm.body, ctx, reachable);
        return;
      }
      case Stmt::Kind::DoWhile:
        record_nested_obligations(
            static_cast<const DoWhileStmt&>(statement).body(), ctx, reachable);
        return;
      case Stmt::Kind::Label: {
        const auto& label = static_cast<const LabelStmt&>(statement);
        if (label.body()) record_nested_obligations(*label.body(), ctx, reachable);
        return;
      }
      case Stmt::Kind::TaskScope:
        record_nested_obligations(
            static_cast<const TaskScopeStmt&>(statement).body(), ctx, reachable);
        return;
      case Stmt::Kind::StreamFor:
        record_nested_obligations(
            static_cast<const StreamForStmt&>(statement).body(), ctx, reachable);
        return;
      case Stmt::Kind::Timeout:
        record_nested_obligations(
            static_cast<const TimeoutStmt&>(statement).body(), ctx, reachable);
        return;
      default:
        return;
    }
  }

  std::string statement_kind_name(const Stmt& statement) const {
    switch (statement.kind()) {
      case Stmt::Kind::Destructuring: return "destructuring";
      case Stmt::Kind::ForIn: return "for-in";
      case Stmt::Kind::Switch: return "switch";
      case Stmt::Kind::Match: return "match";
      case Stmt::Kind::Goto: return "goto";
      case Stmt::Kind::Label: return "label";
      case Stmt::Kind::TaskScope: return "task_scope";
      case Stmt::Kind::StreamFor: return "await for";
      case Stmt::Kind::Timeout: return "with_timeout";
      case Stmt::Kind::Resolve: return "resolve";
      case Stmt::Kind::Fallback: return "fallback";
      case Stmt::Kind::DeferredCleanup: return "defer";
      default: return "unsupported";
    }
  }

  void analyze_unsupported_statement(const Stmt& statement, State& state,
                                     AnalysisContext& ctx) {
    const std::string kind = statement_kind_name(statement);
    if (ctx.summary_state != nullptr && !ctx.dry) {
      ctx.summary_state->unusable = true;
      if (ctx.summary_state->unusable_reason.empty())
        ctx.summary_state->unusable_reason =
            "function uses unsupported statement '" + kind + "'";
      return;
    }
    if (!ctx.record) {
      // Dry runs of enclosing supported loops only need conservative state.
      if (state.reachable)
        invalidate_all_values(state, "unsupported_statement");
      return;
    }
    if (!ctx.dry && state.reachable && ctx.runtime != nullptr)
      ctx.runtime->unsupported_control_flow = true;
    record_nested_obligations(statement, ctx, state.reachable);
    if (state.reachable) invalidate_all_values(state, "unsupported_statement");
  }

  void analyze_expression_statement(const ExprStmt& statement, State& state,
                                    AnalysisContext& ctx) {
    if (!state.reachable) return;
    const Expr& expr = statement.expr();
    if (expr.kind() == Expr::Kind::Unary) {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      if (unary.op() == UnaryOp::PreIncrement ||
          unary.op() == UnaryOp::PostIncrement ||
          unary.op() == UnaryOp::PreDecrement ||
          unary.op() == UnaryOp::PostDecrement) {
        handle_increment(unary, state, ctx);
        return;
      }
    }
    if (expr.kind() == Expr::Kind::Call) {
      const auto& call = static_cast<const CallExpr&>(expr);
      const std::string& callee = call.callee();
      if (call.receiver() == nullptr && call.callee_expr() == nullptr) {
        if (callee == "panic" || callee == "unreachable") {
          if (ctx.summary_state != nullptr && !ctx.dry) {
            ctx.summary_state->unusable = true;
            if (ctx.summary_state->unusable_reason.empty())
              ctx.summary_state->unusable_reason =
                  "function calls '" + callee + "'";
          }
          state.reachable = false;
          return;
        }
        if (ctx.summary_state != nullptr && !ctx.dry &&
            (callee == "print" || callee == "println" || callee == "eprint")) {
          ctx.summary_state->unusable = true;
          if (ctx.summary_state->unusable_reason.empty())
            ctx.summary_state->unusable_reason =
                "function performs I/O through '" + callee + "'";
          return;
        }
        if (callee == "print" || callee == "println" || callee == "eprint")
          return;
      }
      EvalResult evaluated = eval_expr(call, state, ctx);
      note_summary_eval(ctx, evaluated);
      if (ctx.summary_state != nullptr && !ctx.dry) return;
      if (evaluated.unsupported)
        invalidate_address_taken(state, "unverified_call");
      return;
    }
    if (ctx.summary_state != nullptr && !ctx.dry) {
      EvalResult evaluated = eval_expr(expr, state, ctx);
      note_summary_eval(ctx, evaluated);
      if (evaluated.unsupported && ctx.summary_state->unusable_reason.empty()) {
        ctx.summary_state->unusable = true;
        ctx.summary_state->unusable_reason =
            "function uses an expression outside the verified pure subset";
      }
      return;
    }
    // Any other expression statement can mutate through calls or memory.
    bool has_call = false;
    {
      ModifiedSet modified;
      collect_modified_expr(expr, modified);
      has_call = modified.has_call;
    }
    if (has_call)
      invalidate_address_taken(state, "unverified_call");
  }

  void analyze_statement(const Stmt& statement, State& state,
                         AnalysisContext& ctx) {
    switch (statement.kind()) {
      case Stmt::Kind::Block:
        analyze_block(static_cast<const BlockStmt&>(statement), state, ctx);
        return;
      case Stmt::Kind::Verify:
        if (ctx.record ||
            (ctx.summary_state != nullptr && !ctx.dry))
          analyze_verify(static_cast<const VerifyStmt&>(statement), state, ctx);
        return;
      case Stmt::Kind::VariableDeclaration:
        analyze_variable_declaration(
            static_cast<const VariableDeclarationStmt&>(statement), state, ctx);
        return;
      case Stmt::Kind::Seal: {
        const auto found = state.vars.find(
            static_cast<const SealStmt&>(statement).name());
        if (found != state.vars.end()) found->second.mutable_binding = false;
        return;
      }
      case Stmt::Kind::Assignment:
        analyze_assignment(static_cast<const AssignmentStmt&>(statement), state,
                           ctx);
        return;
      case Stmt::Kind::CompoundAssignment:
        analyze_compound_assignment(
            static_cast<const CompoundAssignmentStmt&>(statement), state, ctx);
        return;
      case Stmt::Kind::If:
        analyze_if(static_cast<const IfStmt&>(statement), state, ctx);
        return;
      case Stmt::Kind::While:
        analyze_while(static_cast<const WhileStmt&>(statement), state, ctx);
        return;
      case Stmt::Kind::DoWhile:
        analyze_do_while(static_cast<const DoWhileStmt&>(statement), state, ctx);
        return;
      case Stmt::Kind::For:
        analyze_for(static_cast<const ForStmt&>(statement), state, ctx);
        return;
      case Stmt::Kind::Break: {
        if (!state.reachable) return;
        if (ctx.loop_stack != nullptr && !ctx.loop_stack->empty()) {
          check_scoped_frames_abrupt(ctx, state,
                                     ctx.loop_stack->back().scoped_frame_base);
          ctx.loop_stack->back().breaks.push_back(state);
        }
        state.reachable = false;
        return;
      }
      case Stmt::Kind::Continue: {
        if (!state.reachable) return;
        if (ctx.loop_stack != nullptr && !ctx.loop_stack->empty()) {
          check_scoped_frames_abrupt(ctx, state,
                                     ctx.loop_stack->back().scoped_frame_base);
          ctx.loop_stack->back().continues.push_back(state);
        }
        state.reachable = false;
        return;
      }
      case Stmt::Kind::Return: {
        if (!state.reachable) return;
        const auto& ret = static_cast<const ReturnStmt&>(statement);
        const bool has_value = ret.has_value();
        EvalResult result;
        if (has_value) result = eval_expr(*ret.value(), state, ctx);
        if (ctx.summary_state != nullptr && !ctx.dry) {
          if (has_value) {
            if (result.unsupported) {
              note_summary_eval(ctx, result);
              ctx.summary_state->unusable = true;
            } else {
              ctx.summary_state->returns.push_back(result);
            }
          }
        }
        if (ctx.scoped_frames != nullptr && !ctx.dry)
          check_scoped_frames_abrupt(ctx, state, 0);
        check_deferred_at_return(ctx, state, has_value, result);
        state.reachable = false;
        return;
      }
      case Stmt::Kind::Expression:
        analyze_expression_statement(static_cast<const ExprStmt&>(statement),
                                     state, ctx);
        return;
      case Stmt::Kind::DeferredCleanup: {
        if (ctx.summary_state != nullptr && !ctx.dry) {
          ctx.summary_state->unusable = true;
          if (ctx.summary_state->unusable_reason.empty())
            ctx.summary_state->unusable_reason =
                "function uses a deferred cleanup call";
        } else if (state.reachable) {
          invalidate_address_taken(state, "unverified_call");
        }
        return;
      }
      default:
        analyze_unsupported_statement(statement, state, ctx);
        return;
    }
  }

  // ---- driver

  void analyze_function(const FunctionDecl& function, const std::string& symbol,
                        Program& program) {
    if (!function.has_body()) return;
    if (function.is_generic()) return;
    State state;
    std::set<std::string> taken;
    collect_address_taken(function.body(), taken);
    for (const Parameter& parameter : function.parameters()) {
      VarState var;
      var.type = parameter.type;
      var.initialized = true;
      var.mutable_binding = true;
      var.nullable_pointer = false;
      var.address_taken = taken.count(parameter.name) != 0;
      if (type_is_int_like(var.type))
        var.value = Value::integer_top(int_type_for(var.type));
      else if (var.type.is_bool())
        var.value = Value::bool_unknown();
      else if (var.type.is_pointer())
        var.value = Value::pointer(true, false);
      else
        var.value = Value::unknown();
      state.vars.emplace(parameter.name, std::move(var));
    }

    // One linear pre-scan assigns stable ids for all clauses. Ordinary
    // functions with no clauses skip every contract structure below.
    FunctionAnalysisRuntime runtime;
    collect_contracts_in_statement(function.body(), runtime.contracts);
    const bool has_clauses = !runtime.contracts.ids.empty();
    if (!runtime.contracts.postconditions.empty() ||
        !runtime.contracts.object_invariants.empty()) {
      runtime.deferred.reserve(runtime.contracts.postconditions.size() +
                               runtime.contracts.object_invariants.size());
      for (const VerifyClause* clause : runtime.contracts.postconditions) {
        DeferredRecord record;
        record.clause = clause;
        runtime.deferred.push_back(record);
      }
      for (const VerifyClause* clause : runtime.contracts.object_invariants) {
        DeferredRecord record;
        record.clause = clause;
        runtime.deferred.push_back(record);
      }
      std::sort(runtime.deferred.begin(), runtime.deferred.end(),
                [&](const DeferredRecord& a, const DeferredRecord& b) {
                  return runtime.contracts.ids.at(a.clause) <
                         runtime.contracts.ids.at(b.clause);
                });
    }
    if (has_clauses) {
      FunctionVerification& record =
          program.verification_for_or_create(symbol, function.name());
      record.next_obligation_id = runtime.contracts.next_clause_id;
    }

    std::vector<ScopedFrame> frames;
    State old_state;
    const bool old_needed = !runtime.deferred.empty();
    if (old_needed) old_state = state;

    SummaryState summary_state;
    // The top-level pass records obligations; it is not a summary analysis.
    std::vector<LoopTarget> loops;
    AnalysisContext ctx;
    ctx.impl = this;
    ctx.program = &program;
    ctx.function = &function;
    ctx.symbol = symbol;
    ctx.name = function.name();
    ctx.path = "entry";
    ctx.record = true;
    ctx.dry = false;
    ctx.summary_state = nullptr;
    ctx.loop_stack = &loops;
    ctx.address_taken = &taken;
    ctx.runtime = &runtime;
    ctx.scoped_frames = has_clauses ? &frames : nullptr;
    ctx.old_state = old_needed ? &old_state : nullptr;

    // Object-state invariants are the method's entry assumption; the final
    // deferred check proves that every successful return preserves them.
    for (const VerifyClause* clause : runtime.contracts.object_invariants) {
      if (clause == nullptr || !clause->condition) continue;
      assume_condition_into_state(*clause->condition, state, ctx);
      if (old_needed) {
        AnalysisContext old_ctx = ctx;
        old_ctx.record = false;
        old_ctx.dry = true;
        old_ctx.summary_state = nullptr;
        old_ctx.old_state = &old_state;
        assume_condition_into_state(*clause->condition, old_state, old_ctx);
      }
    }

    analyze_block(function.body(), state, ctx);
    if (state.reachable) {
      // A void function can complete without an explicit `return`.
      check_deferred_at_return(ctx, state, false, EvalResult{});
      state.reachable = false;
    }
    finalize_deferred(runtime, ctx);

    FunctionVerification& record =
        program.verification_for_or_create(symbol, function.name());
    std::sort(record.obligations.begin(), record.obligations.end(),
              [](const Obligation& a, const Obligation& b) {
                return a.id < b.id;
              });
    (void)summary_state;
  }
};

StaticVerifier::StaticVerifier(
    DiagnosticEngine& diagnostics,
    std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
    std::unordered_map<const FunctionDecl*, std::string> declaration_symbols)
    : impl_(std::make_unique<Impl>(diagnostics, std::move(symbol_declarations),
                                   std::move(declaration_symbols))) {}

StaticVerifier::~StaticVerifier() = default;

VerificationSummary StaticVerifier::run(std::vector<Program*> programs) {
  for (Program* program : programs) {
    if (program == nullptr) continue;
    program->verifications().clear();
    for (const std::unique_ptr<FunctionDecl>& function : program->functions()) {
      if (!function) continue;
      if (!function->has_body()) continue;
      if (function->is_generic()) continue;
      const std::string symbol = impl_->symbol_for_declaration(*function);
      FunctionVerification& record =
          program->verification_for_or_create(symbol, function->name());
      record.next_obligation_id = 1;
    }
    for (const std::unique_ptr<FunctionDecl>& function : program->functions()) {
      if (!function) continue;
      if (!function->has_body()) continue;
      if (function->is_generic()) continue;
      const std::string symbol = impl_->symbol_for_declaration(*function);
      Program* target = program;
      impl_->analyze_function(*function, symbol, *target);
    }
    // Drop empty records: a function without verify clauses has no obligations
    // and must not appear in the manifest.
    auto& records = program->verifications();
    records.erase(std::remove_if(records.begin(), records.end(),
                                 [](const FunctionVerification& entry) {
                                   return entry.obligations.empty();
                                 }),
                  records.end());
    // Every record the engine produces must satisfy the same structural and
    // classification invariants the TIR verifier checks later. Report a
    // violation immediately (fail closed) instead of carrying a malformed
    // record into lowering.
    std::vector<VerificationInvariantViolation> violations;
    validate_verification_records(records, violations);
    for (const VerificationInvariantViolation& violation : violations) {
      impl_->diagnostics.error(
          diag::kVerificationInvariantViolation, SourceLocation{},
          "NVE verification invariant violation in '" +
              (violation.function_symbol.empty()
                   ? std::string("<unknown>")
                   : violation.function_symbol) +
              "' (" + invariant_field_name(violation.field) + "): " +
              violation.message);
    }
  }
  VerificationSummary summary;
  for (Program* program : programs) {
    if (program == nullptr) continue;
    const VerificationSummary part =
        summarize_verifications(program->verifications());
    summary.total += part.total;
    summary.proven += part.proven;
    summary.contradicted += part.contradicted;
    summary.unproven += part.unproven;
    summary.unsupported += part.unsupported;
    summary.runtime_enforced += part.runtime_enforced;
  }
  return summary;
}

void StaticVerifier::invalidate_summary(const std::string& function_symbol) {
  bool changed = true;
  while (changed) {
    changed = false;
    for (auto it = impl_->summary_cache.begin();
         it != impl_->summary_cache.end();) {
      bool remove = it->second.symbol == function_symbol;
      if (!remove) {
        for (const auto& dependency : it->second.dependencies) {
          if (dependency.first == function_symbol) {
            remove = true;
            break;
          }
        }
      }
      if (remove) {
        it = impl_->summary_cache.erase(it);
        ++impl_->invalidations;
        changed = true;
      } else {
        ++it;
      }
    }
  }
}

std::size_t StaticVerifier::summary_cache_hits() const {
  return impl_->cache_hits;
}

std::size_t StaticVerifier::summary_cache_misses() const {
  return impl_->cache_misses;
}

std::size_t StaticVerifier::summaries_computed() const {
  return impl_->summaries_computed;
}

std::size_t StaticVerifier::summary_invalidations() const {
  return impl_->invalidations;
}

}  // namespace nve

}  // namespace nirq
