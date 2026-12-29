// NVE Phase 8.4 (1.207-beta) resource guarantees static verifier.

#include "nirqoba/NVE/ResourceGuarantees.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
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

constexpr std::uint64_t kMaxU64 = std::numeric_limits<std::uint64_t>::max();
constexpr std::uint64_t kDefaultScalarBytes = 8;
constexpr std::size_t kMaxAnalysisDepth = 64;

std::uint64_t sat_add_u64(std::uint64_t a, std::uint64_t b, bool& overflow) {
  if (b > kMaxU64 - a) {
    overflow = true;
    return kMaxU64;
  }
  return a + b;
}

std::uint64_t sat_mul_u64(std::uint64_t a, std::uint64_t b, bool& overflow) {
  if (a == 0 || b == 0) return 0;
  if (a > kMaxU64 / b) {
    overflow = true;
    return kMaxU64;
  }
  return a * b;
}

bool try_get_int_literal(const Expr* expr, std::int64_t& out) {
  if (expr == nullptr) return false;
  if (const auto* int_lit = dynamic_cast<const IntegerLiteralExpr*>(expr)) {
    out = static_cast<std::int64_t>(int_lit->value());
    return true;
  }
  if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
    if (unary->op() == UnaryOp::Negate) {
      std::int64_t inner = 0;
      if (try_get_int_literal(&unary->operand(), inner)) {
        if (inner == std::numeric_limits<std::int64_t>::min()) return false;
        out = -inner;
        return true;
      }
    }
  }
  if (const auto* cast_expr = dynamic_cast<const CastExpr*>(expr)) {
    return try_get_int_literal(&cast_expr->operand(), out);
  }
  return false;
}

bool try_get_string_literal(const Expr* expr, std::string& out) {
  if (expr == nullptr) return false;
  if (const auto* str_lit = dynamic_cast<const StringLiteralExpr*>(expr)) {
    out = str_lit->value();
    return true;
  }
  return false;
}

std::uint64_t estimate_type_size_bytes(const Type& type) {
  if (type.is_array() && type.array_length() > 0) {
    bool overflow = false;
    const std::uint64_t elem = estimate_type_size_bytes(type.element_type());
    return sat_mul_u64(elem, static_cast<std::uint64_t>(type.array_length()),
                       overflow);
  }
  switch (type.kind()) {
    case TypeKind::Bool:
    case TypeKind::I8:
    case TypeKind::U8:
      return 1;
    case TypeKind::I16:
    case TypeKind::U16:
    case TypeKind::F16:
      return 2;
    case TypeKind::I32:
    case TypeKind::U32:
    case TypeKind::F32:
      return 4;
    case TypeKind::Int:
    case TypeKind::I64:
    case TypeKind::U64:
    case TypeKind::F64:
    case TypeKind::Pointer:
      return 8;
    default:
      return kDefaultScalarBytes;
  }
}

bool is_alloc_call_name(const std::string& sym) {
  return sym.find("memory.allocate") != std::string::npos ||
         sym.find("memory.manual_allocate") != std::string::npos ||
         sym.find("memory.shared_allocate") != std::string::npos ||
         sym.find("memory.secure_allocate") != std::string::npos ||
         sym.find("memory.secure_duplicate") != std::string::npos ||
         (sym.find("allocate") != std::string::npos &&
          sym.find("memory") != std::string::npos);
}

bool is_lock_acquire_call(const std::string& sym) {
  return sym.find("lock_acquire") != std::string::npos ||
         sym.find("Mutex_lock") != std::string::npos ||
         sym.find("mutex_lock") != std::string::npos ||
         sym.find("RwLock_read") != std::string::npos ||
         sym.find("RwLock_write") != std::string::npos;
}

bool is_lock_release_call(const std::string& sym) {
  return sym.find("lock_release") != std::string::npos ||
         sym.find("Mutex_unlock") != std::string::npos ||
         sym.find("mutex_unlock") != std::string::npos ||
         sym.find("RwLock_unlock") != std::string::npos;
}

std::string format_lock_key_from_arg(const Expr* arg) {
  std::string str;
  if (try_get_string_literal(arg, str) && !str.empty()) return str;
  std::int64_t id = 0;
  if (try_get_int_literal(arg, id)) return std::to_string(id);
  if (const auto* name = dynamic_cast<const NameExpr*>(arg)) {
    return name->name();
  }
  return "";
}

