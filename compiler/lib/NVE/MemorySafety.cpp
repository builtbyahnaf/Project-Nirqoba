#include "nirqoba/NVE/MemorySafety.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "nirqoba/Common/Type.h"
#include "nirqoba/NVE/VerificationIR.h"

namespace nirq {
namespace nve {
namespace {

using std::string;
using std::unordered_map;
using std::unordered_set;
using std::vector;

enum class Tri { No, Maybe, Yes };

Tri join_tri(Tri a, Tri b) { return a == b ? a : Tri::Maybe; }

std::uint64_t fnv1a64(const string& text) {
  std::uint64_t hash = 14695981039346656037ull;
  for (unsigned char c : text) {
    hash ^= c;
    hash *= 1099511628211ull;
  }
  return hash;
}

string contract_identity(const string& symbol, const string& kind,
                         const string& scope, const SourceLocation& location,
                         const string& source) {
  std::ostringstream text;
  text << symbol << "|" << kind << "|" << scope << "|" << location.file << "|"
       << location.line << ":" << location.column << "@" << location.offset
       << "|" << source;
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%016llx",
                static_cast<unsigned long long>(fnv1a64(text.str())));
  return string("nve-") + buffer;
}

bool is_null_pointer_literal(const Expr& expr) {
  return expr.kind() == Expr::Kind::IntegerLiteral &&
         static_cast<const IntegerLiteralExpr&>(expr).is_null_pointer();
}

string collapse_whitespace(const string& text) {
  string out;
  bool pending_space = false;
  for (char c : text) {
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
      pending_space = !out.empty();
      continue;
    }
    if (pending_space) {
      out.push_back(' ');
      pending_space = false;
    }
    out.push_back(c);
  }
  return out;
}

string expr_text(const Expr& expr, int depth = 0) {
  if (depth > 24) return "<expression>";
  auto child = [&](const Expr& e) { return expr_text(e, depth + 1); };
  switch (expr.kind()) {
    case Expr::Kind::IntegerLiteral: {
      const auto& lit = static_cast<const IntegerLiteralExpr&>(expr);
      if (lit.is_null_pointer()) return "nullptr";
      return std::to_string(lit.value());
    }
    case Expr::Kind::BoolLiteral:
      return static_cast<const BoolLiteralExpr&>(expr).value() ? "true" : "false";
    case Expr::Kind::FloatLiteral: return "<float>";
    case Expr::Kind::CharLiteral: return "<char>";
    case Expr::Kind::StringLiteral: return "\"...\"";
    case Expr::Kind::Name: return static_cast<const NameExpr&>(expr).name();
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      string op(unary_op_spelling(unary.op()));
      if (unary.op() == UnaryOp::PostIncrement || unary.op() == UnaryOp::PostDecrement)
        return child(unary.operand()) + op;
      return op + child(unary.operand());
    }
    case Expr::Kind::Binary: {
      const auto& binary = static_cast<const BinaryExpr&>(expr);
      return child(binary.lhs()) + " " + string(binary_op_spelling(binary.op())) +
             " " + child(binary.rhs());
    }
    case Expr::Kind::Index: {
      const auto& idx = static_cast<const IndexExpr&>(expr);
      return child(idx.base()) + "[" + child(idx.index()) + "]";
    }
    case Expr::Kind::MemberAccess: {
      const auto& m = static_cast<const MemberAccessExpr&>(expr);
      return child(m.base()) + "." + m.member();
    }
    case Expr::Kind::StructInit: {
      const auto& init = static_cast<const StructInitExpr&>(expr);
      if (init.is_uninitialized()) return init.struct_name() + " = uninit";
      return init.struct_name() + " { ... }";
    }
    case Expr::Kind::Call: {
      const auto& call = static_cast<const CallExpr&>(expr);
      string name = call.has_resolved_symbol() ? call.resolved_symbol() : call.callee();
      if (call.callee_expr()) name = child(*call.callee_expr());
      string args;
      for (std::size_t i = 0; i < call.arguments().size(); ++i) {
        if (i != 0) args += ", ";
        args += child(*call.arguments()[i]);
      }
      string rendered = name + "(" + args + ")";
      if (rendered.size() > 120) rendered.resize(120);
      return rendered;
    }
    case Expr::Kind::Cast: return child(static_cast<const CastExpr&>(expr).operand());
    case Expr::Kind::Conditional: {
      const auto& c = static_cast<const ConditionalExpr&>(expr);
      return child(c.condition()) + " ? " + child(c.then_value()) + " : " +
             child(c.else_value());
    }
    case Expr::Kind::Closure: return "fn(...)";
    case Expr::Kind::ArrayLiteral: return "[...]";
    case Expr::Kind::TupleLiteral: return "(...)";
    default: break;
  }
  return "<expression>";
}

long long type_size_bytes(const Type& type) {
  if (!type.is_valid()) return 0;
  if (type.byte_size() != 0) return type.byte_size();
  if (type.is_struct()) {
    long long total = 0;
    for (const auto& field : type.struct_fields()) {
      const long long size = type_size_bytes(field.second);
      if (size <= 0) return 0;
      total += size;
    }
    return total;
  }
  if (type.is_array()) {
    const long long element = type_size_bytes(type.element_type());
    if (element <= 0) return 0;
    return element * static_cast<long long>(type.array_length());
  }
  if (type.is_tuple()) {
    long long total = 0;
    for (const Type& element : type.tuple_elements()) {
      const long long size = type_size_bytes(element);
      if (size <= 0) return 0;
      total += size;
    }
    return total;
  }
  return 0;
}

struct ObjectState {
  Tri alive = Tri::Yes;
  string family;
};

struct Binding {
  Type type;
  bool pointer = false;
  bool nullable = false;
  Tri non_null = Tri::Yes;
  Tri writable = Tri::Yes;
  string place;
  string alias_of;
  string target_object;
  bool target_unknown_lifetime = false;
  long long capacity = -1;
  bool capacity_known = false;
  string family;
  string origin_param;
  bool owned_pointer = false;
  bool is_borrow_param = false;
  Tri moved = Tri::No;
  bool immutable = false;
  bool uninit = false;
  bool is_local_array = false;
  unordered_set<string> uninit_fields;
  unordered_set<string> initialized_fields;
};

struct ExprInfo {
  const Expr* expr = nullptr;
  Type type;
  bool type_known = false;
  bool is_pointer = false;
  Tri non_null = Tri::Yes;
  bool is_nullptr = false;
  bool is_borrow_param = false;
  string place;
  string alias_of;
  string target_object;
  bool target_unknown_lifetime = false;
  long long capacity = -1;
  bool capacity_known = false;
  string family;
  string origin_param;
  bool owned_pointer = false;
  Tri writable = Tri::Yes;
  bool uninit_aggregate = false;
  bool is_const_int = false;
  long long const_int = 0;
  bool is_array = false;
};

struct State {
  vector<unordered_map<string, Binding>> scopes;
  unordered_map<string, ObjectState> objects;
  bool terminated = false;

  State() { scopes.emplace_back(); }
  void push_scope() { scopes.emplace_back(); }
  void pop_scope() {
    if (!scopes.empty()) scopes.pop_back();
  }
  Binding* find(const string& name) {
    for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
      auto found = it->find(name);
      if (found != it->end()) return &found->second;
    }
    return nullptr;
  }
  const Binding* find(const string& name) const {
    for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
      auto found = it->find(name);
      if (found != it->end()) return &found->second;
    }
    return nullptr;
  }
};

const Binding* find_in_scope(const State& state, std::size_t index,
                             const string& name) {
  if (index >= state.scopes.size()) return nullptr;
  auto found = state.scopes[index].find(name);
  return found == state.scopes[index].end() ? nullptr : &found->second;
}

Binding merge_binding(const Binding& base, const Binding& a, const Binding& b) {
  Binding result = base;
  result.non_null = join_tri(a.non_null, b.non_null);
  result.writable = join_tri(a.writable, b.writable);
  result.moved = join_tri(a.moved, b.moved);
  // A side that is definitely null carries no object identity. Joining it
  // with a side that points at a known target keeps that target: any non-null
  // value the merged pointer can hold still refers to it, and the null edge is
  // governed by the merged non-null state instead.
  const bool a_null = a.non_null == Tri::No && a.target_object.empty() &&
                      a.alias_of.empty();
  const bool b_null = b.non_null == Tri::No && b.target_object.empty() &&
                      b.alias_of.empty();
  const Binding& ta = a_null && !b_null ? b : a;
  const Binding& tb = b_null && !a_null ? a : b;
  result.alias_of = ta.alias_of == tb.alias_of ? ta.alias_of : "";
  result.target_object =
      ta.target_object == tb.target_object ? ta.target_object : "";
  result.target_unknown_lifetime =
      ta.target_unknown_lifetime || tb.target_unknown_lifetime ||
      ta.target_object != tb.target_object;
  result.capacity_known = ta.capacity_known && tb.capacity_known &&
                          ta.capacity == tb.capacity;
  result.capacity = result.capacity_known ? ta.capacity : -1;
  result.family = ta.family == tb.family ? ta.family : "";
  result.origin_param =
      ta.origin_param == tb.origin_param ? ta.origin_param : "";
  result.owned_pointer = ta.owned_pointer && tb.owned_pointer;
  result.is_borrow_param = ta.is_borrow_param && tb.is_borrow_param;
  result.uninit = a.uninit || b.uninit;
  result.uninit_fields.clear();
  for (const string& field : a.uninit_fields)
    if (b.uninit_fields.count(field)) result.uninit_fields.insert(field);
  result.initialized_fields.clear();
  for (const string& field : a.initialized_fields)
    if (b.initialized_fields.count(field)) result.initialized_fields.insert(field);
  return result;
}

State merge_states(const State& base, const State& a, const State& b) {
  State merged = base;
  auto merge_object = [&](const string& key, const ObjectState& value) {
    auto existing = merged.objects.find(key);
    if (existing == merged.objects.end()) {
      merged.objects[key] = value;
      return;
    }
    if (base.objects.count(key) != 0)
      existing->second.alive = join_tri(existing->second.alive, value.alive);
  };
  for (const auto& entry : a.objects) merge_object(entry.first, entry.second);
  for (const auto& entry : b.objects) merge_object(entry.first, entry.second);
  for (std::size_t i = 0; i < base.scopes.size() && i < merged.scopes.size(); ++i) {
    for (const auto& entry : base.scopes[i]) {
      const Binding* left = find_in_scope(a, i, entry.first);
      const Binding* right = find_in_scope(b, i, entry.first);
      if (left == nullptr || right == nullptr) continue;
      merged.scopes[i][entry.first] = merge_binding(entry.second, *left, *right);
    }
  }
  return merged;
}

struct NullFacts {
  unordered_set<string> nonnull;
  unordered_set<string> null_names;
};

NullFacts unite_facts(const NullFacts& a, const NullFacts& b) {
  NullFacts result;
  result.nonnull = a.nonnull;
  result.nonnull.insert(b.nonnull.begin(), b.nonnull.end());
  result.null_names = a.null_names;
  result.null_names.insert(b.null_names.begin(), b.null_names.end());
  return result;
}

NullFacts intersect_facts(const NullFacts& a, const NullFacts& b) {
  NullFacts result;
  for (const string& name : a.nonnull)
    if (b.nonnull.count(name)) result.nonnull.insert(name);
  for (const string& name : a.null_names)
    if (b.null_names.count(name)) result.null_names.insert(name);
  return result;
}

NullFacts null_facts_for(const Expr& expr, bool truth) {
  auto named_facts = [&](const string& name, bool nonnull) {
    NullFacts facts;
    if (nonnull) facts.nonnull.insert(name);
    else facts.null_names.insert(name);
    return facts;
  };
  if (expr.kind() == Expr::Kind::Unary) {
    const auto& unary = static_cast<const UnaryExpr&>(expr);
    if (unary.op() == UnaryOp::LogicalNot)
      return null_facts_for(unary.operand(), !truth);
  }
  if (expr.kind() != Expr::Kind::Binary) return {};
  const auto& binary = static_cast<const BinaryExpr&>(expr);
  if (binary.op() == BinaryOp::LogicalAnd) {
    if (truth) return unite_facts(null_facts_for(binary.lhs(), true),
                                  null_facts_for(binary.rhs(), true));
    return intersect_facts(null_facts_for(binary.lhs(), false),
                           unite_facts(null_facts_for(binary.lhs(), true),
                                       null_facts_for(binary.rhs(), false)));
  }
  if (binary.op() == BinaryOp::LogicalOr) {
    if (!truth) return unite_facts(null_facts_for(binary.lhs(), false),
                                   null_facts_for(binary.rhs(), false));
    return intersect_facts(null_facts_for(binary.lhs(), true),
                           unite_facts(null_facts_for(binary.lhs(), false),
                                       null_facts_for(binary.rhs(), true)));
  }
  if (binary.op() != BinaryOp::Equal && binary.op() != BinaryOp::NotEqual)
    return {};
  const Expr* on_left = &binary.lhs();
  const Expr* on_right = &binary.rhs();
  if (is_null_pointer_literal(*on_left)) std::swap(on_left, on_right);
  if (!is_null_pointer_literal(*on_right) ||
      on_left->kind() != Expr::Kind::Name)
    return {};
  const string& name = static_cast<const NameExpr&>(*on_left).name();
  const bool nonnull = binary.op() == BinaryOp::NotEqual ? truth : !truth;
  return named_facts(name, nonnull);
}

