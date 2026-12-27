// Lowers a type-checked AST into TIR.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/TIR/IR.h"

namespace nirq {

class TirBuilder {
 public:
  explicit TirBuilder(DiagnosticEngine& diagnostics) : diagnostics_(diagnostics) {}

  std::unique_ptr<tir::Module> lower(const Program& program);

  // Pre-scans one module's `Drop` implementations and records their emitted
  // link symbols on both the builder and `module` before any module body is
  // lowered, so cross-module generics and value/pointer teardowns see every
  // destructor regardless of module lowering order.
  void collect_destructors(const std::string& symbol_prefix,
                           const Program& program, tir::Module& module);

  // Lowers one module of a multi-file program. `symbol_prefix` is empty for the
  // root module (functions keep their bare names so `main` links) and the module
  // name otherwise, producing `module.function` symbols that calls resolve to.
  void lower_module(const std::string& symbol_prefix, const Program& program,
                    tir::Module& module);

 private:
  struct LoopContext {
    int break_label = -1;
    int continue_label = -1;
    std::size_t deferred_scope_depth = 0;
    // Borrow scopes opened inside the loop body end when the iteration is left
    // by `break` or `continue`, just as the deferred cleanups do.
    std::size_t borrow_scope_depth = 0;
    // A `switch` arm can be left with `break`, but `continue` belongs to the loop
    // around it, so the two kinds share this stack and disagree only about which
    // entry `continue` may target.
    bool is_loop = true;
  };
  struct DeferredCall {
    std::string callee;
    SourceLocation location;
    std::vector<tir::Value> arguments;
    std::vector<bool> move_arguments_on_exit;
    Type result_type;
    bool automatic = false;
    bool release_slot_on_exit = false;
    bool active = true;
    tir::Value owner_slot;
    bool clear_owner_slot_after_call = false;
    // When true, `owner_slot` holds a pointer to the aggregate (e.g. an outer
    // pointer binding assigned `*p = StructInit`), so teardown loads the
    // pointer at the owner's scope exit before destroying its managed fields.
    bool deref_owner_slot_for_field_destroy = false;
    // The fields of the owner that own storage of their own, with the release
    // each one calls. An owner that has any is destroyed field by field, which is
    // what makes an aggregate a container of owners rather than one opaque value.
    std::vector<std::pair<int, std::string>> field_releases;
    // The user destructor this owner runs before its fields are released, when
    // its type implements `Drop`. Empty for every other owner.
    std::string drop_callee;
    // Per-slot runtime liveness flag (`bool` alloca) for values with a user
    // `Drop` destructor. Cleared when the value is conditionally moved so an
    // early return or scope exit never invokes `Drop::drop` on moved storage.
    tir::Value drop_live_slot;
    // Per-field runtime liveness flags for nested user-`Drop` struct fields,
    // keyed by the declaration-index path from the owner root. A moved-out
    // field clears its flag so the owner's teardown skips it.
    std::vector<std::pair<std::vector<int>, tir::Value>> drop_guards;
  };

