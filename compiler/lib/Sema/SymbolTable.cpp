#include "nirqoba/Sema/SymbolTable.h"

#include <algorithm>
#include <utility>

namespace nirq {
using namespace std;

bool borrow_paths_overlap(const string& left, const string& right) {
  if (left.empty() || right.empty()) return true;
  if (left == right) return true;
  if (left.size() < right.size())
    return right.compare(0, left.size(), left) == 0 &&
           right[left.size()] == '.';
  return left.compare(0, right.size(), right) == 0 &&
         left[right.size()] == '.';
}

void BorrowPathSet::add(const string& value) {
  // An empty primary path already covers every field of the owner.
  if (path.empty()) return;
  if (value.empty()) {
    path.clear();
    alternatives.clear();
    return;
  }
  if (value == path) return;
  for (const string& alternative : alternatives)
    if (alternative == value) return;
  alternatives.push_back(value);
}

void BorrowPathSet::merge(const BorrowPathSet& other) {
  if (other.path.empty()) {
    path.clear();
    alternatives.clear();
    return;
  }
  add(other.path);
  for (const string& alternative : other.alternatives) add(alternative);
}

bool BorrowPathSet::overlaps(const string& requested) const {
  if (borrow_paths_overlap(path, requested)) return true;
  for (const string& alternative : alternatives)
    if (borrow_paths_overlap(alternative, requested)) return true;
  return false;
}

bool BorrowPathSet::overlaps(const BorrowPathSet& requested) const {
  if (overlaps(requested.path)) return true;
  for (const string& alternative : requested.alternatives)
    if (overlaps(alternative)) return true;
  return false;
}

bool BorrowPathSet::overlaps_field(const string& requested) const {
  if (!path.empty() && borrow_paths_overlap(path, requested)) return true;
  for (const string& alternative : alternatives)
    if (!alternative.empty() && borrow_paths_overlap(alternative, requested))
      return true;
  return false;
}

bool BorrowPathSet::has_field_projection() const {
  if (!path.empty()) return true;
  for (const string& alternative : alternatives)
    if (!alternative.empty()) return true;
  return false;
}

bool SymbolTable::declare(Symbol symbol) {
  if (scopes_.empty()) scopes_.emplace_back();
  auto& scope = scopes_.back();
  const string name = symbol.name;
  symbol.scope_depth = scopes_.size();
  auto [iterator, inserted] = scope.emplace(name, move(symbol));
  (void)iterator;
  return inserted;
}

const Symbol* SymbolTable::declare_in_base_scope(Symbol symbol) {
  if (scopes_.empty()) scopes_.emplace_back();
  auto& scope = scopes_.front();
  const string name = symbol.name;
  symbol.scope_depth = 1;
  auto [iterator, inserted] = scope.emplace(name, move(symbol));
  (void)inserted;
  return &iterator->second;
}

void SymbolTable::set_capture_free_c_symbol(const string& name, string symbol) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.capture_free_c_symbol = move(symbol);
      return;
    }
  }
}

const Symbol* SymbolTable::lookup(const string& name) const {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    const auto found = scope->find(name);
    if (found != scope->end()) return &found->second;
  }
  return nullptr;
}

Symbol* SymbolTable::lookup_mut(const string& name) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) return &found->second;
  }
  return nullptr;
}

bool SymbolTable::has_readonly_working_for(const string& source_name) const {
  for (const auto& scope : scopes_)
    for (const auto& entry : scope) {
      const Symbol& symbol = entry.second;
      if (symbol.tracked_working && symbol.readonly_source_name == source_name)
        return true;
    }
  return false;
}