void apply_null_facts(State& state, const NullFacts& facts) {
  for (const string& name : facts.null_names) {
    Binding* binding = state.find(name);
    if (binding != nullptr && binding->pointer) binding->non_null = Tri::No;
  }
  for (const string& name : facts.nonnull) {
    Binding* binding = state.find(name);
    if (binding != nullptr && binding->pointer) binding->non_null = Tri::Yes;
  }
}

int severity(ProofState state) {
  switch (state) {
    case ProofState::Contradicted: return 4;
    case ProofState::Unsupported: return 3;
    case ProofState::Unproven: return 2;
    case ProofState::RuntimeEnforced: return 1;
    case ProofState::Proven: return 0;
  }
  return 0;
}

bool expr_has_memory_op(const Expr& expr) {
  switch (expr.kind()) {
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      if (unary.op() == UnaryOp::Dereference ||
          unary.op() == UnaryOp::AddressOf)
        return true;
      return expr_has_memory_op(unary.operand());
    }
    case Expr::Kind::Index:
      return true;
    case Expr::Kind::MemberAccess:
      return expr_has_memory_op(
          static_cast<const MemberAccessExpr&>(expr).base());
    case Expr::Kind::Binary: {
      const auto& binary = static_cast<const BinaryExpr&>(expr);
      return expr_has_memory_op(binary.lhs()) ||
             expr_has_memory_op(binary.rhs());
    }
    case Expr::Kind::Call: {
      const auto& call = static_cast<const CallExpr&>(expr);
      if (call.callee_expr() != nullptr) return true;
      const string name =
          call.has_resolved_symbol() ? call.resolved_symbol() : call.callee();
      if (name.rfind("memory.", 0) == 0 || name.rfind("aggregate.", 0) == 0)
        return true;
      if (call.receiver() != nullptr && expr_has_memory_op(*call.receiver()))
        return true;
      for (const ExprPtr& argument : call.arguments()) {
        if (!argument) continue;
        if (argument->type().is_pointer() || argument->type().is_array_view())
          return true;
        if (expr_has_memory_op(*argument)) return true;
      }
      return false;
    }
    case Expr::Kind::Cast:
      return expr_has_memory_op(static_cast<const CastExpr&>(expr).operand());
    case Expr::Kind::Conditional: {
      const auto& conditional = static_cast<const ConditionalExpr&>(expr);
      return expr_has_memory_op(conditional.condition()) ||
             expr_has_memory_op(conditional.then_value()) ||
             expr_has_memory_op(conditional.else_value());
    }
    case Expr::Kind::ArrayLiteral: {
      for (const ExprPtr& element :
           static_cast<const ArrayLiteralExpr&>(expr).elements())
        if (element && expr_has_memory_op(*element)) return true;
      return false;
    }
    case Expr::Kind::TupleLiteral: {
      for (const ExprPtr& element :
           static_cast<const TupleLiteralExpr&>(expr).elements())
        if (element && expr_has_memory_op(*element)) return true;
      return false;
    }
    case Expr::Kind::StructInit: {
      const auto& init = static_cast<const StructInitExpr&>(expr);
      for (const auto& field : init.field_inits())
        if (field.second && expr_has_memory_op(*field.second)) return true;
      for (const ExprPtr& positional : init.positional_inits())
        if (positional && expr_has_memory_op(*positional)) return true;
      return false;
    }
    case Expr::Kind::Readonly:
      return expr_has_memory_op(
          static_cast<const ReadonlyExpr&>(expr).operand());
    case Expr::Kind::Old:
      return expr_has_memory_op(static_cast<const OldExpr&>(expr).operand());
    case Expr::Kind::Await:
      return expr_has_memory_op(static_cast<const AwaitExpr&>(expr).operand());
    case Expr::Kind::Propagate:
      return expr_has_memory_op(
          static_cast<const PropagateExpr&>(expr).operand());
    default:
      return false;
  }
}

bool stmt_has_memory_op(const Stmt& stmt) {
  switch (stmt.kind()) {
    case Stmt::Kind::Block: {
      for (const StmtPtr& child :
           static_cast<const BlockStmt&>(stmt).statements())
        if (child && stmt_has_memory_op(*child)) return true;
      return false;
    }
    case Stmt::Kind::VariableDeclaration:
      return expr_has_memory_op(
          static_cast<const VariableDeclarationStmt&>(stmt).initializer());
    case Stmt::Kind::Seal:
      return false;
    case Stmt::Kind::Assignment: {
      const auto& assignment = static_cast<const AssignmentStmt&>(stmt);
      return expr_has_memory_op(assignment.target()) ||
             expr_has_memory_op(assignment.value());
    }
    case Stmt::Kind::CompoundAssignment: {
      const auto& compound = static_cast<const CompoundAssignmentStmt&>(stmt);
      return expr_has_memory_op(compound.target()) ||
             expr_has_memory_op(compound.value());
    }
    case Stmt::Kind::Destructuring:
      return expr_has_memory_op(
          static_cast<const DestructuringStmt&>(stmt).value());
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(stmt);
      return expr_has_memory_op(branch.condition()) ||
             stmt_has_memory_op(branch.then_branch()) ||
             (branch.has_else() && stmt_has_memory_op(*branch.else_branch()));
    }
    case Stmt::Kind::While: {
      const auto& loop = static_cast<const WhileStmt&>(stmt);
      return expr_has_memory_op(loop.condition()) ||
             stmt_has_memory_op(loop.body());
    }
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(stmt);
      if (loop.has_initializer() && stmt_has_memory_op(*loop.initializer()))
        return true;
      if (loop.has_condition() && expr_has_memory_op(*loop.condition()))
        return true;
      if (loop.has_step() && stmt_has_memory_op(*loop.step())) return true;
      return stmt_has_memory_op(loop.body());
    }
    case Stmt::Kind::ForIn: {
      const auto& loop = static_cast<const ForInStmt&>(stmt);
      return expr_has_memory_op(loop.container()) ||
             stmt_has_memory_op(loop.body());
    }
    case Stmt::Kind::Switch: {
      const auto& switching = static_cast<const SwitchStmt&>(stmt);
      if (expr_has_memory_op(switching.subject())) return true;
      for (const SwitchCase& arm : switching.cases()) {
        if (arm.guard && expr_has_memory_op(*arm.guard)) return true;
        if (arm.label && expr_has_memory_op(*arm.label)) return true;
        if (arm.body && stmt_has_memory_op(*arm.body)) return true;
      }
      return false;
    }
    case Stmt::Kind::Match: {
      const auto& matching = static_cast<const MatchStmt&>(stmt);
      return expr_has_memory_op(matching.subject());
    }
    case Stmt::Kind::DoWhile: {
      const auto& loop = static_cast<const DoWhileStmt&>(stmt);
      return stmt_has_memory_op(loop.body()) ||
             expr_has_memory_op(loop.condition());
    }
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(stmt);
      return label.body() != nullptr && stmt_has_memory_op(*label.body());
    }
    case Stmt::Kind::Return: {
      const auto& returning = static_cast<const ReturnStmt&>(stmt);
      return returning.has_value() && expr_has_memory_op(*returning.value());
    }
    case Stmt::Kind::Fallback:
      return expr_has_memory_op(static_cast<const FallbackStmt&>(stmt).value());
    case Stmt::Kind::Resolve:
      return expr_has_memory_op(static_cast<const ResolveStmt&>(stmt).value());
    case Stmt::Kind::DeferredCleanup:
      return expr_has_memory_op(
          static_cast<const DeferredCleanupStmt&>(stmt).expression());
    case Stmt::Kind::TaskScope:
      return stmt_has_memory_op(static_cast<const TaskScopeStmt&>(stmt).body());
    case Stmt::Kind::StreamFor:
      return stmt_has_memory_op(static_cast<const StreamForStmt&>(stmt).body());
    case Stmt::Kind::Timeout: {
      const auto& timeout = static_cast<const TimeoutStmt&>(stmt);
      return expr_has_memory_op(timeout.duration()) ||
             stmt_has_memory_op(timeout.body());
    }
    case Stmt::Kind::Expression:
      return expr_has_memory_op(static_cast<const ExprStmt&>(stmt).expr());
    default:
      return false;
  }
}

bool stmt_has_runtime_verify(const Stmt& stmt) {
  if (stmt.kind() == Stmt::Kind::Verify) {
    const auto& verify = static_cast<const VerifyStmt&>(stmt);
    if (verify.mode() != VerifyMode::Static) return true;
    for (const VerifyClause& clause : verify.clauses())
      if (clause.mode != VerifyMode::Static) return true;
    return false;
  }
  switch (stmt.kind()) {
    case Stmt::Kind::Block: {
      for (const StmtPtr& child :
           static_cast<const BlockStmt&>(stmt).statements())
        if (child && stmt_has_runtime_verify(*child)) return true;
      return false;
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(stmt);
      if (stmt_has_runtime_verify(branch.then_branch())) return true;
      return branch.has_else() && stmt_has_runtime_verify(*branch.else_branch());
    }
    case Stmt::Kind::While:
      return stmt_has_runtime_verify(static_cast<const WhileStmt&>(stmt).body());
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(stmt);
      if (loop.has_initializer() && stmt_has_runtime_verify(*loop.initializer()))
        return true;
      if (loop.has_step() && stmt_has_runtime_verify(*loop.step())) return true;
      return stmt_has_runtime_verify(loop.body());
    }
    case Stmt::Kind::ForIn:
      return stmt_has_runtime_verify(static_cast<const ForInStmt&>(stmt).body());
    case Stmt::Kind::Switch: {
      for (const SwitchCase& arm : static_cast<const SwitchStmt&>(stmt).cases())
        if (arm.body && stmt_has_runtime_verify(*arm.body)) return true;
      return false;
    }
    case Stmt::Kind::DoWhile:
      return stmt_has_runtime_verify(static_cast<const DoWhileStmt&>(stmt).body());
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(stmt);
      return label.body() != nullptr && stmt_has_runtime_verify(*label.body());
    }
    case Stmt::Kind::TaskScope:
      return stmt_has_runtime_verify(
          static_cast<const TaskScopeStmt&>(stmt).body());
    case Stmt::Kind::StreamFor:
      return stmt_has_runtime_verify(
          static_cast<const StreamForStmt&>(stmt).body());
    case Stmt::Kind::Timeout:
      return stmt_has_runtime_verify(
          static_cast<const TimeoutStmt&>(stmt).body());
    default:
      return false;
  }
}

class FunctionAnalyzer {
 public:
  FunctionAnalyzer(
      DiagnosticEngine& diagnostics,
      const unordered_map<string, const FunctionDecl*>& symbol_declarations,
      const vector<Program*>& programs, Program* program,
      FunctionVerification& record, const FunctionDecl& function)
      : diagnostics_(diagnostics),
        symbol_declarations_(symbol_declarations),
        programs_(programs),
        program_(program),
        record_(record),
        function_(function),
        symbol_(record.function_symbol.empty() ? function.name()
                                               : record.function_symbol),
        name_(record.function_name.empty() ? function.name()
                                           : record.function_name),
        return_borrow_parameter_(function.return_borrow_parameter()) {}

  void run();
  std::size_t obligations_created() const { return obligations_created_; }
  std::size_t runtime_enforced() const { return runtime_enforced_; }

 private:
  void seed_parameter(const Parameter& parameter);
  void leave_scope(State& state);
  void havoc_pointers(State& state);
  void analyze_block(const BlockStmt& block);
  void analyze_stmt(const Stmt& statement);
  void analyze_if(const IfStmt& statement);
  void analyze_while(const WhileStmt& statement);
  void analyze_for(const ForStmt& statement);
  void analyze_for_in(const ForInStmt& statement);
  void analyze_declaration(const VariableDeclarationStmt& declaration);
  void analyze_assignment(const AssignmentStmt& assignment);
  void analyze_return(const ReturnStmt& statement);
  void analyze_unsupported(const Stmt& statement, const string& construct);
  void check_lvalue_write(const Expr& target, bool read_first);
  ExprInfo eval(const Expr& expr, bool move_out = false);
  ExprInfo analyze_call(const CallExpr& call);
  ExprInfo analyze_index(const IndexExpr& index, bool write);
  ExprInfo analyze_deref(const UnaryExpr& unary, bool write);
  ExprInfo analyze_address_of(const UnaryExpr& unary);
  ExprInfo analyze_member(const MemberAccessExpr& member, bool write);
  ExprInfo analyze_binary(const BinaryExpr& binary);
  ExprInfo analyze_cast(const CastExpr& cast);
  ExprInfo analyze_conditional(const ConditionalExpr& conditional);
  ExprInfo unsupported_expression(const Expr& expr);
  void analyze_release(const string& callee, const CallExpr& call,
                       const vector<ExprInfo>& args);
  void check_pointer_access(const ExprInfo& pointer,
                            const SourceLocation& location, const string& source,
                            bool write);
  void emit_bounds(const ExprInfo& base, long long capacity,
                   const IndexExpr& index, long long static_bound);
  string place_of(const Expr& expr) const;
  string root_object_of(const string& place) const;
  Tri object_alive(const string& key) const;
  const FunctionDecl* lookup_declaration(const string& callee) const;
  bool is_memory_builtin(const string& callee) const;
  void emit_obligation(ObligationKind kind, const SourceLocation& location,
                       const string& source, ProofState state,
                       const string& category, const string& rule,
                       const string& inferred, const string& explanation,
                       const string& guidance, long long static_bound = -1);
  void report_failure(const Obligation& obligation);
  void finalize();
  void add_field_names(const Type& type, vector<string>& names) const;
  bool find_struct_field_names(const string& struct_name,
                               vector<string>& names) const;