struct BudgetMap {
  std::unordered_map<std::string, std::pair<std::uint64_t, SourceLocation>>
      limits;

  bool has(const std::string& kind) const { return limits.count(kind) != 0; }
  std::uint64_t get(const std::string& kind) const {
    const auto it = limits.find(kind);
    return it == limits.end() ? 0 : it->second.first;
  }
  SourceLocation loc(const std::string& kind) const {
    const auto it = limits.find(kind);
    return it == limits.end() ? SourceLocation{} : it->second.second;
  }
  void set_min(const std::string& kind, std::uint64_t limit,
               const SourceLocation& location) {
    auto it = limits.find(kind);
    if (it == limits.end() || limit < it->second.first) {
      limits[kind] = {limit, location};
    }
  }
};

BudgetMap collect_budgets(const std::vector<ResourceBudgetAnnotation>& anns) {
  BudgetMap map;
  for (const auto& ann : anns) {
    if (!ann.has_limit) continue;
    map.set_min(ann.kind, ann.limit, ann.location);
  }
  return map;
}

struct LockOrderMap {
  std::unordered_map<std::string, std::size_t> rank;
  bool has_order = false;

  void add(const LockOrderAnnotation& ann) {
    if (ann.locks.size() < 2) return;
    has_order = true;
    for (std::size_t i = 0; i < ann.locks.size(); ++i) {
      if (rank.find(ann.locks[i]) == rank.end()) {
        rank[ann.locks[i]] = i;
      }
    }
  }
};

struct LockEvent {
  bool is_acquire = true;
  std::string name;
  SourceLocation location;
};

struct FunctionResourceSummary {
  std::uint64_t alloc_bytes = 0;
  std::uint64_t heap_bytes = 0;
  std::uint64_t stack_bytes = 0;
  std::uint64_t exec_ops = 0;
  bool overflow = false;
  bool has_unknown_alloc = false;
  bool has_unbounded_loop = false;
  bool has_unknown_call = false;
  bool has_dynamic_lock = false;
  bool has_deadline = false;
  std::uint64_t deadline_ms = 0;
  SourceLocation deadline_location;
  std::vector<const FunctionDecl*> direct_callees;
  std::vector<std::pair<const FunctionDecl*, SourceLocation>> call_sites;
  std::vector<LockEvent> lock_events;
  std::vector<std::string> acquired_lock_names;
  bool is_recursive = false;
  bool computed = false;
};

}  // namespace

struct ResourceGuaranteesVerifier::Impl {
  DiagnosticEngine& diagnostics;
  std::unordered_map<std::string, const FunctionDecl*> symbol_declarations;
  std::unordered_map<const FunctionDecl*, std::string> declaration_symbols;
  std::unordered_map<const FunctionDecl*, const Program*> function_program;
  std::unordered_map<const FunctionDecl*, FunctionResourceSummary> summaries;
  std::unordered_set<const FunctionDecl*> recursive_functions;
  NvePolicy policy;

  std::size_t functions_analyzed = 0;
  std::size_t contradictions_reported = 0;
  std::size_t advisories_reported = 0;
  std::size_t recursion_cycles_found = 0;
  std::size_t lock_violations_found = 0;
  double elapsed_ms = 0.0;

  Impl(DiagnosticEngine& diag,
       std::unordered_map<std::string, const FunctionDecl*> sym_decls,
       std::unordered_map<const FunctionDecl*, std::string> decl_syms)
      : diagnostics(diag),
        symbol_declarations(std::move(sym_decls)),
        declaration_symbols(std::move(decl_syms)) {}

  void emit_error(const SourceLocation& loc, const std::string& message) {
    ++contradictions_reported;
    diagnostics.error(diag::kResourceViolation, loc, message);
  }