  void lower_function(const FunctionDecl& function, const std::string& symbol,
                      tir::Module& module);
  // NVE verification record of the function currently being lowered. Verify
  // clause and call-site markers are matched to records by kind, scope, source
  // span and expression text instead of a positional index, so reordered or
  // repeated clauses cannot silently pair with the wrong obligation.
  const nve::FunctionVerification* current_verification_ = nullptr;
  std::unordered_set<int> emitted_verification_ids_;
  void emit_verification_marker(tir::Function& function,
                                const nve::Obligation& obligation,
                                const SourceLocation& location,
                                bool before_terminator = false);
  void lower_verify_statement(const VerifyStmt& verify,
                              tir::Function& function,
                              bool before_terminator = false);
  // Emits markers for verify clauses inside a statement that TIR lowering had
  // to skip because the surrounding block is already terminated. The static
  // engine still records those clauses as vacuous obligations, so their
  // metadata markers must be retained without lowering any executable code.
  void emit_unreachable_verification_markers(const Stmt& statement,
                                             tir::Function& function);
  void emit_call_site_verification_markers(const CallExpr& call,
                                           tir::Function& function);
  const nve::Obligation* find_verification_obligation(
      VerifyClauseKind kind, VerifyClauseScope scope,
      const SourceLocation& location, const std::string& source) const;
  std::vector<const nve::Obligation*> call_site_obligations_at(
      const SourceLocation& location) const;
  // Memory-safety obligations are bound to the operation they protect: the
  // dereference, index or pointer field address lowered at `location`. Every
  // pending obligation at that source location receives its metadata marker;
  // runtime-enforced nullability/bounds obligations additionally evaluate
  // their guard on the values already computed for the access, so the guarded
  // operation is never re-evaluated. Static-proven obligations emit their
  // marker and no executable code.
  void emit_memory_obligation_at(const SourceLocation& location,
                                 tir::Function& function,
                                 const tir::Value& pointer,
                                 const tir::Value& index);
  const nve::Obligation* find_pending_memory_obligation(
      nve::ObligationKind kind, const SourceLocation& location) const;
  // Emits markers for memory obligations that were not bound at an access site
  // (ownership, returns, aliasing, releases, calls, initialization) and fails
  // lowering when a runtime-enforced obligation was never bound to a guarded
  // operation.
  void emit_unbound_memory_markers(tir::Function& function);
  // Recursion bounds for nested statements and expressions. The parser keeps
  // source under its own lower limit, so this is a backstop against generated
  // trees exhausting the builder's stack. Expression lowering has much larger
  // stack frames than block/statement dispatch.
  static constexpr int kMaxLowerStatementDepth = 256;
  static constexpr int kMaxLowerExpressionDepth = 64;
  int lower_statement_depth_ = 0;
  int lower_expression_depth_ = 0;
  bool lower_statement_depth_reported_ = false;
  bool lower_expression_depth_reported_ = false;
  void report_lower_statement_depth_limit(SourceLocation location);
  void report_lower_expression_depth_limit(SourceLocation location);
  class LowerStatementDepthGuard {
   public:
    explicit LowerStatementDepthGuard(TirBuilder& builder) : builder_(builder) {
      ++builder_.lower_statement_depth_;
    }
    ~LowerStatementDepthGuard() { --builder_.lower_statement_depth_; }
    LowerStatementDepthGuard(const LowerStatementDepthGuard&) = delete;
    LowerStatementDepthGuard& operator=(const LowerStatementDepthGuard&) = delete;

   private:
    TirBuilder& builder_;
  };
  class LowerExpressionDepthGuard {
   public:
    explicit LowerExpressionDepthGuard(TirBuilder& builder) : builder_(builder) {
      ++builder_.lower_expression_depth_;
    }
    ~LowerExpressionDepthGuard() { --builder_.lower_expression_depth_; }
    LowerExpressionDepthGuard(const LowerExpressionDepthGuard&) = delete;
    LowerExpressionDepthGuard& operator=(const LowerExpressionDepthGuard&) = delete;

