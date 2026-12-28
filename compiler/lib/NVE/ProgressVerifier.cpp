// NVE Phase 11 (1.221-beta) progress, termination, liveness and timing verifier.

#include "nirqoba/NVE/ProgressVerifier.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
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
constexpr std::uint64_t kMaxU64 = std::numeric_limits<std::uint64_t>::max();

bool try_const_int(const Expr* expr, std::int64_t& out) {
  if (expr == nullptr) return false;
  if (const auto* lit = dynamic_cast<const IntegerLiteralExpr*>(expr)) {
    if (lit->exceeds_signed_range()) return false;
    out = lit->value();
    return true;
  }
  if (const auto* name = dynamic_cast<const NameExpr*>(expr)) {
    if (name->folded_constant().is_valid() &&
        name->folded_constant().kind == FoldedConstant::Kind::Int) {
      out = name->folded_constant().int_value;
      return true;
    }
    return false;
  }
  if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
    std::int64_t inner = 0;
    if (!try_const_int(&unary->operand(), inner)) return false;
    if (unary->op() == UnaryOp::Plus) {
      out = inner;
      return true;
    }
    if (unary->op() == UnaryOp::Negate) {
      if (inner == std::numeric_limits<std::int64_t>::min()) return false;
      out = -inner;
      return true;
    }
    return false;
  }
  if (const auto* cast_expr = dynamic_cast<const CastExpr*>(expr)) {
    return try_const_int(&cast_expr->operand(), out);
  }
  if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
    std::int64_t a = 0;
    std::int64_t b = 0;
    if (!try_const_int(&bin->lhs(), a) || !try_const_int(&bin->rhs(), b)) {
      return false;
    }
    if (bin->op() == BinaryOp::Add) {
      if ((b > 0 && a > std::numeric_limits<std::int64_t>::max() - b) ||
          (b < 0 && a < std::numeric_limits<std::int64_t>::min() - b)) {
        return false;
      }
      out = a + b;
      return true;
    }
    if (bin->op() == BinaryOp::Subtract) {
      if ((b < 0 && a > std::numeric_limits<std::int64_t>::max() + b) ||
          (b > 0 && a < std::numeric_limits<std::int64_t>::min() + b)) {
        return false;
      }
      out = a - b;
      return true;
    }
    return false;
  }
  return false;
}

bool is_literal_bool(const Expr* expr, bool& value) {
  if (expr == nullptr) return false;
  if (const auto* lit = dynamic_cast<const BoolLiteralExpr*>(expr)) {
    value = lit->value();
    return true;
  }
  return false;
}

bool is_known_pure_builtin(const std::string& sym) {
  static const std::unordered_set<std::string> kBuiltins = {
      "print",    "println",  "eprint",   "eprintln", "len",
      "str",      "toString", "format",   "debug",    "sizeof",
      "min",      "max",      "abs",      "to_string",
      // Non-blocking synchronization management and release operations are
      // modeled primitives (Phase 8.4 / Phase 11 concurrency model), not
      // unmodeled external calls. Blocking waits are classified separately
      // above before this list is consulted.
      "mutex.create",          "mutex.destroy",
      "mutex.is_locked",       "mutex.unlock",
      "rwlock.create",         "rwlock.destroy",
      "rwlock.read_unlock",    "rwlock.write_unlock",
      "rwlock.unlock",         "sem.create",
      "sem.destroy",           "sem.count",
      "sem.release",           "semaphore.create",
      "semaphore.destroy",     "semaphore.count",
      "semaphore.release",     "condvar.create",
      "condvar.destroy",       "condvar.notify_one",
      "condvar.notify_all",    "channel.create",
      "channel.close",         "barrier.create",
      "barrier.destroy",       "barrier.parties",
      "once.create",           "once.destroy",
      "once.is_done",          "once.enter",
      "once.finish"};
  return kBuiltins.count(sym) != 0;
}

bool is_atomic_builtin(const std::string& sym) {
  return sym.rfind("atomic.", 0) == 0;
}

bool is_non_returning_builtin(const std::string& sym) {
  const std::size_t dot = sym.find_last_of('.');
  const std::string tail =
      dot == std::string::npos ? sym : sym.substr(dot + 1);
  return tail == "panic" || tail == "abort" || tail == "exit" ||
         tail == "unreachable";
}

bool is_sleep_symbol(const std::string& sym, bool& is_us) {
  if (sym.find("sleep_us") != std::string::npos) {
    is_us = true;
    return true;
  }
  if (sym.find("sleep_ms") != std::string::npos) {
    is_us = false;
    return true;
  }
  return false;
}

bool is_timed_wait_symbol(const std::string& sym) {
  return sym.find("lock_for") != std::string::npos ||
         sym.find("lock_for_write") != std::string::npos ||
         sym.find("acquire_for") != std::string::npos ||
         sym.find("wait_for") != std::string::npos ||
         sym.find("receive_for") != std::string::npos ||
         sym.find("read_lock_for") != std::string::npos ||
         sym.find("write_lock_for") != std::string::npos;
}

bool is_try_wait_symbol(const std::string& sym) {
  return sym.find("try_lock") != std::string::npos ||
         sym.find("try_write_lock") != std::string::npos ||
         sym.find("try_read_lock") != std::string::npos ||
         sym.find("try_acquire") != std::string::npos ||
         sym.find("try_receive") != std::string::npos;
}

bool is_unbounded_wait_symbol(const std::string& sym) {
  if (is_timed_wait_symbol(sym) || is_try_wait_symbol(sym)) return false;
  const bool is_join = sym.find("thread.join") != std::string::npos ||
                       sym.find("thread_join") != std::string::npos;
  if (is_join) return true;
  const bool mutex_lock = sym.find("mutex.lock") != std::string::npos ||
                          sym.find("mutex_lock") != std::string::npos;
  const bool rw_lock = sym.find("rwlock.read_lock") != std::string::npos ||
                       sym.find("rwlock.write_lock") != std::string::npos;
  const bool sem_acquire =
      (sym.find("sem.acquire") != std::string::npos ||
       sym.find("semaphore.acquire") != std::string::npos) &&
      sym.find("try_") == std::string::npos &&
      sym.find("_for") == std::string::npos;
  const bool cond_wait = sym.find("condvar.wait") != std::string::npos;
  const bool channel_receive =
      sym.find("channel.receive") != std::string::npos;
  return mutex_lock || rw_lock || sem_acquire || cond_wait ||
         channel_receive;
}

bool is_spawn_symbol(const std::string& sym) {
  return sym.find("thread.spawn") != std::string::npos ||
         sym.find("thread_spawn") != std::string::npos;
}

struct Issue {
  SourceLocation location;
  std::string message;
};

enum class TermStatus { Proven, Unproven, Contradiction };

struct FunctionInfo {
  const Program* program = nullptr;
  std::vector<const FunctionDecl*> direct_callees;

  bool has_self_call = false;
  std::vector<const CallExpr*> self_calls;
  bool self_decreasing_proven = false;
  bool has_mutual_recursion = false;

  std::vector<Issue> contradictions;
  std::vector<Issue> unproven;
  std::vector<Issue> waits;

  std::uint64_t local_delay_us = 0;
  bool delay_overflow = false;
  bool has_dynamic_delay = false;
  std::vector<Issue> dynamic_delay;

  TermStatus local_status = TermStatus::Proven;
  TermStatus status = TermStatus::Proven;
};

bool is_integer_type(const Type& type) { return type.is_integer(); }

BinaryOp reverse_comparison(BinaryOp op) {
  switch (op) {
    case BinaryOp::Less:
      return BinaryOp::Greater;
    case BinaryOp::LessEqual:
      return BinaryOp::GreaterEqual;
    case BinaryOp::Greater:
      return BinaryOp::Less;
    case BinaryOp::GreaterEqual:
      return BinaryOp::LessEqual;
    default:
      return op;
  }
}

bool is_relational(BinaryOp op) {
  return op == BinaryOp::Less || op == BinaryOp::LessEqual ||
         op == BinaryOp::Greater || op == BinaryOp::GreaterEqual;
}

struct InductionSpec {
  std::string variable;
  std::int64_t bound = 0;
  BinaryOp op = BinaryOp::Less;
  SourceLocation location;
};

bool parse_induction_condition(const Expr& condition, InductionSpec& out) {
  const auto* bin = dynamic_cast<const BinaryExpr*>(&condition);
  if (bin == nullptr) return false;
  if (!is_relational(bin->op())) return false;
  std::int64_t constant = 0;
  if (const auto* name = dynamic_cast<const NameExpr*>(&bin->lhs())) {
    if (!try_const_int(&bin->rhs(), constant)) return false;
    out.variable = name->name();
    out.bound = constant;
    out.op = bin->op();
    out.location = condition.location();
    return true;
  }
  if (const auto* name = dynamic_cast<const NameExpr*>(&bin->rhs())) {
    if (!try_const_int(&bin->lhs(), constant)) return false;
    out.variable = name->name();
    out.bound = constant;
    out.op = reverse_comparison(bin->op());
    out.location = condition.location();
    return true;
  }
  return false;
}

bool constant_condition(const Expr& condition, bool& value) {
  if (const auto* lit = dynamic_cast<const BoolLiteralExpr*>(&condition)) {
    value = lit->value();
    return true;
  }
  std::int64_t int_value = 0;
  if (try_const_int(&condition, int_value)) {
    value = int_value != 0;
    return true;
  }
  return false;
}

std::uint64_t sat_add_u64(std::uint64_t a, std::uint64_t b, bool& overflow) {
  if (b > kMaxU64 - a) {
    overflow = true;
    return kMaxU64;
  }
  return a + b;
}

// Computes the number of iterations of a simple induction loop when it is
// guaranteed to terminate, or false when termination cannot be shown.
bool compute_trip_count(std::int64_t initial, std::int64_t bound,
                        BinaryOp op, std::int64_t delta,
                        std::uint64_t& trips) {
  const bool increases = delta > 0;
  if (delta == 0) return false;
  auto already_done = [&]() {
    switch (op) {
      case BinaryOp::Less:
        return initial >= bound;
      case BinaryOp::LessEqual:
        return initial > bound;
      case BinaryOp::Greater:
        return initial <= bound;
      case BinaryOp::GreaterEqual:
        return initial < bound;
      default:
        return false;
    }
  };
  if (already_done()) {
    trips = 0;
    return true;
  }
  if ((op == BinaryOp::Less || op == BinaryOp::LessEqual) && !increases) {
    return false;
  }
  if ((op == BinaryOp::Greater || op == BinaryOp::GreaterEqual) && increases) {
    return false;
  }
  const std::uint64_t step =
      increases ? static_cast<std::uint64_t>(delta)
                : static_cast<std::uint64_t>(-(delta + 1)) + 1;
  if (op == BinaryOp::Less) {
    const std::uint64_t distance =
        static_cast<std::uint64_t>(bound - initial);
    trips = (distance + step - 1) / step;
    return true;
  }
  if (op == BinaryOp::LessEqual) {
    if (bound == std::numeric_limits<std::int64_t>::max()) return false;
    const std::uint64_t distance =
        static_cast<std::uint64_t>(bound - initial) + 1;
    trips = (distance + step - 1) / step;
    return true;
  }
  if (op == BinaryOp::Greater) {
    const std::uint64_t distance =
        static_cast<std::uint64_t>(initial - bound);
    trips = (distance + step - 1) / step;
    return true;
  }
  if (op == BinaryOp::GreaterEqual) {
    if (initial == std::numeric_limits<std::int64_t>::max()) return false;
    const std::uint64_t distance =
        static_cast<std::uint64_t>(initial - bound) + 1;
    trips = (distance + step - 1) / step;
    return true;
  }
  return false;
}

}  // namespace