  void emit_finding(const SourceLocation& loc, const std::string& message,
                    const std::string& recommendation) {
    if (policy.mode == NvePolicyMode::Enforce) {
      ++contradictions_reported;
      diagnostics.error(diag::kResourceViolation, loc, message);
      return;
    }
    ++advisories_reported;
    const std::string limits =
        std::string(diag::kSecurityLimitsDisclosure) +
        " Ordinary resource-bound analysis does not prove general "
        "termination, liveness, or universal deadlock freedom.";
    diagnostics.security_warning(
        diag::kSecurityAdvisoryResourceGuarantee, loc, message,
        recommendation, "Add explicit resource bounds or runtime guards.",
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

  std::string callee_symbol_name(const CallExpr& call) const {
    if (!call.resolved_symbol().empty()) return call.resolved_symbol();
    return call.callee();
  }

  void analyze_expr(const Expr* expr, FunctionResourceSummary& out,
                    std::size_t depth) {
    if (expr == nullptr || depth > kMaxAnalysisDepth) return;
    out.exec_ops = sat_add_u64(out.exec_ops, 1, out.overflow);

    if (const auto* call = dynamic_cast<const CallExpr*>(expr)) {
      const std::string sym = callee_symbol_name(*call);
      for (const auto& arg : call->arguments()) {
        analyze_expr(arg.get(), out, depth + 1);
      }
      if (call->receiver() != nullptr) {
        analyze_expr(call->receiver(), out, depth + 1);
      }
      if (call->callee_expr() != nullptr) {
        analyze_expr(call->callee_expr(), out, depth + 1);
      }

      // Check constant-argument resource API misuse (negative values).
      if (sym.find("resource.") != std::string::npos ||
          sym.find("budget_") != std::string::npos ||
          sym.find("deadline_") != std::string::npos) {
        if (sym.find("budget_alloc") != std::string::npos ||
            sym.find("budget_heap") != std::string::npos ||
            sym.find("budget_stack") != std::string::npos ||
            sym.find("budget_exec") != std::string::npos ||
            sym.find("budget_recursion") != std::string::npos ||
            sym.find("deadline_ms") != std::string::npos ||
            sym.find("deadline_narrow") != std::string::npos) {
          const std::size_t idx =
              sym.find("deadline_narrow") != std::string::npos ? 1 : 0;
          if (call->arguments().size() > idx) {
            std::int64_t val = 0;
            if (try_get_int_literal(call->arguments()[idx].get(), val) &&
                val < 0) {
              emit_error(call->location(),
                         "resource budget/deadline parameter must be "
                         "non-negative");
            }
          }
        }
      }

      // Track allocation calls. Duplication takes the source pointer first and
      // the allocated byte count second; every other allocation takes the byte
      // count first.
      if (is_alloc_call_name(sym)) {
        const std::size_t size_index =
            sym.find("memory.secure_duplicate") != std::string::npos ? 1 : 0;
        if (call->arguments().size() > size_index) {
          std::int64_t bytes = 0;
          if (try_get_int_literal(call->arguments()[size_index].get(), bytes)) {
            if (bytes < 0) {
              emit_error(call->location(),
                         "allocation size must be non-negative");
            } else {
              const std::uint64_t ubytes = static_cast<std::uint64_t>(bytes);
              out.alloc_bytes = sat_add_u64(out.alloc_bytes, ubytes, out.overflow);
              out.heap_bytes = sat_add_u64(out.heap_bytes, ubytes, out.overflow);
            }
          } else {
            out.has_unknown_alloc = true;
          }
        } else {
          out.has_unknown_alloc = true;
        }
      }

      // Track lock acquisition/release calls.
      if (is_lock_acquire_call(sym)) {
        const std::string key = !call->arguments().empty()
                                    ? format_lock_key_from_arg(
                                          call->arguments()[0].get())
                                    : "";
        if (key.empty()) {
          out.has_dynamic_lock = true;
        }
        out.lock_events.push_back(LockEvent{true, key, call->location()});
        if (!key.empty()) out.acquired_lock_names.push_back(key);
      } else if (is_lock_release_call(sym)) {
        const std::string key = !call->arguments().empty()
                                    ? format_lock_key_from_arg(
                                          call->arguments()[0].get())
                                    : "";
        out.lock_events.push_back(LockEvent{false, key, call->location()});
      }

      // Track direct call graph.
      if (const FunctionDecl* callee = resolve_callee(*call)) {
        out.direct_callees.push_back(callee);
        out.call_sites.emplace_back(callee, call->location());
      } else if (call->callee_expr() != nullptr || sym.empty()) {
        out.has_unknown_call = true;
      }
      return;
    }

    if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
      analyze_expr(&bin->lhs(), out, depth + 1);
      analyze_expr(&bin->rhs(), out, depth + 1);
      return;
    }
    if (const auto* un = dynamic_cast<const UnaryExpr*>(expr)) {
      analyze_expr(&un->operand(), out, depth + 1);
      return;
    }
    if (const auto* cond = dynamic_cast<const ConditionalExpr*>(expr)) {
      analyze_expr(&cond->condition(), out, depth + 1);
      analyze_expr(&cond->then_value(), out, depth + 1);
      analyze_expr(&cond->else_value(), out, depth + 1);
      return;
    }
    if (const auto* idx = dynamic_cast<const IndexExpr*>(expr)) {
      analyze_expr(&idx->base(), out, depth + 1);
      analyze_expr(&idx->index(), out, depth + 1);
      return;
    }
    if (const auto* mem = dynamic_cast<const MemberAccessExpr*>(expr)) {
      analyze_expr(&mem->base(), out, depth + 1);
      return;
    }
    if (const auto* cast_expr = dynamic_cast<const CastExpr*>(expr)) {
      analyze_expr(&cast_expr->operand(), out, depth + 1);
      return;
    }
    if (const auto* arr = dynamic_cast<const ArrayLiteralExpr*>(expr)) {
      for (const auto& elem : arr->elements()) {
        analyze_expr(elem.get(), out, depth + 1);
      }
      return;
    }
    if (const auto* tup = dynamic_cast<const TupleLiteralExpr*>(expr)) {
      for (const auto& elem : tup->elements()) {
        analyze_expr(elem.get(), out, depth + 1);
      }
      return;
    }
    if (const auto* closure = dynamic_cast<const ClosureExpr*>(expr)) {
      analyze_stmt(&closure->body(), out, depth + 1);
      return;
    }
  }

  void analyze_stmt(const Stmt* stmt, FunctionResourceSummary& out,
                    std::size_t depth) {
    if (stmt == nullptr || depth > kMaxAnalysisDepth) return;
    out.exec_ops = sat_add_u64(out.exec_ops, 1, out.overflow);

    if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
      for (const auto& child : block->statements()) {
        analyze_stmt(child.get(), out, depth + 1);
      }
      return;
    }
    if (const auto* var_decl =
            dynamic_cast<const VariableDeclarationStmt*>(stmt)) {
      if (var_decl->has_annotation()) {
        out.stack_bytes = sat_add_u64(
            out.stack_bytes, estimate_type_size_bytes(var_decl->annotation()),
            out.overflow);
      } else {
        out.stack_bytes =
            sat_add_u64(out.stack_bytes, kDefaultScalarBytes, out.overflow);
      }
      analyze_expr(&var_decl->initializer(), out, depth + 1);
      return;
    }
    if (const auto* expr_stmt = dynamic_cast<const ExprStmt*>(stmt)) {
      analyze_expr(&expr_stmt->expr(), out, depth + 1);
      return;
    }
    if (const auto* ret = dynamic_cast<const ReturnStmt*>(stmt)) {
      if (ret->has_value()) analyze_expr(ret->value(), out, depth + 1);
      return;
    }
    if (const auto* assign = dynamic_cast<const AssignmentStmt*>(stmt)) {
      analyze_expr(&assign->value(), out, depth + 1);
      return;
    }
    if (const auto* if_stmt = dynamic_cast<const IfStmt*>(stmt)) {
      analyze_expr(&if_stmt->condition(), out, depth + 1);
      analyze_stmt(&if_stmt->then_branch(), out, depth + 1);
      if (if_stmt->has_else()) {
        analyze_stmt(if_stmt->else_branch(), out, depth + 1);
      }
      return;
    }
    if (const auto* while_stmt = dynamic_cast<const WhileStmt*>(stmt)) {
      out.has_unbounded_loop = true;
      analyze_expr(&while_stmt->condition(), out, depth + 1);
      analyze_stmt(&while_stmt->body(), out, depth + 1);
      return;
    }
    if (const auto* do_while = dynamic_cast<const DoWhileStmt*>(stmt)) {
      out.has_unbounded_loop = true;
      analyze_stmt(&do_while->body(), out, depth + 1);
      analyze_expr(&do_while->condition(), out, depth + 1);
      return;
    }
    if (const auto* for_stmt = dynamic_cast<const ForStmt*>(stmt)) {
      out.has_unbounded_loop = true;
      if (for_stmt->has_initializer()) {
        analyze_stmt(for_stmt->initializer(), out, depth + 1);
      }
      if (for_stmt->has_condition()) {
        analyze_expr(for_stmt->condition(), out, depth + 1);
      }
      if (for_stmt->has_step()) {
        analyze_stmt(for_stmt->step(), out, depth + 1);
      }
      analyze_stmt(&for_stmt->body(), out, depth + 1);
      return;
    }
    if (const auto* for_in = dynamic_cast<const ForInStmt*>(stmt)) {
      out.has_unbounded_loop = true;
      analyze_expr(&for_in->container(), out, depth + 1);
      analyze_stmt(&for_in->body(), out, depth + 1);
      return;
    }
  }

