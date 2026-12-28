#include "nirqoba/NVE/ConstantTimeVerifier.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "nirqoba/Diagnostics/Diagnostic.h"

namespace nirq {
namespace nve {
namespace {

constexpr std::size_t kMaxAnalysisDepth = 96;
constexpr std::size_t kMaxContextDepth = 48;
constexpr std::size_t kMaxDeferredClosures = 128;
constexpr std::size_t kMaxLoopFixpointPasses = 96;

std::string normalize_symbol(std::string symbol) {
  for (char& ch : symbol) {
    if (ch == '/' || ch == ':') ch = '.';
  }
  const std::size_t angle = symbol.find('<');
  if (angle != std::string::npos) symbol = symbol.substr(0, angle);
  const std::size_t dunder = symbol.find("__");
  if (dunder != std::string::npos) symbol = symbol.substr(0, dunder);
  return symbol;
}

bool is_secret_op(const std::string& symbol, const std::string& op) {
  const std::string target = "secret." + op;
  if (symbol == target) return true;
  if (symbol.size() <= target.size() + 1) return false;
  if (symbol.compare(symbol.size() - target.size(), target.size(), target) !=
      0) {
    return false;
  }
  return symbol[symbol.size() - target.size() - 1] == '.';
}

bool contains_token(const std::string& symbol, const std::string& token) {
  return symbol.find(token) != std::string::npos;
}

bool is_spawn_symbol(const std::string& symbol) {
  return contains_token(symbol, "thread.spawn") ||
         contains_token(symbol, "thread_spawn") ||
         contains_token(symbol, "task.spawn");
}

bool is_timing_sensitive_symbol(const std::string& symbol) {
  if (contains_token(symbol, "sleep")) return true;
  if (contains_token(symbol, "with_timeout")) return true;
  if (contains_token(symbol, "lock_for") ||
      contains_token(symbol, "acquire_for") ||
      contains_token(symbol, "read_lock_for") ||
      contains_token(symbol, "write_lock_for")) {
    return true;
  }
  if (contains_token(symbol, "condvar.wait_for") ||
      contains_token(symbol, "channel.receive_for")) {
    return true;
  }
  const std::size_t dot = symbol.find_last_of('.');
  const std::string tail =
      dot == std::string::npos ? symbol : symbol.substr(dot + 1);
  return tail == "wait_for" || tail == "receive_for";
}

const std::string& parameter_name(
    const std::vector<Parameter>& parameters, std::size_t index) {
  static const std::string empty;
  if (index >= parameters.size()) return empty;
  return parameters[index].name;
}

}  // namespace

struct ConstantTimeVerifier::Impl {
  using Env = std::unordered_set<std::string>;

  struct ContextState {
    bool analyzing = false;
    bool analyzed = false;
    bool return_tainted = false;
  };

  struct DeferredClosure {
    const ClosureExpr* closure = nullptr;
  };

  DiagnosticEngine& diagnostics;
  std::unordered_map<std::string, const FunctionDecl*> symbol_declarations;
  std::unordered_map<const FunctionDecl*, std::string> declaration_symbols;

  NvePolicy policy;
  std::unordered_set<std::string> emitted;
  std::unordered_map<std::string, ContextState> contexts;

  // Current analysis context.
  const FunctionDecl* current_fn = nullptr;
  bool context_return_tainted = false;
  Env ever_tainted;
  std::vector<DeferredClosure> deferred_closures;
  std::vector<bool*> result_collectors;
  bool in_deferred_closure_scan = false;
  std::size_t closure_scan_depth = 0;
  std::size_t context_depth = 0;

  std::size_t functions_analyzed = 0;
  std::size_t contradictions_reported = 0;
  std::size_t advisories_reported = 0;
  std::size_t timing_risks_detected = 0;
  double elapsed_ms = 0.0;

  // Frontend-lowered async functions: the user-visible declaration is a
  // state-machine factory, and its resume/step/drop helpers are generated.
  // Their scheduling-dependent timing is not modeled by this verifier.
  std::unordered_set<const FunctionDecl*> async_factories;
  std::unordered_map<const Program*, std::unordered_set<std::string>>
      async_generated_by_program;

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

  Impl(DiagnosticEngine& diag,
       std::unordered_map<std::string, const FunctionDecl*> sym_decls,
       std::unordered_map<const FunctionDecl*, std::string> decl_syms)
      : diagnostics(diag),
        symbol_declarations(std::move(sym_decls)),
        declaration_symbols(std::move(decl_syms)) {}

  std::string current_name() const {
    return current_fn != nullptr ? current_fn->name()
                                 : std::string("<unknown>");
  }

  void emit_risk(const SourceLocation& loc, const std::string& message) {
    const std::string key =
        "E|" + loc.file + ":" + std::to_string(loc.offset) + "|" + message;
    if (!emitted.insert(key).second) return;
    ++contradictions_reported;
    ++timing_risks_detected;
    diagnostics.error(diag::kConstantTimeViolation, loc, message);
  }