struct ProgressVerifier::Impl {
  DiagnosticEngine& diagnostics;
  std::unordered_map<std::string, const FunctionDecl*> symbol_declarations;
  std::unordered_map<const FunctionDecl*, std::string> declaration_symbols;
  std::unordered_map<const FunctionDecl*, FunctionInfo> infos;
  std::vector<const FunctionDecl*> functions_with_bodies;
  // Async functions are lowered by the frontend into a state-machine factory
  // (the user-visible function) plus generated resume/step/drop functions.
  // Generated helpers are not user obligations; annotated factories are
  // reported as unproven because scheduling is not modeled here.
  std::unordered_set<const FunctionDecl*> async_factories;
  std::unordered_map<const Program*, std::unordered_set<std::string>>
      async_generated_by_program;
  NvePolicy policy;

  const FunctionDecl* current_fn = nullptr;
  FunctionInfo* current = nullptr;
  bool in_closure = false;
  int timeout_depth = 0;
  std::size_t closure_scan_depth = 0;

  std::unordered_set<std::string> emitted;
  std::size_t functions_analyzed = 0;
  std::size_t contradictions_reported = 0;
  std::size_t advisories_reported = 0;
  std::size_t termination_proven_count = 0;
  std::size_t liveness_proven_count = 0;
  std::size_t timing_violation_count = 0;
  double elapsed_ms = 0.0;

  Impl(DiagnosticEngine& diag,
       std::unordered_map<std::string, const FunctionDecl*> sym_decls,
       std::unordered_map<const FunctionDecl*, std::string> decl_syms)
      : diagnostics(diag),
        symbol_declarations(std::move(sym_decls)),
        declaration_symbols(std::move(decl_syms)) {}

  void emit_error(const SourceLocation& loc, const std::string& message) {
    const std::string key = "E|" + loc.file + ":" +
                            std::to_string(loc.offset) + "|" + message;
    if (!emitted.insert(key).second) return;
    ++contradictions_reported;
    diagnostics.error(diag::kProgressViolation, loc, message);
  }

  void emit_unproven(const SourceLocation& loc, const std::string& message,
                     const std::string& recommendation) {
    const std::string key = "U|" + loc.file + ":" +
                            std::to_string(loc.offset) + "|" + message;
    if (!emitted.insert(key).second) return;
    if (policy.mode == NvePolicyMode::Enforce) {
      ++contradictions_reported;
      diagnostics.error(diag::kProgressViolation, loc, message);
      return;
    }
    ++advisories_reported;
    const std::string limits =
        std::string(diag::kSecurityLimitsDisclosure) +
        " Ordinary progress analysis does not prove general termination, "
        "temporal liveness, real-time deadlines, fairness, or OS scheduling.";
    diagnostics.security_warning(
        diag::kSecurityAdvisoryProgress, loc, message, recommendation,
        "Add a structural termination argument or enforce the obligation.",
        limits);
  }