   private:
    TirBuilder& builder_;
  };
  void lower_block(const BlockStmt& block, tir::Function& function);
  void lower_statement(const Stmt& statement, tir::Function& function);
  // Emits the pending cleanups of every scope deeper than `scope_depth`. A return
  // that hands one owner to its caller names that owner's slot, so the move is
  // not also a destruction in the frame the value leaves.
  void emit_deferred_from(std::size_t scope_depth, tir::Function& function,
                          int skip_owner_slot = -1);
  // Emits the load/drop/clear sequence for one active automatic cleanup. Used
  // both at scope exit and immediately before an owner slot is overwritten.
  void emit_destruction(const DeferredCall& deferred, tir::Function& function);
  void emit_destruction_body(const DeferredCall& deferred,
                             tir::Function& function);
  tir::Value allocate_drop_live_flag(tir::Function& function,
                                     SourceLocation location,
                                     const std::string& name,
                                     bool initial = true);
  void set_drop_live_flag(const tir::Value& owner_slot, bool live,
                          tir::Function& function, SourceLocation location);
  // Fills `cleanup.drop_guards` with one flag per nested user-`Drop` struct
  // field reachable from the owner's type. Flags start `initial`; an `uninit`
  // declaration passes false so untouched fields are not destroyed.
  void populate_drop_guards(DeferredCall& cleanup, tir::Function& function,
                            bool initial = true);
  void collect_drop_guard_paths(const Type& type, std::vector<int>& prefix,
                                std::vector<std::vector<int>>& out,
                                std::unordered_set<std::string>& active) const;
  bool resolve_guard_path(const Expr& expression, tir::Value& root_slot,
                          std::vector<int>& path);
  // Clears (or restores) every field liveness flag under an lvalue path.
  void apply_drop_guards(const Expr& lvalue, bool live, tir::Function& function,
                         const SourceLocation& location);
  tir::Value lower_expression(const Expr& expr, tir::Function& function);
  // Materializes a Sema-folded constant (scalar or aggregate) as TIR values.
  tir::Value lower_folded_constant(const FoldedConstant& constant,
                                   const Type& type,
                                   const SourceLocation& location,
                                   tir::Function& function);
  // The discriminator check of an `is` test over an already-lowered subject, so an
  // `if` that also projects the payload evaluates the subject exactly once.
  // `or_slots` persists the alternative selectors an `|` pattern wrote during the
  // test so the true branch can project the alternative that matched.
  tir::Value lower_is_test(
      const IsExpr& test, tir::Value subject, tir::Function& function,
      std::unordered_map<const Pattern*, tir::Value>* or_slots = nullptr);