  void detect_recursion_cycles() {
    std::unordered_map<const FunctionDecl*, int> color;
    std::vector<const FunctionDecl*> stack;

    auto dfs = [&](auto& self, const FunctionDecl* fn) -> void {
      color[fn] = 1;
      stack.push_back(fn);
      const auto it = summaries.find(fn);
      if (it != summaries.end()) {
        for (const FunctionDecl* callee : it->second.direct_callees) {
          const int c = color[callee];
          if (c == 1) {
            for (auto rit = stack.rbegin(); rit != stack.rend(); ++rit) {
              if (recursive_functions.insert(*rit).second) {
                ++recursion_cycles_found;
              }
              if (*rit == callee) break;
            }
          } else if (c == 0) {
            self(self, callee);
          }
        }
      }
      stack.pop_back();
      color[fn] = 2;
    };

    for (const auto& entry : summaries) {
      if (color[entry.first] == 0) dfs(dfs, entry.first);
    }
    for (const FunctionDecl* fn : recursive_functions) {
      summaries[fn].is_recursive = true;
    }
  }

  void verify_lock_order(const FunctionDecl& fn,
                         const FunctionResourceSummary& summary,
                         const LockOrderMap& order) {
    if (!order.has_order) return;
    std::vector<std::string> held;
    for (const LockEvent& ev : summary.lock_events) {
      if (ev.name.empty()) continue;
      if (ev.is_acquire) {
        if (std::find(held.begin(), held.end(), ev.name) != held.end()) {
          ++lock_violations_found;
          emit_error(ev.location,
                     "function '" + fn.name() + "' acquires lock '" + ev.name +
                         "' while already holding it (non-reentrant lock)");
          continue;
        }
        const auto new_it = order.rank.find(ev.name);
        if (new_it != order.rank.end()) {
          for (const std::string& held_name : held) {
            const auto held_it = order.rank.find(held_name);
            if (held_it != order.rank.end() &&
                new_it->second < held_it->second) {
              ++lock_violations_found;
              emit_error(
                  ev.location,
                  "function '" + fn.name() + "' violates @lock_order: acquires '" +
                      ev.name + "' while holding higher-rank lock '" +
                      held_name + "'");
            }
          }
        }
        held.push_back(ev.name);
      } else {
        for (auto it = held.rbegin(); it != held.rend(); ++it) {
          if (*it == ev.name) {
            held.erase(std::next(it).base());
            break;
          }
        }
      }
    }
  }