  void emit_unproven(const SourceLocation& loc, const std::string& message) {
    const std::string key =
        "U|" + loc.file + ":" + std::to_string(loc.offset) + "|" + message;
    if (!emitted.insert(key).second) return;
    if (policy.mode == NvePolicyMode::Enforce) {
      ++contradictions_reported;
      ++timing_risks_detected;
      diagnostics.error(diag::kConstantTimeViolation, loc, message);
      return;
    }
    ++advisories_reported;
    ++timing_risks_detected;
    const std::string limits =
        std::string(diag::kSecurityLimitsDisclosure) +
        " Source-level constant-time analysis does not prove constant-time "
        "machine execution; compiler optimization, caches, speculative "
        "execution, variable-latency instructions, interrupts and hardware "
        "side channels are outside this model.";
    diagnostics.security_warning(
        diag::kSecurityAdvisoryConstantTime, loc, message,
        "Make the operation/data flow public, declassify explicitly at a "
        "reviewed boundary, or enforce the obligation.",
        "Add a data-independent formulation or declassify explicitly.",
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

  std::string display_name(const CallExpr& call) const {
    const std::string sym = normalize_symbol(call_sym(call));
    return sym.empty() ? std::string("<unknown>") : sym;
  }

  bool call_matches_secret_op(const CallExpr& call,
                              const std::string& op) const {
    const std::string resolved = call.resolved_symbol().empty()
                                     ? call.callee()
                                     : call.resolved_symbol();
    if (is_secret_op(normalize_symbol(resolved), op)) return true;
    return is_secret_op(normalize_symbol(call.callee()), op);
  }

  bool call_is_timing_sink(const CallExpr& call) const {
    const std::string resolved = call.resolved_symbol().empty()
                                     ? call.callee()
                                     : call.resolved_symbol();
    if (is_timing_sensitive_symbol(normalize_symbol(resolved))) return true;
    return is_timing_sensitive_symbol(normalize_symbol(call.callee()));
  }

  bool call_is_spawn(const CallExpr& call) const {
    const std::string resolved = call.resolved_symbol().empty()
                                     ? call.callee()
                                     : call.resolved_symbol();
    if (is_spawn_symbol(normalize_symbol(resolved))) return true;
    return is_spawn_symbol(normalize_symbol(call.callee()));
  }

  void collect_pattern_names(const Pattern* pattern,
                             std::vector<std::string>& out) const {
    if (pattern == nullptr) return;
    if (pattern->kind == PatternKind::Binding &&
        !pattern->binding.name.empty()) {
      out.push_back(pattern->binding.name);
    }
    if (pattern->subpattern != nullptr) {
      collect_pattern_names(pattern->subpattern.get(), out);
    }
    for (const auto& element : pattern->elements) {
      collect_pattern_names(element.get(), out);
    }
    for (const auto& field : pattern->fields) {
      collect_pattern_names(field.pattern.get(), out);
    }
    if (pattern->range_lower != nullptr) {
      collect_pattern_names(pattern->range_lower.get(), out);
    }
    if (pattern->range_upper != nullptr) {
      collect_pattern_names(pattern->range_upper.get(), out);
    }
  }

  void record_taint(Env& env, const std::string& name, bool tainted) {
    if (name.empty()) return;
    if (tainted) {
      env.insert(name);
      ever_tainted.insert(name);
    } else {
      env.erase(name);
    }
  }

  bool env_tainted(const Env& env, const std::string& name) const {
    return env.count(name) != 0;
  }

  // -------------------------------------------------------- expressions
  void eval_closure(const ClosureExpr& closure, Env& env, std::size_t depth) {
    if (!closure.has_body() || closure_scan_depth > 8 ||
        depth > kMaxAnalysisDepth) {
      return;
    }
    if (!in_deferred_closure_scan &&
        deferred_closures.size() < kMaxDeferredClosures) {
      deferred_closures.push_back({&closure});
    }
    const bool saved_deferred = in_deferred_closure_scan;
    ++closure_scan_depth;
    in_deferred_closure_scan = false;

    Env closure_env = env;
    for (const auto& parameter : closure.parameters()) {
      closure_env.erase(parameter.name);
    }
    scan_block(closure.body(), closure_env, depth + 1);

    // A closure can run after its definition and mutate a captured cell. Any
    // capture that the body taints is treated as tainted in the enclosing
    // context immediately (flow-insensitive over the closure's lifetime).
    for (const auto& capture : closure.captures()) {
      if (closure_env.count(capture.name) != 0) {
        env.insert(capture.name);
        ever_tainted.insert(capture.name);
      }
    }
    --closure_scan_depth;
    in_deferred_closure_scan = saved_deferred;
  }

  void eval_deferred_closures(std::size_t depth) {
    if (closure_scan_depth > 8 || depth > kMaxAnalysisDepth) return;
    std::size_t index = 0;
    while (index < deferred_closures.size() &&
           index < kMaxDeferredClosures) {
      const ClosureExpr* closure = deferred_closures[index].closure;
      ++index;
      if (closure == nullptr || !closure->has_body()) continue;
      const bool saved_deferred = in_deferred_closure_scan;
      in_deferred_closure_scan = true;
      ++closure_scan_depth;
      Env closure_env;
      for (const auto& capture : closure->captures()) {
        if (ever_tainted.count(capture.name) != 0) {
          closure_env.insert(capture.name);
        }
      }
      for (const auto& parameter : closure->parameters()) {
        closure_env.erase(parameter.name);
      }
      scan_block(closure->body(), closure_env, depth + 1);
      --closure_scan_depth;
      in_deferred_closure_scan = saved_deferred;
    }
  }

  bool eval_launch(const LaunchExpr& launch, Env& env, std::size_t depth) {
    const CallExpr& call = launch.call();
    std::vector<bool> arg_taints;
    bool any_tainted = false;
    for (const auto& arg : call.arguments()) {
      const bool tainted = eval_expr(arg.get(), env, depth + 1);
      arg_taints.push_back(tainted);
      any_tainted = any_tainted || tainted;
    }
    bool recv_taint = false;
    if (call.receiver() != nullptr) {
      recv_taint = eval_expr(call.receiver(), env, depth + 1);
      any_tainted = any_tainted || recv_taint;
    }
    const FunctionDecl* callee = resolve_callee(call);
    if (callee != nullptr && async_factories.count(callee) != 0) {
      emit_unproven(call.location(),
                    "launch of async function '" + callee->name() +
                        "' in function '" + current_name() +
                        "' has unmodeled state-machine scheduling and "
                        "concurrent timing; constant-time property is "
                        "unproven");
      return false;
    }
    if (callee != nullptr && !callee->is_external() && callee->has_body() &&
        !call.is_indirect_call()) {
      std::vector<bool> mask = build_param_mask(*callee, call, arg_taints,
                                                recv_taint);
      const std::string key = context_key(*callee, mask);
      if (context_depth < kMaxContextDepth) {
        const auto it = contexts.find(key);
        if (it != contexts.end() && it->second.analyzing) {
          emit_unproven(call.location(),
                        "recursive launch of '" + callee->name() +
                            "' under @constant_time is modeled "
                            "conservatively");
        } else {
          analyze_context(*callee, mask, key);
        }
      }
    } else if (any_tainted) {
      emit_unproven(call.location(),
                    "secret-tainted data flows into unmodeled launch call '" +
                        display_name(call) + "' in function '" +
                        current_name() + "'; constant-time property is "
                        "unproven");
    }
    if (any_tainted) {
      emit_unproven(call.location(),
                    "secret-tainted data flows into concurrent launch in "
                    "function '" +
                        current_name() +
                        "'; concurrent timing behaviour is unproven");
    }
    return false;
  }

  std::vector<bool> build_param_mask(const FunctionDecl& callee,
                                     const CallExpr& call,
                                     const std::vector<bool>& arg_taints,
                                     bool recv_taint) const {
    const std::size_t count = callee.parameters().size();
    std::vector<bool> mask(count + 1, false);
    bool extra = false;
    const bool has_receiver = call.receiver() != nullptr;
    if (has_receiver && count > arg_taints.size()) {
      mask[0] = recv_taint;
      for (std::size_t i = 0; i < arg_taints.size(); ++i) {
        mask[i + 1] = arg_taints[i];
      }
    } else {
      if (has_receiver) extra = extra || recv_taint;
      for (std::size_t i = 0; i < arg_taints.size(); ++i) {
        if (i < count) {
          mask[i] = arg_taints[i];
        } else {
          extra = extra || arg_taints[i];
        }
      }
    }
    mask[count] = extra;
    return mask;
  }

  std::string context_key(const FunctionDecl& fn,
                          const std::vector<bool>& mask) const {
    std::string key = std::to_string(
        static_cast<unsigned long long>(
            reinterpret_cast<std::uintptr_t>(&fn)));
    key.push_back('|');
    for (bool bit : mask) key.push_back(bit ? '1' : '0');
    return key;
  }

  bool eval_call(const CallExpr& call, Env& env, std::size_t depth) {
    std::vector<bool> arg_taints;
    bool any_tainted = false;
    for (const auto& arg : call.arguments()) {
      const bool tainted = eval_expr(arg.get(), env, depth + 1);
      arg_taints.push_back(tainted);
      any_tainted = any_tainted || tainted;
    }
    bool recv_taint = false;
    if (call.receiver() != nullptr) {
      recv_taint = eval_expr(call.receiver(), env, depth + 1);
      any_tainted = any_tainted || recv_taint;
    }
    bool callee_expr_taint = false;
    if (call.callee_expr() != nullptr) {
      callee_expr_taint = eval_expr(call.callee_expr(), env, depth + 1);
      any_tainted = any_tainted || callee_expr_taint;
    }

    if (call_matches_secret_op(call, "classify")) return true;
    if (call_matches_secret_op(call, "declassify")) return false;
    if (call_matches_secret_op(call, "redact")) return false;
    if (call_matches_secret_op(call, "require_public")) return false;

    const std::string display = display_name(call);

    if (call_is_timing_sink(call)) {
      if (any_tainted) {
        emit_risk(call.location(),
                  "secret-tainted argument flows into timing-sensitive "
                  "operation '" +
                      display + "' in function '" + current_name() + "'");
      }
      return false;
    }

    if (call_is_spawn(call)) {
      if (any_tainted) {
        emit_unproven(call.location(),
                      "secret-tainted data flows into concurrent spawn '" +
                          display + "' in function '" + current_name() +
                          "'; concurrent timing behaviour is unproven");
      }
      return false;
    }

    if (call.is_indirect_call()) {
      if (any_tainted) {
        emit_unproven(call.location(),
                      "secret-tainted data flows into indirect call in "
                      "function '" +
                          current_name() +
                          "'; constant-time property is unproven");
      } else {
        emit_unproven(call.location(),
                      "indirect call via value in function '" + current_name() +
                          "' has no constant-time summary; timing behaviour "
                          "is unproven");
      }
      return any_tainted;
    }

    const FunctionDecl* callee = resolve_callee(call);
    if (callee == nullptr || callee->is_external() || !callee->has_body()) {
      if (any_tainted) {
        emit_unproven(call.location(),
                      "secret-tainted data flows into unmodeled or external "
                      "function '" +
                          display + "' in function '" + current_name() +
                          "'; constant-time property is unproven");
        return true;
      }
      return false;
    }

    if (async_factories.count(callee) != 0) {
      if (any_tainted) {
        emit_unproven(call.location(),
                      "secret-tainted data flows into async function '" +
                          callee->name() + "' in function '" + current_name() +
                          "'; state-machine scheduling timing is unmodeled "
                          "and constant-time property is unproven");
        return true;
      }
      return false;
    }

    std::vector<bool> mask =
        build_param_mask(*callee, call, arg_taints, recv_taint);
    const std::string key = context_key(*callee, mask);
    const auto it = contexts.find(key);
    if (it != contexts.end() && it->second.analyzing) {
      emit_unproven(call.location(),
                    "recursive call to '" + callee->name() +
                        "' under @constant_time is modeled conservatively; "
                        "its result is treated as secret-tainted");
      return true;
    }
    if (context_depth >= kMaxContextDepth) {
      emit_unproven(call.location(),
                    "constant-time call graph depth limit reached at '" +
                        callee->name() + "' in function '" + current_name() +
                        "'; result is conservatively treated as "
                        "secret-tainted");
      return true;
    }
    return analyze_context(*callee, mask, key);
  }

  bool eval_expr(const Expr* expr, Env& env, std::size_t depth) {
    if (expr == nullptr) return false;
    if (depth > kMaxAnalysisDepth) {
      emit_unproven(expr->location(),
                    "constant-time analysis depth limit reached in function '" +
                        current_name() +
                        "'; result is conservatively treated as "
                        "secret-tainted");
      return true;
    }
    if (const auto* name = dynamic_cast<const NameExpr*>(expr)) {
      return env_tainted(env, name->name());
    }
    if (dynamic_cast<const IntegerLiteralExpr*>(expr) != nullptr ||
        dynamic_cast<const FloatLiteralExpr*>(expr) != nullptr ||
        dynamic_cast<const CharLiteralExpr*>(expr) != nullptr ||
        dynamic_cast<const StringLiteralExpr*>(expr) != nullptr ||
        dynamic_cast<const BoolLiteralExpr*>(expr) != nullptr ||
        dynamic_cast<const ResultExpr*>(expr) != nullptr) {
      return false;
    }
    if (const auto* call = dynamic_cast<const CallExpr*>(expr)) {
      return eval_call(*call, env, depth);
    }
    if (const auto* launch = dynamic_cast<const LaunchExpr*>(expr)) {
      return eval_launch(*launch, env, depth);
    }
    if (const auto* closure = dynamic_cast<const ClosureExpr*>(expr)) {
      eval_closure(*closure, env, depth);
      return false;
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
      const bool tainted = eval_expr(&unary->operand(), env, depth + 1);
      if (tainted && unary->op() == UnaryOp::Dereference) {
        emit_risk(unary->location(),
                  "secret-tainted pointer is dereferenced in function '" +
                      current_name() + "'");
      }
      return tainted;
    }
    if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
      const bool lhs = eval_expr(&bin->lhs(), env, depth + 1);
      const bool rhs = eval_expr(&bin->rhs(), env, depth + 1);
      const bool tainted = lhs || rhs;
      if (tainted) {
        const BinaryOp op = bin->op();
        if (op == BinaryOp::Divide || op == BinaryOp::Remainder ||
            op == BinaryOp::Exponentiate) {
          emit_unproven(bin->location(),
                        "variable-latency operation on secret-tainted "
                        "operands in function '" +
                            current_name() +
                            "'; constant-time property is unproven under the "
                            "source-level model");
        } else if ((op == BinaryOp::LogicalAnd ||
                    op == BinaryOp::LogicalOr) &&
                   lhs) {
          emit_risk(bin->location(),
                    "secret-tainted short-circuit condition controls "
                    "evaluation in function '" +
                        current_name() + "'");
        }
      }
      return tainted;
    }
    if (const auto* cond = dynamic_cast<const ConditionalExpr*>(expr)) {
      const bool condition = eval_expr(&cond->condition(), env, depth + 1);
      if (condition) {
        emit_risk(cond->location(),
                  "secret-tainted condition controls a conditional expression "
                  "in function '" +
                      current_name() + "'");
      }
      const bool then_t = eval_expr(&cond->then_value(), env, depth + 1);
      const bool else_t = eval_expr(&cond->else_value(), env, depth + 1);
      return condition || then_t || else_t;
    }
    if (const auto* idx = dynamic_cast<const IndexExpr*>(expr)) {
      const bool base = eval_expr(&idx->base(), env, depth + 1);
      const bool index = eval_expr(&idx->index(), env, depth + 1);
      if (index) {
        emit_risk(idx->location(),
                  "secret-tainted index performs a secret-dependent memory "
                  "access in function '" +
                      current_name() + "'");
      }
      return base || index;
    }
    if (const auto* mem = dynamic_cast<const MemberAccessExpr*>(expr)) {
      const bool base = eval_expr(&mem->base(), env, depth + 1);
      if (base && mem->base().type().is_pointer()) {
        emit_risk(mem->location(),
                  "secret-tainted pointer member access in function '" +
                      current_name() + "'");
      }
      return base;
    }
    if (const auto* cast = dynamic_cast<const CastExpr*>(expr)) {
      return eval_expr(&cast->operand(), env, depth + 1);
    }
    if (const auto* arr = dynamic_cast<const ArrayLiteralExpr*>(expr)) {
      bool tainted = false;
      for (const auto& element : arr->elements()) {
        const bool value = eval_expr(element.get(), env, depth + 1);
        tainted = tainted || value;
      }
      return tainted;
    }
    if (const auto* tup = dynamic_cast<const TupleLiteralExpr*>(expr)) {
      bool tainted = false;
      for (const auto& element : tup->elements()) {
        const bool value = eval_expr(element.get(), env, depth + 1);
        tainted = tainted || value;
      }
      return tainted;
    }
    if (const auto* init = dynamic_cast<const StructInitExpr*>(expr)) {
      bool tainted = false;
      for (const auto& field : init->field_inits()) {
        const bool value = eval_expr(field.second.get(), env, depth + 1);
        tainted = tainted || value;
      }
      for (const auto& positional : init->positional_inits()) {
        const bool value = eval_expr(positional.get(), env, depth + 1);
        tainted = tainted || value;
      }
      return tainted;
    }
    if (const auto* aw = dynamic_cast<const AwaitExpr*>(expr)) {
      return eval_expr(&aw->operand(), env, depth + 1);
    }
    if (const auto* pr = dynamic_cast<const PropagateExpr*>(expr)) {
      const bool tainted = eval_expr(&pr->operand(), env, depth + 1);
      if (tainted) {
        emit_risk(pr->location(),
                  "secret-tainted error status controls propagation in "
                  "function '" +
                      current_name() + "'");
      }
      return tainted;
    }
    if (const auto* ro = dynamic_cast<const ReadonlyExpr*>(expr)) {
      return eval_expr(&ro->operand(), env, depth + 1);
    }
    if (const auto* old = dynamic_cast<const OldExpr*>(expr)) {
      return eval_expr(&old->operand(), env, depth + 1);
    }
    if (const auto* is = dynamic_cast<const IsExpr*>(expr)) {
      return eval_expr(&is->subject(), env, depth + 1);
    }
    if (const auto* match = dynamic_cast<const MatchExpr*>(expr)) {
      const bool subject = eval_expr(&match->subject(), env, depth + 1);
      if (subject) {
        emit_risk(match->location(),
                  "secret-tainted match subject controls dispatch in function '" +
                      current_name() + "'");
      }
      bool result = subject;
      for (const auto& arm : match->arms()) {
        Env arm_env = env;
        std::vector<std::string> binding_names;
        if (arm.pattern != nullptr) {
          collect_pattern_names(arm.pattern.get(), binding_names);
        }
        for (const auto& binding : arm.pattern_bindings) {
          if (!binding.name.empty()) binding_names.push_back(binding.name);
        }
        for (const auto& binding : binding_names) {
          if (subject) {
            arm_env.insert(binding);
            ever_tainted.insert(binding);
          } else {
            arm_env.erase(binding);
          }
        }
        if (arm.guard != nullptr) {
          const bool guard = eval_expr(arm.guard.get(), arm_env, depth + 1);
          if (guard) {
            emit_risk(arm.guard->location(),
                      "secret-tainted match guard controls dispatch in "
                      "function '" +
                          current_name() + "'");
          }
        }
        const bool body = eval_expr(arm.body.get(), arm_env, depth + 1);
        result = result || body;
        for (const auto& name : binding_names) arm_env.erase(name);
        for (const auto& name : arm_env) env.insert(name);
      }
      return result;
    }
    if (const auto* attempt = dynamic_cast<const AttemptExpr*>(expr)) {
      if (attempt->form() == AttemptForm::Grouped) {
        bool body_result = false;
        result_collectors.push_back(&body_result);
        Env body_env = env;
        scan_block(attempt->body(), body_env, depth + 1);
        result_collectors.pop_back();
        for (const auto& name : body_env) env.insert(name);
        bool result = body_result;
        for (const auto& arm : attempt->arms()) {
          bool arm_result = false;
          result_collectors.push_back(&arm_result);
          Env arm_env = env;
          if (arm.body != nullptr) {
            scan_stmt(arm.body.get(), arm_env, depth + 1);
          }
          result_collectors.pop_back();
          for (const auto& name : arm_env) env.insert(name);
          result = result || arm_result;
        }
        return result;
      }
      const bool subject = eval_expr(&attempt->subject(), env, depth + 1);
      if (subject) {
        emit_risk(attempt->location(),
                  "secret-tainted attempt subject controls error dispatch in "
                  "function '" +
                      current_name() + "'");
      }
      bool result = subject;
      for (const auto& arm : attempt->arms()) {
        bool arm_result = false;
        result_collectors.push_back(&arm_result);
        Env arm_env = env;
        if (arm.body != nullptr) {
          scan_stmt(arm.body.get(), arm_env, depth + 1);
        }
        result_collectors.pop_back();
        for (const auto& name : arm_env) env.insert(name);
        result = result || arm_result;
      }
      return result;
    }
    return false;
  }

  // -------------------------------------------------------- statements
  std::string root_name(const Expr& expr) const;
  template <typename ScanOne>
  void loop_fixpoint(Env& env, ScanOne&& scan_one);
  void check_loop_condition(const Expr& condition, Env& env,
                            std::size_t depth, const std::string& kind);
  void scan_block(const BlockStmt& block, Env& env, std::size_t depth);
  void scan_stmt(const Stmt* stmt, Env& env, std::size_t depth);
  bool analyze_context(const FunctionDecl& fn, const std::vector<bool>& mask,
                       const std::string& key);
  void run_analysis(std::vector<Program*> programs);
};
std::string ConstantTimeVerifier::Impl::root_name(const Expr& expr) const {
  const Expr* current = &expr;
  while (current != nullptr) {
    if (const auto* name = dynamic_cast<const NameExpr*>(current)) {
      return name->name();
    }
    if (const auto* idx = dynamic_cast<const IndexExpr*>(current)) {
      current = &idx->base();
      continue;
    }
    if (const auto* mem = dynamic_cast<const MemberAccessExpr*>(current)) {
      current = &mem->base();
      continue;
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(current)) {
      if (unary->op() == UnaryOp::Dereference ||
          unary->op() == UnaryOp::AddressOf) {
        current = &unary->operand();
        continue;
      }
    }
    if (const auto* cast = dynamic_cast<const CastExpr*>(current)) {
      current = &cast->operand();
      continue;
    }
    if (const auto* ro = dynamic_cast<const ReadonlyExpr*>(current)) {
      current = &ro->operand();
      continue;
    }
    break;
  }
  return {};
}

template <typename ScanOne>
void ConstantTimeVerifier::Impl::loop_fixpoint(Env& env, ScanOne&& scan_one) {
  for (std::size_t pass = 0; pass < kMaxLoopFixpointPasses; ++pass) {
    Env iteration_env = env;
    scan_one(iteration_env);
    bool changed = false;
    for (const auto& name : iteration_env) {
      if (env.insert(name).second) {
        changed = true;
        ever_tainted.insert(name);
      }
    }
    if (!changed) return;
  }
  emit_unproven(current_fn != nullptr ? current_fn->location()
                                      : SourceLocation(),
                "loop taint analysis did not converge in function '" +
                    current_name() +
                    "'; constant-time property is unproven");
}

void ConstantTimeVerifier::Impl::scan_block(const BlockStmt& block, Env& env,
                                            std::size_t depth) {
  if (depth > kMaxAnalysisDepth) return;
  std::vector<std::string> declared;
  for (const auto& child : block.statements()) {
    if (const auto* var =
            dynamic_cast<const VariableDeclarationStmt*>(child.get())) {
      declared.push_back(var->name());
    } else if (const auto* dst =
                   dynamic_cast<const DestructuringStmt*>(child.get())) {
      for (const auto& name : dst->names()) declared.push_back(name);
      if (dst->pattern_ptr() != nullptr) {
        collect_pattern_names(dst->pattern_ptr(), declared);
      }
    }
  }
  std::sort(declared.begin(), declared.end());
  declared.erase(std::unique(declared.begin(), declared.end()),
                 declared.end());
  std::unordered_map<std::string, bool> saved;
  for (const auto& name : declared) {
    saved[name] = env.count(name) != 0;
    env.erase(name);
  }
  for (const auto& child : block.statements()) {
    scan_stmt(child.get(), env, depth + 1);
  }
  for (const auto& name : declared) {
    if (saved[name]) {
      env.insert(name);
    } else {
      env.erase(name);
    }
  }
}

void ConstantTimeVerifier::Impl::check_loop_condition(const Expr& condition,
                                                      Env& env,
                                                      std::size_t depth,
                                                      const std::string& kind) {
  const bool tainted = eval_expr(&condition, env, depth + 1);
  if (tainted) {
    emit_risk(condition.location(),
              "secret-tainted condition controls a " + kind +
                  " loop in function '" + current_name() + "'");
  }
}

void ConstantTimeVerifier::Impl::scan_stmt(const Stmt* stmt, Env& env,
                                           std::size_t depth) {
  if (stmt == nullptr) return;
  if (depth > kMaxAnalysisDepth) {
    emit_unproven(stmt->location(),
                  "constant-time analysis depth limit reached in function '" +
                      current_name() + "'; constant-time property is unproven");
    return;
  }
  if (const auto* block = dynamic_cast<const BlockStmt*>(stmt)) {
    scan_block(*block, env, depth);
    return;
  }
  if (const auto* var = dynamic_cast<const VariableDeclarationStmt*>(stmt)) {
    const bool tainted = eval_expr(&var->initializer(), env, depth + 1);
    record_taint(env, var->name(), tainted);
    return;
  }
  if (const auto* dst = dynamic_cast<const DestructuringStmt*>(stmt)) {
    const bool tainted = eval_expr(&dst->value(), env, depth + 1);
    std::vector<std::string> names = dst->names();
    if (dst->pattern_ptr() != nullptr) {
      collect_pattern_names(dst->pattern_ptr(), names);
    }
    for (const auto& name : names) record_taint(env, name, tainted);
    return;
  }
  if (const auto* assign = dynamic_cast<const AssignmentStmt*>(stmt)) {
    const bool target_taint = eval_expr(&assign->target(), env, depth + 1);
    const bool value_taint = eval_expr(&assign->value(), env, depth + 1);
    if (const auto* name =
            dynamic_cast<const NameExpr*>(&assign->target())) {
      record_taint(env, name->name(), value_taint);
    } else {
      const std::string root = root_name(assign->target());
      if (!root.empty()) {
        record_taint(env, root,
                     target_taint || env_tainted(env, root) || value_taint);
      }
    }
    return;
  }
  if (const auto* ca = dynamic_cast<const CompoundAssignmentStmt*>(stmt)) {
    const bool target_taint = eval_expr(&ca->target(), env, depth + 1);
    const bool value_taint = eval_expr(&ca->value(), env, depth + 1);
    const bool tainted = target_taint || value_taint;
    if (tainted && (ca->op() == BinaryOp::Divide ||
                    ca->op() == BinaryOp::Remainder ||
                    ca->op() == BinaryOp::Exponentiate)) {
      emit_unproven(ca->location(),
                    "variable-latency operation on secret-tainted operands in "
                    "function '" +
                        current_name() +
                        "'; constant-time property is unproven under the "
                        "source-level model");
    }
    if (const auto* name = dynamic_cast<const NameExpr*>(&ca->target())) {
      record_taint(env, name->name(), tainted);
    } else {
      const std::string root = root_name(ca->target());
      if (!root.empty()) {
        record_taint(env, root, env_tainted(env, root) || tainted);
      }
    }
    return;
  }
  if (const auto* exprs = dynamic_cast<const ExprStmt*>(stmt)) {
    (void)eval_expr(&exprs->expr(), env, depth + 1);
    return;
  }
  if (const auto* ret = dynamic_cast<const ReturnStmt*>(stmt)) {
    if (ret->has_value()) {
      const bool tainted = eval_expr(ret->value(), env, depth + 1);
      context_return_tainted = context_return_tainted || tainted;
    }
    return;
  }
  if (const auto* ifs = dynamic_cast<const IfStmt*>(stmt)) {
    const bool condition = eval_expr(&ifs->condition(), env, depth + 1);
    if (condition) {
      emit_risk(ifs->condition().location(),
                "secret-tainted condition controls an if branch in function '" +
                    current_name() + "'");
    }
    Env then_env = env;
    Env else_env = env;
    scan_stmt(&ifs->then_branch(), then_env, depth + 1);
    if (ifs->has_else()) {
      scan_stmt(ifs->else_branch(), else_env, depth + 1);
    }
    for (const auto& name : then_env) env.insert(name);
    for (const auto& name : else_env) env.insert(name);
    return;
  }
  if (const auto* w = dynamic_cast<const WhileStmt*>(stmt)) {
    loop_fixpoint(env, [&](Env& loop_env) {
      check_loop_condition(w->condition(), loop_env, depth, "while");
      scan_block(w->body(), loop_env, depth + 1);
    });
    return;
  }
  if (const auto* d = dynamic_cast<const DoWhileStmt*>(stmt)) {
    loop_fixpoint(env, [&](Env& loop_env) {
      scan_block(d->body(), loop_env, depth + 1);
      check_loop_condition(d->condition(), loop_env, depth, "do-while");
    });
    return;
  }
  if (const auto* fs = dynamic_cast<const ForStmt*>(stmt)) {
    std::string init_var;
    bool init_had_binding = false;
    if (fs->has_initializer()) {
      const auto* init_var_decl =
          dynamic_cast<const VariableDeclarationStmt*>(fs->initializer());
      if (init_var_decl != nullptr) {
        init_var = init_var_decl->name();
        init_had_binding = env.count(init_var) != 0;
      }
      scan_stmt(fs->initializer(), env, depth + 1);
    }
    loop_fixpoint(env, [&](Env& loop_env) {
      if (fs->has_condition()) {
        check_loop_condition(*fs->condition(), loop_env, depth, "for");
      }
      scan_block(fs->body(), loop_env, depth + 1);
      if (fs->has_step()) scan_stmt(fs->step(), loop_env, depth + 1);
    });
    if (!init_var.empty()) {
      if (init_had_binding) {
        env.insert(init_var);
      } else {
        env.erase(init_var);
      }
    }
    return;
  }
  if (const auto* fi = dynamic_cast<const ForInStmt*>(stmt)) {
    const bool container = eval_expr(&fi->container(), env, depth + 1);
    if (container) {
      emit_risk(fi->location(),
                "secret-tainted container controls for-in iteration in "
                "function '" +
                    current_name() + "'");
    }
    const std::string& item = fi->item_name();
    const bool item_had_binding = env.count(item) != 0;
    loop_fixpoint(env, [&](Env& loop_env) {
      if (container) {
        loop_env.insert(item);
        ever_tainted.insert(item);
      }
      scan_block(fi->body(), loop_env, depth + 1);
    });
    if (item_had_binding) {
      env.insert(item);
    } else {
      env.erase(item);
    }
    return;
  }
  if (const auto* sf = dynamic_cast<const StreamForStmt*>(stmt)) {
    const bool container = env_tainted(env, sf->stream_name());
    if (container) {
      emit_risk(sf->location(),
                "secret-tainted stream controls stream iteration in function '" +
                    current_name() + "'");
    }
    const std::string& item = sf->item_name();
    const bool item_had_binding = env.count(item) != 0;
    loop_fixpoint(env, [&](Env& loop_env) {
      if (container) {
        loop_env.insert(item);
        ever_tainted.insert(item);
      }
      scan_block(sf->body(), loop_env, depth + 1);
    });
    if (item_had_binding) {
      env.insert(item);
    } else {
      env.erase(item);
    }
    return;
  }
  if (const auto* sw = dynamic_cast<const SwitchStmt*>(stmt)) {
    const bool subject = eval_expr(&sw->subject(), env, depth + 1);
    if (subject) {
      emit_risk(sw->location(),
                "secret-tainted switch subject controls dispatch in function '" +
                    current_name() + "'");
    }
    for (const auto& c : sw->cases()) {
      if (c.label != nullptr) {
        const bool label = eval_expr(c.label.get(), env, depth + 1);
        if (label) {
          emit_risk(c.label->location(),
                    "secret-tainted switch case label in function '" +
                        current_name() + "'");
        }
      }
      Env case_env = env;
      std::vector<std::string> bindings;
      if (c.pattern != nullptr) collect_pattern_names(c.pattern.get(), bindings);
      for (const auto& binding : c.pattern_bindings) {
        if (!binding.name.empty()) bindings.push_back(binding.name);
      }
      for (const auto& name : bindings) {
        if (subject) {
          case_env.insert(name);
          ever_tainted.insert(name);
        } else {
          case_env.erase(name);
        }
      }
      if (c.guard != nullptr) {
        const bool guard = eval_expr(c.guard.get(), case_env, depth + 1);
        if (guard) {
          emit_risk(c.guard->location(),
                    "secret-tainted switch guard controls dispatch in "
                    "function '" +
                        current_name() + "'");
        }
      }
      if (c.body != nullptr) scan_stmt(c.body.get(), case_env, depth + 1);
      for (const auto& name : bindings) case_env.erase(name);
      for (const auto& name : case_env) env.insert(name);
    }
    return;
  }
  if (const auto* ms = dynamic_cast<const MatchStmt*>(stmt)) {
    const bool subject = eval_expr(&ms->subject(), env, depth + 1);
    if (subject) {
      emit_risk(ms->location(),
                "secret-tainted match subject controls dispatch in function '" +
                    current_name() + "'");
    }
    for (const auto& arm : ms->arms()) {
      Env arm_env = env;
      std::vector<std::string> bindings;
      if (arm.pattern != nullptr) {
        collect_pattern_names(arm.pattern.get(), bindings);
      }
      for (const auto& name : bindings) {
        if (subject) {
          arm_env.insert(name);
          ever_tainted.insert(name);
        } else {
          arm_env.erase(name);
        }
      }
      if (arm.guard != nullptr) {
        const bool guard = eval_expr(arm.guard.get(), arm_env, depth + 1);
        if (guard) {
          emit_risk(arm.guard->location(),
                    "secret-tainted match guard controls dispatch in function '" +
                        current_name() + "'");
        }
      }
      if (arm.body != nullptr) scan_stmt(arm.body.get(), arm_env, depth + 1);
      for (const auto& name : bindings) arm_env.erase(name);
      for (const auto& name : arm_env) env.insert(name);
    }
    return;
  }
  if (const auto* ts = dynamic_cast<const TaskScopeStmt*>(stmt)) {
    scan_block(ts->body(), env, depth + 1);
    return;
  }
  if (const auto* t = dynamic_cast<const TimeoutStmt*>(stmt)) {
    const bool duration = eval_expr(&t->duration(), env, depth + 1);
    if (duration) {
      emit_risk(t->location(),
                "secret-tainted duration controls a with_timeout region in "
                "function '" +
                    current_name() + "'");
    }
    scan_stmt(&t->body(), env, depth + 1);
    return;
  }
  if (const auto* l = dynamic_cast<const LabelStmt*>(stmt)) {
    if (l->body() != nullptr) scan_stmt(l->body(), env, depth + 1);
    return;
  }
  if (const auto* r = dynamic_cast<const ResolveStmt*>(stmt)) {
    const bool tainted = eval_expr(&r->value(), env, depth + 1);
    if (!result_collectors.empty()) {
      bool& slot = *result_collectors.back();
      slot = slot || tainted;
    }
    return;
  }
  if (const auto* fb = dynamic_cast<const FallbackStmt*>(stmt)) {
    const bool tainted = eval_expr(&fb->value(), env, depth + 1);
    if (!result_collectors.empty()) {
      bool& slot = *result_collectors.back();
      slot = slot || tainted;
    }
    return;
  }
  if (const auto* dc = dynamic_cast<const DeferredCleanupStmt*>(stmt)) {
    (void)eval_expr(&dc->expression(), env, depth + 1);
    return;
  }
  // Break, continue, goto and static verify clauses have no timing-relevant
  // secret data flow at this source-level model.
}

bool ConstantTimeVerifier::Impl::analyze_context(
    const FunctionDecl& fn, const std::vector<bool>& mask,
    const std::string& key) {
  const auto existing = contexts.find(key);
  if (existing != contexts.end() && existing->second.analyzed) {
    return existing->second.return_tainted;
  }
  ContextState& state = contexts[key];
  state.analyzing = true;

  // Save the enclosing analysis context.
  const FunctionDecl* saved_fn = current_fn;
  const bool saved_return = context_return_tainted;
  Env saved_ever = ever_tainted;
  std::vector<DeferredClosure> saved_deferred = deferred_closures;
  std::vector<bool*> saved_collectors = result_collectors;
  const bool saved_deferred_flag = in_deferred_closure_scan;
  const std::size_t saved_closure_depth = closure_scan_depth;

  current_fn = &fn;
  context_return_tainted = false;
  ever_tainted.clear();
  deferred_closures.clear();
  result_collectors.clear();
  in_deferred_closure_scan = false;
  closure_scan_depth = 0;
  ++context_depth;

  Env env;
  for (std::size_t i = 0; i < fn.parameters().size(); ++i) {
    if (i < mask.size() && mask[i]) {
      const std::string& name = fn.parameters()[i].name;
      if (!name.empty()) {
        env.insert(name);
        ever_tainted.insert(name);
      }
    }
  }
  scan_block(fn.body(), env, 0);
  eval_deferred_closures(0);
  if (deferred_closures.size() >= kMaxDeferredClosures) {
    emit_unproven(fn.location(),
                  "closure capture analysis limit reached in function '" +
                      fn.name() + "'; constant-time property is unproven");
  }
  state.return_tainted = context_return_tainted;
  state.analyzing = false;
  state.analyzed = true;
  ++functions_analyzed;
  --context_depth;

  current_fn = saved_fn;
  context_return_tainted = saved_return;
  ever_tainted = std::move(saved_ever);
  deferred_closures = std::move(saved_deferred);
  result_collectors = std::move(saved_collectors);
  in_deferred_closure_scan = saved_deferred_flag;
  closure_scan_depth = saved_closure_depth;
  return state.return_tainted;
}

void ConstantTimeVerifier::Impl::run_analysis(std::vector<Program*> programs) {
  bool active = false;
  for (const Program* program : programs) {
    if (program == nullptr) continue;
    if (program->has_constant_time_annotation()) {
      active = true;
      break;
    }
    for (const auto& fn : program->functions()) {
      if (fn && fn->has_constant_time_annotation()) {
        active = true;
        break;
      }
    }
    if (active) break;
  }
  if (!active) return;

  for (Program* program : programs) {
    if (program == nullptr) continue;
    collect_async_metadata(*program);
  }

  for (Program* program : programs) {
    if (program == nullptr) continue;
    const bool module_annotated = program->has_constant_time_annotation();
    for (const auto& fn_ptr : program->functions()) {
      if (!fn_ptr || !fn_ptr->has_body() || fn_ptr->is_external()) continue;
      const FunctionDecl& fn = *fn_ptr;
      if (is_async_generated(*program, fn)) continue;
      if (!module_annotated && !fn.has_constant_time_annotation()) continue;
      if (async_factories.count(&fn) != 0) {
        emit_unproven(
            fn.has_constant_time_annotation()
                ? fn.constant_time_location()
                : fn.location(),
            "constant-time guarantee for async function '" + fn.name() +
                "' is unproven: lowered state-machine resumption and "
                "scheduling timing are not modeled; analyze the synchronous "
                "core separately under @constant_time or enforce constant-time "
                "behaviour at the runtime or primitive level");
        continue;
      }
      const std::vector<bool> mask(fn.parameters().size() + 1, false);
      const std::string key = context_key(fn, mask);
      analyze_context(fn, mask, key);
    }
  }
}

ConstantTimeVerifier::ConstantTimeVerifier(
    DiagnosticEngine& diagnostics,
    std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
    std::unordered_map<const FunctionDecl*, std::string> declaration_symbols)
    : impl_(std::make_unique<Impl>(diagnostics, std::move(symbol_declarations),
                                   std::move(declaration_symbols))) {}

ConstantTimeVerifier::~ConstantTimeVerifier() = default;

void ConstantTimeVerifier::set_policy(NvePolicy policy) {
  impl_->policy = policy;
}

std::size_t ConstantTimeVerifier::run(std::vector<Program*> programs) {
  const auto start = std::chrono::steady_clock::now();
  impl_->run_analysis(std::move(programs));
  impl_->elapsed_ms =
      std::chrono::duration<double, std::milli>(
          std::chrono::steady_clock::now() - start)
          .count();
  return impl_->contradictions_reported + impl_->advisories_reported;
}

std::size_t ConstantTimeVerifier::functions_analyzed() const {
  return impl_->functions_analyzed;
}

std::size_t ConstantTimeVerifier::contradictions_reported() const {
  return impl_->contradictions_reported;
}

std::size_t ConstantTimeVerifier::advisories_reported() const {
  return impl_->advisories_reported;
}

std::size_t ConstantTimeVerifier::timing_risks_detected() const {
  return impl_->timing_risks_detected;
}

double ConstantTimeVerifier::elapsed_milliseconds() const {
  return impl_->elapsed_ms;
}

}  // namespace nve
}  // namespace nirq