  // Pattern lowering shared by destructuring, `if ... is`, `switch`, and
  // `match`. One recursive pattern tree drives both the runtime test and the
  // binding projection.
  bool pattern_always_matches(const Pattern& pattern) const;
  bool pattern_contains_or(const Pattern& pattern) const;
  void collect_or_patterns(const Pattern& pattern,
                           std::vector<const Pattern*>& out) const;
  void collect_pattern_bindings(const Pattern& pattern,
                                std::vector<const PatternBinding*>& out) const;
  // Allocates one scope slot per unique binding name under `pattern` (OR
  // alternatives share slots by name) and returns the owning binding for each.
  void allocate_pattern_binding_slots(
      const Pattern& pattern,
      std::unordered_map<std::string, tir::Value>& slots,
      std::vector<std::pair<const PatternBinding*, tir::Value>>& bindings,
      const SourceLocation& fallback_location, tir::Function& function);
  // Emits short-circuiting TIR that matches `subject` against `pattern` and
  // yields a bool value. `cached_tag` is an already-read ADT tag for `subject`.
  tir::Value lower_pattern_test(
      const Pattern& pattern, const tir::Value& subject,
      const Type& subject_type,
      std::unordered_map<const Pattern*, tir::Value>& or_slots,
      tir::Function& function,
      const tir::Value& cached_tag = tir::Value{});
  // Projects the bindings a matching pattern introduces into their slots and,
  // when `consuming`, releases owned values no binding claimed.
  void materialize_pattern_bindings(
      const Pattern& pattern, const tir::Value& subject,
      const Type& subject_type, bool consuming,
      const std::unordered_map<std::string, tir::Value>& binding_slots,
      std::unordered_map<const Pattern*, tir::Value>& or_slots,
      tir::Function& function);
  // Registers teardown for the owning bindings of a consumed pattern arm. Called
  // once per arm after any guard has passed.
  void register_pattern_binding_cleanups(
      const std::vector<std::pair<const PatternBinding*, tir::Value>>& bindings,
      const Type& subject_type, tir::Function& function);
  // Releases one owned value with the same teardown a binding or discarded
  // temporary runs (user `Drop`, then resource release or managed-field walk).
  void release_owned_value(
      const Type& type, const tir::Value& value,
      const SourceLocation& location, tir::Function& function,
      const std::vector<int>* suppressed_path = nullptr,
      const std::vector<std::pair<std::vector<int>, tir::Value>>* guards =
          nullptr);
  // `attempt <expr> fetch_error { ... }`, `attempt { ... } fetch_error { ... }`,
  // and the bare `attempt <expr>` that bubbles. Routes the error through the
  // matching arm and merges every `resolve`/`fallback` into one value.
  // `match`: one result slot written by the single arm that runs, so the whole
  // expression leaves a value through one merge point. Each arm projects its
  // payload into its own scope and owns it from there.
  tir::Value lower_match(const MatchExpr& match, tir::Function& function);
  void lower_match_statement(const MatchStmt& match, tir::Function& function);
  // Lowers a pattern subject once. A `readonly T&` subject is loaded through
  // its reference so patterns test the referred value without consuming it.
  tir::Value load_pattern_subject(const Expr& subject, Type& subject_type,
                                  tir::Function& function);
  tir::Value lower_propagate(const PropagateExpr& propagate,
                             tir::Function& function);
  tir::Value lower_attempt(const AttemptExpr& attempt, tir::Function& function);
  tir::Value lower_attempt_bubble(const AttemptExpr& attempt,
                                  tir::Function& function);
  tir::Value lower_attempt_grouped(const AttemptExpr& attempt,
                                   tir::Function& function);
  // The variant chain and arm bodies shared by every attempt form. The caller has
  // stored the error in `error_slot` and branched to the dispatch point.
  void lower_attempt_routing(const AttemptExpr& attempt, tir::Value error_slot,
                             tir::Value result_slot, int merge_label,
                             tir::Function& function);
  // The attempt a `fallback` currently yields to.
  struct AttemptContext {
    tir::Value result_slot;
    int merge_label = -1;
  };
  std::vector<AttemptContext> attempt_stack_;
  // Where a bare `attempt <expr>` sends its error: the enclosing group's slot and
  // the block label that dispatches it to that group's arms.
  struct ErrorRoute {
    tir::Value error_slot;
    int dispatch_label = -1;
    // Deferred-cleanup depth when the block was entered. A failing `attempt` inside
    // the block releases everything the block owns up to that point before jumping,
    // which is the static replacement for stack unwinding.
    std::size_t deferred_depth = 0;
  };
  std::vector<ErrorRoute> error_routes_;
  // is_ok/is_err/unwrap/unwrap_err over an already-lowered Result box.
  tir::Value lower_result_operation(const CallExpr& call, const tir::Value& box,
                                    tir::Function& function);
  // is_some/is_none/is_ok/is_err/unwrap/unwrap_err/unwrap_or over an ADT value.
  tir::Value lower_adt_method_call(const CallExpr& call, tir::Function& function);
  // Resolves the address of an lvalue. `for_write` selects write-pointer
  // tracking for a readonly working value (lazy copy-on-write) instead of the
  // shared read pointer, so reading through a working value never triggers a
  // copy.
  tir::Value resolve_lvalue_ptr(const Expr& target, tir::Function& function,
                                bool for_write = false);
  tir::Value lower_readonly_working_call(const CallExpr& call,
                                         tir::Function& function);
  void bump_readonly_source_version(const Expr& target, tir::Function& function);
  // Interfaces, vtable construction, and dynamic dispatch.
  static bool is_interface_object(const Type& type);
  void register_interface_catalog(const Program& program);
  // The interface a lowered interface value names, from its `__iface_` type name.
  static std::string interface_name_of(const Type& type);
  // Lowers `expression` and, when `target` is an interface the value does not yet
  // have, builds the `{ data_ptr, vtable_ptr }` object it stands for.
  tir::Value lower_coerced(const Expr& expression, const Type& target,
                           tir::Function& function);
  // The `{ data_ptr, vtable_ptr }` value for one concrete value.
  tir::Value lower_interface_value(const tir::Value& concrete,
                                   const Type& concrete_type,
                                   const Type& interface_type,
                                   tir::Function& function,
                                   const SourceLocation& location);
  // `s.area()` on an interface value: load the table entry and call through it.
  tir::Value lower_interface_method_call(const CallExpr& call,
                                         tir::Function& function);
  // The declared type of one argument, so arguments can be coerced at the call.
  Type call_argument_type(const CallExpr& call, std::size_t index) const;
  // The interface's drop entry for a concrete type: the standard teardown that
  // takes the object pointer. Created once per type and module, and referenced by
  // slot 0 of every table the type appears in.
  std::string ensure_drop_function(const Type& concrete_type);
  // Destructor for the payload stored in a mutable-capture cell: runs the
  // payload's user `Drop` (if any), its owned/shared field walk, or the
  // explicit cleanup callee for pointer-shaped owned values. Returns empty
  // when the payload needs no teardown.
  std::string ensure_cell_drop_function(const Type& payload_type,
                                        const std::string& cleanup_callee,
                                        const SourceLocation& location);
  // `__iface_drop`: release the object an interface owns by calling its table's
  // slot 0 with the object pointer.
  void emit_interface_drop(const DeferredCall& deferred, tir::Function& function);
  // Symbol of `name` as the module being lowered emits it.
  std::string qualified_symbol(const std::string& name) const;
  // The destructor a value of `type` runs, or empty when the type owns no user
  // teardown. A pointer names storage someone else owns, so it has no destructor
  // of its own here.
  std::string destructor_symbol_for(const Type& type) const;
  bool has_nested_destructor(const Type& type) const;
  bool type_contains_destructor(const Type& type,
                                std::unordered_set<std::string>& active) const;
  tir::Module* current_module_ = nullptr;
  std::unordered_set<std::string> drop_functions_;
  // Every label in the body gets its block id before the first statement is
  // lowered, so a `goto` may branch forward and every target already exists.
  void collect_function_labels(const Stmt& statement, tir::Function& function);

