// Lexically scoped symbol table.
//
// Phase 1 bindings live in one function and shadowing across nested blocks is
// allowed. Lookup walks from innermost to outermost scope; declaration checks
// only the innermost scope, so `{ let x = 1; } { let x = 2; }` is legal while
// `let x = 1; let x = 2;` in the same block is not.
#pragma once

#include <algorithm>
#include <string>
#include <cstdint>
#include <utility>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "nirqoba/Common/Type.h"
#include "nirqoba/Diagnostics/SourceLocation.h"
#include "nirqoba/Frontend/Ast.h"

namespace nirq {

// True when two dotted field paths refer to the same storage: equal paths, an
// ancestor/descendant pair, or either whole-binding empty path. Independent
// sibling paths do not overlap.
bool borrow_paths_overlap(const std::string& left, const std::string& right);

// The possible field paths of a borrow. A single path stays in `path`; only a
// branch merge with different paths allocates `alternatives`, so the common
// case adds no container cost. Empty `path` means the whole binding.
struct BorrowPathSet {
  std::string path;
  std::vector<std::string> alternatives;

  BorrowPathSet() = default;
  explicit BorrowPathSet(std::string value) : path(std::move(value)) {}

  void set(std::string value) {
    path = std::move(value);
    alternatives.clear();
  }
  void add(const std::string& value);
  void merge(const BorrowPathSet& other);
  bool overlaps(const std::string& requested) const;
  bool overlaps(const BorrowPathSet& requested) const;
  // Whole-owner paths (empty) are ignored: this answers whether a projected
  // field borrow overlaps the request.
  bool overlaps_field(const std::string& requested) const;
  bool has_field_projection() const;
};

// A secondary possible borrow target after a branch merge. The primary target
// stays in Symbol's existing fields so ordinary single-owner borrows do not
// allocate this representation.
struct BorrowTarget {
  uint64_t allocation_id = 0;
  std::string owner;
  BorrowPathSet paths;
  bool mutable_borrow = false;
};

struct Symbol {
  std::string name;
  Type type;
  BindingKind binding = BindingKind::Let;
  SourceLocation location;
  // Pointer aliases share an allocation id so explicit deallocation invalidates
  // every lexical alias visible to the current type-checking pass.
  uint64_t allocation_id = 0;
  bool moved = false;
  // A secure allocation that was explicitly released. Distinct from `moved`
  // so later use and repeated release can report a secure lifecycle error
  // instead of a generic use-after-move message.
  bool released = false;
  // Declared with `register`: nothing may take its address or capture it, so its
  // whole lifetime is a register and lowering never gives it a stack slot.
  bool register_binding = false;
  // True when the binding uniquely owns an explicit runtime allocation/resource.
  bool owns_allocation = false;
  // True when the binding holds a shallow copy of an element the container
  // still owns (the result of `list_get`/`list_get_checked`). It is a non-owning
  // view: it never installs cleanup and pattern bindings read from it are views.
  bool stored_element_view = false;
  bool shared_allocation = false;
  // True when the allocation came from memory.manual_allocate<T>. Manual
  // storage is released only through memory.manual_release and cannot be
  // transferred across a function boundary while the language has no manual
  // pointer type to carry that provenance.
  bool manual_allocation = false;
  // Arena/pool lifetime metadata. A handle symbol carries arena_kind 1 (arena)
  // or 2 (pool) and owns the id; storage allocated from it is arena_bound and
  // carries the same id without an individual release obligation.
  int arena_id = 0;
  int arena_kind = 0;
  bool arena_bound = false;
  std::string cleanup_callee;
  bool borrowed = false;
  bool mutable_borrow = false;
  // True when this pointer was produced by `&` on a binding that cannot be
  // mutated (`let`, an immutable parameter). The pointee's mutability belongs
  // to the binding the address was taken from, not to the pointer binding, so
  // `*p = ...` must be judged against this flag rather than against `p`'s own
  // declaration.
  bool pointee_immutable = false;
  // True when this binding was introduced by an explicit borrow contract
  // (`borrow` parameter, returned borrow, or borrowed field), rather than a raw
  // address-of pointer. Only explicit immutable borrows are read-only.
  bool explicit_borrow = false;
  // The borrow is live on at least one branch after a merge, but not on every
  // path. Conflict checks must treat its field paths as possibly live, while
  // using the binding itself as a borrow requires a definite borrow.
  bool borrow_conditional = false;
  // True when the path where this conditional borrow is absent is known to hold
  // nullptr. Only then does an explicit non-null check prove the borrow live.
  bool borrow_conditional_absent_null = false;
  // Lexical depth of this binding, and for a borrow the name of the binding
  // whose storage it aliases. A borrow cannot outlive that owner, so the
  // checker validates the origin before every rebind and call.
  std::size_t scope_depth = 0;
  std::string borrow_owner;
  // Dotted field paths from borrow_owner when this borrow aliases a field, for
  // example `.inner.data`. A branch merge keeps every possible path so a later
  // overlapping access is rejected while disjoint fields stay available. An
  // empty path means the borrow covers the whole binding.
  BorrowPathSet borrow_paths;
  // Additional owner/path possibilities selected by mutually exclusive branches.
  // Empty for ordinary borrows; populated only when branch owners differ.
  std::vector<BorrowTarget> borrow_targets;
  // Borrowed-field origins held inside an aggregate value. They travel with the
  // aggregate on declaration/move so an outer binding can reject a lifetime
  // escape before its borrowed fields are used.
  std::vector<BorrowTarget> field_borrows;
  // Set for '@Nullable' pointer bindings: the value may be nullptr, so dereference
  // requires a non-null proof in the current branch.
  bool nullable = false;
  // Source-aware readonly tracking metadata. A `readonly T&` binding is an
  // explicit immutable borrow. A tracked working binding stores
  // `working_element_type` (its declared T) while its runtime representation is
  // a tracking handle; `readonly_source_name` names the local it tracks and
  // `working_decl_loop_depth` records the loop nesting where it was declared so
  // detach() cannot consume the same handle on more than one iteration.
  // `readonly_detached` is may-be-detached state merged across control flow:
  // once set, the binding cannot be used again. `readonly_address_taken` is set
  // on a source whose address was taken, since a write through that alias could
  // bypass change tracking.
  bool tracked_working = false;
  Type working_element_type;
  std::string readonly_source_name;
  int working_decl_loop_depth = 0;
  bool readonly_detached = false;
  bool readonly_address_taken = false;
  // Permanent immutable-after-initialization state. `sealed` is may-sealed state
  // merged conservatively across control flow; `definitely_sealed` is true only
  // when every live path completed a seal transition. Mutations are forbidden
  // whenever `sealed` holds.
  bool sealed = false;
  bool definitely_sealed = false;
  // True when this binding aliases storage derived from a sealed value through
  // an immutable borrow or returned borrow. Such aliases stay read-only even
  // where legacy raw address extraction from ordinary borrows remains allowed.
  bool sealed_derived = false;
  // Loop nesting depth at the binding's declaration, used to reject sealing a
  // binding declared outside a loop from inside that loop.
  int decl_loop_depth = 0;
  // The current path proves this pointer is nullptr. Used only to make sure a
  // non-null guard turns a conditional borrow into a definite borrow when the
  // absent path is null; unknown and non-null both remain false.
  bool definitely_null = false;
  // A partial aggregate move clears the corresponding runtime field. Keep the
  // path in semantic state so later reads and branch merges cannot resurrect it.
  std::unordered_set<std::string> moved_fields;
  std::unordered_set<std::string> definitely_moved_fields;
  // Fields of an aggregate whose owned secure pointer was explicitly released.
  // The release transfers the field out and nulls the slot, so the aggregate's
  // automatic drop skips it; these paths keep stale field access rejected too.
  std::unordered_set<std::string> released_fields;
  // Fields of an aggregate declared with `uninit` that have not been assigned
  // yet. Reads are rejected; destruction is safe because the slot is zeroed.
  std::unordered_set<std::string> uninitialized_fields;
  // Fields explicitly assigned since `uninit`; a nested projection stays readable
  // even though its enclosing aggregate is not complete yet.
  std::unordered_set<std::string> initialized_fields;
  // Nested aggregates with some, but not all, fields initialized. Assigning the
  // whole field would overwrite the initialized parts without destroying them.
  std::unordered_set<std::string> partially_initialized_fields;
  // Links back to the AST declaration or parameter that introduced this binding,
  // so closure capture analysis can mark mutable captured bindings as boxed.
  VariableDeclarationStmt* decl_node = nullptr;
  Parameter* param_node = nullptr;
  // Non-empty when this function-typed binding is statically known to hold a
  // capture-free closure or top-level function, enabling C-FFI degradation.
  std::string capture_free_c_symbol;
  // Non-empty when this binding holds a closure value whose environment
  // captures a non-escaping reference. Returning, storing or passing the
  // binding carries the same restriction as the closure expression itself.
  std::string closure_escape_reason;
  bool is_captured = false;
  // True when this binding is a by-value capture whose value is owned by the
  // closure environment (an owned/`Drop` value or a retained shared handle).
  // Returning such a binding hands the environment's copy to the caller, so
  // the environment must clear its field instead of destroying it later.
  bool capture_owned_storage = false;

