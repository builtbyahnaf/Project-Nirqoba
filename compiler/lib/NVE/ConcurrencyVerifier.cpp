// NVE Phase 11 (1.221-beta) concurrency verifier.

#include "nirqoba/NVE/ConcurrencyVerifier.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "nirqoba/Diagnostics/Diagnostic.h"

namespace nirq {
namespace nve {
namespace {

constexpr std::size_t kMaxAnalysisDepth = 64;

bool try_get_int_literal(const Expr* expr, std::int64_t& out) {
  if (expr == nullptr) return false;
  if (const auto* lit = dynamic_cast<const IntegerLiteralExpr*>(expr)) {
    out = static_cast<std::int64_t>(lit->value());
    return true;
  }
  if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
    if (unary->op() == UnaryOp::Negate) {
      std::int64_t inner = 0;
      if (try_get_int_literal(&unary->operand(), inner)) {
        out = -inner;
        return true;
      }
    }
  }
  if (const auto* cast = dynamic_cast<const CastExpr*>(expr)) {
    return try_get_int_literal(&cast->operand(), out);
  }
  return false;
}

bool is_known_pure_builtin(const std::string& sym) {
  static const std::unordered_set<std::string> kBuiltins = {
      "print",      "println",     "eprint",     "eprintln",
      "assert",     "panic",       "len",        "str",
      "toString",   "format",      "debug",      "sizeof",
      "min",        "max",         "abs",        "to_string"};
  return kBuiltins.count(sym) != 0;
}

std::string call_suffix(const std::string& sym) {
  const std::size_t dot = sym.find_last_of('.');
  if (dot == std::string::npos) return sym;
  return sym.substr(dot + 1);
}

std::string lock_key_from_expr(const Expr* expr) {
  if (expr == nullptr) return "";
  if (const auto* name = dynamic_cast<const NameExpr*>(expr)) {
    return name->name();
  }
  if (const auto* member = dynamic_cast<const MemberAccessExpr*>(expr)) {
    const std::string base = lock_key_from_expr(&member->base());
    if (!base.empty()) return base + "." + member->member();
  }
  if (const auto* cast = dynamic_cast<const CastExpr*>(expr)) {
    return lock_key_from_expr(&cast->operand());
  }
  if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
    if (unary->op() == UnaryOp::AddressOf ||
        unary->op() == UnaryOp::Dereference) {
      return lock_key_from_expr(&unary->operand());
    }
  }
  if (const auto* lit = dynamic_cast<const StringLiteralExpr*>(expr)) {
    return lit->value();
  }
  std::int64_t id = 0;
  if (try_get_int_literal(expr, id)) return "id:" + std::to_string(id);
  return "";
}

struct Access {
  std::string context;
  std::string fn_key;
  std::string key;
  bool is_write = false;
  bool atomic = false;
  std::unordered_set<std::string> excl_locks;
  std::unordered_set<std::string> read_locks;
  SourceLocation location;
};

struct ContextInfo {
  std::string id;
  std::string parent;
  std::string spawner_fn_key;
  std::string file;
  std::size_t spawn_offset = 0;
  std::size_t join_offset = std::numeric_limits<std::size_t>::max();
};

struct LockEdge {
  std::string from;
  std::string to;
  std::string fn_key;
  SourceLocation location;
};

struct Frame {
  const FunctionDecl* fn = nullptr;
  const Program* program = nullptr;
  std::string fn_key;
  std::unordered_map<std::string, std::string> alias;
  std::unordered_map<std::string, std::string> pointer_pointee;
  std::unordered_set<std::string> pointer_bindings;
  std::unordered_set<std::string> shared_locals;
  // Async state-machine fields (accessed as `self.<field>` in a lowered
  // coroutine resume body). Storage keys are per-invocation; pointer-typed
  // fields carry the pointee key passed to a launch call.
  std::unordered_map<std::string, std::string> self_fields;
  std::unordered_set<std::string> self_pointer_fields;
  std::unordered_map<std::string, std::string> self_pointer_pointee;
  bool async_machine = false;
  std::string self_machine_prefix;
};

struct Analysis {
  std::string context;
  std::unordered_set<std::string> held_excl;
  std::unordered_set<std::string> held_read;
  std::size_t depth = 0;
};

struct LockOrderMap {
  std::unordered_map<std::string, std::size_t> rank;
  bool has_order = false;
  void add(const LockOrderAnnotation& ann) {
    if (ann.locks.size() < 2) return;
    has_order = true;
    for (std::size_t i = 0; i < ann.locks.size(); ++i) {
      rank.emplace(ann.locks[i], i);
    }
  }
  bool has(const std::string& name) const { return rank.count(name) != 0; }
};

}  // namespace

struct ConcurrencyVerifier::Impl {
  DiagnosticEngine& diagnostics;
  std::unordered_map<std::string, const FunctionDecl*> symbol_declarations;
  std::unordered_map<const FunctionDecl*, std::string> declaration_symbols;
  std::unordered_map<const FunctionDecl*, const Program*> function_program;
  std::unordered_map<const FunctionDecl*, std::unordered_set<std::string>>
      shared_locals_by_function;
  std::unordered_map<std::string, ContextInfo> contexts;
  std::vector<Access> accesses;
  std::unordered_set<std::string> access_seen;
  std::vector<LockEdge> lock_edges;
  std::unordered_set<std::string> emitted;
  std::unordered_set<std::string> active_calls;
  std::unordered_set<std::string> reported_race_pairs;
  std::unordered_set<std::string> reported_cycles;
  std::vector<std::pair<LockOrderMap, SourceLocation>> declared_orders;
  std::unordered_map<std::string, std::string> spawned_handles;

  NvePolicy policy;
  std::size_t functions_analyzed = 0;
  std::size_t contradictions_reported = 0;
  std::size_t advisories_reported = 0;
  std::size_t races_detected = 0;
  std::size_t lock_cycles_detected = 0;
  double elapsed_ms = 0.0;

  Impl(DiagnosticEngine& diag,
       std::unordered_map<std::string, const FunctionDecl*> sym_decls,
       std::unordered_map<const FunctionDecl*, std::string> decl_syms)
      : diagnostics(diag),
        symbol_declarations(std::move(sym_decls)),
        declaration_symbols(std::move(decl_syms)) {}

  std::string fn_key_of(const FunctionDecl& fn) const {
    const auto it = declaration_symbols.find(&fn);
    if (it != declaration_symbols.end()) return it->second;
    return fn.has_link_symbol() ? fn.link_symbol() : fn.name();
  }

  void emit_error(const SourceLocation& loc, const std::string& message) {
    const std::string id = "E:" + loc.file + ":" + std::to_string(loc.offset) +
                           ":" + message;
    if (!emitted.insert(id).second) return;
    ++contradictions_reported;
    diagnostics.error(diag::kConcurrencyViolation, loc, message);
  }

  void emit_unproven(const SourceLocation& loc, const std::string& message) {
    const std::string id = "U:" + loc.file + ":" + std::to_string(loc.offset) +
                           ":" + message;
    if (!emitted.insert(id).second) return;
    if (policy.mode == NvePolicyMode::Enforce) {
      ++contradictions_reported;
      diagnostics.error(diag::kConcurrencyViolation, loc, message);
      return;
    }
    ++advisories_reported;
    const std::string limits =
        std::string(diag::kSecurityLimitsDisclosure) +
        " Concurrency verification is bounded by the documented shared-state, "
        "lock, atomic and scheduling model; it does not prove universal race "
        "freedom or deadlock freedom.";
    diagnostics.security_warning(
        diag::kSecurityAdvisoryConcurrency, loc, message,
        "Model the lock or atomic operation, or remove the unsupported "
        "construct from the @concurrency guarantee.",
        "Annotate sharing boundaries explicitly or use modeled primitives.",
        limits);
  }