  DiagnosticEngine& diagnostics_;
  const unordered_map<string, const FunctionDecl*>& symbol_declarations_;
  const vector<Program*>& programs_;
  Program* program_;
  FunctionVerification& record_;
  const FunctionDecl& function_;
  string symbol_;
  string name_;
  string return_borrow_parameter_;
  State state_;
  string context_ = "entry";
  bool runtime_or_hybrid_ = false;
  unordered_map<string, std::size_t> emitted_;
  std::size_t next_alloc_id_ = 1;
  std::size_t obligations_created_ = 0;
  std::size_t runtime_enforced_ = 0;
  int depth_ = 0;
  string assignment_target_;
};

void FunctionAnalyzer::run() {
  runtime_or_hybrid_ = stmt_has_runtime_verify(function_.body());
  state_ = State{};
  state_.scopes.clear();
  state_.scopes.emplace_back();
  for (const Parameter& parameter : function_.parameters())
    seed_parameter(parameter);
  analyze_block(function_.body());
  finalize();
}

void FunctionAnalyzer::seed_parameter(const Parameter& parameter) {
  Binding binding;
  binding.type = parameter.type;
  binding.pointer = parameter.type.is_pointer();
  binding.non_null = Tri::Yes;
  binding.place = "local:" + parameter.name;
  binding.immutable = parameter.borrowed && !parameter.mutable_borrow;
  binding.writable = binding.immutable ? Tri::No : Tri::Yes;
  if (binding.pointer) {
    binding.origin_param = parameter.name;
    if (parameter.borrowed) {
      binding.is_borrow_param = true;
      binding.target_object = "borrow:" + parameter.name;
      binding.family = "borrowed";
      state_.objects[binding.target_object] =
          ObjectState{Tri::Yes, "borrowed"};
    } else if (parameter.type.is_owned_pointer()) {
      binding.owned_pointer = true;
      binding.family = "owned";
      binding.target_object = "alloc:" + std::to_string(next_alloc_id_++);
      state_.objects[binding.target_object] = ObjectState{Tri::Yes, "owned"};
    } else if (parameter.type.is_shared_pointer()) {
      binding.family = "shared";
      binding.target_object = "alloc:" + std::to_string(next_alloc_id_++);
      state_.objects[binding.target_object] = ObjectState{Tri::Yes, "shared"};
    } else {
      binding.family = "raw";
      binding.target_unknown_lifetime = true;
    }
  } else if (parameter.type.is_array()) {
    binding.is_local_array = true;
  }
  state_.objects[binding.place] = ObjectState{Tri::Yes, "local"};
  state_.scopes[0][parameter.name] = binding;
}

void FunctionAnalyzer::leave_scope(State& state) {
  if (state.scopes.empty()) return;
  for (const auto& entry : state.scopes.back()) {
    const Binding& binding = entry.second;
    if (binding.place.rfind("local:", 0) != 0) continue;
    auto object = state.objects.find(binding.place);
    if (object != state.objects.end()) object->second.alive = Tri::No;
  }
}

void FunctionAnalyzer::havoc_pointers(State& state) {
  for (auto& scope : state.scopes) {
    for (auto& entry : scope) {
      Binding& binding = entry.second;
      if (!binding.pointer) continue;
      binding.non_null = join_tri(binding.non_null, Tri::Maybe);
      binding.alias_of.clear();
      binding.target_object.clear();
      binding.target_unknown_lifetime = true;
      binding.family.clear();
      binding.capacity_known = false;
      binding.capacity = -1;
      binding.moved = join_tri(binding.moved, Tri::Maybe);
    }
  }
  for (auto& entry : state.objects) {
    if (entry.first.rfind("local:", 0) == 0) continue;
    if (entry.second.alive == Tri::Yes) entry.second.alive = Tri::Maybe;
  }
}

void FunctionAnalyzer::add_field_names(const Type& type,
                                       vector<string>& names) const {
  if (type.is_struct()) {
    for (const auto& field : type.struct_fields()) names.push_back(field.first);
    if (!names.empty()) return;
    find_struct_field_names(type.struct_name(), names);
  } else if (type.is_tuple()) {
    for (std::size_t i = 0; i < type.tuple_elements().size(); ++i)
      names.push_back(std::to_string(i));
  }
}

bool FunctionAnalyzer::find_struct_field_names(const string& struct_name,
                                               vector<string>& names) const {
  for (Program* program : programs_) {
    if (program == nullptr) continue;
    for (const std::unique_ptr<StructDecl>& declaration : program->structs()) {
      if (!declaration || declaration->name() != struct_name) continue;
      for (const Parameter& field : declaration->fields())
        names.push_back(field.name);
      return !names.empty();
    }
  }
  return false;
}

string FunctionAnalyzer::place_of(const Expr& expr) const {
  switch (expr.kind()) {
    case Expr::Kind::Name:
      return "local:" + static_cast<const NameExpr&>(expr).name();
    case Expr::Kind::MemberAccess: {
      const auto& member = static_cast<const MemberAccessExpr&>(expr);
      const string base = place_of(member.base());
      if (base.empty()) return "";
      const string name = member.is_tuple_access()
                              ? std::to_string(member.tuple_index())
                              : member.member();
      return base + "." + name;
    }
    case Expr::Kind::Index: {
      const auto& index = static_cast<const IndexExpr&>(expr);
      const string base = place_of(index.base());
      if (base.empty()) return "";
      return base + "[" + expr_text(index.index()) + "]";
    }
    case Expr::Kind::Cast:
      return place_of(static_cast<const CastExpr&>(expr).operand());
    case Expr::Kind::Readonly:
      return place_of(static_cast<const ReadonlyExpr&>(expr).operand());
    default:
      return "";
  }
}

string FunctionAnalyzer::root_object_of(const string& place) const {
  if (place.empty()) return "";
  const std::size_t cut = place.find_first_of(".[*");
  return cut == string::npos ? place : place.substr(0, cut);
}

Tri FunctionAnalyzer::object_alive(const string& key) const {
  auto found = state_.objects.find(key);
  return found == state_.objects.end() ? Tri::Maybe : found->second.alive;
}

const FunctionDecl* FunctionAnalyzer::lookup_declaration(
    const string& callee) const {
  auto found = symbol_declarations_.find(callee);
  if (found != symbol_declarations_.end()) return found->second;
  for (Program* program : programs_) {
    if (program == nullptr) continue;
    for (const std::unique_ptr<FunctionDecl>& candidate : program->functions()) {
      if (!candidate) continue;
      if (candidate->name() == callee) return candidate.get();
      if (candidate->has_link_symbol() && candidate->link_symbol() == callee)
        return candidate.get();
    }
  }
  return nullptr;
}

bool FunctionAnalyzer::is_memory_builtin(const string& callee) const {
  static const char* const kPrefixes[] = {
      "memory.", "aggregate.", "thread.", "mutex.", "runtime.", "print",
      "string.", "array.", "list.", "vec.", "file.", "net.", "io.",
      "convert.", "math.", "alloc.", "channel.", "stream."};
  for (const char* prefix : kPrefixes) {
    if (callee.rfind(prefix, 0) == 0) return true;
  }
  return false;
}

void FunctionAnalyzer::emit_obligation(ObligationKind kind,
                                       const SourceLocation& location,
                                       const string& source, ProofState state,
                                       const string& category,
                                       const string& rule,
                                       const string& inferred,
                                       const string& explanation,
                                       const string& guidance,
                                       long long static_bound) {
  if (!location.is_valid()) return;
  const string text = source.empty() ? string("<memory operation>") : source;
  const string key = obligation_kind_name(kind) + "|" +
                     std::to_string(location.offset) + "|" + text;
  auto existing = emitted_.find(key);
  if (existing != emitted_.end()) {
    Obligation& obligation = record_.obligations[existing->second];
    if (severity(state) > severity(obligation.state)) {
      obligation.state = state;
      obligation.failure_category =
          state == ProofState::Proven ? "" : category;
      obligation.rule = rule;
      obligation.inferred = inferred;
      obligation.explanation = explanation;
      obligation.guidance = guidance;
      if (static_bound >= 0) obligation.static_bound = static_bound;
    } else if (static_bound >= 0 && obligation.static_bound < 0) {
      obligation.static_bound = static_bound;
    }
    return;
  }
  Obligation obligation;
  obligation.id = record_.next_obligation_id++;
  obligation.kind = kind;
  obligation.function_symbol = symbol_;
  obligation.function_name = name_;
  obligation.location = location;
  obligation.source_text = text;
  obligation.type_info = "memory";
  obligation.control_flow_context = context_;
  obligation.state = state;
  obligation.failure_category = state == ProofState::Proven ? "" : category;
  obligation.rule = rule;
  obligation.inferred = inferred;
  obligation.explanation = explanation;
  obligation.guidance = guidance;
  obligation.reachable = true;
  obligation.contract_scope = "memory";
  obligation.contract_id =
      contract_identity(symbol_, obligation_kind_name(kind), "memory",
                        location, obligation.source_text);
  obligation.trust = TrustClassification::Verified;
  obligation.static_bound = static_bound;
  record_.obligations.push_back(std::move(obligation));
  emitted_[key] = record_.obligations.size() - 1;
  ++obligations_created_;
}

void FunctionAnalyzer::report_failure(const Obligation& obligation) {
  const string status = proof_state_name(obligation.state);
  const string kind = obligation_kind_name(obligation.kind);
  const string expression = collapse_whitespace(obligation.source_text);
  const string message = kind + " obligation '" + expression + "' is " +
                         status + " [failure category: " +
                         obligation.failure_category + "]";
  const string help = "proof status: " + status +
                      "; failure category: " +
                      obligation.failure_category +
                      "; rule: " + obligation.rule +
                      "; inferred: " + obligation.inferred +
                      "; explanation: " + obligation.explanation;
  const string code = obligation.state == ProofState::Contradicted
                          ? "NRQ3051"
                          : (obligation.state == ProofState::Unproven
                                 ? "NRQ3050"
                                 : "NRQ3052");
  diagnostics_.error_with_fix(code, obligation.location, message, help,
                              obligation.guidance);
}

void FunctionAnalyzer::finalize() {
  for (Obligation& obligation : record_.obligations) {
    if (obligation.contract_scope != "memory") continue;
    if (runtime_or_hybrid_ && obligation.state == ProofState::Unproven) {
      bool eligible = false;
      string category;
      if (obligation.kind == ObligationKind::MemoryNullability) {
        eligible = true;
        category = "null_dereference";
      } else if (obligation.kind == ObligationKind::MemoryBounds &&
                 obligation.static_bound >= 0) {
        eligible = true;
        category = "out_of_bounds";
      }
      if (eligible) {
        obligation.state = ProofState::RuntimeEnforced;
        obligation.failure_category = category;
        obligation.rule = "runtime_guard";
        obligation.guidance =
            "the runtime guard checks this access at the protected operation; "
            "a failing check reports NRQ3061";
        ++runtime_enforced_;
      }
    }
    if (obligation.state != ProofState::Proven &&
        obligation.state != ProofState::RuntimeEnforced) {
      report_failure(obligation);
    }
  }
  std::sort(record_.obligations.begin(), record_.obligations.end(),
            [](const Obligation& a, const Obligation& b) { return a.id < b.id; });
}

void FunctionAnalyzer::analyze_block(const BlockStmt& block) {
  if (state_.terminated) return;
  ++depth_;
  if (depth_ > 48) {
    --depth_;
    emit_obligation(ObligationKind::MemoryOwnership, block.location(),
                    "<nested block>", ProofState::Unsupported,
                    "unsupported_expression", "nesting_limit", "depth",
                    "block nesting exceeds the memory-safety analysis limit",
                    "reduce nesting depth", -1);
    havoc_pointers(state_);
    return;
  }
  state_.push_scope();
  for (const StmtPtr& statement : block.statements()) {
    if (!statement || state_.terminated) break;
    analyze_stmt(*statement);
  }
  if (!state_.terminated) leave_scope(state_);
  state_.pop_scope();
  --depth_;
}