  bool is_mutable() const { return binding == BindingKind::Var; }
};

class SymbolTable {
 public:
  SymbolTable() = default;
  // Copies keep the source's scope-vector capacity. A branch state is restored
  // into `symbols_` before its body pushes a scope; without the spare capacity
  // every nested block would reallocate the vector and copy the live scopes.
  SymbolTable(const SymbolTable& other) : scopes_(other.scopes_) {
    if (scopes_.capacity() < other.scopes_.capacity())
      scopes_.reserve(other.scopes_.capacity());
  }
  SymbolTable& operator=(const SymbolTable& other) {
    if (this != &other) {
      scopes_ = other.scopes_;
      if (scopes_.capacity() < other.scopes_.capacity())
        scopes_.reserve(other.scopes_.capacity());
    }
    return *this;
  }
  SymbolTable(SymbolTable&&) noexcept = default;
  SymbolTable& operator=(SymbolTable&&) noexcept = default;

  // Takes over the scope stack, leaving this table empty but with enough
  // reserved scope capacity for the branch body that is checked next.
  SymbolTable take_state() {
    SymbolTable taken;
    const std::size_t capacity =
        std::max(scopes_.capacity(), scopes_.size() + 4);
    taken.scopes_.swap(scopes_);
    scopes_.reserve(capacity);
    return taken;
  }