string SymbolTable::find_seal_alias(const Symbol& target) const {
  for (const auto& scope : scopes_) {
    for (const auto& entry : scope) {
      const Symbol& symbol = entry.second;
      if (&symbol == &target || symbol.moved) continue;
      bool same_allocation = target.allocation_id != 0 &&
                             symbol.allocation_id == target.allocation_id;
      for (const BorrowTarget& borrow : symbol.borrow_targets) {
        if (target.allocation_id != 0 &&
            borrow.allocation_id == target.allocation_id)
          same_allocation = true;
      }
      for (const BorrowTarget& borrow : symbol.field_borrows) {
        if (target.allocation_id != 0 &&
            borrow.allocation_id == target.allocation_id)
          same_allocation = true;
        if (borrow.owner == target.name)
          return "binding '" + symbol.name +
                 "' holds a borrowed field of it; release that borrow first";
      }
      if (same_allocation)
        return "binding '" + symbol.name +
               "' still shares its storage (pointer or borrow alias); end that alias before sealing";
      if (symbol.borrowed && symbol.borrow_owner == target.name)
        return "binding '" + symbol.name +
               "' is a live borrow of it; end that borrow before sealing";
      if (symbol.tracked_working && symbol.readonly_source_name == target.name)
        return "working value '" + symbol.name +
               "' tracks it; detach or scope the working value before sealing";
      if (symbol.borrowed && symbol.name != target.name &&
          symbol.type.is_readonly_reference() &&
          symbol.borrow_owner == target.name)
        return "readonly reference '" + symbol.name +
               "' borrows it; end that reference before sealing";
    }
  }
  return {};
}

void SymbolTable::mark_allocation_moved(uint64_t allocation_id) {
  if (allocation_id == 0) return;
  for (auto& scope : scopes_)
    for (auto& entry : scope) {
      Symbol& symbol = entry.second;
      bool matches = symbol.allocation_id == allocation_id;
      for (const auto& target : symbol.borrow_targets)
        matches = matches || target.allocation_id == allocation_id;
      if (matches) symbol.moved = true;
    }
}

void SymbolTable::mark_allocation_released(uint64_t allocation_id) {
  if (allocation_id == 0) return;
  for (auto& scope : scopes_)
    for (auto& entry : scope) {
      Symbol& symbol = entry.second;
      bool matches = symbol.allocation_id == allocation_id;
      for (const auto& target : symbol.borrow_targets)
        matches = matches || target.allocation_id == allocation_id;
      if (matches) {
        symbol.moved = true;
        symbol.released = true;
      }
    }
}

bool SymbolTable::allocation_is_released(uint64_t allocation_id) const {
  if (allocation_id == 0) return false;
  for (const auto& scope : scopes_)
    for (const auto& entry : scope) {
      const Symbol& symbol = entry.second;
      bool matches = symbol.allocation_id == allocation_id;
      for (const auto& target : symbol.borrow_targets)
        matches = matches || target.allocation_id == allocation_id;
      if (matches && symbol.released) return true;
    }
  return false;
}

bool SymbolTable::has_live_arena_values(int arena_id) const {
  if (arena_id == 0) return false;
  for (const auto& scope : scopes_)
    for (const auto& entry : scope) {
      const Symbol& symbol = entry.second;
      if (symbol.arena_id != arena_id || symbol.moved) continue;
      if (symbol.arena_bound || symbol.borrowed) return true;
    }
  return false;
}

void SymbolTable::invalidate_arena(int arena_id) {
  if (arena_id == 0) return;
  for (auto& scope : scopes_)
    for (auto& entry : scope) {
      Symbol& symbol = entry.second;
      if (symbol.arena_id == arena_id &&
          (symbol.arena_bound || symbol.borrowed))
        symbol.moved = true;
    }
}

void SymbolTable::mark_name_moved(const string& name) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.moved = true;
      return;
    }
  }
}

uint64_t SymbolTable::ensure_allocation_id(const string& name,
                                           uint64_t allocation_id) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      if (found->second.allocation_id == 0)
        found->second.allocation_id = allocation_id;
      return found->second.allocation_id;
    }
  }
  return 0;
}