void FunctionAnalyzer::analyze_stmt(const Stmt& statement) {
  if (state_.terminated) return;
  switch (statement.kind()) {
    case Stmt::Kind::Block:
      analyze_block(static_cast<const BlockStmt&>(statement));
      return;
    case Stmt::Kind::VariableDeclaration:
      analyze_declaration(
          static_cast<const VariableDeclarationStmt&>(statement));
      return;
    case Stmt::Kind::Assignment:
      analyze_assignment(static_cast<const AssignmentStmt&>(statement));
      return;
    case Stmt::Kind::CompoundAssignment: {
      const auto& compound =
          static_cast<const CompoundAssignmentStmt&>(statement);
      if (compound.target().kind() == Expr::Kind::Name) {
        Binding* binding = state_.find(
            static_cast<const NameExpr&>(compound.target()).name());
        if (binding != nullptr && binding->pointer) {
          binding->target_unknown_lifetime = true;
          binding->alias_of.clear();
          binding->capacity_known = false;
          binding->capacity = -1;
        }
      } else {
        check_lvalue_write(compound.target(), true);
      }
      eval(compound.value(), false);
      return;
    }
    case Stmt::Kind::If:
      analyze_if(static_cast<const IfStmt&>(statement));
      return;
    case Stmt::Kind::While:
      analyze_while(static_cast<const WhileStmt&>(statement));
      return;
    case Stmt::Kind::For:
      analyze_for(static_cast<const ForStmt&>(statement));
      return;
    case Stmt::Kind::ForIn:
      analyze_for_in(static_cast<const ForInStmt&>(statement));
      return;
    case Stmt::Kind::Break:
    case Stmt::Kind::Continue:
      state_.terminated = true;
      return;
    case Stmt::Kind::Return:
      analyze_return(static_cast<const ReturnStmt&>(statement));
      return;
    case Stmt::Kind::Expression:
      eval(static_cast<const ExprStmt&>(statement).expr(), false);
      return;
    case Stmt::Kind::Verify:
    case Stmt::Kind::DeferredCleanup:
      return;
    case Stmt::Kind::Seal:
      analyze_unsupported(statement, "sealed state transition");
      return;
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      if (label.body() != nullptr) analyze_stmt(*label.body());
      return;
    }
    case Stmt::Kind::DoWhile: {
      const auto& loop = static_cast<const DoWhileStmt&>(statement);
      State base = state_;
      State joined = base;
      for (int iteration = 0; iteration < 2; ++iteration) {
        state_ = joined;
        state_.terminated = false;
        analyze_block(loop.body());
        state_.terminated = false;
        eval(loop.condition(), false);
        State after = state_;
        after.terminated = false;
        joined = merge_states(base, joined, after);
      }
      state_ = joined;
      state_.terminated = false;
      return;
    }
    case Stmt::Kind::Destructuring:
      analyze_unsupported(statement, "destructuring declaration");
      return;
    case Stmt::Kind::Switch:
      analyze_unsupported(statement, "switch statement");
      return;
    case Stmt::Kind::Match:
      analyze_unsupported(statement, "match statement");
      return;
    case Stmt::Kind::Goto:
      analyze_unsupported(statement, "goto statement");
      return;
    case Stmt::Kind::Fallback:
      analyze_unsupported(statement, "fallback statement");
      return;
    case Stmt::Kind::Resolve:
      analyze_unsupported(statement, "resolve statement");
      return;
    case Stmt::Kind::TaskScope:
      analyze_unsupported(statement, "task_scope block");
      return;
    case Stmt::Kind::StreamFor:
      analyze_unsupported(statement, "stream loop");
      return;
    case Stmt::Kind::Timeout:
      analyze_unsupported(statement, "timeout block");
      return;
  }
  analyze_unsupported(statement, "statement");
}

void FunctionAnalyzer::analyze_if(const IfStmt& statement) {
  eval(statement.condition(), false);
  if (statement.condition().kind() == Expr::Kind::BoolLiteral) {
    const bool taken =
        static_cast<const BoolLiteralExpr&>(statement.condition()).value();
    apply_null_facts(state_, null_facts_for(statement.condition(), taken));
    if (taken) {
      analyze_block(statement.then_branch());
    } else if (statement.has_else()) {
      const Stmt* otherwise = statement.else_branch();
      if (otherwise->kind() == Stmt::Kind::Block)
        analyze_block(static_cast<const BlockStmt&>(*otherwise));
      else
        analyze_stmt(*otherwise);
    }
    return;
  }
  const NullFacts then_facts = null_facts_for(statement.condition(), true);
  const NullFacts else_facts = null_facts_for(statement.condition(), false);
  const State base = state_;
  const string saved_context = context_;

  state_ = base;
  state_.terminated = false;
  context_ = saved_context + "/if-then";
  apply_null_facts(state_, then_facts);
  analyze_block(statement.then_branch());
  const State then_state = state_;

  state_ = base;
  state_.terminated = false;
  context_ = saved_context + "/if-else";
  apply_null_facts(state_, else_facts);
  if (statement.has_else()) {
    const Stmt* otherwise = statement.else_branch();
    if (otherwise->kind() == Stmt::Kind::Block)
      analyze_block(static_cast<const BlockStmt&>(*otherwise));
    else
      analyze_stmt(*otherwise);
  }
  const State else_state = state_;
  context_ = saved_context;

  const bool then_falls = !then_state.terminated;
  const bool else_falls = !else_state.terminated;
  if (then_falls && else_falls) {
    state_ = merge_states(base, then_state, else_state);
    state_.terminated = false;
  } else if (then_falls) {
    state_ = then_state;
  } else if (else_falls) {
    state_ = else_state;
  } else {
    state_ = base;
    state_.terminated = true;
  }
}

void FunctionAnalyzer::analyze_while(const WhileStmt& statement) {
  eval(statement.condition(), false);
  const State base = state_;
  const NullFacts true_facts = null_facts_for(statement.condition(), true);
  const NullFacts false_facts = null_facts_for(statement.condition(), false);
  State joined = base;
  const string saved_context = context_;
  for (int iteration = 0; iteration < 2; ++iteration) {
    state_ = joined;
    state_.terminated = false;
    context_ = saved_context + "/while-body";
    apply_null_facts(state_, true_facts);
    analyze_block(statement.body());
    State after = state_;
    after.terminated = false;
    joined = merge_states(base, joined, after);
  }
  context_ = saved_context;
  state_ = joined;
  state_.terminated = false;
  apply_null_facts(state_, false_facts);
}

void FunctionAnalyzer::analyze_for(const ForStmt& statement) {
  state_.push_scope();
  if (statement.has_initializer() && statement.initializer() != nullptr)
    analyze_stmt(*statement.initializer());
  const State base = state_;
  State joined = base;
  const string saved_context = context_;
  for (int iteration = 0; iteration < 2; ++iteration) {
    state_ = joined;
    state_.terminated = false;
    context_ = saved_context + "/for-body";
    if (statement.has_condition() && statement.condition() != nullptr) {
      eval(*statement.condition(), false);
      apply_null_facts(state_, null_facts_for(*statement.condition(), true));
    }
    analyze_block(statement.body());
    if (!state_.terminated) {
      if (statement.has_step() && statement.step() != nullptr)
        analyze_stmt(*statement.step());
    }
    State after = state_;
    after.terminated = false;
    joined = merge_states(base, joined, after);
  }
  context_ = saved_context;
  state_ = joined;
  state_.terminated = false;
  leave_scope(state_);
  state_.pop_scope();
}

void FunctionAnalyzer::analyze_for_in(const ForInStmt& statement) {
  eval(statement.container(), false);
  const State base = state_;
  State joined = base;
  const string saved_context = context_;
  for (int iteration = 0; iteration < 2; ++iteration) {
    state_ = joined;
    state_.terminated = false;
    context_ = saved_context + "/for-body";
    state_.push_scope();
    Binding item;
    item.type = statement.element_type();
    item.pointer = item.type.is_pointer();
    item.non_null = Tri::Maybe;
    item.place = "local:" + statement.item_name();
    item.target_unknown_lifetime = item.pointer;
    state_.scopes.back()[statement.item_name()] = item;
    state_.objects[item.place] = ObjectState{Tri::Yes, "local"};
    analyze_block(statement.body());
    State after = state_;
    after.terminated = false;
    leave_scope(after);
    after.pop_scope();
    joined = merge_states(base, joined, after);
  }
  context_ = saved_context;
  state_ = joined;
  state_.terminated = false;
}

void FunctionAnalyzer::analyze_unsupported(const Stmt& statement,
                                           const string& construct) {
  if (stmt_has_memory_op(statement)) {
    const SourceLocation location =
        statement.location().is_valid() ? statement.location()
                                        : function_.location();
    emit_obligation(
        ObligationKind::MemoryOwnership, location, construct,
        ProofState::Unsupported, "unsupported_expression",
        "unsupported_construct", "unsupported",
        "statement '" + construct +
            "' is outside the supported memory-safety subset and may contain "
            "a memory operation",
        "rewrite the construct using if/while/for blocks, or move the memory "
        "operation into its own verified function",
        -1);
  }
  havoc_pointers(state_);
}

void FunctionAnalyzer::analyze_declaration(
    const VariableDeclarationStmt& declaration) {
  const Expr& initializer = declaration.initializer();
  bool move_out = false;
  if (initializer.kind() == Expr::Kind::Name) {
    const Binding* source =
        state_.find(static_cast<const NameExpr&>(initializer).name());
    if (source != nullptr && source->owned_pointer) move_out = true;
  }
  assignment_target_ = declaration.name();
  ExprInfo info = eval(initializer, move_out);
  assignment_target_.clear();
  Type declared = declaration.has_annotation() &&
                          declaration.annotation().is_valid()
                      ? declaration.annotation()
                      : initializer.type();
  if (!declared.is_valid()) declared = info.type;

  Binding binding;
  binding.type = declared;
  binding.pointer = declared.is_pointer();
  binding.nullable = declaration.is_nullable();
  binding.immutable = declaration.binding() != BindingKind::Var;
  binding.writable = binding.immutable ? Tri::No : Tri::Yes;
  if (declaration.readonly_kind() ==
      ReadonlyDeclarationKind::ReadonlyReference) {
    binding.immutable = true;
    binding.writable = Tri::No;
  }
  binding.place = "local:" + declaration.name();
  binding.is_local_array = declared.is_array();
  if (binding.pointer) {
    binding.non_null = info.is_nullptr ? Tri::No : info.non_null;
    binding.alias_of = info.alias_of;
    binding.target_object = info.target_object;
    binding.target_unknown_lifetime = info.target_unknown_lifetime;
    binding.capacity = info.capacity;
    binding.capacity_known = info.capacity_known;
    binding.family = info.family;
    binding.origin_param = info.origin_param;
    binding.owned_pointer =
        info.owned_pointer || declared.is_owned_pointer();
    if (declared.is_owned_pointer() && binding.family.empty())
      binding.family = "owned";
    if (declared.is_shared_pointer() && binding.family.empty())
      binding.family = "shared";
    if (binding.owned_pointer) binding.writable = Tri::Yes;
    if (!binding.nullable && binding.non_null == Tri::No)
      binding.non_null = Tri::Maybe;
  } else {
    binding.non_null = Tri::Yes;
  }
  if (info.uninit_aggregate) {
    binding.uninit = true;
    vector<string> names;
    add_field_names(declared, names);
    if (names.empty() && initializer.kind() == Expr::Kind::StructInit) {
      find_struct_field_names(
          static_cast<const StructInitExpr&>(initializer).struct_name(), names);
    }
    for (const string& field : names) binding.uninit_fields.insert(field);
    if (binding.uninit_fields.empty()) binding.uninit = false;
  }
  state_.objects[binding.place] = ObjectState{
      Tri::Yes, declared.is_array() ? "local_array" : "local"};
  state_.scopes.back()[declaration.name()] = binding;
}

void FunctionAnalyzer::analyze_assignment(const AssignmentStmt& assignment) {
  const Expr& target = assignment.target();
  const Expr& value = assignment.value();
  if (target.kind() == Expr::Kind::Name) {
    const string& target_name = static_cast<const NameExpr&>(target).name();
    Binding* binding = state_.find(target_name);
    bool move_out = false;
    if (value.kind() == Expr::Kind::Name) {
      const Binding* source =
          state_.find(static_cast<const NameExpr&>(value).name());
      if (source != nullptr && source->owned_pointer &&
          binding != nullptr && binding != source && binding->pointer)
        move_out = true;
    }
    assignment_target_ = target_name;
    ExprInfo info = eval(value, move_out);
    assignment_target_.clear();
    if (binding == nullptr) return;
    if (binding->pointer) {
      binding->non_null = info.is_nullptr ? Tri::No : info.non_null;
      binding->alias_of = info.alias_of;
      binding->target_object = info.target_object;
      binding->target_unknown_lifetime = info.target_unknown_lifetime;
      binding->capacity = info.capacity;
      binding->capacity_known = info.capacity_known;
      binding->family = info.family;
      binding->origin_param = info.origin_param;
      binding->owned_pointer = info.owned_pointer;
      binding->writable = info.writable;
      binding->moved = Tri::No;
    } else {
      binding->non_null = Tri::Yes;
      binding->writable = binding->immutable ? Tri::No : Tri::Yes;
      binding->moved = Tri::No;
      if (info.uninit_aggregate) {
        binding->uninit = true;
        binding->uninit_fields.clear();
        binding->initialized_fields.clear();
        vector<string> names;
        add_field_names(binding->type, names);
        if (names.empty() && value.kind() == Expr::Kind::StructInit) {
          find_struct_field_names(
              static_cast<const StructInitExpr&>(value).struct_name(), names);
        }
        for (const string& field : names)
          binding->uninit_fields.insert(field);
        if (binding->uninit_fields.empty()) binding->uninit = false;
      } else if (binding->uninit || !binding->uninit_fields.empty()) {
        binding->uninit = false;
        binding->uninit_fields.clear();
        binding->initialized_fields.clear();
      }
    }
    return;
  }
  check_lvalue_write(target, false);
  eval(value, false);
}