  void push_scope() { scopes_.emplace_back(); }
  void pop_scope() {
    if (!scopes_.empty()) scopes_.pop_back();
  }

  // Returns false when `name` already exists in the current scope.
  bool declare(Symbol symbol);
  // Declares a captured outer binding in the outermost (parameter) scope of
  // the current closure so inner blocks can still shadow it.
  const Symbol* declare_in_base_scope(Symbol symbol);
  void set_capture_free_c_symbol(const std::string& name, std::string symbol);

  // Innermost binding of `name`, or nullptr.
  const Symbol* lookup(const std::string& name) const;
  // Mutable lookup of the innermost visible binding, for semantic annotations
  // such as marking a detached working value or an address-taken source.
  Symbol* lookup_mut(const std::string& name);
  // True when a tracked working binding for `source_name` is still visible in
  // this scope chain. Address-taking on the source is refused while it holds.
  bool has_readonly_working_for(const std::string& source_name) const;
  // Returns a human-readable reason when a visible binding still aliases,
  // borrows, tracks, or captures the storage of `target`; empty when sealing
  // the target has no live alias in this scope chain.
  std::string find_seal_alias(const Symbol& target) const;
  void mark_allocation_moved(uint64_t allocation_id);
  // Marks every alias of a secure allocation both moved and explicitly
  // released so stale references cannot reach the storage again.
  void mark_allocation_released(uint64_t allocation_id);
  bool allocation_is_moved(uint64_t allocation_id) const;
  bool allocation_is_released(uint64_t allocation_id) const;
  // True when an arena-bound value or borrow belonging to `arena_id` is still
  // live in a visible scope. Reset/destroy must be rejected while this holds.
  bool has_live_arena_values(int arena_id) const;
  // Invalidates every arena-bound value and borrow for an arena after a reset
  // or destroy. The handle itself stays usable; destroy separately marks it.
  void invalidate_arena(int arena_id);
  void mark_name_moved(const std::string& name);
  // Address-taking gives a scalar a tracked lifetime shared with its aliases.
  uint64_t ensure_allocation_id(const std::string& name, uint64_t allocation_id);
  bool has_live_borrow(uint64_t allocation_id) const;
  bool has_live_field_borrow(uint64_t allocation_id,
                             const std::string& path) const;
  // The first live borrow that conflicts with a request of the given
  // mutability and path, or nullptr. Immutable requests conflict only with
  // mutable borrows; mutable requests conflict with either kind.
  const Symbol* find_conflicting_borrow(
      uint64_t allocation_id, bool requested_mutable,
      const BorrowPathSet& requested_paths = {},
      const std::string& except_name = {}) const;
  void rebind_pointer(const std::string& name, uint64_t allocation_id);
  void set_definitely_null(const std::string& name, bool definitely_null);
  // Retargets a binding's release. Storage a foreign call filled in place was
  // allocated by the foreign allocator, so only its own deallocator may release
  // it, and that replaces whatever destructor the declaration installed.
  void set_cleanup_callee(const std::string& name, std::string callee);
  void set_field_borrows(const std::string& name,
                         std::vector<BorrowTarget> field_borrows);
  // A non-null branch can discharge a conditional borrow only when the absence
  // path is known null. Returns true when the binding became definite.
  bool refine_conditional_borrow(const std::string& name);
  // Records whether the storage a pointer binding addresses may be mutated.
  // Rebinding a pointer to a different address-of expression replaces it.
  void set_pointee_immutable(const std::string& name, bool pointee_immutable);
  void set_pointer_ownership(const std::string& name, bool owns_allocation,
                             bool borrowed, bool mutable_borrow,
                             bool shared_allocation = false,
                             std::string cleanup_callee = {},
                             std::string borrow_owner = {},
                             BorrowPathSet borrow_paths = {},
                             bool explicit_borrow = false,
                             bool manual_allocation = false);
  void set_borrowed_resource_domain(const std::string& name,
                                    std::string cleanup_callee);
  bool field_is_moved(const std::string& name, const std::string& path) const;
  bool field_is_released(const std::string& name, const std::string& path) const;
  void mark_field_released(const std::string& name, const std::string& path);
  bool field_is_definitely_moved(const std::string& name,
                                 const std::string& path) const;
  bool field_has_moved_descendant(const std::string& name,
                                  const std::string& path) const;
  void mark_field_moved(const std::string& name, const std::string& path);
  void clear_field_moved(const std::string& name, const std::string& path);
  void mark_field_uninitialized(const std::string& name, const std::string& path);
  bool field_is_uninitialized(const std::string& name, const std::string& path) const;
  void clear_field_uninitialized(const std::string& name, const std::string& path);
  void mark_partially_initialized(const std::string& name, const std::string& path);
  bool is_partially_initialized(const std::string& name, const std::string& path) const;
  void clear_partially_initialized(const std::string& name, const std::string& path);
  void merge_conditional_ownership(const SymbolTable& then_state,
                                   const SymbolTable& else_state);
  std::vector<std::string> owners_moved_since(const SymbolTable& previous) const;

  std::size_t scope_depth() const { return scopes_.size(); }

 private:
  std::vector<std::unordered_map<std::string, Symbol>> scopes_;
};

}  // namespace nirq