  // Removes an automatic cleanup once its owner is proven transferred or
  // destroyed on every path reaching it. Conditional regions keep the cleanup:
  // the runtime slot is nulled on the transferring path, so the fallback still
  // destroys a value that remains live on the other path.
  void suppress_automatic_cleanup(const tir::Value& slot);
  // Suppresses or zeroes an owning ADT binding slot when `match`, `unwrap*`,
  // or `attempt` consumes its payload so outer scope teardown cannot double-drop.
  void consume_adt_slot(const Expr& subject_expr,
                        const SourceLocation& location,
                        tir::Function& function);
  // Restores or adds the automatic cleanup for a slot that receives a new owner
  // after a move, explicit release, or an uninitialized declaration.
  void track_assignment_cleanup(const tir::Value& slot, const std::string& callee,
                                const SourceLocation& location,
                                tir::Function& function);
  // Reinstalls the cleanup of a binding that was turned into a stored-element
  // view and is now receiving an owned value again. Reactivates the original
  // pending cleanup when one exists, otherwise derives the cleanup from the
  // slot type (including user-`Drop` teardown, which Sema cannot spell as a
  // callee).
  void restore_owned_cleanup(const tir::Value& slot,
                             const std::string& provided_callee,
                             const SourceLocation& location,
                             tir::Function& function);

  struct ConditionalRegion {
    explicit ConditionalRegion(std::size_t& depth) : depth_(depth) { ++depth_; }
    ~ConditionalRegion() { --depth_; }
    ConditionalRegion(const ConditionalRegion&) = delete;
    ConditionalRegion& operator=(const ConditionalRegion&) = delete;

   private:
    std::size_t& depth_;
  };

  // True when the block currently being built already ends in a terminator
  // (return, branch or conditional branch). Used to avoid emitting unreachable
  // operations after `return`, `break` or `continue`.
  static bool block_terminated(const tir::Function& function);

  void push_scope() { scopes_.emplace_back(); }
  void pop_scope() { scopes_.pop_back(); }
  tir::Value lookup_slot(const std::string& name) const;