bool SymbolTable::allocation_is_moved(uint64_t allocation_id) const {
  if (allocation_id == 0) return false;
  bool found_allocation = false;
  bool found_live_allocation = false;
  for (const auto& scope : scopes_)
    for (const auto& entry : scope) {
      const Symbol& symbol = entry.second;
      bool matches = symbol.allocation_id == allocation_id;
      for (const auto& target : symbol.borrow_targets)
        matches = matches || target.allocation_id == allocation_id;
      if (matches) {
        found_allocation = true;
        if (!symbol.moved) found_live_allocation = true;
      }
    }
  return found_allocation && !found_live_allocation;
}

bool SymbolTable::has_live_borrow(uint64_t allocation_id) const {
  if (allocation_id == 0) return false;
  for (const auto& scope : scopes_)
    for (const auto& entry : scope) {
      const Symbol& symbol = entry.second;
      if (symbol.moved) continue;
      for (const auto& target : symbol.field_borrows)
        if (target.allocation_id == allocation_id) return true;
      if (!symbol.borrowed) continue;
      if (symbol.allocation_id == allocation_id) return true;
      for (const auto& target : symbol.borrow_targets)
        if (target.allocation_id == allocation_id) return true;
    }
  return false;
}

bool SymbolTable::has_live_field_borrow(uint64_t allocation_id,
                                         const string& path) const {
  if (allocation_id == 0) return false;
  for (const auto& scope : scopes_)
    for (const auto& entry : scope) {
      const Symbol& symbol = entry.second;
      if (symbol.moved) continue;
      for (const auto& target : symbol.field_borrows)
        if (target.allocation_id == allocation_id &&
            target.paths.has_field_projection() &&
            target.paths.overlaps_field(path))
          return true;
      if (!symbol.borrowed) continue;
      if (symbol.allocation_id == allocation_id &&
          symbol.borrow_paths.has_field_projection() &&
          symbol.borrow_paths.overlaps_field(path))
        return true;
      for (const auto& target : symbol.borrow_targets)
        if (target.allocation_id == allocation_id &&
            target.paths.has_field_projection() &&
            target.paths.overlaps_field(path))
          return true;
    }
  return false;
}

const Symbol* SymbolTable::find_conflicting_borrow(
    uint64_t allocation_id, bool requested_mutable,
    const BorrowPathSet& requested_paths, const string& except_name) const {
  if (allocation_id == 0) return nullptr;
  for (const auto& scope : scopes_)
    for (const auto& entry : scope) {
      const Symbol& symbol = entry.second;
      if (symbol.name == except_name || symbol.moved)
        continue;
      for (const auto& target : symbol.field_borrows)
        if (target.allocation_id == allocation_id &&
            target.paths.overlaps(requested_paths) &&
            (requested_mutable || target.mutable_borrow))
          return &symbol;
      if (!symbol.borrowed) continue;
      if (symbol.allocation_id == allocation_id &&
          symbol.borrow_paths.overlaps(requested_paths) &&
          (requested_mutable || symbol.mutable_borrow))
        return &symbol;
      for (const auto& target : symbol.borrow_targets)
        if (target.allocation_id == allocation_id &&
            target.paths.overlaps(requested_paths) &&
            (requested_mutable || target.mutable_borrow))
          return &symbol;
    }
  return nullptr;
}

void SymbolTable::rebind_pointer(const string& name, uint64_t allocation_id) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.allocation_id = allocation_id;
      found->second.moved = false;
      return;
    }
  }
}

void SymbolTable::set_cleanup_callee(const string& name, string callee) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.cleanup_callee = std::move(callee);
      return;
    }
  }
}

void SymbolTable::set_definitely_null(const string& name, bool definitely_null) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.definitely_null = definitely_null;
      return;
    }
  }
}

void SymbolTable::set_field_borrows(const string& name,
                                    vector<BorrowTarget> field_borrows) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.field_borrows = std::move(field_borrows);
      return;
    }
  }
}

bool SymbolTable::refine_conditional_borrow(const string& name) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found == scope->end()) continue;
    Symbol& symbol = found->second;
    if (!symbol.borrow_conditional || !symbol.borrow_conditional_absent_null)
      return false;
    symbol.borrow_conditional = false;
    symbol.borrow_conditional_absent_null = false;
    symbol.definitely_null = false;
    return true;
  }
  return false;
}