  void emit_unproven_at_obligation(const SourceLocation& loc,
                                   const std::string& message) {
    if (policy.mode == NvePolicyMode::Enforce) {
      emit_unproven(loc, message,
                    "Use timed wait variants or remove the blocking wait.");
      return;
    }
    const std::string key = "UO|" + loc.file + ":" +
                            std::to_string(loc.offset) + "|" + message;
    if (!emitted.insert(key).second) return;
    ++advisories_reported;
    const std::string limits =
        std::string(diag::kSecurityLimitsDisclosure) +
        " Ordinary progress analysis does not prove general termination, "
        "temporal liveness, real-time deadlines, fairness, or OS scheduling.";
    diagnostics.security_warning(
        diag::kSecurityAdvisoryProgress, loc, message,
        "Use timed wait variants or remove the blocking wait from the "
        "liveness-critical path.",
        "Add a structural termination argument or enforce the obligation.",
        limits);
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

  void add_contradiction(const SourceLocation& loc, const std::string& msg) {
    if (current == nullptr) return;
    if (in_closure) {
      current->unproven.push_back({loc, msg + " (inside closure)"});
      return;
    }
    current->contradictions.push_back({loc, msg});
  }

  void add_unproven(const SourceLocation& loc, const std::string& msg) {
    if (current == nullptr) return;
    current->unproven.push_back({loc, msg});
  }

  void add_wait(const SourceLocation& loc, const std::string& msg) {
    if (current == nullptr) return;
    current->waits.push_back({loc, msg});
  }

  void add_delay_us(std::uint64_t us) {
    if (current == nullptr) return;
    current->local_delay_us =
        sat_add_u64(current->local_delay_us, us, current->delay_overflow);
  }

  void add_dynamic_delay(const SourceLocation& loc, const std::string& msg) {
    if (current == nullptr) return;
    current->has_dynamic_delay = true;
    current->dynamic_delay.push_back({loc, msg});
  }

  void collect_async_metadata(const Program& program) {
    auto& generated = async_generated_by_program[&program];
    for (const auto& link : program.async_links()) {
      generated.insert(link.machine_name + "_resume");
      if (!link.step_function_name.empty()) {
        generated.insert(link.step_function_name);
      }
      if (!link.drop_function_name.empty()) {
        generated.insert(link.drop_function_name);
      }
      for (const auto& fn : program.functions()) {
        if (!fn || fn->name() != link.function_name) continue;
        if (fn->has_body() && !fn->is_external()) {
          async_factories.insert(fn.get());
        }
      }
    }
  }

  bool is_async_generated(const Program& program,
                          const FunctionDecl& fn) const {
    const auto it = async_generated_by_program.find(&program);
    if (it == async_generated_by_program.end()) return false;
    return it->second.count(fn.name()) != 0;
  }

  // ----------------------------------------------------------- AST walking
  using Env = std::unordered_map<std::string, std::int64_t>;

  int count_expr_modifications(const Expr* expr, const std::string& var,
                               std::size_t depth) {
    if (expr == nullptr || depth > kMaxAnalysisDepth) return 0;
    int n = 0;
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
        if (unary->op() == UnaryOp::PreIncrement ||
            unary->op() == UnaryOp::PreDecrement ||
            unary->op() == UnaryOp::PostIncrement ||
            unary->op() == UnaryOp::PostDecrement ||
            unary->op() == UnaryOp::AddressOf) {
          if (const auto* name =
                  dynamic_cast<const NameExpr*>(&unary->operand())) {
            if (name->name() == var) ++n;
          }
        }
        n += count_expr_modifications(&unary->operand(), var, depth + 1);
      } else if (const auto* closure = dynamic_cast<const ClosureExpr*>(expr)) {
        for (const auto& capture : closure->captures()) {
          if (capture.name == var) ++n;
        }
        if (closure->has_body()) {
          for (const auto& child : closure->body().statements()) {
            n += count_var_modifications(child.get(), var, depth + 1);
          }
        }
      } else if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
        n += count_expr_modifications(&bin->lhs(), var, depth + 1);
        n += count_expr_modifications(&bin->rhs(), var, depth + 1);
      } else if (const auto* cond = dynamic_cast<const ConditionalExpr*>(expr)) {
        n += count_expr_modifications(&cond->condition(), var, depth + 1);
        n += count_expr_modifications(&cond->then_value(), var, depth + 1);
        n += count_expr_modifications(&cond->else_value(), var, depth + 1);
      } else if (const auto* idx = dynamic_cast<const IndexExpr*>(expr)) {
        n += count_expr_modifications(&idx->base(), var, depth + 1);
        n += count_expr_modifications(&idx->index(), var, depth + 1);
      } else if (const auto* mem =
                     dynamic_cast<const MemberAccessExpr*>(expr)) {
        n += count_expr_modifications(&mem->base(), var, depth + 1);
      } else if (const auto* call = dynamic_cast<const CallExpr*>(expr)) {
        for (const auto& arg : call->arguments()) {
          n += count_expr_modifications(arg.get(), var, depth + 1);
        }
        if (call->receiver() != nullptr) n += count_expr_modifications(call->receiver(), var, depth + 1);
        if (call->callee_expr() != nullptr)
          n += count_expr_modifications(call->callee_expr(), var, depth + 1);
      } else if (const auto* cast_expr =
                     dynamic_cast<const CastExpr*>(expr)) {
        n += count_expr_modifications(&cast_expr->operand(), var, depth + 1);
      } else if (const auto* arr =
                     dynamic_cast<const ArrayLiteralExpr*>(expr)) {
        for (const auto& e : arr->elements()) n += count_expr_modifications(e.get(), var, depth + 1);
      } else if (const auto* tup =
                     dynamic_cast<const TupleLiteralExpr*>(expr)) {
        for (const auto& e : tup->elements()) n += count_expr_modifications(e.get(), var, depth + 1);
      } else if (const auto* aw = dynamic_cast<const AwaitExpr*>(expr)) {
        n += count_expr_modifications(&aw->operand(), var, depth + 1);
      } else if (const auto* pr = dynamic_cast<const PropagateExpr*>(expr)) {
        n += count_expr_modifications(&pr->operand(), var, depth + 1);
      } else if (const auto* ro = dynamic_cast<const ReadonlyExpr*>(expr)) {
        n += count_expr_modifications(&ro->operand(), var, depth + 1);
      } else if (const auto* att = dynamic_cast<const AttemptExpr*>(expr)) {
        if (att->form() == AttemptForm::Grouped) {
          for (const auto& child : att->body().statements()) {
            n += count_var_modifications(child.get(), var, depth + 1);
          }
        } else {
          n += count_expr_modifications(&att->subject(), var, depth + 1);
        }
        for (const auto& arm : att->arms()) {
          n += count_var_modifications(arm.body.get(), var, depth + 1);
        }
      } else if (const auto* m = dynamic_cast<const MatchExpr*>(expr)) {
        n += count_expr_modifications(&m->subject(), var, depth + 1);
        for (const auto& arm : m->arms()) {
          n += count_expr_modifications(arm.guard.get(), var, depth + 1);
          n += count_expr_modifications(arm.body.get(), var, depth + 1);
        }
      }
      return n;
  }

  int count_var_modifications(const Stmt* stmt, const std::string& var,
                              std::size_t depth = 0) {
    if (stmt == nullptr || depth > kMaxAnalysisDepth) return 0;
    int count = 0;

    if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
      for (const auto& child : block->statements()) {
        count += count_var_modifications(child.get(), var, depth + 1);
      }
      return count;
    }
    if (const auto* var_decl =
            dynamic_cast<const VariableDeclarationStmt*>(stmt)) {
      return count_expr_modifications(&var_decl->initializer(), var, depth + 1);
    }
    if (const auto* assign = dynamic_cast<const AssignmentStmt*>(stmt)) {
      if (const auto* name =
              dynamic_cast<const NameExpr*>(&assign->target())) {
        if (name->name() == var) ++count;
      }
      count += count_expr_modifications(&assign->value(), var, depth + 1);
      return count;
    }
    if (const auto* ca = dynamic_cast<const CompoundAssignmentStmt*>(stmt)) {
      if (ca->is_simple_name() && ca->name() == var) ++count;
      count += count_expr_modifications(&ca->value(), var, depth + 1);
      return count;
    }
    if (const auto* exprs = dynamic_cast<const ExprStmt*>(stmt)) {
      return count_expr_modifications(&exprs->expr(), var, depth + 1);
    }
    if (const auto* ret = dynamic_cast<const ReturnStmt*>(stmt)) {
      return count_expr_modifications(ret->value(), var, depth + 1);
    }
    if (const auto* ifs = dynamic_cast<const IfStmt*>(stmt)) {
      count += count_expr_modifications(&ifs->condition(), var, depth + 1);
      count += count_var_modifications(&ifs->then_branch(), var, depth + 1);
      if (ifs->has_else()) {
        count += count_var_modifications(ifs->else_branch(), var, depth + 1);
      }
      return count;
    }
    if (const auto* w = dynamic_cast<const WhileStmt*>(stmt)) {
      count += count_expr_modifications(&w->condition(), var, depth + 1);
      count += count_var_modifications(&w->body(), var, depth + 1);
      return count;
    }
    if (const auto* d = dynamic_cast<const DoWhileStmt*>(stmt)) {
      count += count_var_modifications(&d->body(), var, depth + 1);
      count += count_expr_modifications(&d->condition(), var, depth + 1);
      return count;
    }
    if (const auto* fs = dynamic_cast<const ForStmt*>(stmt)) {
      if (fs->has_initializer())
        count += count_var_modifications(fs->initializer(), var, depth + 1);
      if (fs->has_condition()) count += count_expr_modifications(fs->condition(), var, depth + 1);
      if (fs->has_step())
        count += count_var_modifications(fs->step(), var, depth + 1);
      count += count_var_modifications(&fs->body(), var, depth + 1);
      return count;
    }
    if (const auto* fi = dynamic_cast<const ForInStmt*>(stmt)) {
      count += count_expr_modifications(&fi->container(), var, depth + 1);
      count += count_var_modifications(&fi->body(), var, depth + 1);
      return count;
    }
    if (const auto* sw = dynamic_cast<const SwitchStmt*>(stmt)) {
      count += count_expr_modifications(&sw->subject(), var, depth + 1);
      for (const auto& c : sw->cases()) {
        count += count_expr_modifications(c.label.get(), var, depth + 1);
        count += count_expr_modifications(c.guard.get(), var, depth + 1);
        if (c.body)
          count += count_var_modifications(c.body.get(), var, depth + 1);
      }
      return count;
    }
    if (const auto* ms = dynamic_cast<const MatchStmt*>(stmt)) {
      count += count_expr_modifications(&ms->subject(), var, depth + 1);
      for (const auto& arm : ms->arms()) {
        count += count_expr_modifications(arm.guard.get(), var, depth + 1);
        if (arm.body)
          count += count_var_modifications(arm.body.get(), var, depth + 1);
      }
      return count;
    }
    if (const auto* ts = dynamic_cast<const TaskScopeStmt*>(stmt)) {
      return count_var_modifications(&ts->body(), var, depth + 1);
    }
    if (const auto* sf = dynamic_cast<const StreamForStmt*>(stmt)) {
      return count_var_modifications(&sf->body(), var, depth + 1);
    }
    if (const auto* t = dynamic_cast<const TimeoutStmt*>(stmt)) {
      count += count_expr_modifications(&t->duration(), var, depth + 1);
      count += count_var_modifications(&t->body(), var, depth + 1);
      return count;
    }
    if (const auto* l = dynamic_cast<const LabelStmt*>(stmt)) {
      return l->body() ? count_var_modifications(l->body(), var, depth + 1)
                       : 0;
    }
    if (const auto* r = dynamic_cast<const ResolveStmt*>(stmt)) {
      return count_expr_modifications(&r->value(), var, depth + 1);
    }
    if (const auto* fb = dynamic_cast<const FallbackStmt*>(stmt)) {
      return count_expr_modifications(&fb->value(), var, depth + 1);
    }
    if (const auto* dc = dynamic_cast<const DeferredCleanupStmt*>(stmt)) {
      return count_expr_modifications(&dc->expression(), var, depth + 1);
    }
    if (const auto* dst = dynamic_cast<const DestructuringStmt*>(stmt)) {
      return count_expr_modifications(&dst->value(), var, depth + 1);
    }
    return count;
  }

  void collect_modified_vars(const Stmt* stmt, std::unordered_set<std::string>& out,
                             std::size_t depth = 0) {
    if (stmt == nullptr || depth > kMaxAnalysisDepth) return;
    auto expr_walk = [&](const Expr* expr) {
      if (expr == nullptr) return;
      if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
        if (unary->op() == UnaryOp::PreIncrement ||
            unary->op() == UnaryOp::PreDecrement ||
            unary->op() == UnaryOp::PostIncrement ||
            unary->op() == UnaryOp::PostDecrement) {
          if (const auto* name =
                  dynamic_cast<const NameExpr*>(&unary->operand())) {
            out.insert(name->name());
          }
        }
      }
    };
    if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
      for (const auto& child : block->statements()) {
        collect_modified_vars(child.get(), out, depth + 1);
      }
    } else if (const auto* assign = dynamic_cast<const AssignmentStmt*>(stmt)) {
      if (const auto* name = dynamic_cast<const NameExpr*>(&assign->target())) {
        out.insert(name->name());
      }
      collect_modified_vars_expr(&assign->value(), out, depth + 1);
    } else if (const auto* ca =
                   dynamic_cast<const CompoundAssignmentStmt*>(stmt)) {
      if (ca->is_simple_name()) out.insert(ca->name());
      collect_modified_vars_expr(&ca->value(), out, depth + 1);
    } else if (const auto* es = dynamic_cast<const ExprStmt*>(stmt)) {
      collect_modified_vars_expr(&es->expr(), out, depth + 1);
    } else if (const auto* ifs = dynamic_cast<const IfStmt*>(stmt)) {
      collect_modified_vars(&ifs->then_branch(), out, depth + 1);
      if (ifs->has_else())
        collect_modified_vars(ifs->else_branch(), out, depth + 1);
    } else if (const auto* w = dynamic_cast<const WhileStmt*>(stmt)) {
      collect_modified_vars(&w->body(), out, depth + 1);
    } else if (const auto* d = dynamic_cast<const DoWhileStmt*>(stmt)) {
      collect_modified_vars(&d->body(), out, depth + 1);
    } else if (const auto* fs = dynamic_cast<const ForStmt*>(stmt)) {
      if (fs->has_step()) collect_modified_vars(fs->step(), out, depth + 1);
      collect_modified_vars(&fs->body(), out, depth + 1);
    } else if (const auto* fi = dynamic_cast<const ForInStmt*>(stmt)) {
      out.insert(fi->item_name());
      collect_modified_vars(&fi->body(), out, depth + 1);
    } else if (const auto* sw = dynamic_cast<const SwitchStmt*>(stmt)) {
      for (const auto& c : sw->cases()) {
        if (c.body) collect_modified_vars(c.body.get(), out, depth + 1);
      }
    } else if (const auto* ms = dynamic_cast<const MatchStmt*>(stmt)) {
      for (const auto& arm : ms->arms()) {
        if (arm.body) collect_modified_vars(arm.body.get(), out, depth + 1);
      }
    } else if (const auto* ts = dynamic_cast<const TaskScopeStmt*>(stmt)) {
      collect_modified_vars(&ts->body(), out, depth + 1);
    } else if (const auto* t = dynamic_cast<const TimeoutStmt*>(stmt)) {
      collect_modified_vars(&t->body(), out, depth + 1);
    } else if (const auto* l = dynamic_cast<const LabelStmt*>(stmt)) {
      if (l->body()) collect_modified_vars(l->body(), out, depth + 1);
    } else if (const auto* dc = dynamic_cast<const DeferredCleanupStmt*>(stmt)) {
      collect_modified_vars_expr(&dc->expression(), out, depth + 1);
    } else if (const auto* sf = dynamic_cast<const StreamForStmt*>(stmt)) {
      collect_modified_vars(&sf->body(), out, depth + 1);
    }
    (void)expr_walk;
  }

  void collect_modified_vars_expr(const Expr* expr,
                                  std::unordered_set<std::string>& out,
                                  std::size_t depth) {
    if (expr == nullptr || depth > kMaxAnalysisDepth) return;
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
      if (unary->op() == UnaryOp::PreIncrement ||
          unary->op() == UnaryOp::PreDecrement ||
          unary->op() == UnaryOp::PostIncrement ||
          unary->op() == UnaryOp::PostDecrement ||
          unary->op() == UnaryOp::AddressOf) {
        if (const auto* name =
                dynamic_cast<const NameExpr*>(&unary->operand())) {
          out.insert(name->name());
        }
      }
      collect_modified_vars_expr(&unary->operand(), out, depth + 1);
    } else if (const auto* closure = dynamic_cast<const ClosureExpr*>(expr)) {
      for (const auto& capture : closure->captures()) {
        out.insert(capture.name);
      }
      if (closure->has_body()) {
        collect_modified_vars(&closure->body(), out, depth + 1);
      }
    } else if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
      collect_modified_vars_expr(&bin->lhs(), out, depth + 1);
      collect_modified_vars_expr(&bin->rhs(), out, depth + 1);
    } else if (const auto* call = dynamic_cast<const CallExpr*>(expr)) {
      for (const auto& arg : call->arguments()) {
        collect_modified_vars_expr(arg.get(), out, depth + 1);
      }
      if (call->receiver() != nullptr)
        collect_modified_vars_expr(call->receiver(), out, depth + 1);
    } else if (const auto* cond =
                   dynamic_cast<const ConditionalExpr*>(expr)) {
      collect_modified_vars_expr(&cond->then_value(), out, depth + 1);
      collect_modified_vars_expr(&cond->else_value(), out, depth + 1);
    } else if (const auto* cast_expr = dynamic_cast<const CastExpr*>(expr)) {
      collect_modified_vars_expr(&cast_expr->operand(), out, depth + 1);
    } else if (const auto* aw = dynamic_cast<const AwaitExpr*>(expr)) {
      collect_modified_vars_expr(&aw->operand(), out, depth + 1);
    }
  }

  bool extract_step(const Stmt* stmt, const std::string& var,
                    std::int64_t& delta) {
    if (stmt == nullptr) return false;
    if (const auto* ca = dynamic_cast<const CompoundAssignmentStmt*>(stmt)) {
      if (!ca->is_simple_name() || ca->name() != var) return false;
      std::int64_t k = 0;
      if (!try_const_int(&ca->value(), k) || k <= 0) return false;
      if (ca->op() == BinaryOp::Add) {
        delta = k;
        return true;
      }
      if (ca->op() == BinaryOp::Subtract) {
        delta = -k;
        return true;
      }
      return false;
    }
    if (const auto* es = dynamic_cast<const ExprStmt*>(stmt)) {
      const Expr* expr = &es->expr();
      if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
        const auto* name = dynamic_cast<const NameExpr*>(&unary->operand());
        if (name == nullptr || name->name() != var) return false;
        if (unary->op() == UnaryOp::PreIncrement ||
            unary->op() == UnaryOp::PostIncrement) {
          delta = 1;
          return true;
        }
        if (unary->op() == UnaryOp::PreDecrement ||
            unary->op() == UnaryOp::PostDecrement) {
          delta = -1;
          return true;
        }
        return false;
      }
      if (const auto* assign = dynamic_cast<const AssignmentStmt*>(expr)) {
        const auto* target =
            dynamic_cast<const NameExpr*>(&assign->target());
        if (target == nullptr || target->name() != var) return false;
        const auto* bin = dynamic_cast<const BinaryExpr*>(&assign->value());
        if (bin == nullptr) return false;
        const auto* lhs = dynamic_cast<const NameExpr*>(&bin->lhs());
        if (lhs == nullptr || lhs->name() != var) return false;
        std::int64_t k = 0;
        if (!try_const_int(&bin->rhs(), k) || k < 0) return false;
        if (bin->op() == BinaryOp::Add && k > 0) {
          delta = k;
          return true;
        }
        if (bin->op() == BinaryOp::Subtract && k > 0) {
          delta = -k;
          return true;
        }
        return false;
      }
      return false;
    }
    if (const auto* assign = dynamic_cast<const AssignmentStmt*>(stmt)) {
      const auto* target = dynamic_cast<const NameExpr*>(&assign->target());
      if (target == nullptr || target->name() != var) return false;
      const auto* bin = dynamic_cast<const BinaryExpr*>(&assign->value());
      if (bin == nullptr) return false;
      const auto* lhs = dynamic_cast<const NameExpr*>(&bin->lhs());
      if (lhs == nullptr || lhs->name() != var) return false;
      std::int64_t k = 0;
      if (!try_const_int(&bin->rhs(), k) || k <= 0) return false;
      if (bin->op() == BinaryOp::Add) {
        delta = k;
        return true;
      }
      if (bin->op() == BinaryOp::Subtract) {
        delta = -k;
        return true;
      }
    }
    return false;
  }

  // Finds a top-level step over the variable in a while/do-while body. Returns
  // true only when the body has exactly one modification of the variable and
  // that modification is a simple monotonic step.
  bool find_body_step(const BlockStmt& body, const std::string& var,
                      std::int64_t& delta) {
    if (count_var_modifications(&body, var) != 1) return false;
    for (const auto& child : body.statements()) {
      std::int64_t local_delta = 0;
      if (extract_step(child.get(), var, local_delta)) {
        delta = local_delta;
        return true;
      }
    }
    return false;
  }

  void check_exec_budget_trips(const FunctionDecl& fn, const Program& program,
                               std::uint64_t trips,
                               const SourceLocation& loc) {
    std::uint64_t limit = kMaxU64;
    bool has_limit = false;
    for (const auto& b : program.resource_budgets()) {
      if (b.kind == "exec" && b.has_limit) {
        if (!has_limit || b.limit < limit) limit = b.limit;
        has_limit = true;
      }
    }
    for (const auto& b : fn.resource_budgets()) {
      if (b.kind == "exec" && b.has_limit) {
        if (!has_limit || b.limit < limit) limit = b.limit;
        has_limit = true;
      }
    }
    if (has_limit && trips > limit) {
      add_contradiction(loc,
                        "loop in function '" + fn.name() + "' requires at "
                        "least " + std::to_string(trips) +
                            " iterations, exceeding @budget(\"exec\", " +
                            std::to_string(limit) + ")");
    }
  }

  // Returns true when the loop has a proven finite trip count.
  bool analyze_induction_loop(const FunctionDecl& fn, const Program& program,
                              const Expr& condition, const BlockStmt& body,
                              const Env& env, const SourceLocation& loop_loc,
                              bool condition_literal_false) {
    if (condition_literal_false) {
      return true;
    }
    InductionSpec spec;
    if (!parse_induction_condition(condition, spec)) {
      add_unproven(loop_loc,
                   "loop in function '" + fn.name() +
                       "' has no proven structural iteration bound");
      return false;
    }
    std::int64_t delta = 0;
    if (!find_body_step(body, spec.variable, delta)) {
      add_unproven(loop_loc,
                   "loop in function '" + fn.name() +
                       "' does not step induction variable '" +
                       spec.variable + "' monotonically at the loop level");
      return false;
    }
    const auto it = env.find(spec.variable);
    if (it == env.end()) {
      add_unproven(loop_loc,
                   "loop in function '" + fn.name() +
                       "' has an unknown initial value for induction variable '" +
                       spec.variable + "'");
      return false;
    }
    std::uint64_t trips = 0;
    if (!compute_trip_count(it->second, spec.bound, spec.op, delta, trips)) {
      add_unproven(loop_loc,
                   "loop in function '" + fn.name() +
                       "' induction variable '" + spec.variable +
                       "' does not move toward its constant bound");
      return false;
    }
    check_exec_budget_trips(fn, program, trips, loop_loc);
    return true;
  }

  bool analyze_for_loop(const FunctionDecl& fn, const Program& program,
                        const ForStmt& fs, const Env& env,
                        const SourceLocation& loop_loc) {
    if (!fs.has_condition()) return false;
    InductionSpec spec;
    if (!parse_induction_condition(*fs.condition(), spec)) {
      add_unproven(loop_loc,
                   "for loop in function '" + fn.name() +
                       "' has no proven structural iteration bound");
      return false;
    }
    if (count_var_modifications(&fs.body(), spec.variable) != 0) {
      add_unproven(loop_loc,
                   "for loop in function '" + fn.name() +
                       "' modifies induction variable '" + spec.variable +
                       "' in its body");
      return false;
    }
    std::int64_t delta = 0;
    if (!fs.has_step() || !extract_step(fs.step(), spec.variable, delta)) {
      add_unproven(loop_loc,
                   "for loop in function '" + fn.name() +
                       "' does not step induction variable '" +
                       spec.variable + "' monotonically");
      return false;
    }
    const auto it = env.find(spec.variable);
    if (it == env.end()) {
      add_unproven(loop_loc,
                   "for loop in function '" + fn.name() +
                       "' has an unknown initial value for induction variable '" +
                       spec.variable + "'");
      return false;
    }
    std::uint64_t trips = 0;
    if (!compute_trip_count(it->second, spec.bound, spec.op, delta, trips)) {
      add_unproven(loop_loc,
                   "for loop in function '" + fn.name() +
                       "' induction variable '" + spec.variable +
                       "' does not move toward its constant bound");
      return false;
    }
    check_exec_budget_trips(fn, program, trips, loop_loc);
    return true;
  }

  bool expr_has_call(const Expr* expr, const FunctionDecl* target,
                      std::size_t depth) {
    if (expr == nullptr || depth > kMaxAnalysisDepth) return false;
    if (const auto* call = dynamic_cast<const CallExpr*>(expr)) {
      if (target == nullptr) return true;
      if (resolve_callee(*call) == target) return true;
      for (const auto& arg : call->arguments()) {
        if (expr_has_call(arg.get(), target, depth + 1)) return true;
      }
      if (call->receiver() != nullptr &&
          expr_has_call(call->receiver(), target, depth + 1)) {
        return true;
      }
      if (call->callee_expr() != nullptr &&
          expr_has_call(call->callee_expr(), target, depth + 1)) {
        return true;
      }
      return false;
    }
    if (const auto* launch = dynamic_cast<const LaunchExpr*>(expr)) {
      if (target == nullptr) return true;
      const CallExpr& call = launch->call();
      if (resolve_callee(call) == target) return true;
      for (const auto& arg : call.arguments()) {
        if (expr_has_call(arg.get(), target, depth + 1)) return true;
      }
      if (call.receiver() != nullptr &&
          expr_has_call(call.receiver(), target, depth + 1)) {
        return true;
      }
      return false;
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
      return expr_has_call(&unary->operand(), target, depth + 1);
    }
    if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
      return expr_has_call(&bin->lhs(), target, depth + 1) ||
             expr_has_call(&bin->rhs(), target, depth + 1);
    }
    if (const auto* cond = dynamic_cast<const ConditionalExpr*>(expr)) {
      return expr_has_call(&cond->condition(), target, depth + 1) ||
             expr_has_call(&cond->then_value(), target, depth + 1) ||
             expr_has_call(&cond->else_value(), target, depth + 1);
    }
    if (const auto* idx = dynamic_cast<const IndexExpr*>(expr)) {
      return expr_has_call(&idx->base(), target, depth + 1) ||
             expr_has_call(&idx->index(), target, depth + 1);
    }
    if (const auto* mem = dynamic_cast<const MemberAccessExpr*>(expr)) {
      return expr_has_call(&mem->base(), target, depth + 1);
    }
    if (const auto* cast_expr = dynamic_cast<const CastExpr*>(expr)) {
      return expr_has_call(&cast_expr->operand(), target, depth + 1);
    }
    if (const auto* arr = dynamic_cast<const ArrayLiteralExpr*>(expr)) {
      for (const auto& e : arr->elements()) {
        if (expr_has_call(e.get(), target, depth + 1)) return true;
      }
      return false;
    }
    if (const auto* tup = dynamic_cast<const TupleLiteralExpr*>(expr)) {
      for (const auto& e : tup->elements()) {
        if (expr_has_call(e.get(), target, depth + 1)) return true;
      }
      return false;
    }
    if (const auto* init = dynamic_cast<const StructInitExpr*>(expr)) {
      for (const auto& f : init->field_inits()) {
        if (expr_has_call(f.second.get(), target, depth + 1)) return true;
      }
      for (const auto& e : init->positional_inits()) {
        if (expr_has_call(e.get(), target, depth + 1)) return true;
      }
      return false;
    }
    if (const auto* closure = dynamic_cast<const ClosureExpr*>(expr)) {
      if (closure->has_body() &&
          stmt_contains_call(&closure->body(), target, depth + 1)) {
        return true;
      }
      return false;
    }
    if (const auto* aw = dynamic_cast<const AwaitExpr*>(expr)) {
      return expr_has_call(&aw->operand(), target, depth + 1);
    }
    if (const auto* pr = dynamic_cast<const PropagateExpr*>(expr)) {
      return expr_has_call(&pr->operand(), target, depth + 1);
    }
    if (const auto* ro = dynamic_cast<const ReadonlyExpr*>(expr)) {
      return expr_has_call(&ro->operand(), target, depth + 1);
    }
    if (const auto* old = dynamic_cast<const OldExpr*>(expr)) {
      return expr_has_call(&old->operand(), target, depth + 1);
    }
    if (const auto* match = dynamic_cast<const MatchExpr*>(expr)) {
      if (expr_has_call(&match->subject(), target, depth + 1)) return true;
      for (const auto& arm : match->arms()) {
        if (expr_has_call(arm.guard.get(), target, depth + 1)) return true;
        if (expr_has_call(arm.body.get(), target, depth + 1)) return true;
      }
      return false;
    }
    if (const auto* is = dynamic_cast<const IsExpr*>(expr)) {
      return expr_has_call(&is->subject(), target, depth + 1);
    }
    if (const auto* attempt = dynamic_cast<const AttemptExpr*>(expr)) {
      if (attempt->form() == AttemptForm::Grouped) {
        if (stmt_contains_call(&attempt->body(), target, depth + 1)) {
          return true;
        }
      } else if (expr_has_call(&attempt->subject(), target, depth + 1)) {
        return true;
      }
      for (const auto& arm : attempt->arms()) {
        if (stmt_contains_call(arm.body.get(), target, depth + 1)) {
          return true;
        }
      }
      return false;
    }
    return false;
  }

  bool stmt_contains_call(const Stmt* stmt, const FunctionDecl* target,
                          std::size_t depth) {
    if (stmt == nullptr || depth > kMaxAnalysisDepth) return false;
    if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
      for (const auto& child : block->statements()) {
        if (stmt_contains_call(child.get(), target, depth + 1)) return true;
      }
      return false;
    }
    if (const auto* var = dynamic_cast<const VariableDeclarationStmt*>(stmt)) {
      return expr_has_call(&var->initializer(), target, depth + 1);
    }
    if (const auto* dst = dynamic_cast<const DestructuringStmt*>(stmt)) {
      return expr_has_call(&dst->value(), target, depth + 1);
    }
    if (const auto* assign = dynamic_cast<const AssignmentStmt*>(stmt)) {
      return expr_has_call(&assign->value(), target, depth + 1) ||
             expr_has_call(&assign->target(), target, depth + 1);
    }
    if (const auto* ca = dynamic_cast<const CompoundAssignmentStmt*>(stmt)) {
      return expr_has_call(&ca->value(), target, depth + 1);
    }
    if (const auto* es = dynamic_cast<const ExprStmt*>(stmt)) {
      return expr_has_call(&es->expr(), target, depth + 1);
    }
    if (const auto* ret = dynamic_cast<const ReturnStmt*>(stmt)) {
      return expr_has_call(ret->value(), target, depth + 1);
    }
    if (const auto* ifs = dynamic_cast<const IfStmt*>(stmt)) {
      if (expr_has_call(&ifs->condition(), target, depth + 1)) return true;
      if (stmt_contains_call(&ifs->then_branch(), target, depth + 1)) {
        return true;
      }
      if (ifs->has_else() &&
          stmt_contains_call(ifs->else_branch(), target, depth + 1)) {
        return true;
      }
      return false;
    }
    if (const auto* w = dynamic_cast<const WhileStmt*>(stmt)) {
      if (expr_has_call(&w->condition(), target, depth + 1)) return true;
      return stmt_contains_call(&w->body(), target, depth + 1);
    }
    if (const auto* d = dynamic_cast<const DoWhileStmt*>(stmt)) {
      if (stmt_contains_call(&d->body(), target, depth + 1)) return true;
      return expr_has_call(&d->condition(), target, depth + 1);
    }
    if (const auto* fs = dynamic_cast<const ForStmt*>(stmt)) {
      if (fs->has_initializer() &&
          stmt_contains_call(fs->initializer(), target, depth + 1)) {
        return true;
      }
      if (fs->has_condition() &&
          expr_has_call(fs->condition(), target, depth + 1)) {
        return true;
      }
      if (fs->has_step() &&
          stmt_contains_call(fs->step(), target, depth + 1)) {
        return true;
      }
      return stmt_contains_call(&fs->body(), target, depth + 1);
    }
    if (const auto* fi = dynamic_cast<const ForInStmt*>(stmt)) {
      if (expr_has_call(&fi->container(), target, depth + 1)) return true;
      return stmt_contains_call(&fi->body(), target, depth + 1);
    }
    if (const auto* sw = dynamic_cast<const SwitchStmt*>(stmt)) {
      if (expr_has_call(&sw->subject(), target, depth + 1)) return true;
      for (const auto& c : sw->cases()) {
        if (expr_has_call(c.label.get(), target, depth + 1)) return true;
        if (expr_has_call(c.guard.get(), target, depth + 1)) return true;
        if (c.body &&
            stmt_contains_call(c.body.get(), target, depth + 1)) {
          return true;
        }
      }
      return false;
    }
    if (const auto* ms = dynamic_cast<const MatchStmt*>(stmt)) {
      if (expr_has_call(&ms->subject(), target, depth + 1)) return true;
      for (const auto& arm : ms->arms()) {
        if (expr_has_call(arm.guard.get(), target, depth + 1)) return true;
        if (arm.body &&
            stmt_contains_call(arm.body.get(), target, depth + 1)) {
          return true;
        }
      }
      return false;
    }
    if (const auto* ts = dynamic_cast<const TaskScopeStmt*>(stmt)) {
      return stmt_contains_call(&ts->body(), target, depth + 1);
    }
    if (const auto* sf = dynamic_cast<const StreamForStmt*>(stmt)) {
      return stmt_contains_call(&sf->body(), target, depth + 1);
    }
    if (const auto* t = dynamic_cast<const TimeoutStmt*>(stmt)) {
      if (expr_has_call(&t->duration(), target, depth + 1)) return true;
      return stmt_contains_call(&t->body(), target, depth + 1);
    }
    if (const auto* l = dynamic_cast<const LabelStmt*>(stmt)) {
      return l->body() &&
             stmt_contains_call(l->body(), target, depth + 1);
    }
    if (const auto* r = dynamic_cast<const ResolveStmt*>(stmt)) {
      return expr_has_call(&r->value(), target, depth + 1);
    }
    if (const auto* fb = dynamic_cast<const FallbackStmt*>(stmt)) {
      return expr_has_call(&fb->value(), target, depth + 1);
    }
    if (const auto* dc = dynamic_cast<const DeferredCleanupStmt*>(stmt)) {
      return expr_has_call(&dc->expression(), target, depth + 1);
    }
    return false;
  }

  void scan_loop_exits(const Stmt* stmt, bool& has_exit, bool& has_call,
                       std::size_t depth = 0) {
    if (stmt == nullptr || depth > kMaxAnalysisDepth) return;
    if (dynamic_cast<const BreakStmt*>(stmt) != nullptr ||
        dynamic_cast<const ReturnStmt*>(stmt) != nullptr ||
        dynamic_cast<const ResolveStmt*>(stmt) != nullptr ||
        dynamic_cast<const GotoStmt*>(stmt) != nullptr) {
      has_exit = true;
      return;
    }
    if (!has_call && stmt_contains_call(stmt, nullptr, depth)) {
      has_call = true;
    }
    if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
      for (const auto& child : block->statements()) {
        scan_loop_exits(child.get(), has_exit, has_call, depth + 1);
      }
    } else if (const auto* ifs = dynamic_cast<const IfStmt*>(stmt)) {
      scan_loop_exits(&ifs->then_branch(), has_exit, has_call, depth + 1);
      if (ifs->has_else()) {
        scan_loop_exits(ifs->else_branch(), has_exit, has_call, depth + 1);
      }
    } else if (const auto* w = dynamic_cast<const WhileStmt*>(stmt)) {
      scan_loop_exits(&w->body(), has_exit, has_call, depth + 1);
    } else if (const auto* d = dynamic_cast<const DoWhileStmt*>(stmt)) {
      scan_loop_exits(&d->body(), has_exit, has_call, depth + 1);
    } else if (const auto* fs = dynamic_cast<const ForStmt*>(stmt)) {
      scan_loop_exits(&fs->body(), has_exit, has_call, depth + 1);
    } else if (const auto* fi = dynamic_cast<const ForInStmt*>(stmt)) {
      scan_loop_exits(&fi->body(), has_exit, has_call, depth + 1);
    } else if (const auto* ts = dynamic_cast<const TaskScopeStmt*>(stmt)) {
      scan_loop_exits(&ts->body(), has_exit, has_call, depth + 1);
    } else if (const auto* sf = dynamic_cast<const StreamForStmt*>(stmt)) {
      scan_loop_exits(&sf->body(), has_exit, has_call, depth + 1);
    } else if (const auto* t = dynamic_cast<const TimeoutStmt*>(stmt)) {
      scan_loop_exits(&t->body(), has_exit, has_call, depth + 1);
    } else if (const auto* sw = dynamic_cast<const SwitchStmt*>(stmt)) {
      for (const auto& c : sw->cases()) {
        if (c.body) {
          scan_loop_exits(c.body.get(), has_exit, has_call, depth + 1);
        }
      }
    } else if (const auto* ms = dynamic_cast<const MatchStmt*>(stmt)) {
      for (const auto& arm : ms->arms()) {
        if (arm.body) {
          scan_loop_exits(arm.body.get(), has_exit, has_call, depth + 1);
        }
      }
    } else if (const auto* l = dynamic_cast<const LabelStmt*>(stmt)) {
      if (l->body()) {
        scan_loop_exits(l->body(), has_exit, has_call, depth + 1);
      }
    }
  }
  void report_infinite_loop(const SourceLocation& loc, bool& has_exit,
                            bool& has_call) {
    if (!in_closure && !has_exit && !has_call) {
      add_contradiction(loc,
                        "literal infinite loop has no modeled exit; function '" +
                            (current_fn ? current_fn->name() : std::string()) +
                            "' does not terminate");
      return;
    }
    add_unproven(loc,
                 "literal infinite loop in function '" +
                     (current_fn ? current_fn->name() : std::string()) +
                     "' has no proven exit path");
  }

  void invalidate_modified(const Stmt& body, Env& env) {
    std::unordered_set<std::string> modified;
    collect_modified_vars(&body, modified);
    for (const auto& name : modified) env.erase(name);
  }

  // ------------------------------------------------------- expression scan
  void scan_expr(const Expr* expr, Env& env, std::size_t depth) {
    if (expr == nullptr || depth > kMaxAnalysisDepth) return;
    if (const auto* call = dynamic_cast<const CallExpr*>(expr)) {
      scan_call(*call, env, depth);
      return;
    }
    if (const auto* launch = dynamic_cast<const LaunchExpr*>(expr)) {
      const CallExpr& call = launch->call();
      for (const auto& arg : call.arguments()) {
        scan_expr(arg.get(), env, depth + 1);
      }
      if (call.receiver() != nullptr)
        scan_expr(call.receiver(), env, depth + 1);
      add_dynamic_delay(
          launch->location(),
          "launch of an async task in '" +
              (current_fn ? current_fn->name() : std::string()) +
              "' has unmodeled scheduling and completion timing");
      return;
    }
    if (const auto* closure = dynamic_cast<const ClosureExpr*>(expr)) {
      if (!closure->has_body() || closure_scan_depth > 8) return;
      const bool saved_in_closure = in_closure;
      const int saved_timeout_depth = timeout_depth;
      in_closure = true;
      timeout_depth = 0;
      ++closure_scan_depth;
      Env closure_env;
      scan_block(closure->body(), closure_env, depth + 1);
      --closure_scan_depth;
      in_closure = saved_in_closure;
      timeout_depth = saved_timeout_depth;
      return;
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
      scan_expr(&unary->operand(), env, depth + 1);
      return;
    }
    if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
      scan_expr(&bin->lhs(), env, depth + 1);
      scan_expr(&bin->rhs(), env, depth + 1);
      return;
    }
    if (const auto* cond = dynamic_cast<const ConditionalExpr*>(expr)) {
      scan_expr(&cond->condition(), env, depth + 1);
      scan_expr(&cond->then_value(), env, depth + 1);
      scan_expr(&cond->else_value(), env, depth + 1);
      return;
    }
    if (const auto* idx = dynamic_cast<const IndexExpr*>(expr)) {
      scan_expr(&idx->base(), env, depth + 1);
      scan_expr(&idx->index(), env, depth + 1);
      return;
    }
    if (const auto* mem = dynamic_cast<const MemberAccessExpr*>(expr)) {
      scan_expr(&mem->base(), env, depth + 1);
      return;
    }
    if (const auto* cast_expr = dynamic_cast<const CastExpr*>(expr)) {
      scan_expr(&cast_expr->operand(), env, depth + 1);
      return;
    }
    if (const auto* arr = dynamic_cast<const ArrayLiteralExpr*>(expr)) {
      for (const auto& e : arr->elements())
        scan_expr(e.get(), env, depth + 1);
      return;
    }
    if (const auto* tup = dynamic_cast<const TupleLiteralExpr*>(expr)) {
      for (const auto& e : tup->elements())
        scan_expr(e.get(), env, depth + 1);
      return;
    }
    if (const auto* init = dynamic_cast<const StructInitExpr*>(expr)) {
      for (const auto& f : init->field_inits())
        scan_expr(f.second.get(), env, depth + 1);
      for (const auto& e : init->positional_inits())
        scan_expr(e.get(), env, depth + 1);
      return;
    }
    if (const auto* aw = dynamic_cast<const AwaitExpr*>(expr)) {
      scan_expr(&aw->operand(), env, depth + 1);
      return;
    }
    if (const auto* pr = dynamic_cast<const PropagateExpr*>(expr)) {
      scan_expr(&pr->operand(), env, depth + 1);
      return;
    }
    if (const auto* ro = dynamic_cast<const ReadonlyExpr*>(expr)) {
      scan_expr(&ro->operand(), env, depth + 1);
      return;
    }
    if (const auto* old = dynamic_cast<const OldExpr*>(expr)) {
      scan_expr(&old->operand(), env, depth + 1);
      return;
    }
    if (const auto* match = dynamic_cast<const MatchExpr*>(expr)) {
      scan_expr(&match->subject(), env, depth + 1);
      for (const auto& arm : match->arms()) {
        Env arm_env = env;
        scan_expr(arm.guard.get(), arm_env, depth + 1);
        scan_expr(arm.body.get(), arm_env, depth + 1);
      }
      return;
    }
    if (const auto* is = dynamic_cast<const IsExpr*>(expr)) {
      scan_expr(&is->subject(), env, depth + 1);
      return;
    }
    if (const auto* attempt = dynamic_cast<const AttemptExpr*>(expr)) {
      if (attempt->form() == AttemptForm::Grouped) {
        Env body_env = env;
        scan_block(attempt->body(), body_env, depth + 1);
      } else {
        scan_expr(&attempt->subject(), env, depth + 1);
      }
      for (const auto& arm : attempt->arms()) {
        Env arm_env = env;
        scan_stmt(arm.body.get(), arm_env, depth + 1);
      }
      return;
    }
  }

  void scan_call(const CallExpr& call, Env& env, std::size_t depth) {
    const std::string sym = call_sym(call);
    for (const auto& arg : call.arguments()) {
      scan_expr(arg.get(), env, depth + 1);
    }
    if (call.receiver() != nullptr) {
      scan_expr(call.receiver(), env, depth + 1);
    }
    if (call.callee_expr() != nullptr) {
      scan_expr(call.callee_expr(), env, depth + 1);
    }

    bool is_us = false;
    if (is_sleep_symbol(sym, is_us)) {
      std::int64_t amount = 0;
      if (!call.arguments().empty() &&
          try_const_int(call.arguments()[0].get(), amount) && amount >= 0) {
        const std::uint64_t unit = is_us ? 1 : 1000;
        add_delay_us(static_cast<std::uint64_t>(amount) * unit);
      } else {
        add_dynamic_delay(call.location(),
                          "sleep duration in '" +
                              (current_fn ? current_fn->name() : std::string()) +
                              "' is not a constant; timing bound is unproven");
      }
      return;
    }

    if (is_spawn_symbol(sym)) {
      // Spawned closures are scanned above; the call itself returns a handle.
      return;
    }

    if (is_try_wait_symbol(sym)) {
      return;
    }
    if (is_timed_wait_symbol(sym)) {
      std::int64_t ms = 0;
      const bool has_args = !call.arguments().empty();
      if (has_args &&
          try_const_int(call.arguments().back().get(), ms) && ms >= 0) {
        add_delay_us(static_cast<std::uint64_t>(ms) * 1000);
      } else if (has_args) {
        add_dynamic_delay(
            call.location(),
            "timed wait in '" +
                (current_fn ? current_fn->name() : std::string()) +
                "' uses a non-constant timeout; timing bound is unproven");
      }
      return;
    }
    if (is_unbounded_wait_symbol(sym)) {
      if (timeout_depth > 0) {
        // Bounded under the enclosing with_timeout region and the documented
        // timer/scheduler assumption.
        return;
      }
      add_wait(call.location(),
               "function '" +
                   (current_fn ? current_fn->name() : std::string()) +
                   "' performs an untimed blocking wait via '" + sym + "'");
      return;
    }

    if (is_non_returning_builtin(sym)) return;
    if (is_known_pure_builtin(sym) || is_atomic_builtin(sym)) return;

    if (call.is_indirect_call()) {
      add_unproven(call.location(),
                   "function '" +
                       (current_fn ? current_fn->name() : std::string()) +
                       "' performs an indirect call; termination and progress "
                       "are unproven");
      return;
    }
    const FunctionDecl* callee = resolve_callee(call);
    if (callee == nullptr || callee->is_external() || !callee->has_body()) {
      add_unproven(call.location(),
                   "function '" +
                       (current_fn ? current_fn->name() : std::string()) +
                       "' calls unmodeled or external function '" +
                       (sym.empty() ? std::string("<unknown>") : sym) +
                       "'; termination is unproven");
      return;
    }
    if (async_factories.count(callee) != 0) {
      add_unproven(call.location(),
                   "function '" +
                       (current_fn ? current_fn->name() : std::string()) +
                       "' calls async function '" + callee->name() +
                       "' directly; its state-machine scheduling and progress "
                       "are unproven");
      add_dynamic_delay(call.location(),
                        "call to async function '" + callee->name() +
                            "' has unmodeled scheduling timing");
      return;
    }
    if (current != nullptr) {
      current->direct_callees.push_back(callee);
      if (callee == current_fn) {
        current->has_self_call = true;
        current->self_calls.push_back(&call);
      }
    }
  }

  // -------------------------------------------------------- statement scan
  void scan_block(const BlockStmt& block, Env& env, std::size_t depth) {
    std::unordered_set<std::string> declared;
    for (const auto& child : block.statements()) {
      if (const auto* var =
              dynamic_cast<const VariableDeclarationStmt*>(child.get())) {
        declared.insert(var->name());
      }
      scan_stmt(child.get(), env, depth + 1);
    }
    for (const auto& name : declared) env.erase(name);
  }

  void scan_stmt(const Stmt* stmt, Env& env, std::size_t depth) {
    if (stmt == nullptr || depth > kMaxAnalysisDepth || current_fn == nullptr ||
        current == nullptr) {
      return;
    }
    if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
      scan_block(*block, env, depth);
      return;
    }
    if (const auto* var = dynamic_cast<const VariableDeclarationStmt*>(stmt)) {
      scan_expr(&var->initializer(), env, depth + 1);
      std::int64_t value = 0;
      if (try_const_int(&var->initializer(), value)) {
        env[var->name()] = value;
      } else {
        env.erase(var->name());
      }
      return;
    }
    if (const auto* dst = dynamic_cast<const DestructuringStmt*>(stmt)) {
      scan_expr(&dst->value(), env, depth + 1);
      return;
    }
    if (const auto* assign = dynamic_cast<const AssignmentStmt*>(stmt)) {
      scan_expr(&assign->value(), env, depth + 1);
      if (const auto* name =
              dynamic_cast<const NameExpr*>(&assign->target())) {
        std::int64_t value = 0;
        if (try_const_int(&assign->value(), value)) {
          env[name->name()] = value;
        } else {
          env.erase(name->name());
        }
      }
      return;
    }
    if (const auto* ca = dynamic_cast<const CompoundAssignmentStmt*>(stmt)) {
      scan_expr(&ca->value(), env, depth + 1);
      if (ca->is_simple_name()) {
        const auto it = env.find(ca->name());
        std::int64_t rhs = 0;
        bool folded = false;
        if (it != env.end() && try_const_int(&ca->value(), rhs)) {
          if (ca->op() == BinaryOp::Add) {
            env[ca->name()] = it->second + rhs;
            folded = true;
          } else if (ca->op() == BinaryOp::Subtract) {
            env[ca->name()] = it->second - rhs;
            folded = true;
          }
        }
        if (!folded) env.erase(ca->name());
      }
      return;
    }
    if (const auto* exprs = dynamic_cast<const ExprStmt*>(stmt)) {
      scan_expr(&exprs->expr(), env, depth + 1);
      return;
    }
    if (const auto* ret = dynamic_cast<const ReturnStmt*>(stmt)) {
      scan_expr(ret->value(), env, depth + 1);
      return;
    }
    if (const auto* ifs = dynamic_cast<const IfStmt*>(stmt)) {
      scan_expr(&ifs->condition(), env, depth + 1);
      Env then_env = env;
      Env else_env = env;
      scan_stmt(&ifs->then_branch(), then_env, depth + 1);
      if (ifs->has_else()) scan_stmt(ifs->else_branch(), else_env, depth + 1);
      Env merged;
      for (const auto& entry : then_env) {
        const auto it = else_env.find(entry.first);
        if (it != else_env.end() && it->second == entry.second) {
          merged[entry.first] = entry.second;
        }
      }
      env = std::move(merged);
      return;
    }
    if (const auto* w = dynamic_cast<const WhileStmt*>(stmt)) {
      scan_expr(&w->condition(), env, depth + 1);
      bool literal = false;
      bool literal_true = is_literal_bool(&w->condition(), literal) && literal;
      bool literal_false = is_literal_bool(&w->condition(), literal) && !literal;
      if (literal_true) {
        bool has_exit = false;
        bool has_call = false;
        scan_loop_exits(&w->body(), has_exit, has_call);
        report_infinite_loop(w->location(), has_exit, has_call);
      } else {
        analyze_induction_loop(*current_fn, *current->program, w->condition(),
                               w->body(), env, w->location(), literal_false);
      }
      Env body_env = env;
      invalidate_modified(w->body(), body_env);
      scan_stmt(&w->body(), body_env, depth + 1);
      invalidate_modified(w->body(), env);
      return;
    }
    if (const auto* d = dynamic_cast<const DoWhileStmt*>(stmt)) {
      bool literal = false;
      bool literal_true = is_literal_bool(&d->condition(), literal) && literal;
      bool literal_false = is_literal_bool(&d->condition(), literal) && !literal;
      if (literal_true) {
        bool has_exit = false;
        bool has_call = false;
        scan_loop_exits(&d->body(), has_exit, has_call);
        report_infinite_loop(d->location(), has_exit, has_call);
      } else if (literal_false) {
        // Executes at most once.
      } else {
        analyze_induction_loop(*current_fn, *current->program, d->condition(),
                               d->body(), env, d->location(), false);
      }
      Env body_env = env;
      invalidate_modified(d->body(), body_env);
      scan_stmt(&d->body(), body_env, depth + 1);
      scan_expr(&d->condition(), env, depth + 1);
      invalidate_modified(d->body(), env);
      return;
    }
    if (const auto* fs = dynamic_cast<const ForStmt*>(stmt)) {
      if (fs->has_initializer()) {
        scan_stmt(fs->initializer(), env, depth + 1);
      }
      if (fs->has_condition()) scan_expr(fs->condition(), env, depth + 1);
      if (!fs->has_condition()) {
        bool has_exit = false;
        bool has_call = false;
        scan_loop_exits(&fs->body(), has_exit, has_call);
        if (fs->has_step()) scan_loop_exits(fs->step(), has_exit, has_call);
        report_infinite_loop(fs->location(), has_exit, has_call);
      } else {
        analyze_for_loop(*current_fn, *current->program, *fs, env,
                         fs->location());
      }
      Env body_env = env;
      invalidate_modified(fs->body(), body_env);
      if (fs->has_step()) {
        std::unordered_set<std::string> step_modified;
        collect_modified_vars(fs->step(), step_modified);
        for (const auto& name : step_modified) body_env.erase(name);
      }
      if (fs->has_step()) scan_stmt(fs->step(), body_env, depth + 1);
      scan_stmt(&fs->body(), body_env, depth + 1);
      invalidate_modified(fs->body(), env);
      if (fs->has_step()) {
        std::unordered_set<std::string> step_modified;
        collect_modified_vars(fs->step(), step_modified);
        for (const auto& name : step_modified) env.erase(name);
      }
      if (fs->has_initializer()) {
        if (const auto* init_var = dynamic_cast<const VariableDeclarationStmt*>(
                fs->initializer())) {
          env.erase(init_var->name());
        }
      }
      return;
    }
    if (const auto* fi = dynamic_cast<const ForInStmt*>(stmt)) {
      scan_expr(&fi->container(), env, depth + 1);
      bool bounded = false;
      if (fi->container().type().is_array() &&
          fi->container().type().array_length() > 0) {
        bounded = true;
      }
      if (const auto* arr =
              dynamic_cast<const ArrayLiteralExpr*>(&fi->container())) {
        if (!arr->elements().empty()) bounded = true;
      }
      if (!bounded) {
        add_unproven(fi->location(),
                     "for-in loop in function '" + current_fn->name() +
                         "' iterates a container without a proven static "
                         "length bound");
      }
      Env body_env = env;
      invalidate_modified(fi->body(), body_env);
      body_env.erase(fi->item_name());
      scan_stmt(&fi->body(), body_env, depth + 1);
      invalidate_modified(fi->body(), env);
      env.erase(fi->item_name());
      return;
    }
    if (const auto* sw = dynamic_cast<const SwitchStmt*>(stmt)) {
      scan_expr(&sw->subject(), env, depth + 1);
      for (const auto& c : sw->cases()) {
        scan_expr(c.label.get(), env, depth + 1);
        Env case_env = env;
        scan_expr(c.guard.get(), case_env, depth + 1);
        if (c.body) scan_stmt(c.body.get(), case_env, depth + 1);
      }
      env.clear();
      return;
    }
    if (const auto* ms = dynamic_cast<const MatchStmt*>(stmt)) {
      scan_expr(&ms->subject(), env, depth + 1);
      for (const auto& arm : ms->arms()) {
        Env arm_env = env;
        scan_expr(arm.guard.get(), arm_env, depth + 1);
        if (arm.body) scan_stmt(arm.body.get(), arm_env, depth + 1);
      }
      env.clear();
      return;
    }
    if (const auto* ts = dynamic_cast<const TaskScopeStmt*>(stmt)) {
      scan_stmt(&ts->body(), env, depth + 1);
      return;
    }
    if (const auto* sf = dynamic_cast<const StreamForStmt*>(stmt)) {
      add_unproven(sf->location(),
                   "stream iteration in function '" + current_fn->name() +
                       "' has no proven termination bound");
      Env body_env = env;
      invalidate_modified(sf->body(), body_env);
      body_env.erase(sf->item_name());
      scan_stmt(&sf->body(), body_env, depth + 1);
      invalidate_modified(sf->body(), env);
      return;
    }
    if (const auto* t = dynamic_cast<const TimeoutStmt*>(stmt)) {
      scan_expr(&t->duration(), env, depth + 1);
      std::int64_t ms = 0;
      if (try_const_int(&t->duration(), ms) && ms >= 0) {
        add_delay_us(static_cast<std::uint64_t>(ms) * 1000);
      } else {
        add_dynamic_delay(
            t->location(),
            "with_timeout duration in '" + current_fn->name() +
                "' is not a constant; timing bound is unproven");
      }
      ++timeout_depth;
      scan_stmt(&t->body(), env, depth + 1);
      --timeout_depth;
      return;
    }
    if (const auto* l = dynamic_cast<const LabelStmt*>(stmt)) {
      if (l->body()) scan_stmt(l->body(), env, depth + 1);
      return;
    }
    if (const auto* r = dynamic_cast<const ResolveStmt*>(stmt)) {
      scan_expr(&r->value(), env, depth + 1);
      return;
    }
    if (const auto* fb = dynamic_cast<const FallbackStmt*>(stmt)) {
      scan_expr(&fb->value(), env, depth + 1);
      return;
    }
    if (const auto* dc = dynamic_cast<const DeferredCleanupStmt*>(stmt)) {
      scan_expr(&dc->expression(), env, depth + 1);
      return;
    }
  }

  // ------------------------------------------------- recursion measures
  bool is_base_condition_on(const Expr& condition, const std::string& param) {
    const auto* bin = dynamic_cast<const BinaryExpr*>(&condition);
    if (bin == nullptr) return false;
    std::int64_t constant = 0;
    BinaryOp op = bin->op();
    const NameExpr* name = nullptr;
    if (const auto* lhs = dynamic_cast<const NameExpr*>(&bin->lhs())) {
      if (!try_const_int(&bin->rhs(), constant)) return false;
      name = lhs;
    } else if (const auto* rhs = dynamic_cast<const NameExpr*>(&bin->rhs())) {
      if (!try_const_int(&bin->lhs(), constant)) return false;
      name = rhs;
      op = reverse_comparison(op);
    } else {
      return false;
    }
    if (name->name() != param) return false;
    return op == BinaryOp::Less || op == BinaryOp::LessEqual ||
           op == BinaryOp::Equal;
  }

  bool block_contains_return(const Stmt* stmt, std::size_t depth = 0) {
    if (stmt == nullptr || depth > kMaxAnalysisDepth) return false;
    if (dynamic_cast<const ReturnStmt*>(stmt) != nullptr) return true;
    if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
      for (const auto& child : block->statements()) {
        if (block_contains_return(child.get(), depth + 1)) return true;
      }
    } else if (const auto* ifs = dynamic_cast<const IfStmt*>(stmt)) {
      if (block_contains_return(&ifs->then_branch(), depth + 1)) return true;
      if (ifs->has_else() &&
          block_contains_return(ifs->else_branch(), depth + 1)) {
        return true;
      }
    }
    return false;
  }

  bool block_contains_self_call(const Stmt* stmt,
                                std::size_t depth = 0) {
    return stmt_contains_call(stmt, current_fn, depth);
  }

  bool has_base_guard(const Stmt* stmt, const std::string& param,
                      std::size_t depth = 0) {
    if (stmt == nullptr || depth > kMaxAnalysisDepth) return false;
    if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
      for (const auto& child : block->statements()) {
        if (has_base_guard(child.get(), param, depth + 1)) return true;
      }
      return false;
    }
    if (const auto* ifs = dynamic_cast<const IfStmt*>(stmt)) {
      if (is_base_condition_on(ifs->condition(), param) &&
          !block_contains_self_call(&ifs->then_branch()) &&
          block_contains_return(&ifs->then_branch())) {
        return true;
      }
      if (has_base_guard(&ifs->then_branch(), param, depth + 1)) return true;
      if (ifs->has_else() &&
          has_base_guard(ifs->else_branch(), param, depth + 1)) {
        return true;
      }
      return false;
    }
    if (const auto* ts = dynamic_cast<const TaskScopeStmt*>(stmt)) {
      return has_base_guard(&ts->body(), param, depth + 1);
    }
    if (const auto* w = dynamic_cast<const WhileStmt*>(stmt)) {
      return has_base_guard(&w->body(), param, depth + 1);
    }
    return false;
  }

  // Checks whether the self-recursive call at argument index decreases param.
  bool arg_decreases_param(const Expr* arg, const std::string& param) {
    // Accepts param - k, param + (-k), and (param - k) cast forms.
    const Expr* expr = arg;
    while (const auto* cast_expr = dynamic_cast<const CastExpr*>(expr)) {
      expr = &cast_expr->operand();
    }
    const auto* bin = dynamic_cast<const BinaryExpr*>(expr);
    if (bin == nullptr) return false;
    const auto* name = dynamic_cast<const NameExpr*>(&bin->lhs());
    if (name == nullptr || name->name() != param) return false;
    std::int64_t k = 0;
    if (!try_const_int(&bin->rhs(), k)) return false;
    if (bin->op() == BinaryOp::Subtract && k > 0) return true;
    if (bin->op() == BinaryOp::Add && k < 0) return true;
    return false;
  }

  void check_decreasing_recursion(const FunctionDecl& fn, FunctionInfo& info) {
    if (!info.has_self_call) return;
    const auto& params = fn.parameters();
    std::string measure;
    for (const auto& param : params) {
      if (!is_integer_type(param.type)) continue;
      bool all_decrease = true;
      for (const CallExpr* call : info.self_calls) {
        // Match by parameter name when the call supplies it positionally.
        std::size_t index = 0;
        bool found_index = false;
        for (std::size_t i = 0; i < params.size(); ++i) {
          if (params[i].name == param.name) {
            index = i;
            found_index = true;
            break;
          }
        }
        if (!found_index || index >= call->arguments().size() ||
            !arg_decreases_param(call->arguments()[index].get(),
                                 param.name)) {
          all_decrease = false;
          break;
        }
      }
      if (all_decrease && has_base_guard(&fn.body(), param.name)) {
        measure = param.name;
        break;
      }
    }
    if (!measure.empty()) {
      info.self_decreasing_proven = true;
    } else {
      info.unproven.push_back(
          {fn.location(),
           "recursive function '" + fn.name() +
               "' has no proven structural decreasing measure toward a base "
               "case"});
    }
  }

  bool reaches(const FunctionDecl* from, const FunctionDecl* target,
               const std::unordered_map<const FunctionDecl*,
                                        std::unordered_set<const FunctionDecl*>>&
                   edges) {
    std::unordered_set<const FunctionDecl*> visited;
    std::vector<const FunctionDecl*> work;
    work.push_back(from);
    while (!work.empty()) {
      const FunctionDecl* node = work.back();
      work.pop_back();
      if (!visited.insert(node).second) continue;
      if (node == target) return true;
      const auto it = edges.find(node);
      if (it == edges.end()) continue;
      for (const FunctionDecl* next : it->second) {
        if (visited.count(next) == 0) work.push_back(next);
      }
    }
    return false;
  }

  void compute_recursion_and_mutual() {
    std::unordered_map<const FunctionDecl*,
                       std::unordered_set<const FunctionDecl*>>
        edges;
    for (const auto& entry : infos) {
      for (const FunctionDecl* callee : entry.second.direct_callees) {
        if (infos.count(callee) != 0) edges[entry.first].insert(callee);
      }
    }
    for (auto& entry : infos) {
      const FunctionDecl* fn = entry.first;
      FunctionInfo& info = entry.second;
      bool mutual = false;
      for (const FunctionDecl* callee : info.direct_callees) {
        if (callee == fn || infos.count(callee) == 0) continue;
        if (reaches(callee, fn, edges)) {
          mutual = true;
          break;
        }
      }
      if (mutual) {
        info.has_mutual_recursion = true;
        info.self_decreasing_proven = false;
        info.unproven.push_back(
            {fn->location(),
             "mutually recursive function '" + fn->name() +
                 "' has no proven structural decreasing measure"});
      } else if (info.has_self_call) {
        check_decreasing_recursion(*fn, info);
      }
    }
  }

  // --------------------------------------------------- liveness & timing
  bool reachable_unbounded_wait(const FunctionDecl* start,
                                const FunctionDecl*& origin,
                                SourceLocation& loc, std::string& message) {
    std::unordered_set<const FunctionDecl*> visited;
    std::vector<const FunctionDecl*> work;
    work.push_back(start);
    while (!work.empty()) {
      const FunctionDecl* node = work.back();
      work.pop_back();
      if (!visited.insert(node).second) continue;
      const auto it = infos.find(node);
      if (it == infos.end()) continue;
      const FunctionInfo& info = it->second;
      if (!info.waits.empty()) {
        origin = node;
        loc = info.waits.front().location;
        message = info.waits.front().message;
        return true;
      }
      for (const FunctionDecl* callee : info.direct_callees) {
        if (visited.count(callee) == 0) work.push_back(callee);
      }
    }
    return false;
  }

  struct TimingSummary {
    std::uint64_t delay_us = 0;
    bool overflow = false;
    bool dynamic = false;
    SourceLocation dynamic_location;
    std::string dynamic_message;
  };

  TimingSummary collect_timing(const FunctionDecl* fn,
                               std::unordered_set<const FunctionDecl*>& active) {
    TimingSummary out;
    const auto it = infos.find(fn);
    if (it == infos.end()) {
      out.dynamic = true;
      out.dynamic_message = "call to unmodeled function has unknown timing";
      return out;
    }
    const FunctionInfo& info = it->second;
    out.delay_us = info.local_delay_us;
    out.overflow = info.delay_overflow;
    if (info.has_dynamic_delay && !info.dynamic_delay.empty()) {
      out.dynamic = true;
      out.dynamic_location = info.dynamic_delay.front().location;
      out.dynamic_message = info.dynamic_delay.front().message;
    }
    for (const Issue& w : info.waits) {
      out.dynamic = true;
      if (!out.dynamic_location.is_valid()) {
        out.dynamic_location = w.location;
        out.dynamic_message = w.message;
      }
    }
    if (!active.insert(fn).second) {
      out.dynamic = true;
      if (!out.dynamic_location.is_valid()) {
        out.dynamic_location = fn->location();
        out.dynamic_message = "recursive call cycle has unknown timing";
      }
      return out;
    }
    for (const FunctionDecl* callee : info.direct_callees) {
      if (callee == fn) continue;
      TimingSummary sub = collect_timing(callee, active);
      out.delay_us = sat_add_u64(out.delay_us, sub.delay_us, out.overflow);
      if (sub.dynamic && !out.dynamic) {
        out.dynamic = true;
        out.dynamic_location = sub.dynamic_location;
        out.dynamic_message = sub.dynamic_message;
      }
      if (sub.overflow) out.overflow = true;
    }
    active.erase(fn);
    return out;
  }

  void check_timing(const FunctionDecl& fn, const Program& program) {
    bool has_deadline = false;
    std::uint64_t deadline_ms = 0;
    SourceLocation deadline_loc;
    if (program.has_deadline_annotation()) {
      has_deadline = true;
      deadline_ms = program.deadline_annotation().budget_ms;
      deadline_loc = program.deadline_annotation().location;
    }
    if (fn.has_deadline_annotation()) {
      const std::uint64_t fn_ms = fn.deadline_annotation().budget_ms;
      if (!has_deadline || fn_ms < deadline_ms) {
        deadline_ms = fn_ms;
        deadline_loc = fn.deadline_annotation().location;
      }
      has_deadline = true;
    }
    if (!has_deadline) return;
    if (async_factories.count(&fn) != 0) {
      emit_unproven(
          deadline_loc,
          "timing under @deadline(" + std::to_string(deadline_ms) +
              ") for async function '" + fn.name() +
              "' is unproven: state-machine resume scheduling and await timing "
              "are not modeled",
          "Move the deadline obligation to a synchronous driver and bound it "
          "with modeled waits, or add runtime deadline enforcement.");
      return;
    }
    std::unordered_set<const FunctionDecl*> active;
    TimingSummary summary = collect_timing(&fn, active);
    const std::uint64_t limit_us =
        deadline_ms > kMaxU64 / 1000 ? kMaxU64 : deadline_ms * 1000;
    if (summary.delay_us > limit_us) {
      ++timing_violation_count;
      emit_error(deadline_loc,
                 "function '" + fn.name() + "' modeled sleep/timeout bound " +
                     std::to_string(summary.delay_us / 1000) +
                     " ms exceeds @deadline(" + std::to_string(deadline_ms) +
                     ")");
      return;
    }
    if (summary.dynamic) {
      emit_unproven(
          summary.dynamic_location.is_valid() ? summary.dynamic_location
                                              : fn.location(),
          "function '" + fn.name() + "' timing under @deadline(" +
              std::to_string(deadline_ms) + ") is unproven: " +
              (summary.dynamic_message.empty()
                   ? std::string("unmodeled duration or blocking call")
                   : summary.dynamic_message),
          "Use constant sleep/timeout durations and modeled calls, or add "
          "runtime deadline enforcement.");
    }
  }

  // ----------------------------------------------------------- reporting
  void report_termination_obligation(const FunctionDecl& fn,
                                     const std::string& context,
                                     const SourceLocation& obligation_loc) {
    const auto it = infos.find(&fn);
    if (it == infos.end()) return;
    const FunctionInfo& info = it->second;
    if (info.status == TermStatus::Proven) {
      ++termination_proven_count;
      return;
    }
    if (info.status == TermStatus::Contradiction) {
      if (!info.contradictions.empty()) {
        const Issue& issue = info.contradictions.front();
        emit_error(issue.location, issue.message);
      } else {
        emit_error(obligation_loc,
                   "function '" + fn.name() + "' contradicts " + context);
      }
      return;
    }
    // Unproven: prefer a local reason, then a callee reason, else generic.
    if (!info.unproven.empty()) {
      const Issue& issue = info.unproven.front();
      emit_unproven(issue.location,
                    context + " for function '" + fn.name() +
                        "' is unproven: " + issue.message,
                    "Add a structural bound, a decreasing recursion measure, "
                    "or replace unmodeled calls with modeled ones.");
      return;
    }
    if (!info.waits.empty()) {
      emit_unproven(info.waits.front().location,
                    context + " for function '" + fn.name() +
                        "' is unproven: " + info.waits.front().message,
                    "Use a timed wait variant or remove the blocking wait from "
                    "the liveness-critical path.");
      return;
    }
    // Propagated from a callee; locate the first unproven callee.
    for (const FunctionDecl* callee : info.direct_callees) {
      if (callee == &fn && info.self_decreasing_proven) continue;
      const auto cit = infos.find(callee);
      if (cit != infos.end() && cit->second.status != TermStatus::Proven) {
        emit_unproven(
            fn.location(),
            context + " for function '" + fn.name() +
                "' is unproven because callee '" + callee->name() +
                "' is not proven to terminate",
            "Make the callee structurally terminating or avoid calling it on "
            "the guaranteed path.");
        return;
      }
    }
    emit_unproven(obligation_loc,
                  context + " for function '" + fn.name() + "' is unproven",
                  "Provide a structural termination argument.");
  }

  void finish_statuses() {
    for (auto& entry : infos) {
      FunctionInfo& info = entry.second;
      if (!info.contradictions.empty()) {
        info.local_status = TermStatus::Contradiction;
      } else if (!info.unproven.empty() || !info.waits.empty()) {
        info.local_status = TermStatus::Unproven;
      } else {
        info.local_status = TermStatus::Proven;
      }
      info.status = info.local_status;
    }
    // Monotone propagation over direct calls. A locally proven function becomes
    // unproven when a callee is unproven/contradicting.
    bool changed = true;
    std::size_t rounds = 0;
    while (changed && rounds <= infos.size() + 2) {
      changed = false;
      ++rounds;
      for (auto& entry : infos) {
        const FunctionDecl* fn = entry.first;
        FunctionInfo& info = entry.second;
        if (info.status != TermStatus::Proven) continue;
        for (const FunctionDecl* callee : info.direct_callees) {
          if (callee == fn && info.self_decreasing_proven &&
              !info.has_mutual_recursion) {
            continue;
          }
          const auto cit = infos.find(callee);
          if (cit == infos.end()) continue;
          if (cit->second.status != TermStatus::Proven) {
            info.status = TermStatus::Unproven;
            changed = true;
            break;
          }
        }
      }
    }
  }

  bool function_annotated_terminates(const FunctionDecl& fn,
                                     const Program& program) const {
    return fn.has_terminates_annotation() ||
           program.has_terminates_annotation();
  }

  bool function_has_advanced_obligation(const FunctionDecl& fn,
                                        const Program& program) const {
    return function_annotated_terminates(fn, program) ||
           fn.has_liveness_annotation() || program.has_liveness_annotation();
  }
};