void FunctionAnalyzer::analyze_return(const ReturnStmt& statement) {
  if (!statement.has_value() || statement.value() == nullptr) {
    state_.terminated = true;
    return;
  }
  const Expr& value = *statement.value();
  const SourceLocation location =
      value.location().is_valid() ? value.location() : statement.location();
  const string source = "return " + expr_text(value);
  if (!statement.implicit_promotion_name().empty()) {
    emit_obligation(ObligationKind::MemoryLifetime, location, source,
                    ProofState::Proven, "", "implicit_promotion",
                    "promoted to owned storage",
                    "the local aggregate is promoted to owned storage at this "
                    "return, so the returned pointer outlives the frame",
                    "no action needed", -1);
    state_.terminated = true;
    return;
  }
  const Type return_type = function_.return_type();
  if (!return_type.is_pointer()) {
    // The scalar result itself carries no pointer lifetime, but the expression
    // producing it can still dereference or index memory.
    eval(value, false);
    state_.terminated = true;
    return;
  }
  ExprInfo info = eval(value, false);
  const bool owned_return =
      return_type.is_owned_pointer() || return_type.is_shared_pointer();
  ProofState state = ProofState::Proven;
  string category;
  string rule = "return_lifetime";
  string inferred = "origin=" +
                    (info.origin_param.empty() ? string("<none>")
                                               : info.origin_param) +
                    " target=" +
                    (info.target_object.empty() ? string("<unknown>")
                                                : info.target_object);
  string explanation;
  string guidance = "no action needed";
  if (!info.is_pointer) {
    if (owned_return) {
      state = ProofState::Unproven;
      category = "lifetime_unknown";
      rule = "return_pointer_unknown";
      explanation = "the returned value is not a tracked pointer";
      guidance = "return a pointer produced by an allocation or a contract";
    } else {
      explanation = "scalar return carries no pointer lifetime";
    }
  } else if (!return_borrow_parameter_.empty()) {
    if (!info.origin_param.empty() &&
        info.origin_param == return_borrow_parameter_) {
      rule = "return_borrow_contract";
      explanation =
          "returned pointer derives from the contracted borrow parameter '" +
          return_borrow_parameter_ + "'";
    } else {
      state = ProofState::Contradicted;
      category = "lifetime_unknown";
      rule = "return_borrow_contract_violation";
      explanation =
          "returned pointer does not derive from the contracted borrow "
          "parameter '" +
          return_borrow_parameter_ + "'";
      guidance = "return a pointer derived from '" + return_borrow_parameter_ +
                 "' or remove the borrow contract";
    }
  } else if (!info.target_object.empty() &&
             info.target_object.rfind("local:", 0) == 0) {
    state = ProofState::Contradicted;
    category = "dangling_pointer";
    rule = "return_local_address";
    explanation = "returning a pointer to local object '" + info.target_object +
                  "' leaves a dangling pointer after the function returns";
    guidance =
        "return an owned allocation or caller-provided storage instead";
  } else if (info.family == "borrowed" || info.is_borrow_param ||
             (!info.target_object.empty() &&
              info.target_object.rfind("borrow:", 0) == 0)) {
    state = ProofState::Contradicted;
    category = "dangling_pointer";
    rule = "borrow_escapes_without_contract";
    explanation =
        "a borrowed reference would escape the function without a borrow "
        "contract";
    guidance = "declare the returned borrow parameter in the function contract "
               "or return owned storage";
  } else if (owned_return &&
             (info.owned_pointer || info.family == "owned" ||
              info.family == "shared" ||
              (!info.target_object.empty() &&
               info.target_object.rfind("alloc:", 0) == 0))) {
    rule = "owned_return";
    explanation =
        "the returned owned or shared allocation transfers ownership to the "
        "caller";
  } else if (info.target_unknown_lifetime || info.target_object.empty()) {
    state = ProofState::Unproven;
    category = "lifetime_unknown";
    rule = "unknown_pointer_origin";
    explanation =
        "the returned pointer cannot be traced to a live allocation or a "
        "contracted borrow parameter";
    guidance =
        "return memory allocated with memory.allocate or "
        "memory.shared_allocate, or add a borrow contract";
  } else {
    rule = "allocation_outlives_frame";
    explanation =
        "the returned pointer targets storage that outlives this frame";
  }
  if (info.is_pointer && state == ProofState::Proven &&
      !info.target_object.empty()) {
    const Tri alive = object_alive(info.target_object);
    if (alive == Tri::No) {
      state = ProofState::Contradicted;
      category = "use_after_free";
      rule = "return_freed_pointer";
      explanation = "the returned pointer targets object '" +
                    info.target_object + "', which was already released";
      guidance = "allocate new storage before returning";
    } else if (alive == Tri::Maybe) {
      state = ProofState::Unproven;
      category = "lifetime_unknown";
      rule = "return_lifetime_unknown";
      explanation = "the lifetime of target object '" + info.target_object +
                    "' is not known at this return";
      guidance = "return a pointer whose allocation outlives the function";
    }
  }
  emit_obligation(ObligationKind::MemoryLifetime, location, source, state,
                  category, rule, inferred, explanation, guidance, -1);
  state_.terminated = true;
}

void FunctionAnalyzer::check_lvalue_write(const Expr& target,
                                          bool read_first) {
  switch (target.kind()) {
    case Expr::Kind::Name: {
      const string& target_name = static_cast<const NameExpr&>(target).name();
      Binding* binding = state_.find(target_name);
      if (binding != nullptr && binding->pointer) {
        if (binding->moved == Tri::Yes) {
          emit_obligation(
              ObligationKind::MemoryOwnership, target.location(),
              expr_text(target), ProofState::Contradicted, "use_after_move",
              "write_to_moved_owner", "moved=yes",
              "the owned pointer binding '" + target_name +
                  "' was moved and is no longer live",
              "use the binding it was moved into, or reassign this binding "
              "first",
              -1);
        } else if (binding->moved == Tri::Maybe) {
          emit_obligation(
              ObligationKind::MemoryOwnership, target.location(),
              expr_text(target), ProofState::Unproven, "use_after_move",
              "write_to_maybe_moved_owner", "moved=maybe",
              "the owned pointer binding '" + target_name +
                  "' may have been moved on this path",
              "reassign the binding before using it again", -1);
        }
      }
      (void)read_first;
      return;
    }
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(target);
      if (unary.op() == UnaryOp::Dereference) {
        analyze_deref(unary, true);
        return;
      }
      eval(target, false);
      return;
    }
    case Expr::Kind::Index:
      analyze_index(static_cast<const IndexExpr&>(target), true);
      return;
    case Expr::Kind::MemberAccess:
      analyze_member(static_cast<const MemberAccessExpr&>(target), true);
      return;
    case Expr::Kind::Cast:
      check_lvalue_write(static_cast<const CastExpr&>(target).operand(),
                         read_first);
      return;
    default:
      eval(target, false);
      return;
  }
}

void FunctionAnalyzer::check_pointer_access(const ExprInfo& pointer,
                                            const SourceLocation& location,
                                            const string& source, bool write) {
  if (!pointer.is_pointer) return;
  const string non_null_text = pointer.non_null == Tri::Yes
                                   ? "yes"
                                   : (pointer.non_null == Tri::No ? "no"
                                                                  : "unknown");
  const string target_text =
      pointer.target_object.empty() ? string("<unknown>")
                                    : pointer.target_object;
  const string inferred =
      "non_null=" + non_null_text + " target=" + target_text;
  if (pointer.non_null == Tri::Yes) {
    emit_obligation(ObligationKind::MemoryNullability, location, source,
                    ProofState::Proven, "", "non_null_pointer", inferred,
                    "the pointer is known to be non-null on this path",
                    "no action needed", -1);
  } else if (pointer.non_null == Tri::No) {
    emit_obligation(ObligationKind::MemoryNullability, location, source,
                    ProofState::Contradicted, "null_dereference",
                    "null_pointer_dereference", inferred,
                    "the pointer is definitely null on this path",
                    "check the pointer against nullptr before dereferencing "
                    "it",
                    -1);
  } else {
    emit_obligation(ObligationKind::MemoryNullability, location, source,
                    ProofState::Unproven, "null_dereference",
                    "nullability_unknown", inferred,
                    "the pointer may be null on this path",
                    "guard the access with an 'is not nullptr' check or use a "
                    "non-null pointer",
                    -1);
  }
  if (!pointer.target_object.empty()) {
    const Tri alive = object_alive(pointer.target_object);
    if (alive == Tri::Yes) {
      emit_obligation(ObligationKind::MemoryLifetime, location, source,
                      ProofState::Proven, "", "live_object", inferred,
                      "the target object is live at this access",
                      "no action needed", -1);
    } else if (alive == Tri::No) {
      emit_obligation(ObligationKind::MemoryLifetime, location, source,
                      ProofState::Contradicted, "use_after_free",
                      "access_to_dead_object", inferred,
                      "the target object was released or left its scope before "
                      "this access",
                      "do not access memory after its owner released it", -1);
    } else {
      emit_obligation(ObligationKind::MemoryLifetime, location, source,
                      ProofState::Unproven, "lifetime_unknown",
                      "lifetime_unknown", inferred,
                      "the target object's lifetime is not known on this path",
                      "derive the pointer from a live local, an allocation, or "
                      "a borrow parameter",
                      -1);
    }
  } else {
    emit_obligation(ObligationKind::MemoryLifetime, location, source,
                    ProofState::Unproven, "lifetime_unknown",
                    "unknown_pointer_origin", inferred,
                    "the pointer's storage has no tracked allocation or "
                    "borrow origin",
                    "derive the pointer from a local, a tracked allocation, "
                    "or a borrow parameter with a contract",
                    -1);
  }
  if (write) {
    if (pointer.writable == Tri::Yes) {
      emit_obligation(ObligationKind::MemoryPermission, location, source,
                      ProofState::Proven, "", "writable_access", inferred,
                      "the storage is writable on this path",
                      "no action needed", -1);
    } else if (pointer.writable == Tri::No) {
      emit_obligation(ObligationKind::MemoryPermission, location, source,
                      ProofState::Contradicted, "write_to_readonly",
                      "readonly_pointer_write", inferred,
                      "the storage is reachable only through a read-only "
                      "borrow or immutable binding",
                      "write through a mutable borrow or a mutable binding",
                      -1);
    } else {
      emit_obligation(ObligationKind::MemoryPermission, location, source,
                      ProofState::Unproven, "permission_unknown",
                      "permission_unknown", inferred,
                      "write permission for the storage is not known on this "
                      "path",
                      "write through a mutable binding or a mutable borrow",
                      -1);
    }
  }
}

ExprInfo FunctionAnalyzer::analyze_deref(const UnaryExpr& unary, bool write) {
  ExprInfo pointer = eval(unary.operand(), false);
  const string source = "*" + expr_text(unary.operand());
  check_pointer_access(pointer, unary.location(), source, write);
  ExprInfo info;
  info.expr = &unary;
  info.type =
      unary.type().is_valid() ? unary.type() : pointer.type.element_type();
  info.type_known = info.type.is_valid();
  info.is_pointer = info.type.is_pointer();
  info.non_null = Tri::Yes;
  info.writable = pointer.writable;
  info.target_object = pointer.target_object;
  info.family = pointer.family;
  return info;
}