void SymbolTable::set_pointee_immutable(const string& name,
                                        bool pointee_immutable) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.pointee_immutable = pointee_immutable;
      return;
    }
  }
}

void SymbolTable::set_pointer_ownership(const string& name,
                                        bool owns_allocation, bool borrowed,
                                        bool mutable_borrow,
                                        bool shared_allocation,
                                        std::string cleanup_callee,
                                        std::string borrow_owner,
                                        BorrowPathSet borrow_paths,
                                        bool explicit_borrow,
                                        bool manual_allocation) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.owns_allocation = owns_allocation;
      found->second.borrowed = borrowed;
      found->second.mutable_borrow = mutable_borrow;
      found->second.borrow_conditional = false;
      found->second.borrow_conditional_absent_null = false;
      found->second.definitely_null = false;
      found->second.borrow_targets.clear();
      found->second.shared_allocation = shared_allocation;
      found->second.manual_allocation = manual_allocation;
      found->second.stored_element_view = false;
      found->second.cleanup_callee = std::move(cleanup_callee);
      found->second.borrow_owner = std::move(borrow_owner);
      found->second.borrow_paths = std::move(borrow_paths);
      found->second.explicit_borrow = explicit_borrow;
      return;
    }
  }
}

void SymbolTable::set_borrowed_resource_domain(const string& name,
                                                std::string cleanup_callee) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.cleanup_callee = std::move(cleanup_callee);
      return;
    }
  }
}

bool SymbolTable::field_is_moved(const string& name, const string& path) const {
  const Symbol* symbol = lookup(name);
  if (!symbol) return false;
  if (symbol->moved_fields.find(path) != symbol->moved_fields.end()) return true;
  // Moving a whole nested field also invalidates all descendant projections.
  for (const string& moved : symbol->moved_fields)
    if (path.size() > moved.size() && path.compare(0, moved.size(), moved) == 0 &&
        path[moved.size()] == '.') return true;
  return false;
}

bool SymbolTable::field_is_released(const string& name,
                                         const string& path) const {
  const Symbol* symbol = lookup(name);
  if (!symbol) return false;
  if (symbol->released_fields.find(path) != symbol->released_fields.end())
    return true;
  for (const string& released : symbol->released_fields) {
    // Releasing a field invalidates its descendants, and using a containing
    // subaggregate after one of its fields was released must also be rejected.
    if (path.size() > released.size() &&
        path.compare(0, released.size(), released) == 0 &&
        path[released.size()] == '.')
      return true;
    if (released.size() > path.size() &&
        released.compare(0, path.size(), path) == 0 &&
        released[path.size()] == '.')
      return true;
  }
  return false;
}

void SymbolTable::mark_field_released(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.released_fields.insert(path);
      return;
    }
  }
}

bool SymbolTable::field_is_definitely_moved(const string& name,
                                            const string& path) const {
  const Symbol* symbol = lookup(name);
  return symbol && symbol->definitely_moved_fields.find(path) !=
                       symbol->definitely_moved_fields.end();
}

bool SymbolTable::field_has_moved_descendant(const string& name,
                                             const string& path) const {
  const Symbol* symbol = lookup(name);
  if (!symbol) return false;
  for (const string& moved : symbol->moved_fields)
    if (moved.size() > path.size() && moved.compare(0, path.size(), path) == 0 &&
        moved[path.size()] == '.') return true;
  return false;
}

void SymbolTable::mark_field_moved(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.moved_fields.insert(path);
      found->second.definitely_moved_fields.insert(path);
      return;
    }
  }
}

void SymbolTable::clear_field_moved(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      auto erase_subtree = [&](std::unordered_set<std::string>& fields) {
        for (auto it = fields.begin(); it != fields.end();) {
          if (it->size() > path.size() &&
              it->compare(0, path.size(), path) == 0 &&
              (*it)[path.size()] == '.')
            it = fields.erase(it);
          else
            ++it;
        }
        fields.erase(path);
      };
      erase_subtree(found->second.moved_fields);
      erase_subtree(found->second.definitely_moved_fields);
      erase_subtree(found->second.released_fields);
      return;
    }
  }
}