ProgressVerifier::ProgressVerifier(
    DiagnosticEngine& diagnostics,
    std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
    std::unordered_map<const FunctionDecl*, std::string> declaration_symbols)
    : impl_(std::make_unique<Impl>(diagnostics, std::move(symbol_declarations),
                                   std::move(declaration_symbols))) {}

ProgressVerifier::~ProgressVerifier() = default;

void ProgressVerifier::set_policy(NvePolicy policy) {
  impl_->policy = policy;
}

std::size_t ProgressVerifier::run(std::vector<Program*> programs) {
  const auto start = std::chrono::steady_clock::now();

  bool active = false;
  for (const Program* program : programs) {
    if (program == nullptr) continue;
    if (program->has_terminates_annotation() ||
        program->has_liveness_annotation() ||
        program->has_deadline_annotation() ||
        !program->resource_budgets().empty()) {
      active = true;
      break;
    }
    for (const auto& fn : program->functions()) {
      if (fn && (fn->has_terminates_annotation() ||
                 fn->has_liveness_annotation() ||
                 fn->has_deadline_annotation() ||
                 !fn->resource_budgets().empty())) {
        active = true;
        break;
      }
    }
    if (active) break;
  }
  if (!active) {
    impl_->elapsed_ms =
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start)
            .count();
    return 0;
  }

  for (Program* program : programs) {
    if (program == nullptr) continue;
    impl_->collect_async_metadata(*program);
  }

  std::vector<const FunctionDecl*> all_functions;
  for (Program* program : programs) {
    if (program == nullptr) continue;
    for (const auto& fn : program->functions()) {
      if (!fn || !fn->has_body() || fn->is_external()) continue;
      if (impl_->is_async_generated(*program, *fn)) continue;
      impl_->infos[fn.get()].program = program;
      impl_->functions_with_bodies.push_back(fn.get());
      all_functions.push_back(fn.get());
    }
  }

  for (const FunctionDecl* fn : all_functions) {
    impl_->current_fn = fn;
    auto& info = impl_->infos[fn];
    impl_->current = &info;
    impl_->in_closure = false;
    impl_->timeout_depth = 0;
    impl_->closure_scan_depth = 0;
    Impl::Env env;
    impl_->scan_block(fn->body(), env, 0);
    ++impl_->functions_analyzed;
  }
  impl_->current = nullptr;
  impl_->current_fn = nullptr;

  impl_->compute_recursion_and_mutual();
  impl_->finish_statuses();

  // Report obligations for annotated functions.
  for (Program* program : programs) {
    if (program == nullptr) continue;
    for (const auto& fn_ptr : program->functions()) {
      if (!fn_ptr || !fn_ptr->has_body() || fn_ptr->is_external()) continue;
      const FunctionDecl& fn = *fn_ptr;
      if (impl_->is_async_generated(*program, fn)) continue;
      const auto it = impl_->infos.find(&fn);
      if (it == impl_->infos.end()) continue;
      const FunctionInfo& info = it->second;
      const bool is_async_factory =
          impl_->async_factories.count(&fn) != 0;

      if (impl_->function_annotated_terminates(fn, *program)) {
        const SourceLocation loc =
            fn.has_terminates_annotation()
                ? fn.terminates_location()
                : program->terminates_location();
        if (is_async_factory) {
          impl_->emit_unproven(
              loc,
              "termination guarantee (@terminates) for async function '" +
                  fn.name() +
                  "' is unproven: lowered state-machine progress depends on "
                  "runtime scheduling",
              "Provide a synchronous driver with modeled termination, or rely "
              "on runtime task cancellation and scheduling guarantees.");
        } else {
          impl_->report_termination_obligation(
              fn, "termination guarantee (@terminates)", loc);
        }
      }

      for (const auto& liveness : fn.liveness_annotations()) {
        if (is_async_factory) {
          impl_->emit_unproven(
              liveness.location,
              "liveness obligation '" + liveness.property +
                  "' for async function '" + fn.name() +
                  "' is unproven: state-machine scheduling is not modeled",
              "Move the liveness obligation to a synchronous driver or add "
              "runtime deadline/cancellation enforcement.");
          continue;
        }
        ++impl_->liveness_proven_count;
        const std::string context =
            "liveness obligation '" + liveness.property + "'";
        bool failed = false;
        if (info.status != TermStatus::Proven) {
          failed = true;
          --impl_->liveness_proven_count;
          if (info.status == TermStatus::Contradiction &&
              !info.contradictions.empty()) {
            impl_->emit_error(info.contradictions.front().location,
                              context + " for function '" + fn.name() +
                                  "' fails: " +
                                  info.contradictions.front().message);
          } else {
            impl_->report_termination_obligation(fn, context + " (requires a "
                                                 "modeled terminating path)",
                                                 liveness.location);
          }
        }
        if (!failed) {
          const FunctionDecl* origin = nullptr;
          SourceLocation wait_loc;
          std::string wait_msg;
          if (impl_->reachable_unbounded_wait(&fn, origin, wait_loc,
                                              wait_msg)) {
            failed = true;
            --impl_->liveness_proven_count;
            impl_->emit_unproven_at_obligation(
                wait_loc,
                context + " for function '" + fn.name() +
                    "' is unproven: " + wait_msg +
                    " (reachable untimed blocking wait)");
          }
        }
        (void)failed;
      }

      impl_->check_timing(fn, *program);
    }
  }

  impl_->elapsed_ms =
      std::chrono::duration<double, std::milli>(
          std::chrono::steady_clock::now() - start)
          .count();
  return impl_->contradictions_reported + impl_->advisories_reported;
}

std::size_t ProgressVerifier::functions_analyzed() const {
  return impl_->functions_analyzed;
}

std::size_t ProgressVerifier::contradictions_reported() const {
  return impl_->contradictions_reported;
}

std::size_t ProgressVerifier::advisories_reported() const {
  return impl_->advisories_reported;
}

std::size_t ProgressVerifier::termination_proven() const {
  return impl_->termination_proven_count;
}

std::size_t ProgressVerifier::liveness_obligations_proven() const {
  return impl_->liveness_proven_count;
}

std::size_t ProgressVerifier::timing_violations() const {
  return impl_->timing_violation_count;
}

double ProgressVerifier::elapsed_milliseconds() const {
  return impl_->elapsed_ms;
}

}  // namespace nve
}  // namespace nirq