ExprInfo FunctionAnalyzer::analyze_index(const IndexExpr& index, bool write) {
  const Expr& base_expr = index.base();
  const Type base_type = base_expr.type();
  ExprInfo base = eval(base_expr, false);
  eval(index.index(), false);
  const string source = expr_text(index);
  ExprInfo info;
  info.expr = &index;
  info.type =
      index.type().is_valid() ? index.type() : base_type.element_type();
  info.type_known = info.type.is_valid();
  info.is_pointer = info.type.is_pointer();
  info.non_null = Tri::Yes;

  auto emit_permission = [&](Tri writable) {
    if (writable == Tri::Yes) {
      emit_obligation(ObligationKind::MemoryPermission, index.location(),
                      source, ProofState::Proven, "", "writable_access",
                      "writable=yes",
                      "the indexed storage is writable on this path",
                      "no action needed", -1);
    } else if (writable == Tri::No) {
      emit_obligation(ObligationKind::MemoryPermission, index.location(),
                      source, ProofState::Contradicted, "write_to_readonly",
                      "readonly_pointer_write", "writable=no",
                      "the indexed storage is immutable on this path",
                      "write through a mutable binding, a mutable borrow, or a "
                      "mutable pointer",
                      -1);
    } else {
      emit_obligation(ObligationKind::MemoryPermission, index.location(),
                      source, ProofState::Unproven, "permission_unknown",
                      "permission_unknown", "writable=unknown",
                      "write permission for the indexed storage is not known "
                      "on this path",
                      "write through a mutable binding, a mutable borrow, or a "
                      "mutable pointer",
                      -1);
    }
  };

  if (base_type.is_array()) {
    const long long bound = static_cast<long long>(base_type.array_length());
    emit_bounds(base, bound, index, bound);
    if (write) emit_permission(base.writable);
  } else if (base_type.is_pointer()) {
    check_pointer_access(base, index.location(), source, write);
    if (base.capacity_known) {
      emit_bounds(base, base.capacity, index, base.capacity);
    } else {
      emit_obligation(ObligationKind::MemoryBounds, index.location(), source,
                      ProofState::Unproven, "out_of_bounds", "bounds_unknown",
                      "bound=unknown",
                      "the number of elements in the pointer's storage is not "
                      "statically known",
                      "index a fixed-size array or allocate a statically known "
                      "element count",
                      -1);
    }
  } else if (base_type.is_array_view() || base_type.is_dynamic_array() ||
             base_type.is_owned_array()) {
    emit_obligation(ObligationKind::MemoryBounds, index.location(), source,
                    ProofState::Unproven, "out_of_bounds",
                    "bounds_runtime_capacity", "bound=dynamic",
                    "the container length is only known at runtime",
                    "index a fixed-size array or guard the index against the "
                    "container length",
                    -1);
    if (write) emit_permission(base.writable);
  }
  return info;
}

void FunctionAnalyzer::emit_bounds(const ExprInfo& base, long long capacity,
                                   const IndexExpr& index,
                                   long long static_bound) {
  (void)base;
  (void)capacity;
  const Expr& position = index.index();
  bool constant = false;
  long long value = 0;
  if (position.kind() == Expr::Kind::IntegerLiteral) {
    const auto& literal = static_cast<const IntegerLiteralExpr&>(position);
    if (!literal.is_null_pointer()) {
      constant = true;
      value = literal.value();
    }
  }
  const string source = expr_text(index);
  const string bound_text =
      static_bound >= 0 ? std::to_string(static_bound) : string("unknown");
  const string inferred =
      "index=" +
      (constant ? std::to_string(value) : string("unknown")) +
      " bound=" + bound_text;
  if (constant && static_bound >= 0) {
    if (value >= 0 && value < static_bound) {
      emit_obligation(ObligationKind::MemoryBounds, index.location(), source,
                      ProofState::Proven, "", "constant_index_in_bounds",
                      inferred,
                      "the constant index is inside the statically known "
                      "bound",
                      "no action needed", static_bound);
    } else {
      emit_obligation(ObligationKind::MemoryBounds, index.location(), source,
                      ProofState::Contradicted, "out_of_bounds",
                      "constant_index_out_of_bounds", inferred,
                      "the constant index is outside the statically known "
                      "bound",
                      "use an index in [0, " + bound_text + ")",
                      static_bound);
    }
  } else if (static_bound >= 0) {
    emit_obligation(ObligationKind::MemoryBounds, index.location(), source,
                    ProofState::Unproven, "out_of_bounds", "bounds_unknown_index",
                    inferred,
                    "the index value is not statically known to be within the "
                    "bound",
                    "guard the index against the bound or use a constant index",
                    static_bound);
  } else {
    emit_obligation(ObligationKind::MemoryBounds, index.location(), source,
                    ProofState::Unproven, "out_of_bounds",
                    "bounds_unknown_capacity", inferred,
                    "the storage bound is not statically known",
                    "index a fixed-size array or allocate a statically known "
                    "element count",
                    -1);
  }
}

ExprInfo FunctionAnalyzer::analyze_member(const MemberAccessExpr& member,
                                          bool write) {
  ExprInfo info;
  info.expr = &member;
  if (member.is_enum_variant() || member.is_adt_unit_variant()) {
    info.type = member.type();
    info.type_known = info.type.is_valid();
    return info;
  }
  const Expr& base_expr = member.base();
  ExprInfo base = eval(base_expr, false);
  info.type = member.type().is_valid() ? member.type() : base.type;
  info.type_known = info.type.is_valid();
  info.is_pointer = info.type.is_pointer();
  info.non_null = Tri::Yes;
  if (base.is_pointer ||
      (base_expr.type().is_valid() && base_expr.type().is_pointer())) {
    check_pointer_access(base, member.location(), expr_text(member), write);
  }
  const string place = place_of(base_expr);
  if (!place.empty() && place.rfind("local:", 0) == 0) {
    string root_name = place.substr(6);
    const std::size_t cut = root_name.find_first_of(".[");
    if (cut != string::npos) root_name.resize(cut);
    Binding* root = state_.find(root_name);
    if (root != nullptr && !root->pointer &&
        (root->uninit || !root->uninit_fields.empty() ||
         !root->initialized_fields.empty())) {
      const string field = member.is_tuple_access()
                               ? std::to_string(member.tuple_index())
                               : member.member();
      const string source = expr_text(member);
      if (write) {
        if (root->uninit_fields.erase(field) != 0)
          root->initialized_fields.insert(field);
        if (root->uninit_fields.empty()) root->uninit = false;
      } else if (root->uninit_fields.count(field) != 0 &&
                 root->initialized_fields.count(field) == 0) {
        emit_obligation(ObligationKind::MemoryInitialization,
                        member.location(), source, ProofState::Contradicted,
                        "uninitialized_read", "read_uninitialized_field",
                        "field=" + field + " uninit=yes",
                        "field '" + field + "' of '" + root_name +
                            "' is read before it is initialized",
                        "assign the field before reading it", -1);
      } else {
        emit_obligation(ObligationKind::MemoryInitialization,
                        member.location(), source, ProofState::Proven, "",
                        "initialized_field",
                        "field=" + field + " uninit=no",
                        "field '" + field + "' of '" + root_name +
                            "' is initialized before this read",
                        "no action needed", -1);
      }
    }
  }
  return info;
}

ExprInfo FunctionAnalyzer::analyze_address_of(const UnaryExpr& unary) {
  const Expr& operand = unary.operand();
  eval(operand, false);
  const string place = place_of(operand);
  ExprInfo info;
  info.expr = &unary;
  info.type = unary.type().is_valid() ? unary.type()
                                      : Type::pointer_type(operand.type());
  info.type_known = info.type.is_valid();
  info.is_pointer = true;
  info.non_null = Tri::Yes;
  info.alias_of = place;
  Tri writable = Tri::Yes;
  long long capacity = 1;
  bool capacity_known = false;
  if (!place.empty() && place.rfind("local:", 0) == 0) {
    string root_name = place.substr(6);
    const std::size_t cut = root_name.find_first_of(".[");
    if (cut != string::npos) root_name.resize(cut);
    const Binding* root = state_.find(root_name);
    if (root != nullptr) {
      writable = root->immutable ? Tri::No : root->writable;
      if (root->type.is_array()) {
        capacity = static_cast<long long>(root->type.array_length());
        capacity_known = true;
      } else if (root->type.is_valid() && !root->pointer) {
        capacity = 1;
        capacity_known = true;
      }
      if (place.find('.') != string::npos || place.find('[') != string::npos) {
        capacity = 1;
        capacity_known = true;
      }
    }
    const string root_key = root_object_of(place);
    if (!root_key.empty()) info.target_object = root_key;
  }
  bool conflict = false;
  for (const auto& scope : state_.scopes) {
    for (const auto& entry : scope) {
      const Binding& binding = entry.second;
      if (!binding.pointer || binding.alias_of.empty() ||
          binding.alias_of != place)
        continue;
      if (binding.moved == Tri::Yes) continue;
      if (!assignment_target_.empty() &&
          binding.place == "local:" + assignment_target_)
        continue;
      conflict = true;
    }
  }
  const string source = "&" + expr_text(operand);
  const string inferred =
      "place=" + (place.empty() ? string("<unknown>") : place);
  if (conflict) {
    emit_obligation(ObligationKind::MemoryAliasing, unary.location(), source,
                    ProofState::Contradicted, "aliasing_violation",
                    "alias_conflict", inferred,
                    "an exclusive pointer to '" + place +
                        "' is already live; taking a second address alias "
                        "violates unique ownership of the storage",
                    "drop or move the existing pointer before taking another "
                    "address of the same place",
                    -1);
  } else {
    emit_obligation(ObligationKind::MemoryAliasing, unary.location(), source,
                    ProofState::Proven, "", "unique_alias", inferred,
                    "the address of '" + place +
                        "' has no other live pointer alias",
                    "no action needed", -1);
  }
  info.writable = writable;
  info.capacity = capacity;
  info.capacity_known = capacity_known;
  return info;
}

ExprInfo FunctionAnalyzer::analyze_binary(const BinaryExpr& binary) {
  ExprInfo info;
  info.expr = &binary;
  info.type = binary.type().is_valid() ? binary.type() : Type::bool_type();
  info.type_known = info.type.is_valid();
  const BinaryOp op = binary.op();
  if (op == BinaryOp::LogicalAnd) {
    eval(binary.lhs(), false);
    const State base = state_;
    apply_null_facts(state_, null_facts_for(binary.lhs(), true));
    eval(binary.rhs(), false);
    const State rhs_state = state_;
    state_ = base;
    apply_null_facts(state_, null_facts_for(binary.lhs(), false));
    const State skip_state = state_;
    state_ = merge_states(base, rhs_state, skip_state);
    state_.terminated = false;
    return info;
  }
  if (op == BinaryOp::LogicalOr) {
    eval(binary.lhs(), false);
    const State base = state_;
    apply_null_facts(state_, null_facts_for(binary.lhs(), false));
    eval(binary.rhs(), false);
    const State rhs_state = state_;
    state_ = base;
    apply_null_facts(state_, null_facts_for(binary.lhs(), true));
    const State skip_state = state_;
    state_ = merge_states(base, rhs_state, skip_state);
    state_.terminated = false;
    return info;
  }
  const ExprInfo lhs = eval(binary.lhs(), false);
  const ExprInfo rhs = eval(binary.rhs(), false);
  if (lhs.is_const_int && rhs.is_const_int) {
    const long long a = lhs.const_int;
    const long long b = rhs.const_int;
    bool folded = true;
    long long out = 0;
    switch (op) {
      case BinaryOp::Add: out = a + b; break;
      case BinaryOp::Subtract: out = a - b; break;
      case BinaryOp::Multiply: out = a * b; break;
      case BinaryOp::Divide:
        if (b == 0)
          folded = false;
        else
          out = a / b;
        break;
      default: folded = false; break;
    }
    if (folded) {
      info.is_const_int = true;
      info.const_int = out;
    }
  }
  return info;
}

ExprInfo FunctionAnalyzer::analyze_cast(const CastExpr& cast) {
  ExprInfo inner = eval(cast.operand(), false);
  ExprInfo info = inner;
  info.expr = &cast;
  info.type = cast.target_type().is_valid() ? cast.target_type() : cast.type();
  info.type_known = info.type.is_valid();
  info.is_pointer = info.type.is_pointer();
  if (info.is_pointer && !inner.is_pointer) {
    info.non_null = Tri::Maybe;
    info.target_object.clear();
    info.target_unknown_lifetime = true;
    info.alias_of.clear();
    info.capacity_known = false;
    info.capacity = -1;
    info.family.clear();
    info.owned_pointer = info.type.is_owned_pointer();
  }
  info.is_const_int = inner.is_const_int;
  info.const_int = inner.const_int;
  return info;
}

ExprInfo FunctionAnalyzer::analyze_conditional(
    const ConditionalExpr& conditional) {
  eval(conditional.condition(), false);
  ExprInfo info;
  info.expr = &conditional;
  info.type = conditional.type();
  if (conditional.condition().kind() == Expr::Kind::BoolLiteral) {
    const bool taken =
        static_cast<const BoolLiteralExpr&>(conditional.condition()).value();
    const ExprInfo chosen = eval(taken ? conditional.then_value()
                                       : conditional.else_value(),
                                 false);
    info = chosen;
    info.expr = &conditional;
    if (conditional.type().is_valid()) info.type = conditional.type();
    info.type_known = info.type.is_valid();
    return info;
  }
  const NullFacts then_facts = null_facts_for(conditional.condition(), true);
  const NullFacts else_facts = null_facts_for(conditional.condition(), false);
  const State base = state_;
  state_ = base;
  apply_null_facts(state_, then_facts);
  const ExprInfo a = eval(conditional.then_value(), false);
  const State then_state = state_;
  state_ = base;
  apply_null_facts(state_, else_facts);
  const ExprInfo b = eval(conditional.else_value(), false);
  const State else_state = state_;
  state_ = merge_states(base, then_state, else_state);
  state_.terminated = false;
  info.type_known = info.type.is_valid();
  info.is_pointer = info.type.is_pointer() || a.is_pointer || b.is_pointer;
  info.non_null = join_tri(a.non_null, b.non_null);
  info.is_nullptr = a.is_nullptr && b.is_nullptr;
  info.alias_of = a.alias_of == b.alias_of ? a.alias_of : "";
  info.target_object =
      a.target_object == b.target_object ? a.target_object : "";
  info.target_unknown_lifetime = a.target_unknown_lifetime ||
                                 b.target_unknown_lifetime ||
                                 a.target_object != b.target_object;
  info.capacity_known =
      a.capacity_known && b.capacity_known && a.capacity == b.capacity;
  info.capacity = info.capacity_known ? a.capacity : -1;
  info.family = a.family == b.family ? a.family : "";
  info.origin_param = a.origin_param == b.origin_param ? a.origin_param : "";
  info.owned_pointer = a.owned_pointer && b.owned_pointer;
  info.writable = join_tri(a.writable, b.writable);
  info.is_const_int =
      a.is_const_int && b.is_const_int && a.const_int == b.const_int;
  info.const_int = info.is_const_int ? a.const_int : 0;
  return info;
}