void SymbolTable::mark_field_uninitialized(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.uninitialized_fields.insert(path);
      return;
    }
  }
}

bool SymbolTable::field_is_uninitialized(const string& name, const string& path) const {
  const Symbol* symbol = lookup(name);
  if (!symbol) return false;
  if (symbol->initialized_fields.find(path) != symbol->initialized_fields.end())
    return false;
  if (symbol->uninitialized_fields.find(path) != symbol->uninitialized_fields.end())
    return true;
  for (const string& pending : symbol->uninitialized_fields)
    if (path.size() > pending.size() &&
        path.compare(0, pending.size(), pending) == 0 &&
        path[pending.size()] == '.') return true;
  return false;
}

void SymbolTable::clear_field_uninitialized(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found == scope->end()) continue;
    auto& fields = found->second.uninitialized_fields;
    for (auto it = fields.begin(); it != fields.end();) {
      if (it->size() > path.size() && it->compare(0, path.size(), path) == 0 &&
          (*it)[path.size()] == '.')
        it = fields.erase(it);
      else
        ++it;
    }
    fields.erase(path);
    found->second.initialized_fields.insert(path);
    return;
  }
}

void SymbolTable::mark_partially_initialized(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.partially_initialized_fields.insert(path);
      return;
    }
  }
}

bool SymbolTable::is_partially_initialized(const string& name, const string& path) const {
  const Symbol* symbol = lookup(name);
  return symbol &&
         symbol->partially_initialized_fields.find(path) !=
             symbol->partially_initialized_fields.end();
}

void SymbolTable::clear_partially_initialized(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found == scope->end()) continue;
    auto& fields = found->second.partially_initialized_fields;
    for (auto it = fields.begin(); it != fields.end();) {
      if (it->size() >= path.size() && it->compare(0, path.size(), path) == 0)
        it = fields.erase(it);
      else
        ++it;
    }
    return;
  }
}