  DiagnosticEngine& diagnostics_;
  // Function currently being lowered. Cleanup suppression uses it to mark a
  // destruction obligation as transferred rather than discharged.
  tir::Function* current_function_ = nullptr;
  // Interface method names in flattened declaration order, and each
  // implementation's symbols in that same order.
  std::unordered_map<std::string, std::vector<std::string>> interface_methods_;
  std::unordered_map<std::string, std::vector<std::string>> impl_vtables_;
  // Program-wide vtable slots keyed by the interface that declared a method.
  // Every interface vtable in the program uses these slot indices, so a value
  // of a subinterface can be passed where a superinterface is expected without
  // rebuilding or rewriting its table pointer.
  std::unordered_map<std::string,
                     std::unordered_map<std::string, std::size_t>>
      interface_method_slots_;
  std::size_t interface_method_slot_count_ = 0;
  // Each type's `drop` body, as the symbol its declaring module emits it under.
  // Keyed by the target type name, because that is what a value's type carries.
  std::unordered_map<std::string, std::string> destructor_symbols_;
  // Declared functions by name, for argument target types.
  std::unordered_map<std::string, const FunctionDecl*> functions_by_name_;
  // Symbol prefix of the module being lowered (empty for the root module).
  std::string symbol_prefix_;
  std::vector<std::unordered_map<std::string, tir::Value>> scopes_;
  // Alloca slot ids that hold a CDMM-allocated cell pointer (`ptr T`) for a
  // mutable variable captured by a closure.
  std::unordered_set<int> boxed_slots_;
  // Handle-slot ids of tracked working values and their element types.
  std::unordered_map<int, Type> readonly_working_slots_;
  // Source stack-slot id to the hidden u64 version counter shared by every
  // tracked working value created from that source in this function.
  std::unordered_map<int, tir::Value> readonly_source_versions_;
  std::vector<LoopContext> loop_stack_;
  // `label:` name to TIR block id, for the function being lowered.
  std::unordered_map<std::string, int> function_labels_;
  std::vector<std::vector<DeferredCall>> deferred_expressions_;
  // Number of enclosing branches, loop bodies, loop conditions and short-circuit
  // right-hand sides. A transfer at depth zero dominates the owner's cleanup.
  std::size_t conditional_depth_ = 0;
  // Reason recorded on the next Move operation. The lowering context sets this
  // around the expression that transfers ownership, so TIR can distinguish a
  // returned value from an argument or an ordinary local transfer.
  tir::TransferKind transfer_context_ = tir::TransferKind::Local;
  // True while lowering the argument of an explicit release call, where a
  // transfer discharges the obligation instead of handing it to a new owner.
  bool lowering_release_argument_ = false;
  // True while lowering an argument of a `defer` call: the slot is read to
  // capture the handle, while the actual move and null-clear happen at scope
  // exit so the owner stays usable until then.
  bool lowering_deferred_argument_ = false;
  // Borrowed values created in each lexical scope, ended when that scope exits.
  std::vector<std::vector<tir::Value>> borrow_scopes_;
  // Borrow value whose EndBorrow must not be emitted: it is being returned to
  // the caller, so its lifetime is the caller's, not this scope's.
  std::unordered_set<int> escaping_borrows_;
  struct TransferContextGuard {
    TransferContextGuard(tir::TransferKind& slot, tir::TransferKind value)
        : slot_(slot), previous_(slot) {
      slot_ = value;
    }
    ~TransferContextGuard() { slot_ = previous_; }
    TransferContextGuard(const TransferContextGuard&) = delete;
    TransferContextGuard& operator=(const TransferContextGuard&) = delete;

   private:
    tir::TransferKind& slot_;
    tir::TransferKind previous_;
  };
  void emit_move(const tir::Value& source, tir::Function& function,
                 const SourceLocation& location, tir::Value& result);
  // Releases the value an expression statement discards. A temporary is an
  // owner like any binding: its `Drop`, owned buffer or managed field walk has
  // to run before the next statement, because no binding will run it later.
  void discard_temporary(const Expr& expression, const tir::Value& value,
                         const SourceLocation& location,
                         tir::Function& function);
  void emit_end_borrows(tir::Function& function);
  // Ends every borrow opened at or below `depth` without clearing the scopes,
  // because a `break` or `continue` only leaves them on the branch it emits.
  void emit_end_borrows_from(std::size_t depth, tir::Function& function);
  void emit_all_end_borrows(tir::Function& function);
  void register_obligation(const tir::Value& slot, const std::string& callee,
                           const SourceLocation& location,
                           tir::Function& function);
};

}  // namespace nirq