ExprInfo FunctionAnalyzer::unsupported_expression(const Expr& expr) {
  ExprInfo info;
  info.expr = &expr;
  info.type = expr.type();
  info.type_known = info.type.is_valid();
  info.is_pointer = info.type.is_pointer();
  info.non_null = Tri::Maybe;
  info.target_unknown_lifetime = info.is_pointer;
  if (info.is_pointer || expr_has_memory_op(expr)) {
    emit_obligation(
        ObligationKind::MemoryOwnership, expr.location(), expr_text(expr),
        ProofState::Unsupported, "unsupported_expression",
        "unsupported_expression", "unsupported",
        "expression form is outside the supported memory-safety subset",
        "rewrite the expression with supported operators or move the memory "
        "operation into a verified helper",
        -1);
    havoc_pointers(state_);
  }
  return info;
}

ExprInfo FunctionAnalyzer::eval(const Expr& expr, bool move_out) {
  ExprInfo info;
  info.expr = &expr;
  switch (expr.kind()) {
    case Expr::Kind::IntegerLiteral: {
      const auto& literal = static_cast<const IntegerLiteralExpr&>(expr);
      info.type = expr.type().is_valid() ? expr.type() : Type::int_type();
      info.type_known = true;
      if (literal.is_null_pointer()) {
        info.is_nullptr = true;
        info.non_null = Tri::No;
      } else {
        info.is_const_int = true;
        info.const_int = literal.value();
        info.non_null = Tri::Yes;
      }
      return info;
    }
    case Expr::Kind::BoolLiteral:
    case Expr::Kind::FloatLiteral:
    case Expr::Kind::CharLiteral:
    case Expr::Kind::StringLiteral: {
      info.type = expr.type();
      info.type_known = info.type.is_valid();
      info.non_null = Tri::Yes;
      return info;
    }
    case Expr::Kind::Name: {
      const auto& name_expr = static_cast<const NameExpr&>(expr);
      const string& name = name_expr.name();
      Binding* binding = state_.find(name);
      info.type = expr.type().is_valid()
                      ? expr.type()
                      : (binding != nullptr ? binding->type : Type::error());
      info.type_known = info.type.is_valid();
      if (binding == nullptr) {
        info.is_pointer = info.type.is_pointer();
        info.non_null = info.is_pointer ? Tri::Maybe : Tri::Yes;
        info.target_unknown_lifetime = info.is_pointer;
        return info;
      }
      info.is_pointer = binding->pointer;
      info.non_null = binding->non_null;
      info.is_borrow_param = binding->is_borrow_param;
      info.place = binding->place;
      info.alias_of = binding->alias_of;
      info.target_object = binding->target_object;
      info.target_unknown_lifetime = binding->target_unknown_lifetime;
      info.capacity = binding->capacity;
      info.capacity_known = binding->capacity_known;
      info.family = binding->family;
      info.origin_param = binding->origin_param;
      info.owned_pointer = binding->owned_pointer;
      info.writable = binding->writable;
      info.is_array = binding->type.is_array();
      if (binding->pointer) {
        if (move_out) {
          if (binding->moved == Tri::Yes) {
            emit_obligation(
                ObligationKind::MemoryOwnership, expr.location(), name,
                ProofState::Contradicted, "use_after_move",
                "move_from_moved_owner", "moved=yes",
                "the owned pointer binding '" + name +
                    "' was already moved and is no longer live",
                "move each owning binding once; reassign it before reusing it",
                -1);
          } else if (binding->moved == Tri::Maybe) {
            emit_obligation(
                ObligationKind::MemoryOwnership, expr.location(), name,
                ProofState::Unproven, "use_after_move",
                "move_from_maybe_moved_owner", "moved=maybe",
                "the owned pointer binding '" + name +
                    "' may already have been moved on this path",
                "use a single move path or reassign the binding first", -1);
          } else {
            emit_obligation(
                ObligationKind::MemoryOwnership, expr.location(), name,
                ProofState::Proven, "", "ownership_transfer", "moved=no",
                "moving the owned pointer transfers ownership to the "
                "destination",
                "no action needed", -1);
          }
          if (binding->moved != Tri::Yes) binding->moved = Tri::Yes;
        } else if (binding->moved == Tri::Yes) {
          emit_obligation(
              ObligationKind::MemoryOwnership, expr.location(), name,
              ProofState::Contradicted, "use_after_move",
              "read_of_moved_owner", "moved=yes",
              "the owned pointer binding '" + name +
                  "' was moved and is no longer live",
              "use the binding it was moved into, or reassign this binding",
              -1);
        } else if (binding->moved == Tri::Maybe) {
          emit_obligation(
              ObligationKind::MemoryOwnership, expr.location(), name,
              ProofState::Unproven, "use_after_move",
              "read_of_maybe_moved_owner", "moved=maybe",
              "the owned pointer binding '" + name +
                  "' may have been moved on this path",
              "reassign the binding before using it, or make the move "
              "unconditional",
              -1);
        }
      }
      return info;
    }
    case Expr::Kind::Index:
      return analyze_index(static_cast<const IndexExpr&>(expr), false);
    case Expr::Kind::MemberAccess:
      return analyze_member(static_cast<const MemberAccessExpr&>(expr),
                            false);
    case Expr::Kind::Call:
      return analyze_call(static_cast<const CallExpr&>(expr));
    case Expr::Kind::Cast:
      return analyze_cast(static_cast<const CastExpr&>(expr));
    case Expr::Kind::Conditional:
      return analyze_conditional(static_cast<const ConditionalExpr&>(expr));
    case Expr::Kind::Binary:
      return analyze_binary(static_cast<const BinaryExpr&>(expr));
    case Expr::Kind::Unary: {
      const auto& unary = static_cast<const UnaryExpr&>(expr);
      if (unary.op() == UnaryOp::AddressOf) return analyze_address_of(unary);
      if (unary.op() == UnaryOp::Dereference) return analyze_deref(unary, false);
      ExprInfo operand = eval(unary.operand(), false);
      info.type = expr.type().is_valid() ? expr.type() : operand.type;
      info.type_known = info.type.is_valid();
      info.non_null = Tri::Yes;
      if (unary.op() == UnaryOp::Negate && operand.is_const_int) {
        info.is_const_int = true;
        info.const_int = -operand.const_int;
      }
      return info;
    }
    case Expr::Kind::StructInit: {
      const auto& init = static_cast<const StructInitExpr&>(expr);
      for (const ExprPtr& positional : init.positional_inits())
        if (positional) eval(*positional, false);
      for (const auto& field : init.field_inits())
        if (field.second) eval(*field.second, false);
      info.type = expr.type();
      info.type_known = info.type.is_valid();
      info.uninit_aggregate = init.is_uninitialized();
      info.non_null = Tri::Yes;
      return info;
    }
    case Expr::Kind::ArrayLiteral: {
      for (const ExprPtr& element :
           static_cast<const ArrayLiteralExpr&>(expr).elements())
        if (element) eval(*element, false);
      info.type = expr.type();
      info.type_known = info.type.is_valid();
      info.is_array = true;
      info.non_null = Tri::Yes;
      return info;
    }
    case Expr::Kind::TupleLiteral: {
      for (const ExprPtr& element :
           static_cast<const TupleLiteralExpr&>(expr).elements())
        if (element) eval(*element, false);
      info.type = expr.type();
      info.type_known = info.type.is_valid();
      info.non_null = Tri::Yes;
      return info;
    }
    case Expr::Kind::Closure: {
      const auto& closure = static_cast<const ClosureExpr&>(expr);
      string capture_name;
      for (const ClosureExpr::Capture& capture : closure.captures()) {
        if (capture.type.is_pointer() || capture.non_escaping_reference) {
          capture_name = capture.name;
          break;
        }
      }
      info.type = expr.type();
      info.type_known = info.type.is_valid();
      info.non_null = Tri::Yes;
      if (!capture_name.empty()) {
        emit_obligation(
            ObligationKind::MemoryLifetime, closure.location(),
            "fn(...) capture '" + capture_name + "'",
            ProofState::Unsupported, "unsupported_expression",
            "closure_pointer_capture", "capture=" + capture_name,
            "the closure captures a pointer or borrowed reference; the "
            "memory-safety verifier does not model closure capture lifetimes",
            "pass the value explicitly as a parameter, or move the memory "
            "operation out of the closure",
            -1);
      }
      return info;
    }
    case Expr::Kind::Readonly:
      return eval(static_cast<const ReadonlyExpr&>(expr).operand(), move_out);
    case Expr::Kind::Old:
      return eval(static_cast<const OldExpr&>(expr).operand(), false);
    default:
      return unsupported_expression(expr);
  }
}