void SymbolTable::merge_conditional_ownership(const SymbolTable& then_state,
                                               const SymbolTable& else_state) {
  for (auto& scope : scopes_) {
    for (auto& entry : scope) {
      Symbol& destination = entry.second;
      const Symbol* then_symbol = then_state.lookup(destination.name);
      const Symbol* else_symbol = else_state.lookup(destination.name);
      if (!then_symbol || !else_symbol) continue;
      const bool one_sided_borrow =
          then_symbol->borrowed != else_symbol->borrowed;
      const bool both_borrowed =
          then_symbol->borrowed && else_symbol->borrowed;
      const bool branch_dependent_owners =
          both_borrowed && then_symbol->allocation_id != 0 &&
          else_symbol->allocation_id != 0 &&
          then_symbol->allocation_id != else_symbol->allocation_id;
      // The incoming state may still have an untracked allocation id (for
      // example a nullable pointer before either branch assigns a borrow). If
      // both branches agree, their shared id is the merged identity. A
      // one-sided borrow may pair a tracked id with the untracked/null id.
      if (then_symbol->allocation_id != else_symbol->allocation_id) {
        const Symbol& inactive =
            then_symbol->borrowed ? *else_symbol : *then_symbol;
        // A one-sided borrow may pair a tracked owner with an ordinary pointer
        // or null binding on the other path. The borrow path is still a real
        // possibility, so retain it; ownership of an inactive owner cannot be
        // merged away silently.
        // An untracked id on one path only means that path never took the
        // binding's address. It is not a different owner: a scalar that gained
        // an id inside a branch or loop body is still the same storage after
        // the merge. Distinct tracked owners remain unsafe.
        const bool untracked_id_pair =
            (then_symbol->allocation_id == 0 ||
             else_symbol->allocation_id == 0) &&
            !then_symbol->owns_allocation &&
            !then_symbol->shared_allocation && !then_symbol->borrowed &&
            !else_symbol->owns_allocation &&
            !else_symbol->shared_allocation && !else_symbol->borrowed;
        if (!(branch_dependent_owners || untracked_id_pair ||
              (one_sided_borrow && !inactive.borrowed &&
               !inactive.owns_allocation && !inactive.shared_allocation))) {
          // Distinct owners cannot be represented safely after this merge.
          destination.moved = true;
          continue;
        }
      }
      // Keep the active borrow's owner identity when only one branch borrows.
      // A null/ordinary pointer assignment can allocate a fresh id on the
      // inactive branch; preferring that id would hide the still-possible
      // borrow from conflict checks after the merge.
      destination.allocation_id = one_sided_borrow
          ? (then_symbol->borrowed ? then_symbol->allocation_id
                                   : else_symbol->allocation_id)
          : (then_symbol->allocation_id != 0
                 ? then_symbol->allocation_id : else_symbol->allocation_id);
      destination.definitely_null = then_symbol->definitely_null &&
                                    else_symbol->definitely_null;
      destination.moved = then_symbol->moved || else_symbol->moved;
      destination.readonly_detached = then_symbol->readonly_detached ||
                                      else_symbol->readonly_detached;
      destination.readonly_address_taken =
          then_symbol->readonly_address_taken ||
          else_symbol->readonly_address_taken;
      destination.sealed = then_symbol->sealed || else_symbol->sealed;
      destination.definitely_sealed = then_symbol->definitely_sealed &&
                                      else_symbol->definitely_sealed;
      destination.owns_allocation = then_symbol->owns_allocation &&
                                    else_symbol->owns_allocation;
      destination.manual_allocation = then_symbol->manual_allocation &&
                                      else_symbol->manual_allocation;
      destination.borrowed = then_symbol->borrowed || else_symbol->borrowed;
      destination.mutable_borrow = then_symbol->mutable_borrow ||
                                   else_symbol->mutable_borrow;
      destination.explicit_borrow = then_symbol->explicit_borrow ||
                                    else_symbol->explicit_borrow;
      destination.borrow_targets.clear();
      if (both_borrowed) {
        // Both paths are real possibilities after the merge. Conflict checks
        // test every owner/path pair, so disjoint fields stay usable while any
        // overlap is rejected without falling back to one arbitrary owner.
        destination.borrow_owner = then_symbol->borrow_owner;
        destination.borrow_paths = then_symbol->borrow_paths;
        const auto add_target = [&](uint64_t allocation_id,
                                    const std::string& owner,
                                    const BorrowPathSet& paths,
                                    bool mutable_borrow) {
          if (allocation_id == 0) return;
          if (allocation_id == destination.allocation_id) {
            destination.borrow_paths.merge(paths);
            destination.mutable_borrow =
                destination.mutable_borrow || mutable_borrow;
            return;
          }
          for (auto& target : destination.borrow_targets) {
            if (target.allocation_id != allocation_id) continue;
            target.paths.merge(paths);
            target.mutable_borrow = target.mutable_borrow || mutable_borrow;
            return;
          }
          destination.borrow_targets.push_back(
              BorrowTarget{allocation_id, owner, paths, mutable_borrow});
        };
        const auto add_symbol = [&](const Symbol& symbol) {
          add_target(symbol.allocation_id, symbol.borrow_owner,
                     symbol.borrow_paths, symbol.mutable_borrow);
          for (const auto& target : symbol.borrow_targets)
            add_target(target.allocation_id, target.owner, target.paths,
                       target.mutable_borrow);
        };
        add_symbol(*then_symbol);
        add_symbol(*else_symbol);
        destination.borrow_conditional = then_symbol->borrow_conditional ||
                                         else_symbol->borrow_conditional;
        // A definite branch has no absent path; for conditional branches the
        // absent path is null only when every possible absence is null.
        const bool then_absence_null = !then_symbol->borrow_conditional ||
                                       then_symbol->borrow_conditional_absent_null;
        const bool else_absence_null = !else_symbol->borrow_conditional ||
                                       else_symbol->borrow_conditional_absent_null;
        destination.borrow_conditional_absent_null =
            then_absence_null && else_absence_null;
      } else if (one_sided_borrow) {
        // The borrow may be live after the merge, but only on one path. Keep
        // its owner and field projection so overlapping accesses are rejected;
        // using the binding as a definite borrow is rejected at the use site.
        const Symbol& active = then_symbol->borrowed ? *then_symbol
                                                      : *else_symbol;
        const Symbol& absent = then_symbol->borrowed ? *else_symbol
                                                      : *then_symbol;
        destination.borrow_owner = active.borrow_owner;
        destination.borrow_paths = active.borrow_paths;
        destination.borrow_targets = active.borrow_targets;
        destination.borrow_conditional = true;
        destination.borrow_conditional_absent_null = absent.definitely_null;
      } else {
        destination.borrow_owner.clear();
        destination.borrow_paths.set({});
        destination.borrow_targets.clear();
        destination.borrow_conditional = false;
        destination.borrow_conditional_absent_null = false;
      }
      destination.field_borrows.clear();
      const auto add_field_borrows = [&](const Symbol& source) {
        for (const BorrowTarget& target : source.field_borrows) {
          const auto duplicate = std::find_if(
              destination.field_borrows.begin(), destination.field_borrows.end(),
              [&](const BorrowTarget& existing) {
                return existing.allocation_id == target.allocation_id &&
                       existing.owner == target.owner &&
                       existing.paths.path == target.paths.path &&
                       existing.paths.alternatives == target.paths.alternatives;
              });
          if (duplicate == destination.field_borrows.end())
            destination.field_borrows.push_back(target);
        }
      };
      add_field_borrows(*then_symbol);
      add_field_borrows(*else_symbol);
      destination.shared_allocation = then_symbol->shared_allocation ||
                                      else_symbol->shared_allocation;
      // Initialization state is path-sensitive. A field that is still
      // uninitialized on either path must remain unavailable after the merge;
      // otherwise a branch-local allocation could be overwritten wholesale and
      // leaked. A field is initialized only when both paths initialized it.
      destination.uninitialized_fields = then_symbol->uninitialized_fields;
      destination.uninitialized_fields.insert(
          else_symbol->uninitialized_fields.begin(),
          else_symbol->uninitialized_fields.end());
      destination.partially_initialized_fields =
          then_symbol->partially_initialized_fields;
      destination.partially_initialized_fields.insert(
          else_symbol->partially_initialized_fields.begin(),
          else_symbol->partially_initialized_fields.end());
      destination.initialized_fields.clear();
      for (const string& path : then_symbol->initialized_fields)
        if (else_symbol->initialized_fields.find(path) !=
            else_symbol->initialized_fields.end())
          destination.initialized_fields.insert(path);
      destination.moved_fields = then_symbol->moved_fields;
      destination.moved_fields.insert(else_symbol->moved_fields.begin(),
                                      else_symbol->moved_fields.end());
      destination.definitely_moved_fields.clear();
      for (const string& path : then_symbol->definitely_moved_fields)
        if (else_symbol->definitely_moved_fields.find(path) !=
            else_symbol->definitely_moved_fields.end())
          destination.definitely_moved_fields.insert(path);
      destination.released_fields = then_symbol->released_fields;
      destination.released_fields.insert(else_symbol->released_fields.begin(),
                                         else_symbol->released_fields.end());
    }
  }
}

std::vector<std::string> SymbolTable::owners_moved_since(
    const SymbolTable& previous) const {
  std::vector<std::string> moved_owners;
  for (const auto& scope : previous.scopes_) {
    for (const auto& entry : scope) {
      const Symbol& before = entry.second;
      if (!before.owns_allocation || before.moved) continue;
      const Symbol* after = lookup(before.name);
      if (after && after->allocation_id == before.allocation_id && after->moved)
        moved_owners.push_back(before.name);
    }
  }
  return moved_owners;
}

}  // namespace nirq