  // ------------------------------------------------------------- pre-scan
  void scan_expr_shared(const Expr* expr,
                        std::unordered_set<std::string>& shared) {
    if (expr == nullptr) return;
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
      if (unary->op() == UnaryOp::AddressOf) {
        if (const auto* name =
                dynamic_cast<const NameExpr*>(&unary->operand())) {
          shared.insert(name->name());
        }
      }
      scan_expr_shared(&unary->operand(), shared);
      return;
    }
    if (const auto* closure = dynamic_cast<const ClosureExpr*>(expr)) {
      for (const auto& capture : closure->captures()) {
        shared.insert(capture.name);
      }
      if (closure->has_body()) scan_stmt_shared(&closure->body(), shared);
      return;
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(expr)) {
      for (const auto& arg : call->arguments()) {
        scan_expr_shared(arg.get(), shared);
      }
      if (call->receiver() != nullptr) {
        scan_expr_shared(call->receiver(), shared);
      }
      if (call->callee_expr() != nullptr) {
        scan_expr_shared(call->callee_expr(), shared);
      }
      return;
    }
    if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
      scan_expr_shared(&bin->lhs(), shared);
      scan_expr_shared(&bin->rhs(), shared);
      return;
    }
    if (const auto* cond = dynamic_cast<const ConditionalExpr*>(expr)) {
      scan_expr_shared(&cond->condition(), shared);
      scan_expr_shared(&cond->then_value(), shared);
      scan_expr_shared(&cond->else_value(), shared);
      return;
    }
    if (const auto* idx = dynamic_cast<const IndexExpr*>(expr)) {
      scan_expr_shared(&idx->base(), shared);
      scan_expr_shared(&idx->index(), shared);
      return;
    }
    if (const auto* mem = dynamic_cast<const MemberAccessExpr*>(expr)) {
      scan_expr_shared(&mem->base(), shared);
      return;
    }
    if (const auto* cast = dynamic_cast<const CastExpr*>(expr)) {
      scan_expr_shared(&cast->operand(), shared);
      return;
    }
    if (const auto* arr = dynamic_cast<const ArrayLiteralExpr*>(expr)) {
      for (const auto& elem : arr->elements()) {
        scan_expr_shared(elem.get(), shared);
      }
      return;
    }
    if (const auto* tup = dynamic_cast<const TupleLiteralExpr*>(expr)) {
      for (const auto& elem : tup->elements()) {
        scan_expr_shared(elem.get(), shared);
      }
      return;
    }
    if (const auto* init = dynamic_cast<const StructInitExpr*>(expr)) {
      for (const auto& field : init->field_inits()) {
        scan_expr_shared(field.second.get(), shared);
      }
      for (const auto& elem : init->positional_inits()) {
        scan_expr_shared(elem.get(), shared);
      }
      return;
    }
    if (const auto* launch = dynamic_cast<const LaunchExpr*>(expr)) {
      scan_expr_shared(&launch->call(), shared);
      return;
    }
    if (const auto* un = dynamic_cast<const AwaitExpr*>(expr)) {
      scan_expr_shared(&un->operand(), shared);
      return;
    }
    if (const auto* un = dynamic_cast<const PropagateExpr*>(expr)) {
      scan_expr_shared(&un->operand(), shared);
      return;
    }
    if (const auto* un = dynamic_cast<const ReadonlyExpr*>(expr)) {
      scan_expr_shared(&un->operand(), shared);
      return;
    }
    if (const auto* un = dynamic_cast<const OldExpr*>(expr)) {
      scan_expr_shared(&un->operand(), shared);
      return;
    }
    if (const auto* match = dynamic_cast<const MatchExpr*>(expr)) {
      scan_expr_shared(&match->subject(), shared);
      for (const auto& arm : match->arms()) {
        scan_expr_shared(arm.guard.get(), shared);
        scan_expr_shared(arm.body.get(), shared);
      }
      return;
    }
    if (const auto* is = dynamic_cast<const IsExpr*>(expr)) {
      scan_expr_shared(&is->subject(), shared);
      return;
    }
    if (const auto* attempt = dynamic_cast<const AttemptExpr*>(expr)) {
      if (attempt->form() == AttemptForm::Grouped) {
        scan_stmt_shared(&attempt->body(), shared);
      } else {
        scan_expr_shared(&attempt->subject(), shared);
      }
      for (const auto& arm : attempt->arms()) {
        scan_stmt_shared(arm.body.get(), shared);
      }
      return;
    }
  }

  void scan_stmt_shared(const Stmt* stmt,
                        std::unordered_set<std::string>& shared) {
    if (stmt == nullptr) return;
    if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
      for (const auto& child : block->statements()) {
        scan_stmt_shared(child.get(), shared);
      }
      return;
    }
    if (const auto* var = dynamic_cast<const VariableDeclarationStmt*>(stmt)) {
      scan_expr_shared(&var->initializer(), shared);
      return;
    }
    if (const auto* dst = dynamic_cast<const DestructuringStmt*>(stmt)) {
      scan_expr_shared(&dst->value(), shared);
      return;
    }
    if (const auto* assign = dynamic_cast<const AssignmentStmt*>(stmt)) {
      scan_expr_shared(&assign->target(), shared);
      scan_expr_shared(&assign->value(), shared);
      return;
    }
    if (const auto* assign = dynamic_cast<const CompoundAssignmentStmt*>(stmt)) {
      scan_expr_shared(&assign->target(), shared);
      scan_expr_shared(&assign->value(), shared);
      return;
    }
    if (const auto* expr = dynamic_cast<const ExprStmt*>(stmt)) {
      scan_expr_shared(&expr->expr(), shared);
      return;
    }
    if (const auto* ret = dynamic_cast<const ReturnStmt*>(stmt)) {
      if (ret->value() != nullptr) scan_expr_shared(ret->value(), shared);
      return;
    }
    if (const auto* ifs = dynamic_cast<const IfStmt*>(stmt)) {
      scan_expr_shared(&ifs->condition(), shared);
      scan_stmt_shared(&ifs->then_branch(), shared);
      if (ifs->has_else()) scan_stmt_shared(ifs->else_branch(), shared);
      return;
    }
    if (const auto* w = dynamic_cast<const WhileStmt*>(stmt)) {
      scan_expr_shared(&w->condition(), shared);
      scan_stmt_shared(&w->body(), shared);
      return;
    }
    if (const auto* d = dynamic_cast<const DoWhileStmt*>(stmt)) {
      scan_stmt_shared(&d->body(), shared);
      scan_expr_shared(&d->condition(), shared);
      return;
    }
    if (const auto* f = dynamic_cast<const ForStmt*>(stmt)) {
      if (f->has_initializer()) scan_stmt_shared(f->initializer(), shared);
      if (f->has_condition()) scan_expr_shared(f->condition(), shared);
      if (f->has_step()) scan_stmt_shared(f->step(), shared);
      scan_stmt_shared(&f->body(), shared);
      return;
    }
    if (const auto* f = dynamic_cast<const ForInStmt*>(stmt)) {
      scan_expr_shared(&f->container(), shared);
      scan_stmt_shared(&f->body(), shared);
      return;
    }
    if (const auto* sw = dynamic_cast<const SwitchStmt*>(stmt)) {
      scan_expr_shared(&sw->subject(), shared);
      for (const auto& c : sw->cases()) {
        scan_expr_shared(c.label.get(), shared);
        scan_expr_shared(c.guard.get(), shared);
        if (c.body) scan_stmt_shared(c.body.get(), shared);
      }
      return;
    }
    if (const auto* m = dynamic_cast<const MatchStmt*>(stmt)) {
      scan_expr_shared(&m->subject(), shared);
      for (const auto& arm : m->arms()) {
        scan_expr_shared(arm.guard.get(), shared);
        if (arm.body) scan_stmt_shared(arm.body.get(), shared);
      }
      return;
    }
    if (const auto* d = dynamic_cast<const DeferredCleanupStmt*>(stmt)) {
      scan_expr_shared(&d->expression(), shared);
      return;
    }
    if (const auto* t = dynamic_cast<const TaskScopeStmt*>(stmt)) {
      scan_stmt_shared(&t->body(), shared);
      return;
    }
    if (const auto* s = dynamic_cast<const StreamForStmt*>(stmt)) {
      scan_stmt_shared(&s->body(), shared);
      return;
    }
    if (const auto* t = dynamic_cast<const TimeoutStmt*>(stmt)) {
      scan_expr_shared(&t->duration(), shared);
      scan_stmt_shared(&t->body(), shared);
      return;
    }
    if (const auto* l = dynamic_cast<const LabelStmt*>(stmt)) {
      scan_stmt_shared(l->body(), shared);
      return;
    }
    if (const auto* r = dynamic_cast<const ResolveStmt*>(stmt)) {
      scan_expr_shared(&r->value(), shared);
      return;
    }
    if (const auto* f = dynamic_cast<const FallbackStmt*>(stmt)) {
      scan_expr_shared(&f->value(), shared);
      return;
    }
  }

  // --------------------------------------------------------- key resolution
  std::string local_key(const Frame& f, const std::string& name) const {
    return "local:" + f.fn_key + ":" + name;
  }

  std::string storage_key_of_name(const Frame& f, const std::string& name) const {
    const auto alias = f.alias.find(name);
    if (alias != f.alias.end()) return alias->second;
    if (f.shared_locals.count(name) != 0) return local_key(f, name);
    return "";
  }

  bool self_field_of(const Expr* expr, const Frame& f,
                     std::string& field) const {
    const auto* mem = dynamic_cast<const MemberAccessExpr*>(expr);
    if (mem == nullptr) return false;
    const auto* base = dynamic_cast<const NameExpr*>(&mem->base());
    if (base == nullptr || base->name() != "self") return false;
    if (!f.async_machine &&
        f.self_fields.count(mem->member()) == 0 &&
        f.self_pointer_fields.count(mem->member()) == 0 &&
        f.self_pointer_pointee.count(mem->member()) == 0) {
      return false;
    }
    field = mem->member();
    return true;
  }

  std::string pointee_key_of_name(const Frame& f, const std::string& name) const {
    const auto pp = f.pointer_pointee.find(name);
    if (pp != f.pointer_pointee.end()) return pp->second;
    const auto alias = f.alias.find(name);
    if (alias != f.alias.end()) return alias->second;
    if (f.shared_locals.count(name) != 0) {
      return "pointee:" + f.fn_key + ":" + name;
    }
    if (f.pointer_bindings.count(name) != 0) {
      return "pointee:" + f.fn_key + ":" + name;
    }
    return "";
  }

  std::string storage_key(const Expr* expr, const Frame& f) const {
    if (expr == nullptr) return "";
    if (const auto* name = dynamic_cast<const NameExpr*>(expr)) {
      return storage_key_of_name(f, name->name());
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
      if (unary->op() == UnaryOp::Dereference) {
        if (const auto* name =
                dynamic_cast<const NameExpr*>(&unary->operand())) {
          return pointee_key_of_name(f, name->name());
        }
        std::string field;
        if (self_field_of(&unary->operand(), f, field)) {
          const auto it = f.self_pointer_pointee.find(field);
          if (it != f.self_pointer_pointee.end()) return it->second;
        }
        const std::string inner = storage_key(&unary->operand(), f);
        if (!inner.empty()) return "pointee:" + inner;
      }
      if (unary->op() == UnaryOp::AddressOf) {
        return storage_key(&unary->operand(), f);
      }
      return "";
    }
    if (const auto* cast = dynamic_cast<const CastExpr*>(expr)) {
      return storage_key(&cast->operand(), f);
    }
    if (const auto* ro = dynamic_cast<const ReadonlyExpr*>(expr)) {
      return storage_key(&ro->operand(), f);
    }
    if (const auto* aw = dynamic_cast<const AwaitExpr*>(expr)) {
      return storage_key(&aw->operand(), f);
    }
    if (const auto* pr = dynamic_cast<const PropagateExpr*>(expr)) {
      return storage_key(&pr->operand(), f);
    }
    if (const auto* mem = dynamic_cast<const MemberAccessExpr*>(expr)) {
      {
        std::string field;
        if (self_field_of(expr, f, field)) {
          const auto it = f.self_fields.find(field);
          if (it != f.self_fields.end()) return it->second;
          if (f.async_machine) {
            return "machine:" + f.self_machine_prefix + ":" + field;
          }
        }
      }
      std::string base;
      if (const auto* base_name =
              dynamic_cast<const NameExpr*>(&mem->base())) {
        if (mem->is_deref_access() ||
            f.pointer_bindings.count(base_name->name()) != 0 ||
            f.pointer_pointee.count(base_name->name()) != 0) {
          base = pointee_key_of_name(f, base_name->name());
        }
        if (base.empty()) base = storage_key_of_name(f, base_name->name());
      } else {
        base = storage_key(&mem->base(), f);
      }
      if (base.empty()) return "";
      return base + "." + mem->member();
    }
    if (const auto* idx = dynamic_cast<const IndexExpr*>(expr)) {
      std::string base;
      if (const auto* base_name =
              dynamic_cast<const NameExpr*>(&idx->base())) {
        if (f.pointer_bindings.count(base_name->name()) != 0 ||
            f.pointer_pointee.count(base_name->name()) != 0) {
          base = pointee_key_of_name(f, base_name->name());
        }
        if (base.empty()) base = storage_key_of_name(f, base_name->name());
      } else {
        base = storage_key(&idx->base(), f);
      }
      if (base.empty()) return "";
      return base + "[]";
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(expr)) {
      const std::string sym = call_sym(*call);
      if (sym.find("allocate") != std::string::npos) {
        return "heap:" + f.fn_key + "@" + std::to_string(expr->location().offset);
      }
    }
    return "";
  }

  std::string address_target_key(const Expr* expr, const Frame& f) const {
    if (expr == nullptr) return "";
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
      if (unary->op() == UnaryOp::AddressOf) {
        return storage_key(&unary->operand(), f);
      }
      if (unary->op() == UnaryOp::Dereference) {
        return storage_key(expr, f);
      }
    }
    if (const auto* name = dynamic_cast<const NameExpr*>(expr)) {
      const auto pp = f.pointer_pointee.find(name->name());
      if (pp != f.pointer_pointee.end()) return pp->second;
      if (f.pointer_bindings.count(name->name()) != 0 ||
          f.alias.count(name->name()) != 0) {
        return pointee_key_of_name(f, name->name());
      }
    }
    {
      std::string field;
      if (self_field_of(expr, f, field)) {
        const auto it = f.self_pointer_pointee.find(field);
        if (it != f.self_pointer_pointee.end()) return it->second;
      }
    }
    const std::string key = storage_key(expr, f);
    if (!key.empty()) return key;
    return "";
  }

  bool has_shared_presence(const Expr* expr, const Frame& f) const {
    if (expr == nullptr) return false;
    const std::string key = storage_key(expr, f);
    if (!key.empty()) return true;
    const std::string addr = address_target_key(expr, f);
    if (!addr.empty()) return true;
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
      return has_shared_presence(&unary->operand(), f);
    }
    if (const auto* cast = dynamic_cast<const CastExpr*>(expr)) {
      return has_shared_presence(&cast->operand(), f);
    }
    if (const auto* mem = dynamic_cast<const MemberAccessExpr*>(expr)) {
      return has_shared_presence(&mem->base(), f);
    }
    if (const auto* idx = dynamic_cast<const IndexExpr*>(expr)) {
      return has_shared_presence(&idx->base(), f) ||
             has_shared_presence(&idx->index(), f);
    }
    if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
      return has_shared_presence(&bin->lhs(), f) ||
             has_shared_presence(&bin->rhs(), f);
    }
    if (const auto* cond = dynamic_cast<const ConditionalExpr*>(expr)) {
      return has_shared_presence(&cond->condition(), f) ||
             has_shared_presence(&cond->then_value(), f) ||
             has_shared_presence(&cond->else_value(), f);
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(expr)) {
      for (const auto& arg : call->arguments()) {
        if (has_shared_presence(arg.get(), f)) return true;
      }
      if (call->receiver() != nullptr &&
          has_shared_presence(call->receiver(), f)) {
        return true;
      }
    }
    if (const auto* arr = dynamic_cast<const ArrayLiteralExpr*>(expr)) {
      for (const auto& elem : arr->elements()) {
        if (has_shared_presence(elem.get(), f)) return true;
      }
    }
    if (const auto* tup = dynamic_cast<const TupleLiteralExpr*>(expr)) {
      for (const auto& elem : tup->elements()) {
        if (has_shared_presence(elem.get(), f)) return true;
      }
    }
    return false;
  }

  const FunctionDecl* resolve_callee(const CallExpr& call) const {
    if (!call.resolved_symbol().empty()) {
      const auto it = symbol_declarations.find(call.resolved_symbol());
      if (it != symbol_declarations.end()) return it->second;
    }
    if (!call.callee().empty()) {
      const auto it = symbol_declarations.find(call.callee());
      if (it != symbol_declarations.end()) return it->second;
    }
    return nullptr;
  }

  std::string call_sym(const CallExpr& call) const {
    if (!call.resolved_symbol().empty()) return call.resolved_symbol();
    return call.callee();
  }

  // ----------------------------------------------------------- access record
  void record_access(const Frame& f, const Analysis& ac, const std::string& key,
                     bool is_write, bool atomic, const SourceLocation& loc) {
    if (key.empty()) return;
    std::string sig = ac.context + "|" + f.fn_key + "|" + key + "|" +
                      (is_write ? "W" : "R") + "|" + (atomic ? "A" : "N") +
                      "|" + loc.file + ":" + std::to_string(loc.offset);
    for (const auto& l : ac.held_excl) sig += "|x" + l;
    for (const auto& l : ac.held_read) sig += "|r" + l;
    if (!access_seen.insert(sig).second) return;
    Access access;
    access.context = ac.context;
    access.fn_key = f.fn_key;
    access.key = key;
    access.is_write = is_write;
    access.atomic = atomic;
    access.excl_locks = ac.held_excl;
    access.read_locks = ac.held_read;
    access.location = loc;
    accesses.push_back(std::move(access));
  }

  // ------------------------------------------------------------- analysis
  void analyze_block(const BlockStmt& block, Frame& f, Analysis& ac) {
    std::vector<const DeferredCleanupStmt*> deferred;
    for (const auto& child : block.statements()) {
      if (const auto* deferred_stmt =
              dynamic_cast<const DeferredCleanupStmt*>(child.get())) {
        deferred.push_back(deferred_stmt);
        continue;
      }
      analyze_stmt(child.get(), f, ac);
    }
    for (auto it = deferred.rbegin(); it != deferred.rend(); ++it) {
      analyze_expr(&(*it)->expression(), f, ac, true);
    }
  }

  void handle_atomic_call(const CallExpr& call, Frame& f, Analysis& ac) {
    const std::string sym = call_sym(call);
    const std::string op = call_suffix(sym);
    const auto& args = call.arguments();
    const std::string target =
        args.empty() ? "" : address_target_key(args[0].get(), f);
    bool is_write = false;
    std::vector<std::size_t> order_indices;
    if (op == "load") {
      order_indices.push_back(1);
    } else if (op == "store" || op == "exchange") {
      is_write = true;
      order_indices.push_back(2);
    } else if (op == "compare_exchange") {
      is_write = true;
      order_indices.push_back(3);
      order_indices.push_back(4);
    } else if (op == "fetch_add" || op == "fetch_sub" ||
               op == "fetch_and" || op == "fetch_or" ||
               op == "fetch_xor") {
      is_write = true;
      order_indices.push_back(2);
    } else if (op == "fence") {
      order_indices.push_back(0);
    } else if (op == "is_lock_free") {
      for (const auto& arg : args) analyze_expr(arg.get(), f, ac, true);
      return;
    } else {
      emit_unproven(call.location(),
                    "unsupported atomic operation '" + sym +
                        "'; atomic memory model is incomplete under "
                        "@concurrency");
      for (const auto& arg : args) analyze_expr(arg.get(), f, ac, true);
      return;
    }

    bool first_order_valid = false;
    std::int64_t first_order = -1;
    for (std::size_t i = 0; i < order_indices.size(); ++i) {
      const std::size_t idx = order_indices[i];
      if (idx >= args.size()) continue;
      std::int64_t order = 0;
      if (!try_get_int_literal(args[idx].get(), order)) {
        emit_unproven(call.location(),
                      "non-constant memory order in '" + sym +
                          "' cannot be validated under @concurrency");
        continue;
      }
      if (order < 0 || order > 5) {
        emit_error(call.location(),
                   "invalid constant memory order " + std::to_string(order) +
                       " in '" + sym + "'; modeled orders are 0..5");
        continue;
      }
      if (i == 0) {
        first_order_valid = true;
        first_order = order;
      } else if (op == "compare_exchange") {
        const bool failure_forbidden = (order == 3 || order == 4);
        if (failure_forbidden || (first_order_valid && order > first_order)) {
          emit_error(call.location(),
                     "invalid compare_exchange failure memory order " +
                         std::to_string(order) + " in '" + sym + "'");
        }
      }
    }

    if (!target.empty()) {
      record_access(f, ac, target, is_write, true, call.location());
    } else {
      emit_unproven(call.location(),
                    "atomic operation '" + sym +
                        "' does not address a tracked shared location");
    }
    for (std::size_t i = 0; i < args.size(); ++i) {
      bool is_order = false;
      for (std::size_t idx : order_indices) {
        if (i == idx) is_order = true;
      }
      if (i == 0 || is_order) continue;
      analyze_expr(args[i].get(), f, ac, true);
    }
  }

  std::string lock_key_for(const Expr* expr, const Frame& f) const {
    if (expr == nullptr) return "";
    std::string field;
    if (self_field_of(expr, f, field)) {
      const auto pointee = f.self_pointer_pointee.find(field);
      if (pointee != f.self_pointer_pointee.end()) return pointee->second;
      const auto storage = f.self_fields.find(field);
      if (storage != f.self_fields.end()) return storage->second;
    }
    if (const auto* name = dynamic_cast<const NameExpr*>(expr)) {
      const auto pp = f.pointer_pointee.find(name->name());
      if (pp != f.pointer_pointee.end()) return pp->second;
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
      if (unary->op() == UnaryOp::Dereference ||
          unary->op() == UnaryOp::AddressOf) {
        const std::string inner = lock_key_for(&unary->operand(), f);
        if (!inner.empty()) return inner;
      }
    }
    if (const auto* mem = dynamic_cast<const MemberAccessExpr*>(expr)) {
      const std::string base = lock_key_for(&mem->base(), f);
      if (!base.empty()) return base + "." + mem->member();
    }
    return lock_key_from_expr(expr);
  }

  void handle_lock_acquire(const CallExpr& call, Frame& f, Analysis& ac,
                           bool exclusive, bool read_only, bool timed) {
    (void)timed;
    const std::string sym = call_sym(call);
    const std::string lock_key =
        lock_key_for(call.arguments().empty()
                         ? nullptr
                         : call.arguments()[0].get(),
                     f);
    const std::string key = lock_key.empty() && call.receiver() != nullptr
                                ? lock_key_for(call.receiver(), f)
                                : lock_key;
    if (key.empty()) {
      emit_unproven(call.location(),
                    "dynamic or unsupported lock key in '" + sym +
                        "'; lock ownership is unproven under @concurrency");
      for (const auto& arg : call.arguments()) {
        analyze_expr(arg.get(), f, ac, true);
      }
      if (call.receiver() != nullptr) {
        analyze_expr(call.receiver(), f, ac, false);
      }
      return;
    }
    if (ac.held_excl.count(key) != 0 || ac.held_read.count(key) != 0) {
      emit_error(call.location(),
                 "lock '" + key +
                     "' is re-acquired while already held; modeled locks are "
                     "non-recursive");
    } else {
      for (const auto& held : ac.held_excl) {
        lock_edges.push_back(LockEdge{held, key, f.fn_key, call.location()});
      }
      for (const auto& held : ac.held_read) {
        lock_edges.push_back(LockEdge{held, key, f.fn_key, call.location()});
      }
    }
    if (exclusive) {
      ac.held_excl.insert(key);
    } else if (read_only) {
      ac.held_read.insert(key);
    }
    for (std::size_t i = 1; i < call.arguments().size(); ++i) {
      analyze_expr(call.arguments()[i].get(), f, ac, true);
    }
    if (call.receiver() != nullptr && call.arguments().empty()) {
      analyze_expr(call.receiver(), f, ac, false);
    }
  }

  void handle_lock_release(const CallExpr& call, Frame& f, Analysis& ac,
                           bool read_unlock) {
    const std::string sym = call_sym(call);
    const std::string lock_key =
        lock_key_for(call.arguments().empty()
                         ? nullptr
                         : call.arguments()[0].get(),
                     f);
    const std::string key = lock_key.empty() && call.receiver() != nullptr
                                ? lock_key_for(call.receiver(), f)
                                : lock_key;
    if (key.empty()) {
      emit_unproven(call.location(),
                    "dynamic or unsupported lock key in '" + sym +
                        "'; lock ownership is unproven under @concurrency");
      for (const auto& arg : call.arguments()) {
        analyze_expr(arg.get(), f, ac, true);
      }
      return;
    }
    bool removed = false;
    if (read_unlock) {
      removed = ac.held_read.erase(key) != 0;
      if (!removed) removed = ac.held_excl.erase(key) != 0;
    } else {
      removed = ac.held_excl.erase(key) != 0;
      if (!removed) removed = ac.held_read.erase(key) != 0;
    }
    if (!removed) {
      emit_unproven(call.location(),
                    "lock '" + key +
                        "' is released while not held by the modeled context; "
                        "lock balance is unproven");
    }
    for (std::size_t i = 1; i < call.arguments().size(); ++i) {
      analyze_expr(call.arguments()[i].get(), f, ac, true);
    }
    if (call.receiver() != nullptr && call.arguments().empty()) {
      analyze_expr(call.receiver(), f, ac, false);
    }
  }

  std::string new_context(const std::string& parent,
                          const std::string& spawner_fn_key,
                          const SourceLocation& loc, std::size_t counter) {
    const std::string id = "child:" + spawner_fn_key + ":" +
                           std::to_string(loc.offset) + ":" +
                           std::to_string(counter);
    ContextInfo info;
    info.id = id;
    info.parent = parent;
    info.spawner_fn_key = spawner_fn_key;
    info.file = loc.file;
    info.spawn_offset = loc.offset;
    contexts[id] = info;
    return id;
  }

  Frame make_child_closure_frame(const Frame& parent,
                                 const ClosureExpr& closure) {
    Frame child = parent;
    for (const auto& capture : closure.captures()) {
      const bool shared_capture =
          capture.by_cell || capture.retains_shared ||
          capture.transfers_ownership || capture.type.is_pointer() ||
          parent.shared_locals.count(capture.name) != 0 ||
          parent.alias.count(capture.name) != 0 ||
          parent.pointer_bindings.count(capture.name) != 0 ||
          parent.pointer_pointee.count(capture.name) != 0;
      if (!shared_capture) continue;
      if (capture.type.is_pointer() ||
          parent.pointer_bindings.count(capture.name) != 0 ||
          parent.pointer_pointee.count(capture.name) != 0) {
        const std::string target = pointee_key_of_name(parent, capture.name);
        if (!target.empty()) child.pointer_pointee[capture.name] = target;
        child.pointer_bindings.insert(capture.name);
      }
      const std::string key = storage_key_of_name(parent, capture.name);
      if (!key.empty()) {
        child.alias[capture.name] = key;
        child.shared_locals.insert(capture.name);
      }
    }
    return child;
  }

  void bind_closure_parameters(const ClosureExpr& closure,
                               const CallExpr& spawn_call,
                               const Frame& caller, Frame& child) {
    const auto& params = closure.parameters();
    const auto& args = spawn_call.arguments();
    for (std::size_t i = 0; i < params.size(); ++i) {
      const std::string& name = params[i].name;
      const bool pointer_param = params[i].type.is_pointer();
      if (pointer_param) child.pointer_bindings.insert(name);
      const Expr* arg = (i + 1 < args.size()) ? args[i + 1].get() : nullptr;
      if (arg == nullptr) continue;
      if (pointer_param) {
        const std::string target = address_target_key(arg, caller);
        if (!target.empty()) {
          child.pointer_pointee[name] = target;
        } else if (const auto* arg_name = dynamic_cast<const NameExpr*>(arg)) {
          if (caller.pointer_bindings.count(arg_name->name()) != 0) {
            child.pointer_pointee[name] =
                pointee_key_of_name(caller, arg_name->name());
          }
        }
      }
    }
  }

  Frame make_callee_frame(const FunctionDecl& callee, const CallExpr& call,
                          const Frame& caller) {
    Frame child;
    child.fn = &callee;
    child.program = function_program.count(&callee) != 0
                        ? function_program[&callee]
                        : caller.program;
    child.fn_key = fn_key_of(callee);
    const auto shared_it = shared_locals_by_function.find(&callee);
    if (shared_it != shared_locals_by_function.end()) {
      child.shared_locals = shared_it->second;
    }
    const auto& params = callee.parameters();
    const auto& args = call.arguments();
    for (std::size_t i = 0; i < params.size(); ++i) {
      const std::string& name = params[i].name;
      if (params[i].type.is_pointer()) child.pointer_bindings.insert(name);
      const Expr* arg = i < args.size() ? args[i].get() : nullptr;
      if (arg == nullptr) continue;
      if (params[i].type.is_pointer()) {
        const std::string target = address_target_key(arg, caller);
        if (!target.empty()) {
          child.pointer_pointee[name] = target;
        } else if (const auto* arg_name = dynamic_cast<const NameExpr*>(arg)) {
          if (caller.pointer_bindings.count(arg_name->name()) != 0) {
            child.pointer_pointee[name] =
                pointee_key_of_name(caller, arg_name->name());
          }
        }
      }
    }
    return child;
  }

  void analyze_spawn(const CallExpr& call, Frame& f, Analysis& ac,
                     const std::string* handle_name) {
    const auto& args = call.arguments();
    for (std::size_t i = 1; i < args.size(); ++i) {
      analyze_expr(args[i].get(), f, ac, true);
    }
    const ClosureExpr* closure = nullptr;
    if (!args.empty()) {
      closure = dynamic_cast<const ClosureExpr*>(args[0].get());
    }
    const std::string child_ctx =
        new_context(ac.context, f.fn_key, call.location(), contexts.size());
    if (closure != nullptr && closure->has_body()) {
      Analysis child_ac;
      child_ac.context = child_ctx;
      child_ac.depth = ac.depth + 1;
      if (child_ac.depth > kMaxAnalysisDepth) return;
      Frame child_frame = make_child_closure_frame(f, *closure);
      bind_closure_parameters(*closure, call, f, child_frame);
      analyze_block(closure->body(), child_frame, child_ac);
      if (handle_name != nullptr && !handle_name->empty()) {
        spawned_handles[f.fn_key + ":" + *handle_name] = child_ctx;
      }
      return;
    }
    if (!args.empty()) {
      const FunctionDecl* target = nullptr;
      if (const auto* name = dynamic_cast<const NameExpr*>(args[0].get())) {
        const std::string sym = !name->function_ref_symbol().empty()
                                    ? name->function_ref_symbol()
                                    : name->name();
        const auto it = symbol_declarations.find(sym);
        if (it != symbol_declarations.end()) target = it->second;
      }
      if (target != nullptr && target->has_body() && !target->is_external()) {
        Analysis child_ac;
        child_ac.context = child_ctx;
        child_ac.depth = ac.depth + 1;
        Frame child_frame = make_callee_frame(*target, call, f);
        analyze_function_body(*target, child_frame, child_ac);
        if (handle_name != nullptr && !handle_name->empty()) {
          spawned_handles[f.fn_key + ":" + *handle_name] = child_ctx;
        }
        return;
      }
    }
    emit_unproven(call.location(),
                  "thread.spawn target is not a modeled closure or direct "
                  "function; concurrent access effects are unproven");
  }

  void handle_join(const CallExpr& call, Frame& f, Analysis& ac) {
    if (!call.arguments().empty()) {
      if (const auto* name =
              dynamic_cast<const NameExpr*>(call.arguments()[0].get())) {
        const std::string id = f.fn_key + ":" + name->name();
        const auto it = spawned_handles.find(id);
        if (it != spawned_handles.end()) {
          const auto ctx_it = contexts.find(it->second);
          if (ctx_it != contexts.end()) {
            ctx_it->second.join_offset = call.location().offset;
          }
        }
      }
    }
    for (const auto& arg : call.arguments()) {
      analyze_expr(arg.get(), f, ac, true);
    }
  }

  const Program::AsyncLink* async_link_for(const FunctionDecl& fn,
                                            const Program* program) const {
    if (program == nullptr) return nullptr;
    for (const auto& link : program->async_links()) {
      if (link.function_name == fn.name()) return &link;
    }
    return nullptr;
  }

  const FunctionDecl* async_resume_function(const Program::AsyncLink& link,
                                              const Program* program) const {
    if (program == nullptr) return nullptr;
    const std::string wanted = link.machine_name + "_resume";
    for (const auto& candidate : program->functions()) {
      if (candidate && candidate->name() == wanted && candidate->has_body() &&
          !candidate->is_external()) {
        return candidate.get();
      }
    }
    return nullptr;
  }

  const ClassDecl* async_machine_class(const Program::AsyncLink& link,
                                        const Program* program) const {
    if (program == nullptr) return nullptr;
    for (const auto& cls : program->classes()) {
      if (cls && cls->name() == link.machine_name) return cls.get();
    }
    return nullptr;
  }

  Frame make_async_resume_frame(const FunctionDecl& resume_fn,
                                const Program* program,
                                const Program::AsyncLink& link,
                                const std::string& ctx_id) {
    Frame f;
    f.fn = &resume_fn;
    f.program = program;
    f.fn_key = fn_key_of(resume_fn);
    const auto shared_it = shared_locals_by_function.find(&resume_fn);
    if (shared_it != shared_locals_by_function.end()) {
      f.shared_locals = shared_it->second;
    }
    // The resume method receives `self` as a borrowed pointer to its machine.
    f.pointer_bindings.insert("self");
    f.async_machine = true;
    f.self_machine_prefix = ctx_id;
    const ClassDecl* machine = async_machine_class(link, program);
    if (machine != nullptr) {
      for (const auto& field : machine->fields()) {
        f.self_fields[field.name] = "machine:" + ctx_id + ":" + field.name;
        if (field.type.is_pointer()) {
          f.self_pointer_fields.insert(field.name);
          f.self_pointer_pointee[field.name] =
              "machineptr:" + ctx_id + ":" + field.name;
        }
      }
    }
    return f;
  }

  void bind_async_launch_arguments(const FunctionDecl& original,
                                   const CallExpr& spawn_call,
                                   const Frame& caller, Frame& child) {
    const auto& params = original.parameters();
    const auto& args = spawn_call.arguments();
    for (std::size_t i = 0; i < params.size(); ++i) {
      const std::string& name = params[i].name;
      if (name.empty() || child.self_pointer_fields.count(name) == 0) continue;
      const Expr* arg = i < args.size() ? args[i].get() : nullptr;
      if (arg == nullptr) continue;
      const std::string target = address_target_key(arg, caller);
      if (!target.empty()) {
        child.self_pointer_pointee[name] = target;
        continue;
      }
      if (const auto* arg_name = dynamic_cast<const NameExpr*>(arg)) {
        if (caller.pointer_bindings.count(arg_name->name()) != 0 ||
            caller.pointer_pointee.count(arg_name->name()) != 0) {
          const std::string pointee =
              pointee_key_of_name(caller, arg_name->name());
          if (!pointee.empty()) child.self_pointer_pointee[name] = pointee;
        }
      }
    }
  }

  void analyze_launch(const LaunchExpr& launch, Frame& f, Analysis& ac,
                      const std::string* handle_name = nullptr) {
    const CallExpr& call = launch.call();
    for (const auto& arg : call.arguments()) {
      analyze_expr(arg.get(), f, ac, true);
    }
    if (call.receiver() != nullptr) {
      analyze_expr(call.receiver(), f, ac, true);
    }
    const std::string child_ctx =
        new_context(ac.context, f.fn_key, launch.location(), contexts.size());
    if (handle_name != nullptr && !handle_name->empty()) {
      spawned_handles[f.fn_key + ":" + *handle_name] = child_ctx;
    }
    const FunctionDecl* target = resolve_callee(call);
    const Program* target_program =
        target != nullptr && function_program.count(target) != 0
            ? function_program[target]
            : f.program;
    const Program::AsyncLink* link =
        target != nullptr ? async_link_for(*target, target_program) : nullptr;
    if (link != nullptr) {
      const FunctionDecl* resume = async_resume_function(*link, target_program);
      if (target->has_body() && !target->is_external() && resume != nullptr) {
        Analysis child_ac;
        child_ac.context = child_ctx;
        child_ac.depth = ac.depth + 1;
        if (child_ac.depth > kMaxAnalysisDepth) return;
        Frame child_frame =
            make_async_resume_frame(*resume, target_program, *link, child_ctx);
        bind_async_launch_arguments(*target, call, f, child_frame);
        analyze_function_body(*resume, child_frame, child_ac);
      } else {
        emit_unproven(launch.location(),
                      "launch target async state machine for '" +
                          target->name() +
                          "' is not modeled; concurrent access effects are "
                          "unproven");
      }
      return;
    }
    if (target != nullptr && target->has_body() && !target->is_external()) {
      Analysis child_ac;
      child_ac.context = child_ctx;
      child_ac.depth = ac.depth + 1;
      if (child_ac.depth > kMaxAnalysisDepth) return;
      Frame child_frame = make_callee_frame(*target, call, f);
      analyze_function_body(*target, child_frame, child_ac);
    } else {
      emit_unproven(launch.location(),
                    "launch target is not a modeled direct function; "
                    "concurrent access effects are unproven");
    }
  }

  void analyze_call(const CallExpr& call, Frame& f, Analysis& ac,
                    const std::string* handle_name = nullptr) {
    const std::string sym = call_sym(call);
    if (sym.find("atomic.") != std::string::npos) {
      handle_atomic_call(call, f, ac);
      return;
    }
    if (sym.find("thread.spawn") != std::string::npos) {
      analyze_spawn(call, f, ac, handle_name);
      return;
    }
    if (sym.find("thread.join") != std::string::npos) {
      handle_join(call, f, ac);
      return;
    }
    // Non-blocking synchronization management calls (create/destroy/query)
    // operate on synchronization handles, not user shared memory. Passing a
    // pointer-typed mutex handle to mutex.destroy must not be misclassified as
    // an unmodeled shared-state call; blocking waits and lock acquisition are
    // still handled by the modeled paths below.
    if (sym == "mutex.create" || sym == "mutex.destroy" ||
        sym == "mutex.is_locked" || sym == "rwlock.create" ||
        sym == "rwlock.destroy" || sym == "sem.create" ||
        sym == "sem.destroy" || sym == "sem.count" ||
        sym == "semaphore.create" || sym == "semaphore.destroy" ||
        sym == "semaphore.count" || sym == "condvar.create" ||
        sym == "condvar.destroy") {
      for (const auto& arg : call.arguments()) {
        analyze_expr(arg.get(), f, ac, false);
      }
      if (call.receiver() != nullptr) {
        analyze_expr(call.receiver(), f, ac, false);
      }
      return;
    }
    if (sym.find("mutex.") != std::string::npos) {
      const std::string op = call_suffix(sym);
      if (op == "lock" || op == "try_lock" || op == "lock_for") {
        handle_lock_acquire(call, f, ac, true, false, op != "lock");
        return;
      }
      if (op == "unlock") {
        handle_lock_release(call, f, ac, false);
        return;
      }
    }
    if (sym.find("rwlock.") != std::string::npos) {
      const std::string op = call_suffix(sym);
      if (op == "write_lock" || op == "try_write_lock" ||
          op == "write_lock_for") {
        handle_lock_acquire(call, f, ac, true, false, op != "write_lock");
        return;
      }
      if (op == "read_lock" || op == "try_read_lock" ||
          op == "read_lock_for") {
        handle_lock_acquire(call, f, ac, false, true, op != "read_lock");
        return;
      }
      if (op == "read_unlock") {
        handle_lock_release(call, f, ac, true);
        return;
      }
      if (op == "write_unlock" || op == "unlock") {
        handle_lock_release(call, f, ac, false);
        return;
      }
    }
    if (sym.find("semaphore.") != std::string::npos ||
        sym.find("sem.") != std::string::npos) {
      const std::string op = call_suffix(sym);
      if (op == "acquire" || op == "try_acquire" || op == "acquire_for") {
        handle_lock_acquire(call, f, ac, true, false, op != "acquire");
        return;
      }
      if (op == "release") {
        handle_lock_release(call, f, ac, false);
        return;
      }
    }
    if (sym.find("condvar.") != std::string::npos) {
      const std::string op = call_suffix(sym);
      if (op == "wait" || op == "wait_for") {
        if (op == "wait") {
          emit_unproven(call.location(),
                        "untimed condvar.wait blocks without a modeled bound; "
                        "deadlock and liveness are unproven under "
                        "@concurrency");
        }
        for (const auto& arg : call.arguments()) {
          analyze_expr(arg.get(), f, ac, false);
        }
        return;
      }
      if (op == "notify_one" || op == "notify_all") {
        for (const auto& arg : call.arguments()) {
          analyze_expr(arg.get(), f, ac, false);
        }
        return;
      }
    }
    if (sym.find("time.sleep") != std::string::npos ||
        sym.find("thread.sleep") != std::string::npos ||
        sym.find("thread.yield") != std::string::npos) {
      for (const auto& arg : call.arguments()) {
        analyze_expr(arg.get(), f, ac, true);
      }
      return;
    }
    if (sym.find("channel.") != std::string::npos ||
        sym.find("barrier.") != std::string::npos ||
        sym.find("once.") != std::string::npos) {
      bool shared = false;
      for (const auto& arg : call.arguments()) {
        analyze_expr(arg.get(), f, ac, true);
        if (has_shared_presence(arg.get(), f)) shared = true;
      }
      if (shared) {
        emit_unproven(call.location(),
                      "synchronization through '" + sym +
                          "' is outside the modeled lock/atomic set; "
                          "concurrency guarantee is unproven");
      }
      return;
    }

    const FunctionDecl* callee = resolve_callee(call);
    if (callee != nullptr && callee->has_body() && !callee->is_external()) {
      for (const auto& arg : call.arguments()) {
        analyze_expr(arg.get(), f, ac, true);
      }
      if (call.receiver() != nullptr) {
        analyze_expr(call.receiver(), f, ac, true);
      }
      const std::string active_key =
          f.fn_key + "->" + fn_key_of(*callee) + "@" + ac.context;
      if (ac.depth >= kMaxAnalysisDepth ||
          active_calls.count(active_key) != 0) {
        return;
      }
      active_calls.insert(active_key);
      Analysis child_ac = ac;
      child_ac.depth = ac.depth + 1;
      Frame child_frame = make_callee_frame(*callee, call, f);
      analyze_function_body(*callee, child_frame, child_ac);
      active_calls.erase(active_key);
      return;
    }

    bool shared_traffic = call.callee_expr() != nullptr ||
                          call.is_external_call() || call.is_indirect_call();
    for (const auto& arg : call.arguments()) {
      analyze_expr(arg.get(), f, ac, true);
      if (has_shared_presence(arg.get(), f)) shared_traffic = true;
    }
    if (call.receiver() != nullptr) {
      analyze_expr(call.receiver(), f, ac, true);
      if (has_shared_presence(call.receiver(), f)) shared_traffic = true;
    }
    if (call.callee_expr() != nullptr) {
      analyze_expr(call.callee_expr(), f, ac, true);
      shared_traffic = true;
    }
    const bool pure_builtin =
        callee == nullptr && !call.is_indirect_call() &&
        !call.is_external_call() && is_known_pure_builtin(sym);
    if (shared_traffic && !pure_builtin) {
      emit_unproven(call.location(),
                    "call to '" +
                        (sym.empty() ? std::string("<indirect>") : sym) +
                        "' may access or transfer shared state; concurrency "
                        "guarantee is unproven");
    }
  }

  void analyze_expr(const Expr* expr, Frame& f, Analysis& ac,
                    bool as_read) {
    if (expr == nullptr || ac.depth > kMaxAnalysisDepth) return;
    if (const auto* name = dynamic_cast<const NameExpr*>(expr)) {
      if (as_read) {
        const std::string key = storage_key_of_name(f, name->name());
        if (!key.empty()) {
          record_access(f, ac, key, false, false, name->location());
        }
      }
      return;
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
      if (unary->op() == UnaryOp::AddressOf) {
        analyze_expr(&unary->operand(), f, ac, false);
        return;
      }
      if (unary->op() == UnaryOp::Dereference) {
        const std::string key = storage_key(expr, f);
        if (as_read && !key.empty()) {
          record_access(f, ac, key, false, false, unary->location());
        }
        analyze_expr(&unary->operand(), f, ac, true);
        return;
      }
      if (unary->op() == UnaryOp::PreIncrement ||
          unary->op() == UnaryOp::PreDecrement ||
          unary->op() == UnaryOp::PostIncrement ||
          unary->op() == UnaryOp::PostDecrement) {
        const std::string key = storage_key(&unary->operand(), f);
        if (!key.empty()) {
          record_access(f, ac, key, true, false, unary->location());
        }
        analyze_expr(&unary->operand(), f, ac, false);
        return;
      }
      analyze_expr(&unary->operand(), f, ac, as_read);
      return;
    }
    if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
      analyze_expr(&bin->lhs(), f, ac, true);
      analyze_expr(&bin->rhs(), f, ac, true);
      return;
    }
    if (const auto* cond = dynamic_cast<const ConditionalExpr*>(expr)) {
      analyze_expr(&cond->condition(), f, ac, true);
      analyze_expr(&cond->then_value(), f, ac, true);
      analyze_expr(&cond->else_value(), f, ac, true);
      return;
    }
    if (const auto* idx = dynamic_cast<const IndexExpr*>(expr)) {
      const std::string key = storage_key(expr, f);
      if (as_read && !key.empty()) {
        record_access(f, ac, key, false, false, idx->location());
      }
      analyze_expr(&idx->base(), f, ac, false);
      analyze_expr(&idx->index(), f, ac, true);
      return;
    }
    if (const auto* mem = dynamic_cast<const MemberAccessExpr*>(expr)) {
      const std::string key = storage_key(expr, f);
      if (as_read && !key.empty()) {
        record_access(f, ac, key, false, false, mem->location());
      }
      analyze_expr(&mem->base(), f, ac, false);
      return;
    }
    if (const auto* cast = dynamic_cast<const CastExpr*>(expr)) {
      analyze_expr(&cast->operand(), f, ac, as_read);
      return;
    }
    if (const auto* arr = dynamic_cast<const ArrayLiteralExpr*>(expr)) {
      for (const auto& elem : arr->elements()) {
        analyze_expr(elem.get(), f, ac, true);
      }
      return;
    }
    if (const auto* tup = dynamic_cast<const TupleLiteralExpr*>(expr)) {
      for (const auto& elem : tup->elements()) {
        analyze_expr(elem.get(), f, ac, true);
      }
      return;
    }
    if (const auto* init = dynamic_cast<const StructInitExpr*>(expr)) {
      for (const auto& field : init->field_inits()) {
        analyze_expr(field.second.get(), f, ac, true);
      }
      for (const auto& elem : init->positional_inits()) {
        analyze_expr(elem.get(), f, ac, true);
      }
      return;
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(expr)) {
      analyze_call(*call, f, ac);
      return;
    }
    if (const auto* launch = dynamic_cast<const LaunchExpr*>(expr)) {
      analyze_launch(*launch, f, ac);
      return;
    }
    if (const auto* closure = dynamic_cast<const ClosureExpr*>(expr)) {
      if (!closure->has_body()) return;
      Frame child_frame = make_child_closure_frame(f, *closure);
      Analysis child_ac = ac;
      child_ac.depth = ac.depth + 1;
      if (child_ac.depth <= kMaxAnalysisDepth) {
        analyze_block(closure->body(), child_frame, child_ac);
      }
      return;
    }
    if (const auto* aw = dynamic_cast<const AwaitExpr*>(expr)) {
      if (const auto* name = dynamic_cast<const NameExpr*>(&aw->operand())) {
        const auto it = spawned_handles.find(f.fn_key + ":" + name->name());
        if (it != spawned_handles.end()) {
          const auto ctx_it = contexts.find(it->second);
          if (ctx_it != contexts.end() &&
              ctx_it->second.join_offset ==
                  std::numeric_limits<std::size_t>::max()) {
            ctx_it->second.join_offset = aw->location().offset;
          }
        }
      }
      analyze_expr(&aw->operand(), f, ac, as_read);
      return;
    }
    if (const auto* pr = dynamic_cast<const PropagateExpr*>(expr)) {
      analyze_expr(&pr->operand(), f, ac, as_read);
      return;
    }
    if (const auto* ro = dynamic_cast<const ReadonlyExpr*>(expr)) {
      analyze_expr(&ro->operand(), f, ac, as_read);
      return;
    }
    if (const auto* old = dynamic_cast<const OldExpr*>(expr)) {
      analyze_expr(&old->operand(), f, ac, as_read);
      return;
    }
    if (const auto* match = dynamic_cast<const MatchExpr*>(expr)) {
      analyze_expr(&match->subject(), f, ac, true);
      for (const auto& arm : match->arms()) {
        analyze_expr(arm.guard.get(), f, ac, true);
        analyze_expr(arm.body.get(), f, ac, true);
      }
      return;
    }
    if (const auto* is = dynamic_cast<const IsExpr*>(expr)) {
      analyze_expr(&is->subject(), f, ac, true);
      return;
    }
    if (const auto* attempt = dynamic_cast<const AttemptExpr*>(expr)) {
      if (attempt->form() == AttemptForm::Grouped) {
        analyze_block(attempt->body(), f, ac);
      } else {
        analyze_expr(&attempt->subject(), f, ac, true);
      }
      for (const auto& arm : attempt->arms()) {
        analyze_stmt(arm.body.get(), f, ac);
      }
      return;
    }
  }

  void merge_branch_aliases(Frame& f, const Frame& a, const Frame& b) {
    for (const auto& entry : a.alias) {
      const auto it = b.alias.find(entry.first);
      if (it != b.alias.end() && it->second == entry.second) {
        f.alias[entry.first] = entry.second;
      }
    }
    for (const auto& entry : a.pointer_pointee) {
      const auto it = b.pointer_pointee.find(entry.first);
      if (it != b.pointer_pointee.end() && it->second == entry.second) {
        f.pointer_pointee[entry.first] = entry.second;
      }
    }
    for (const auto& entry : a.self_pointer_pointee) {
      const auto it = b.self_pointer_pointee.find(entry.first);
      if (it != b.self_pointer_pointee.end() &&
          it->second == entry.second) {
        f.self_pointer_pointee[entry.first] = entry.second;
      }
    }
  }

  void analyze_stmt(const Stmt* stmt, Frame& f, Analysis& ac) {
    if (stmt == nullptr || ac.depth > kMaxAnalysisDepth) return;
    if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
      analyze_block(*block, f, ac);
      return;
    }
    if (const auto* var = dynamic_cast<const VariableDeclarationStmt*>(stmt)) {
      const std::string handle = var->name();
      if (const auto* call =
              dynamic_cast<const CallExpr*>(&var->initializer())) {
        if (call_sym(*call).find("thread.spawn") != std::string::npos) {
          analyze_spawn(*call, f, ac, &handle);
          return;
        }
      }
      if (const auto* launch =
              dynamic_cast<const LaunchExpr*>(&var->initializer())) {
        analyze_launch(*launch, f, ac, &handle);
        return;
      }
      analyze_expr(&var->initializer(), f, ac, true);
      const bool pointer_decl =
          var->has_annotation() && var->annotation().is_pointer();
      if (pointer_decl) f.pointer_bindings.insert(var->name());
      const Expr* init = &var->initializer();
      if (const auto* unary = dynamic_cast<const UnaryExpr*>(init)) {
        if (unary->op() == UnaryOp::AddressOf) {
          const std::string key = storage_key(&unary->operand(), f);
          if (!key.empty()) f.pointer_pointee[var->name()] = key;
          return;
        }
        if (unary->op() == UnaryOp::Dereference) {
          const std::string key = storage_key(init, f);
          if (!key.empty()) {
            f.alias[var->name()] = key;
            f.shared_locals.insert(var->name());
          }
          return;
        }
      }
      if (const auto* init_name = dynamic_cast<const NameExpr*>(init)) {
        if (pointer_decl ||
            f.pointer_bindings.count(init_name->name()) != 0 ||
            f.pointer_pointee.count(init_name->name()) != 0) {
          const std::string target =
              pointee_key_of_name(f, init_name->name());
          if (!target.empty()) f.pointer_pointee[var->name()] = target;
        }
        const std::string key = storage_key_of_name(f, init_name->name());
        if (!key.empty() &&
            (f.shared_locals.count(init_name->name()) != 0 ||
             f.alias.count(init_name->name()) != 0)) {
          f.alias[var->name()] = key;
          f.shared_locals.insert(var->name());
        }
        return;
      }
      if (const auto* call = dynamic_cast<const CallExpr*>(init)) {
        const std::string sym = call_sym(*call);
        if (sym.find("allocate") != std::string::npos ||
            sym.find("handle") != std::string::npos) {
          if (pointer_decl) {
            f.pointer_pointee[var->name()] =
                "heap:" + f.fn_key + ":" + var->name() + ":" +
                std::to_string(var->location().offset);
          }
        }
        return;
      }
      if (pointer_decl) {
        const std::string key = storage_key(init, f);
        if (!key.empty()) {
          f.pointer_pointee[var->name()] = key;
        } else {
          f.pointer_pointee[var->name()] =
              "pointee:" + f.fn_key + ":" + var->name() + ":" +
              std::to_string(var->location().offset);
        }
      }
      return;
    }
    if (const auto* dst = dynamic_cast<const DestructuringStmt*>(stmt)) {
      analyze_expr(&dst->value(), f, ac, true);
      return;
    }
    if (const auto* assign = dynamic_cast<const AssignmentStmt*>(stmt)) {
      const std::string key = storage_key(&assign->target(), f);
      if (!key.empty()) {
        record_access(f, ac, key, true, false, assign->location());
      }
      analyze_expr(&assign->value(), f, ac, true);
      if (const auto* target_name =
              dynamic_cast<const NameExpr*>(&assign->target())) {
        if (f.pointer_bindings.count(target_name->name()) != 0 ||
            f.pointer_pointee.count(target_name->name()) != 0) {
          const std::string target = address_target_key(&assign->value(), f);
          if (!target.empty()) {
            f.pointer_pointee[target_name->name()] = target;
          } else {
            f.pointer_pointee.erase(target_name->name());
          }
        }
      } else {
        std::string field;
        if (self_field_of(&assign->target(), f, field) &&
            f.self_pointer_fields.count(field) != 0) {
          const std::string target = address_target_key(&assign->value(), f);
          if (!target.empty()) {
            f.self_pointer_pointee[field] = target;
          }
        }
      }
      return;
    }
    if (const auto* assign =
            dynamic_cast<const CompoundAssignmentStmt*>(stmt)) {
      const std::string key = storage_key(&assign->target(), f);
      if (!key.empty()) {
        record_access(f, ac, key, true, false, assign->location());
      }
      analyze_expr(&assign->value(), f, ac, true);
      analyze_expr(&assign->target(), f, ac, false);
      return;
    }
    if (const auto* expr = dynamic_cast<const ExprStmt*>(stmt)) {
      analyze_expr(&expr->expr(), f, ac, true);
      return;
    }
    if (const auto* ret = dynamic_cast<const ReturnStmt*>(stmt)) {
      if (ret->value() != nullptr) analyze_expr(ret->value(), f, ac, true);
      return;
    }
    if (const auto* ifs = dynamic_cast<const IfStmt*>(stmt)) {
      analyze_expr(&ifs->condition(), f, ac, true);
      Frame then_frame = f;
      Frame else_frame = f;
      Analysis then_ac = ac;
      Analysis else_ac = ac;
      analyze_stmt(&ifs->then_branch(), then_frame, then_ac);
      if (ifs->has_else()) {
        analyze_stmt(ifs->else_branch(), else_frame, else_ac);
      } else {
        else_ac = ac;
      }
      ac.held_excl.clear();
      ac.held_read.clear();
      for (const auto& l : then_ac.held_excl) {
        if (else_ac.held_excl.count(l) != 0) ac.held_excl.insert(l);
      }
      for (const auto& l : then_ac.held_read) {
        if (else_ac.held_read.count(l) != 0) ac.held_read.insert(l);
      }
      merge_branch_aliases(f, then_frame, else_frame);
      return;
    }
    if (const auto* w = dynamic_cast<const WhileStmt*>(stmt)) {
      analyze_expr(&w->condition(), f, ac, true);
      Frame body_frame = f;
      Analysis body_ac = ac;
      analyze_stmt(&w->body(), body_frame, body_ac);
      merge_branch_aliases(f, f, body_frame);
      return;
    }
    if (const auto* d = dynamic_cast<const DoWhileStmt*>(stmt)) {
      Frame body_frame = f;
      Analysis body_ac = ac;
      analyze_stmt(&d->body(), body_frame, body_ac);
      analyze_expr(&d->condition(), f, ac, true);
      merge_branch_aliases(f, f, body_frame);
      return;
    }
    if (const auto* fs = dynamic_cast<const ForStmt*>(stmt)) {
      if (fs->has_initializer()) analyze_stmt(fs->initializer(), f, ac);
      if (fs->has_condition()) analyze_expr(fs->condition(), f, ac, true);
      Frame body_frame = f;
      Analysis body_ac = ac;
      if (fs->has_step()) analyze_stmt(fs->step(), body_frame, body_ac);
      analyze_stmt(&fs->body(), body_frame, body_ac);
      merge_branch_aliases(f, f, body_frame);
      return;
    }
    if (const auto* fi = dynamic_cast<const ForInStmt*>(stmt)) {
      analyze_expr(&fi->container(), f, ac, true);
      Frame body_frame = f;
      Analysis body_ac = ac;
      analyze_stmt(&fi->body(), body_frame, body_ac);
      merge_branch_aliases(f, f, body_frame);
      return;
    }
    if (const auto* sw = dynamic_cast<const SwitchStmt*>(stmt)) {
      analyze_expr(&sw->subject(), f, ac, true);
      for (const auto& c : sw->cases()) {
        analyze_expr(c.label.get(), f, ac, true);
        analyze_expr(c.guard.get(), f, ac, true);
        Frame case_frame = f;
        Analysis case_ac = ac;
        if (c.body) analyze_stmt(c.body.get(), case_frame, case_ac);
      }
      return;
    }
    if (const auto* ms = dynamic_cast<const MatchStmt*>(stmt)) {
      analyze_expr(&ms->subject(), f, ac, true);
      for (const auto& arm : ms->arms()) {
        analyze_expr(arm.guard.get(), f, ac, true);
        Frame arm_frame = f;
        Analysis arm_ac = ac;
        if (arm.body) analyze_stmt(arm.body.get(), arm_frame, arm_ac);
      }
      return;
    }
    if (const auto* t = dynamic_cast<const TaskScopeStmt*>(stmt)) {
      analyze_stmt(&t->body(), f, ac);
      return;
    }
    if (const auto* s = dynamic_cast<const StreamForStmt*>(stmt)) {
      analyze_stmt(&s->body(), f, ac);
      return;
    }
    if (const auto* t = dynamic_cast<const TimeoutStmt*>(stmt)) {
      analyze_expr(&t->duration(), f, ac, true);
      analyze_stmt(&t->body(), f, ac);
      return;
    }
    if (const auto* l = dynamic_cast<const LabelStmt*>(stmt)) {
      analyze_stmt(l->body(), f, ac);
      return;
    }
    if (const auto* r = dynamic_cast<const ResolveStmt*>(stmt)) {
      analyze_expr(&r->value(), f, ac, true);
      return;
    }
    if (const auto* fb = dynamic_cast<const FallbackStmt*>(stmt)) {
      analyze_expr(&fb->value(), f, ac, true);
      return;
    }
    if (const auto* d = dynamic_cast<const DeferredCleanupStmt*>(stmt)) {
      analyze_expr(&d->expression(), f, ac, true);
      return;
    }
  }

  void analyze_function_body(const FunctionDecl& fn, Frame& frame,
                             Analysis& ac) {
    if (!fn.has_body()) return;
    analyze_block(fn.body(), frame, ac);
  }

  Frame make_root_frame(const FunctionDecl& fn, const Program* program) {
    Frame f;
    f.fn = &fn;
    f.program = program;
    f.fn_key = fn_key_of(fn);
    const auto shared_it = shared_locals_by_function.find(&fn);
    if (shared_it != shared_locals_by_function.end()) {
      f.shared_locals = shared_it->second;
    }
    for (const auto& param : fn.parameters()) {
      if (param.type.is_pointer()) {
        f.pointer_bindings.insert(param.name);
        f.pointer_pointee[param.name] =
            "pointee:" + f.fn_key + ":" + param.name;
      }
    }
    return f;
  }

  // ---------------------------------------------------------- race detection
  bool context_is_ancestor(const std::string& ancestor,
                           const std::string& maybe_descendant) const {
    std::string current = maybe_descendant;
    int guard = 0;
    while (!current.empty() && guard++ < 256) {
      const auto it = contexts.find(current);
      if (it == contexts.end()) return false;
      if (it->second.parent == ancestor) return true;
      current = it->second.parent;
      if (current == "root") return ancestor == "root";
    }
    return false;
  }

  bool contexts_overlap(const Access& a, const Access& b) const {
    auto parent_child_overlap = [&](const std::string& parent_ctx,
                                    const std::string& child_ctx,
                                    const Access& parent_access) -> bool {
      std::string current = child_ctx;
      int guard = 0;
      while (guard++ < 256) {
        const auto it = contexts.find(current);
        if (it == contexts.end()) return true;
        if (it->second.parent == parent_ctx) {
          const ContextInfo& edge = it->second;
          if (parent_access.fn_key == edge.spawner_fn_key &&
              parent_access.location.file == edge.file) {
            return parent_access.location.offset > edge.spawn_offset &&
                   parent_access.location.offset < edge.join_offset;
          }
          return true;
        }
        if (current == "root" || it->second.parent.empty()) return true;
        current = it->second.parent;
      }
      return true;
    };
    if (a.context == b.context) return false;
    if (context_is_ancestor(a.context, b.context)) {
      return parent_child_overlap(a.context, b.context, a);
    }
    if (context_is_ancestor(b.context, a.context)) {
      return parent_child_overlap(b.context, a.context, b);
    }
    // Two sibling tasks whose lifetimes are separated by an await/join do not
    // overlap.
    const auto ia = contexts.find(a.context);
    const auto ib = contexts.find(b.context);
    if (ia != contexts.end() && ib != contexts.end() &&
        ia->second.spawner_fn_key == ib->second.spawner_fn_key &&
        ia->second.file == ib->second.file) {
      if (ia->second.join_offset <= ib->second.spawn_offset ||
          ib->second.join_offset <= ia->second.spawn_offset) {
        return false;
      }
    }
    return true;
  }

  bool protected_by_common_lock(const Access& a, const Access& b) const {
    if (a.is_write || b.is_write) {
      for (const auto& l : a.excl_locks) {
        if (b.excl_locks.count(l) != 0) return true;
      }
      return false;
    }
    for (const auto& l : a.excl_locks) {
      if (b.excl_locks.count(l) != 0 || b.read_locks.count(l) != 0) {
        return true;
      }
    }
    for (const auto& l : a.read_locks) {
      if (b.excl_locks.count(l) != 0 || b.read_locks.count(l) != 0) {
        return true;
      }
    }
    return false;
  }

  void detect_races() {
    for (std::size_t i = 0; i < accesses.size(); ++i) {
      for (std::size_t j = i + 1; j < accesses.size(); ++j) {
        const Access& a = accesses[i];
        const Access& b = accesses[j];
        if (a.key != b.key) continue;
        if (!a.is_write && !b.is_write) continue;
        if (a.context == b.context) continue;
        if (a.atomic && b.atomic) continue;
        if (!contexts_overlap(a, b)) continue;
        if (protected_by_common_lock(a, b)) continue;
        std::string pair_key = a.key + "|" + a.context + "|" + b.context;
        if (!reported_race_pairs.insert(pair_key).second) continue;
        ++races_detected;
        const std::string kind =
            (a.atomic != b.atomic)
                ? "mixed atomic and non-atomic conflicting accesses"
                : "conflicting accesses";
        emit_error(b.location, "detected data race on shared location '" +
                                   a.key + "': " + kind +
                                   " in concurrent contexts");
      }
    }
  }

  // ------------------------------------------------------- lock deadlock checks
  void detect_lock_cycles() {
    std::unordered_map<std::string, std::vector<LockEdge>> graph;
    for (const auto& edge : lock_edges) {
      graph[edge.from].push_back(edge);
    }
    std::vector<LockEdge> declared_edges;
    for (const auto& entry : declared_orders) {
      const LockOrderMap& order = entry.first;
      if (!order.has_order) continue;
      std::vector<std::pair<std::size_t, std::string>> ranked;
      for (const auto& lock : order.rank) {
        ranked.emplace_back(lock.second, lock.first);
      }
      std::sort(ranked.begin(), ranked.end());
      for (std::size_t i = 0; i < ranked.size(); ++i) {
        for (std::size_t j = i + 1; j < ranked.size(); ++j) {
          LockEdge edge;
          edge.from = ranked[i].second;
          edge.to = ranked[j].second;
          edge.location = entry.second;
          declared_edges.push_back(edge);
        }
      }
    }
    auto find_cycle = [&](const std::unordered_map<std::string,
                                                    std::vector<LockEdge>>& g,
                          std::vector<LockEdge>& out_cycle) -> bool {
      std::unordered_map<std::string, int> color;
      std::vector<std::string> stack;
      std::vector<LockEdge> trail;
      std::function<bool(const std::string&)> dfs =
          [&](const std::string& node) -> bool {
        color[node] = 1;
        stack.push_back(node);
        const auto it = g.find(node);
        if (it != g.end()) {
          for (const LockEdge& edge : it->second) {
            const int c = color[edge.to];
            if (c == 0) {
              trail.push_back(edge);
              if (dfs(edge.to)) return true;
              trail.pop_back();
            } else if (c == 1) {
              trail.push_back(edge);
              out_cycle = trail;
              return true;
            }
          }
        }
        stack.pop_back();
        color[node] = 2;
        return false;
      };
      for (const auto& node : g) {
        if (color[node.first] == 0 && dfs(node.first)) return true;
      }
      return false;
    };

    std::unordered_map<std::string, std::vector<LockEdge>> combined = graph;
    for (const auto& edge : declared_edges) {
      combined[edge.from].push_back(edge);
    }
    std::vector<LockEdge> cycle;
    if (find_cycle(combined, cycle)) {
      SourceLocation loc =
          cycle.empty() ? SourceLocation{} : cycle.back().location;
      for (const auto& edge : cycle) {
        bool acquired = false;
        for (const auto& real : lock_edges) {
          if (real.from == edge.from && real.to == edge.to) {
            loc = edge.location;
            acquired = true;
            break;
          }
        }
        if (acquired) break;
      }
      std::vector<std::string> nodes;
      for (const auto& edge : cycle) nodes.push_back(edge.from);
      std::sort(nodes.begin(), nodes.end());
      nodes.erase(std::unique(nodes.begin(), nodes.end()), nodes.end());
      std::string cycle_key;
      for (const auto& node : nodes) cycle_key += node + ",";
      if (reported_cycles.insert(cycle_key).second && !nodes.empty()) {
        ++lock_cycles_detected;
        emit_error(loc, "detected lock-order cycle among modeled locks (" +
                            cycle_key.substr(0, cycle_key.size() - 1) +
                            "); deadlock is possible");
      }
    }
  }

  std::size_t run_analysis(std::vector<Program*> programs) {
    for (const Program* program : programs) {
      if (program == nullptr) continue;
      for (const auto& fn : program->functions()) {
        if (!fn || !fn->has_body()) continue;
        function_program[fn.get()] = program;
        std::unordered_set<std::string> shared;
        scan_stmt_shared(&fn->body(), shared);
        shared_locals_by_function[fn.get()] = std::move(shared);
      }
    }
    for (const Program* program : programs) {
      if (program == nullptr) continue;
      LockOrderMap module_order;
      for (const auto& lo : program->lock_orders()) module_order.add(lo);
      if (module_order.has_order) {
        declared_orders.emplace_back(
            module_order, program->concurrency_location().is_valid()
                              ? program->concurrency_location()
                              : program->module_decl() != nullptr
                                    ? program->module_decl()->location()
                                    : SourceLocation{});
      }
      for (const auto& fn : program->functions()) {
        if (!fn) continue;
        LockOrderMap fn_order = module_order;
        for (const auto& lo : fn->lock_orders()) fn_order.add(lo);
        if (!fn->lock_orders().empty()) {
          declared_orders.emplace_back(fn_order, fn->location());
        }
      }
    }

    std::unordered_set<const FunctionDecl*> roots;
    for (Program* program : programs) {
      if (program == nullptr) continue;
      const bool module_annotated = program->has_concurrency_annotation();
      for (const auto& fn : program->functions()) {
        if (!fn || !fn->has_body() || fn->is_external()) continue;
        if (module_annotated || fn->has_concurrency_annotation()) {
          roots.insert(fn.get());
        }
      }
    }
    if (roots.empty()) return 0;
    contexts["root"] = ContextInfo{
        "root", "", "", "", 0, std::numeric_limits<std::size_t>::max()};
    for (const FunctionDecl* fn : roots) {
      const Program* program =
          function_program.count(fn) != 0 ? function_program[fn] : nullptr;
      const Program::AsyncLink* link = async_link_for(*fn, program);
      Frame frame;
      const FunctionDecl* body_fn = fn;
      if (link != nullptr) {
        const FunctionDecl* resume = async_resume_function(*link, program);
        if (resume == nullptr) {
          emit_unproven(fn->location(),
                        "async state machine for '" + fn->name() +
                            "' is not modeled under @concurrency; shared-state "
                            "accesses are unproven");
          ++functions_analyzed;
          continue;
        }
        frame = make_async_resume_frame(*resume, program, *link, "root");
        body_fn = resume;
      } else {
        frame = make_root_frame(*fn, program);
      }
      Analysis ac;
      ac.context = "root";
      analyze_function_body(*body_fn, frame, ac);
      if (!ac.held_excl.empty() || !ac.held_read.empty()) {
        emit_unproven(fn->location(),
                      "function '" + fn->name() +
                          "' exits with modeled locks still held; lock balance "
                          "is unproven under @concurrency");
      }
      ++functions_analyzed;
    }
    detect_races();
    detect_lock_cycles();
    return contradictions_reported + advisories_reported;
  }
};