ExprInfo FunctionAnalyzer::analyze_call(const CallExpr& call) {
  ExprInfo info;
  info.expr = &call;
  info.type = call.type();
  info.type_known = info.type.is_valid();
  info.is_pointer = info.type.is_pointer();
  info.non_null = Tri::Maybe;
  string callee_name;
  if (call.callee_expr() != nullptr) {
    eval(*call.callee_expr(), false);
    callee_name = expr_text(*call.callee_expr());
  } else {
    callee_name =
        call.has_resolved_symbol() ? call.resolved_symbol() : call.callee();
  }
  const bool indirect =
      call.callee_expr() != nullptr || call.is_indirect_call();
  if (call.receiver() != nullptr) eval(*call.receiver(), false);

  string alloc_family;
  if (callee_name == "memory.allocate") alloc_family = "raw";
  else if (callee_name == "memory.manual_allocate") alloc_family = "manual";
  else if (callee_name == "memory.shared_allocate") alloc_family = "shared";
  else if (callee_name == "memory.secure_allocate" ||
           callee_name == "memory.secure_duplicate")
    alloc_family = "secure";
  else if (callee_name == "memory.arena_alloc") alloc_family = "arena";
  else if (callee_name == "memory.pool_alloc") alloc_family = "pool";
  const bool is_realloc = callee_name == "memory.reallocate";
  const bool is_alloc = !alloc_family.empty();
  const bool is_release =
      callee_name == "memory.deallocate" ||
      callee_name == "memory.manual_release" ||
      callee_name == "memory.shared_release" ||
      callee_name == "memory.secure_release";

  if (is_alloc || is_realloc || is_release ||
      callee_name.rfind("memory.", 0) == 0 ||
      callee_name.rfind("aggregate.", 0) == 0) {
    vector<ExprInfo> args;
    args.reserve(call.arguments().size());
    for (const ExprPtr& argument : call.arguments())
      args.push_back(argument ? eval(*argument, false) : ExprInfo{});
    if (is_release) {
      analyze_release(callee_name, call, args);
      info.non_null = Tri::Yes;
      return info;
    }
    if (is_alloc || is_realloc) {
      if (is_realloc && !args.empty() && !args[0].target_object.empty()) {
        auto old_object = state_.objects.find(args[0].target_object);
        if (old_object != state_.objects.end())
          old_object->second.alive = Tri::No;
      }
      long long bytes = -1;
      if (!args.empty() && args.back().is_const_int &&
          args.back().const_int >= 0)
        bytes = args.back().const_int;
      const Type element_type = call.has_generic_argument()
                                    ? call.generic_argument()
                                    : info.type.element_type();
      const long long element_size = type_size_bytes(element_type);
      long long capacity = -1;
      bool capacity_known = false;
      if (bytes >= 0) {
        if (element_size > 0) {
          capacity = bytes / element_size;
        } else {
          capacity = bytes;
        }
        capacity_known = true;
      }
      const string family =
          is_realloc
              ? (args.empty() || args[0].family.empty() ? string("raw")
                                                         : args[0].family)
              : alloc_family;
      const string key = "alloc:" + std::to_string(next_alloc_id_++);
      state_.objects[key] = ObjectState{Tri::Yes, family};
      info.is_pointer = true;
      if (!info.type.is_valid())
        info.type = Type::pointer_type(element_type);
      info.type_known = info.type.is_valid();
      info.non_null = is_realloc ? Tri::Maybe : Tri::Yes;
      info.target_object = key;
      info.family = family;
      info.capacity = capacity;
      info.capacity_known = capacity_known;
      info.owned_pointer = family == "raw" || family == "manual" ||
                           family == "shared" || family == "secure";
      info.writable = Tri::Yes;
      return info;
    }
    if (info.is_pointer) {
      info.non_null = Tri::Maybe;
      info.target_unknown_lifetime = true;
      info.writable = Tri::Yes;
    } else {
      info.non_null = Tri::Yes;
    }
    return info;
  }

  const FunctionDecl* declaration =
      indirect ? nullptr : lookup_declaration(callee_name);
  bool callee_verified = false;
  if (declaration != nullptr && declaration == &function_) {
    callee_verified = true;
  } else if (declaration != nullptr) {
    for (Program* program : programs_) {
      if (program == nullptr) continue;
      for (const FunctionVerification& other : program->verifications()) {
        if (other.function_symbol == callee_name ||
            other.function_name == declaration->name() ||
            (declaration->has_link_symbol() &&
             other.function_symbol == declaration->link_symbol())) {
          callee_verified = true;
          break;
        }
      }
      if (callee_verified) break;
    }
  }
  const bool external = indirect || declaration == nullptr ||
                        declaration->is_external() ||
                        !declaration->has_body() || !callee_verified;

  vector<ExprInfo> args;
  args.reserve(call.arguments().size());
  for (std::size_t i = 0; i < call.arguments().size(); ++i) {
    const ExprPtr& argument = call.arguments()[i];
    if (!argument) {
      args.push_back(ExprInfo{});
      continue;
    }
    bool move_out = false;
    if (!external && declaration != nullptr &&
        i < declaration->parameters().size()) {
      const Parameter& parameter = declaration->parameters()[i];
      if (!parameter.borrowed && parameter.type.is_pointer() &&
          (parameter.type.is_owned_pointer() ||
           parameter.type.is_shared_pointer()) &&
          argument->kind() == Expr::Kind::Name) {
        const Binding* source =
            state_.find(static_cast<const NameExpr&>(*argument).name());
        if (source != nullptr && source->owned_pointer) move_out = true;
      }
    }
    args.push_back(eval(*argument, move_out));
  }

  if (external) {
    bool any_pointer = false;
    for (const ExprInfo& argument : args) {
      if (argument.is_pointer || argument.is_array) any_pointer = true;
    }
    if (!is_memory_builtin(callee_name) && !indirect) {
      for (std::size_t i = 0; i < call.arguments().size(); ++i) {
        const ExprPtr& argument = call.arguments()[i];
        if (!argument) continue;
        const Type argument_type = argument->type();
        const bool pointer_like =
            argument_type.is_pointer() || argument_type.is_array_view() ||
            argument_type.is_owned_array() ||
            (i < args.size() && args[i].is_pointer);
        if (!pointer_like) continue;
        emit_obligation(
            ObligationKind::MemoryOwnership, call.location(),
            expr_text(call) + " [pointer argument " +
                std::to_string(i + 1) + "]",
            ProofState::Unsupported, "unverified_call", "unverified_call",
            "argument=" + std::to_string(i + 1),
            "call to '" + callee_name +
                "' crosses an external or unverified boundary with a "
                "pointer-like argument; the callee's memory obligations are "
                "not verified",
            "expose the callee with a verified contract or pass a value "
            "instead",
            -1);
      }
    } else if (indirect && any_pointer) {
      for (std::size_t i = 0; i < call.arguments().size(); ++i) {
        const ExprPtr& argument = call.arguments()[i];
        if (!argument) continue;
        const bool pointer_like =
            argument->type().is_pointer() || argument->type().is_array_view() ||
            argument->type().is_owned_array() ||
            (i < args.size() && args[i].is_pointer);
        if (!pointer_like) continue;
        emit_obligation(
            ObligationKind::MemoryOwnership, call.location(),
            expr_text(call) + " [pointer argument " +
                std::to_string(i + 1) + "]",
            ProofState::Unsupported, "unverified_call", "unverified_call",
            "argument=" + std::to_string(i + 1),
            "an indirect call passes a pointer-like argument; the callee's "
            "memory obligations are not verified",
            "call a named verified function or pass a value instead", -1);
      }
    }
    if (any_pointer) havoc_pointers(state_);
    if (info.is_pointer) {
      info.non_null = Tri::Maybe;
      info.target_unknown_lifetime = true;
      info.owned_pointer = info.type.is_owned_pointer() ||
                           info.type.is_shared_pointer();
      info.family = info.type.is_shared_pointer()
                        ? "shared"
                        : (info.type.is_owned_pointer() ? "owned" : "raw");
      if (info.owned_pointer) {
        const string key = "alloc:" + std::to_string(next_alloc_id_++);
        info.target_object = key;
        state_.objects[key] = ObjectState{Tri::Yes, info.family};
        info.target_unknown_lifetime = false;
        info.non_null = Tri::Yes;
      }
      info.writable = Tri::Yes;
    } else {
      info.non_null = Tri::Yes;
    }
    return info;
  }

  const Type return_type = declaration != nullptr ? declaration->return_type()
                                                  : Type::error();
  if (return_type.is_pointer()) {
    info.is_pointer = true;
    info.writable = Tri::Yes;
    info.owned_pointer = return_type.is_owned_pointer() ||
                         return_type.is_shared_pointer();
    if (info.owned_pointer) {
      const string family_name =
          return_type.is_shared_pointer() ? "shared" : "owned";
      const string key = "alloc:" + std::to_string(next_alloc_id_++);
      state_.objects[key] = ObjectState{Tri::Yes, family_name};
      info.target_object = key;
      info.family = family_name;
      info.non_null = Tri::Yes;
    } else {
      info.family = "raw";
      info.non_null = Tri::Yes;
      info.target_unknown_lifetime = true;
      const string& borrow_param = declaration->return_borrow_parameter();
      if (!borrow_param.empty()) {
        for (std::size_t i = 0;
             i < declaration->parameters().size() && i < args.size(); ++i) {
          if (declaration->parameters()[i].name != borrow_param) continue;
          const ExprInfo& source = args[i];
          info.target_object = source.target_object;
          info.target_unknown_lifetime = source.target_unknown_lifetime;
          info.origin_param = source.origin_param;
          info.alias_of = source.alias_of;
          info.capacity = source.capacity;
          info.capacity_known = source.capacity_known;
          info.family = source.family;
          info.non_null = source.non_null;
          info.writable = source.writable;
          info.owned_pointer = source.owned_pointer;
          break;
        }
      }
    }
  } else {
    info.non_null = Tri::Yes;
  }
  return info;
}

void FunctionAnalyzer::analyze_release(const string& callee,
                                       const CallExpr& call,
                                       const vector<ExprInfo>& args) {
  string expected = "raw";
  if (callee == "memory.manual_release") expected = "manual";
  else if (callee == "memory.shared_release") expected = "shared";
  else if (callee == "memory.secure_release") expected = "secure";
  const SourceLocation location = call.location();
  const string source =
      callee + "(" +
      (call.arguments().empty() ? string("")
                                : expr_text(*call.arguments()[0])) +
      ")";
  if (args.empty() || !args[0].is_pointer) return;
  const ExprInfo& pointer = args[0];
  const string target = pointer.target_object;
  const string inferred =
      "target=" + (target.empty() ? string("<unknown>") : target) +
      " family=" + expected;
  if (!target.empty()) {
    auto object = state_.objects.find(target);
    if (object == state_.objects.end()) {
      emit_obligation(
          ObligationKind::MemoryDeallocation, location, source,
          ProofState::Unproven, "deallocation_provenance_unknown",
          "unknown_allocation", inferred,
          "the released pointer's allocation is not tracked",
          "release a pointer obtained from the matching allocation function",
          -1);
      return;
    }
    const string object_family = object->second.family;
    if (object->second.alive == Tri::No) {
      emit_obligation(
          ObligationKind::MemoryDeallocation, location, source,
          ProofState::Contradicted, "double_free", "double_release", inferred,
          "the allocation '" + target + "' was already released on this path",
          "release each allocation exactly once", -1);
      return;
    }
    if (!object_family.empty() && object_family != expected) {
      emit_obligation(
          ObligationKind::MemoryDeallocation, location, source,
          ProofState::Contradicted, "invalid_free", "release_family_mismatch",
          inferred + " actual_family=" + object_family,
          "an allocation of family '" + object_family +
              "' cannot be released with '" + callee + "'",
          "use the release function that matches the allocation family", -1);
      return;
    }
    if (object->second.alive == Tri::Yes) {
      object->second.alive = Tri::No;
      emit_obligation(ObligationKind::MemoryDeallocation, location, source,
                      ProofState::Proven, "", "release_matches_owner", inferred,
                      "the release matches the live allocation owner",
                      "no action needed", -1);
    } else {
      emit_obligation(
          ObligationKind::MemoryDeallocation, location, source,
          ProofState::Unproven, "deallocation_provenance_unknown",
          "release_maybe_live", inferred,
          "the allocation '" + target +
              "' may already be released on this path",
          "make the release unconditional on paths where the allocation is "
          "live",
          -1);
    }
    return;
  }
  const bool borrowed =
      pointer.family == "borrowed" || pointer.is_borrow_param;
  if (borrowed || pointer.alias_of.rfind("local:", 0) == 0) {
    emit_obligation(
        ObligationKind::MemoryDeallocation, location, source,
        ProofState::Contradicted, "invalid_free",
        borrowed ? "release_of_borrow" : "release_of_stack_local", inferred,
        borrowed ? "a borrowed reference cannot be released"
                 : "a pointer to a local object cannot be released",
        borrowed
            ? "let the owner release the storage"
            : "release only heap allocations returned by an allocation "
              "function",
        -1);
    return;
  }
  emit_obligation(
      ObligationKind::MemoryDeallocation, location, source,
      ProofState::Unproven, "deallocation_provenance_unknown",
      "unknown_owner", inferred,
      "the released pointer's allocation provenance is not known",
      "release a pointer obtained from the matching allocation function", -1);
}

}  // namespace

struct MemorySafetyVerifier::Impl {
  DiagnosticEngine& diagnostics;
  std::unordered_map<std::string, const FunctionDecl*> symbol_declarations;
  std::unordered_map<const FunctionDecl*, std::string> declaration_symbols;
  std::size_t functions_analyzed = 0;
  std::size_t obligations_generated = 0;
  std::size_t runtime_enforced = 0;
  double elapsed_ms = 0.0;

  Impl(DiagnosticEngine& engine,
       std::unordered_map<std::string, const FunctionDecl*> symbols,
       std::unordered_map<const FunctionDecl*, std::string> declarations)
      : diagnostics(engine),
        symbol_declarations(std::move(symbols)),
        declaration_symbols(std::move(declarations)) {}

  std::size_t run(const std::vector<Program*>& programs);
};

std::size_t MemorySafetyVerifier::Impl::run(
    const std::vector<Program*>& programs) {
  (void)declaration_symbols;
  const auto start = std::chrono::steady_clock::now();
  for (Program* program : programs) {
    if (program == nullptr) continue;
    for (FunctionVerification& record : program->verifications()) {
      if (record.function_symbol.empty()) continue;
      const FunctionDecl* declaration = nullptr;
      auto found = symbol_declarations.find(record.function_symbol);
      if (found != symbol_declarations.end()) declaration = found->second;
      if (declaration == nullptr) {
        for (const std::unique_ptr<FunctionDecl>& candidate :
             program->functions()) {
          if (!candidate) continue;
          const std::string symbol = candidate->has_link_symbol()
                                         ? candidate->link_symbol()
                                         : candidate->name();
          if (symbol == record.function_symbol ||
              candidate->name() == record.function_name) {
            declaration = candidate.get();
            break;
          }
        }
      }
      if (declaration == nullptr || declaration->is_external() ||
          !declaration->has_body())
        continue;
      if (declaration->is_comptime() || declaration->is_async()) continue;
      FunctionAnalyzer analyzer(diagnostics, symbol_declarations, programs,
                                program, record, *declaration);
      analyzer.run();
      ++functions_analyzed;
      obligations_generated += analyzer.obligations_created();
      runtime_enforced += analyzer.runtime_enforced();
    }
  }
  const auto end = std::chrono::steady_clock::now();
  elapsed_ms =
      std::chrono::duration_cast<std::chrono::duration<double, std::milli>>(
          end - start)
          .count();
  return obligations_generated;
}

MemorySafetyVerifier::MemorySafetyVerifier(
    DiagnosticEngine& diagnostics,
    std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
    std::unordered_map<const FunctionDecl*, std::string> declaration_symbols)
    : impl_(std::make_unique<Impl>(diagnostics, std::move(symbol_declarations),
                                   std::move(declaration_symbols))) {}

MemorySafetyVerifier::~MemorySafetyVerifier() = default;

std::size_t MemorySafetyVerifier::run(std::vector<Program*> programs) {
  impl_->functions_analyzed = 0;
  impl_->obligations_generated = 0;
  impl_->runtime_enforced = 0;
  return impl_->run(programs);
}

std::size_t MemorySafetyVerifier::functions_analyzed() const {
  return impl_->functions_analyzed;
}

std::size_t MemorySafetyVerifier::obligations_generated() const {
  return impl_->obligations_generated;
}

std::size_t MemorySafetyVerifier::runtime_enforced() const {
  return impl_->runtime_enforced;
}

double MemorySafetyVerifier::elapsed_milliseconds() const {
  return impl_->elapsed_ms;
}

}  // namespace nve

}  // namespace nirq