  void check_function(const FunctionDecl& fn, const Program& program) {
    const BudgetMap mod_budgets = collect_budgets(program.resource_budgets());
    const BudgetMap fn_budgets = collect_budgets(fn.resource_budgets());

    LockOrderMap lock_order;
    for (const auto& lo : program.lock_orders()) lock_order.add(lo);
    for (const auto& lo : fn.lock_orders()) lock_order.add(lo);

    for (const auto& entry : fn_budgets.limits) {
      const std::string& kind = entry.first;
      const std::uint64_t fn_lim = entry.second.first;
      if (mod_budgets.has(kind)) {
        const std::uint64_t mod_lim = mod_budgets.get(kind);
        if (fn_lim > mod_lim) {
          emit_error(
              entry.second.second,
              "function '" + fn.name() + "' @budget(\"" + kind + "\", " +
                  std::to_string(fn_lim) + ") exceeds module ceiling " +
                  std::to_string(mod_lim));
        }
      }
    }

    BudgetMap effective = mod_budgets;
    for (const auto& entry : fn_budgets.limits) {
      effective.set_min(entry.first, entry.second.first, entry.second.second);
    }

    bool has_effective_deadline = false;
    std::uint64_t effective_deadline_ms = 0;
    if (program.has_deadline_annotation()) {
      has_effective_deadline = true;
      effective_deadline_ms = program.deadline_annotation().budget_ms;
    }
    if (fn.has_deadline_annotation()) {
      const std::uint64_t fn_ms = fn.deadline_annotation().budget_ms;
      if (program.has_deadline_annotation() &&
          fn_ms > program.deadline_annotation().budget_ms) {
        emit_error(fn.deadline_annotation().location,
                   "function '" + fn.name() + "' @deadline(" +
                       std::to_string(fn_ms) +
                       ") exceeds module deadline ceiling " +
                       std::to_string(program.deadline_annotation().budget_ms));
      }
      if (!has_effective_deadline || fn_ms < effective_deadline_ms) {
        has_effective_deadline = true;
        effective_deadline_ms = fn_ms;
      }
    }

    const FunctionResourceSummary& summary = summaries[&fn];

    const bool has_fn_constraints = !effective.limits.empty() ||
                                    has_effective_deadline ||
                                    lock_order.has_order;
    if (!has_fn_constraints) return;

    if (effective.has("alloc")) {
      const std::uint64_t limit = effective.get("alloc");
      if (summary.alloc_bytes > limit) {
        emit_error(effective.loc("alloc"),
                   "function '" + fn.name() + "' static allocation " +
                       std::to_string(summary.alloc_bytes) +
                       " bytes exceeds @budget(\"alloc\", " +
                       std::to_string(limit) + ")");
      } else if (summary.has_unknown_alloc) {
        emit_finding(
            fn.location(),
            "function '" + fn.name() + "' has dynamic allocation size under "
                "@budget(\"alloc\", " +
                std::to_string(limit) + "); static bound is unproven",
            "Use a statically bounded allocation or guard with runtime "
            "resource.runtime_alloc_charge / tmr<T>.");
      }
    }
    if (effective.has("heap")) {
      const std::uint64_t limit = effective.get("heap");
      if (summary.heap_bytes > limit) {
        emit_error(effective.loc("heap"),
                   "function '" + fn.name() + "' static heap allocation " +
                       std::to_string(summary.heap_bytes) +
                       " bytes exceeds @budget(\"heap\", " +
                       std::to_string(limit) + ")");
      } else if (summary.has_unknown_alloc) {
        emit_finding(
            fn.location(),
            "function '" + fn.name() + "' has dynamic heap allocation under "
                "@budget(\"heap\", " +
                std::to_string(limit) + "); static bound is unproven",
            "Bound allocation size statically or enforce with runtime "
            "alloc budget checks.");
      }
    }
    if (effective.has("stack")) {
      const std::uint64_t limit = effective.get("stack");
      if (summary.stack_bytes > limit) {
        emit_error(effective.loc("stack"),
                   "function '" + fn.name() + "' estimated stack usage " +
                       std::to_string(summary.stack_bytes) +
                       " bytes exceeds @budget(\"stack\", " +
                       std::to_string(limit) + ")");
      }
    }

    if (effective.has("exec")) {
      const std::uint64_t limit = effective.get("exec");
      if (summary.exec_ops > limit) {
        emit_error(effective.loc("exec"),
                   "function '" + fn.name() + "' static operation count " +
                       std::to_string(summary.exec_ops) +
                       " exceeds @budget(\"exec\", " + std::to_string(limit) +
                       ")");
      } else if (summary.has_unbounded_loop) {
        emit_finding(
            fn.location(),
            "function '" + fn.name() +
                "' contains a loop with unproven iteration bound under "
                "@budget(\"exec\", " +
                std::to_string(limit) +
                "); resource analysis does not prove termination",
            "Enforce execution budget at runtime with "
            "resource.runtime_exec_charge / verify runtime.");
      } else if (summary.has_unknown_call) {
        emit_finding(
            fn.location(),
            "function '" + fn.name() +
                "' performs an unresolved indirect call under "
                "@budget(\"exec\", " +
                std::to_string(limit) + "); static bound is unproven",
            "Use a direct call or guard execution budget at runtime.");
      }
    }

    if (has_effective_deadline) {
      for (const auto& call_site : summary.call_sites) {
        const FunctionDecl* callee = call_site.first;
        if (callee == nullptr) continue;
        if (callee->has_deadline_annotation()) {
          const std::uint64_t callee_ms =
              callee->deadline_annotation().budget_ms;
          if (callee_ms > effective_deadline_ms) {
            emit_error(
                call_site.second,
                "function '" + fn.name() + "' (@deadline(" +
                    std::to_string(effective_deadline_ms) +
                    ")) calls '" + callee->name() + "' with looser @deadline(" +
                    std::to_string(callee_ms) + ")");
          }
        }
      }
    }

    if (summary.is_recursive) {
      if (effective.has("recursion")) {
        const std::uint64_t max_depth = effective.get("recursion");
        if (max_depth == 0) {
          emit_error(effective.loc("recursion"),
                     "recursive function '" + fn.name() +
                         "' contradicts @budget(\"recursion\", 0)");
        }
      } else if (fn.has_resource_annotation() ||
                 program.has_resource_annotation()) {
        emit_finding(
            fn.location(),
            "recursive function '" + fn.name() +
                "' has no @budget(\"recursion\", N) declaration; recursion "
                "depth is unproven",
            "Add @budget(\"recursion\", N) and enforce with "
            "resource.runtime_recursion_enter/leave.");
      }
    }

    verify_lock_order(fn, summary, lock_order);
    if (lock_order.has_order && summary.has_dynamic_lock) {
      emit_finding(
          fn.location(),
          "function '" + fn.name() +
              "' uses a dynamic lock name under @lock_order; static lock-order "
              "verification is unsupported for this operation",
          "Use static lock names or runtime lock ordering checks via "
          "resource.runtime_lock_acquire/release.");
    }
  }
};