ConcurrencyVerifier::ConcurrencyVerifier(
    DiagnosticEngine& diagnostics,
    std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
    std::unordered_map<const FunctionDecl*, std::string> declaration_symbols)
    : impl_(std::make_unique<Impl>(diagnostics, std::move(symbol_declarations),
                                   std::move(declaration_symbols))) {}

ConcurrencyVerifier::~ConcurrencyVerifier() = default;

void ConcurrencyVerifier::set_policy(NvePolicy policy) {
  impl_->policy = policy;
}

std::size_t ConcurrencyVerifier::run(std::vector<Program*> programs) {
  const auto start = std::chrono::steady_clock::now();
  const std::size_t result = impl_->run_analysis(std::move(programs));
  impl_->elapsed_ms =
      std::chrono::duration<double, std::milli>(
          std::chrono::steady_clock::now() - start)
          .count();
  return result;
}

std::size_t ConcurrencyVerifier::functions_analyzed() const {
  return impl_->functions_analyzed;
}
std::size_t ConcurrencyVerifier::contradictions_reported() const {
  return impl_->contradictions_reported;
}
std::size_t ConcurrencyVerifier::advisories_reported() const {
  return impl_->advisories_reported;
}
std::size_t ConcurrencyVerifier::races_detected() const {
  return impl_->races_detected;
}
std::size_t ConcurrencyVerifier::lock_cycles_detected() const {
  return impl_->lock_cycles_detected;
}
double ConcurrencyVerifier::elapsed_milliseconds() const {
  return impl_->elapsed_ms;
}

}  // namespace nve
}  // namespace nirq