ResourceGuaranteesVerifier::ResourceGuaranteesVerifier(
    DiagnosticEngine& diagnostics,
    std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
    std::unordered_map<const FunctionDecl*, std::string> declaration_symbols)
    : impl_(std::make_unique<Impl>(diagnostics, std::move(symbol_declarations),
                                   std::move(declaration_symbols))) {}

ResourceGuaranteesVerifier::~ResourceGuaranteesVerifier() = default;

void ResourceGuaranteesVerifier::set_policy(NvePolicy policy) {
  impl_->policy = policy;
}

std::size_t ResourceGuaranteesVerifier::run(std::vector<Program*> programs) {
  const auto start = std::chrono::steady_clock::now();

  bool active = false;
  for (const Program* program : programs) {
    if (program == nullptr) continue;
    if (program->has_resource_annotation() || program->uses_resource_api()) {
      active = true;
      break;
    }
    for (const auto& fn : program->functions()) {
      if (fn && fn->has_resource_annotation()) {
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

  for (const Program* program : programs) {
    if (program == nullptr) continue;
    for (const auto& fn : program->functions()) {
      if (!fn || !fn->has_body()) continue;
      impl_->function_program[fn.get()] = program;
      FunctionResourceSummary summary;
      for (const auto& param : fn->parameters()) {
        summary.stack_bytes = sat_add_u64(
            summary.stack_bytes, estimate_type_size_bytes(param.type),
            summary.overflow);
      }
      if (fn->has_deadline_annotation()) {
        summary.has_deadline = true;
        summary.deadline_ms = fn->deadline_annotation().budget_ms;
        summary.deadline_location = fn->deadline_annotation().location;
      }
      impl_->analyze_stmt(&fn->body(), summary, 0);
      summary.computed = true;
      impl_->summaries[fn.get()] = std::move(summary);
      ++impl_->functions_analyzed;
    }
  }

  impl_->detect_recursion_cycles();

  for (const Program* program : programs) {
    if (program == nullptr) continue;
    for (const auto& fn : program->functions()) {
      if (!fn || !fn->has_body()) continue;
      impl_->check_function(*fn, *program);
    }
  }

  impl_->elapsed_ms =
      std::chrono::duration<double, std::milli>(
          std::chrono::steady_clock::now() - start)
          .count();
  return impl_->contradictions_reported + impl_->advisories_reported;
}

std::size_t ResourceGuaranteesVerifier::functions_analyzed() const {
  return impl_->functions_analyzed;
}

std::size_t ResourceGuaranteesVerifier::contradictions_reported() const {
  return impl_->contradictions_reported;
}

std::size_t ResourceGuaranteesVerifier::advisories_reported() const {
  return impl_->advisories_reported;
}

std::size_t ResourceGuaranteesVerifier::recursion_cycles_found() const {
  return impl_->recursion_cycles_found;
}

std::size_t ResourceGuaranteesVerifier::lock_violations_found() const {
  return impl_->lock_violations_found;
}

double ResourceGuaranteesVerifier::elapsed_milliseconds() const {
  return impl_->elapsed_ms;
}

}  // namespace nve
}  // namespace nirq
