#include "nirqoba/TIR/LifetimeAnalysis.h"

#include <algorithm>
#include <map>
#include <utility>
#include <vector>

namespace nirq {

namespace tir {

namespace {

// Value-numbered union-find over pointer identities. Two values share a set when
// one is the other relocated: a binding slot receives the pointer, a load reads
// it back, a move renames it, a type cast preserves it, and an element index
// offsets it without changing which allocation it addresses.
class ValueSets {
 public:
  void add(int id) {
    if (parent_.find(id) == parent_.end()) parent_.emplace(id, id);
  }

  bool contains(int id) const { return parent_.find(id) != parent_.end(); }

  int find(int id) {
    const auto entry = parent_.find(id);
    if (entry == parent_.end()) return -1;
    if (entry->second == id) return id;
    const int root = find(entry->second);
    entry->second = root;
    return root;
  }

  // Joins two values, admitting either one the numbering has not seen yet. A
  // value only enters the numbering through a relation to a known value, so
  // "absent" means "first seen here", not "unrelated": a move, a load or an
  // element index introduces a new value number that names the same storage.
  //
  // Keeps the smaller value number as the root so the answer does not depend on
  // the order operations happen to be visited in.
  bool unite(int left, int right) {
    const bool has_left = contains(left) || left < 0;
    const bool has_right = contains(right) || right < 0;
    if (!has_left && !has_right) return false;
    bool added = false;
    if (!contains(left)) { add(left); added = true; }
    if (!contains(right)) { add(right); added = true; }
    int first = find(left);
    int second = find(right);
    if (first < 0 || second < 0 || first == second) return added;
    if (first > second) std::swap(first, second);
    parent_[second] = first;
    return true;
  }

 private:
  std::unordered_map<int, int> parent_;
};

// The address of a stack slot, as opposed to the value stored in one.
std::unordered_set<int> collect_slot_addresses(const Function& function) {
  std::unordered_set<int> slots;
  for (const Op& op : function.operations())
    if ((op.kind == OpKind::Alloca || op.kind == OpKind::ArrayAlloca) &&
        op.result.is_valid())
      slots.insert(op.result.id);
  return slots;
}

// Where one allocation's storage goes while the body is scanned.
struct FamilyState {
  EscapeReason reason = EscapeReason::None;
  bool manually_released = false;
  bool used_locally = false;
  // Families stored inside this one, and the families that contain it.
  std::unordered_set<int> contained;
  std::unordered_set<int> containers;
};

void record_escape(FamilyState& state, EscapeReason reason) {
  if (state.reason == EscapeReason::None) {
    state.reason = reason;
    return;
  }
  // The reasons are recorded over the operation stream, not once per control
  // path, so a site that returns its storage on one path and publishes it on
  // another records both. Only the return path is one the caller can reclaim;
  // the published copy outlives any arena the caller would release, so any other
  // reason wins over `Returned`.
  if (state.reason == EscapeReason::Returned &&
      reason != EscapeReason::Returned)
    state.reason = reason;
}

}  // namespace

std::string_view lifetime_name(AllocationLifetime lifetime) {
  switch (lifetime) {
    case AllocationLifetime::Bounded: return "bounded";
    case AllocationLifetime::Escaping: return "escaping";
  }
  return "escaping";
}

std::string_view escape_reason_name(EscapeReason reason) {
  switch (reason) {
    case EscapeReason::None: return "none";
    case EscapeReason::Returned: return "returned";
    case EscapeReason::PassedToCallee: return "passed-to-callee";
    case EscapeReason::StoredOutsideActivation: return "stored-outside-activation";
    case EscapeReason::ContainedInEscapingObject: return "contained-in-escaping-object";
    case EscapeReason::CyclicGraph: return "cyclic-graph";
  }
  return "none";
}

bool is_allocation_site(const Op& op) {
  return op.kind == OpKind::Call && op.result.is_valid() &&
         (op.callee == "memory.allocate" ||
          op.callee == "memory.manual_allocate" ||
          op.callee == "closure.alloc_env" ||
          op.callee == "closure.alloc_cell" ||
          op.callee == "interface.box");
}

// The rule lives with the type so every stage that has to ask - the call-site
// classifier, the allocation classifier and Sema's explicit-allocation check -
// answers it the same way.
bool is_arena_eligible_payload(const Type& type) {
  return arena_eligible_payload(type);
}

// The narrowest loop that encloses a site and everything the site's storage is
// read at. A region scoped to it is created on the loop's entry edge and
// destroyed on its exits, so the storage is reclaimed once per loop instead of
// once per activation.
struct LoopScope {
  bool scoped = false;
  // Positions in the operation stream: the loop's header label and the back edge
  // that closes it.
  std::size_t begin = 0;
  std::size_t end = 0;
  // The header's label id. Positions change when the stream is rewritten; the
  // label names the same loop in every rewrite.
  int header_label = -1;
};

// The loops of one function as spans of its operation stream, plus every position
// a value is read at. Both answers are about the frame the code lives in, not
// about one allocation, so the allocation classifier and the call-site classifier
// ask the same object and cannot disagree about where a loop starts or ends.
class LoopNesting {
 public:
  static LoopNesting analyze(const Function& function) {
    LoopNesting nesting;
    std::unordered_map<int, std::size_t> label_index;
    for (std::size_t index = 0; index < function.operations().size(); ++index) {
      const Op& op = function.operations()[index];
      if (op.kind == OpKind::Label) label_index.emplace(op.label_id, index);
    }
    // A branch that reaches backwards closes a loop: the span runs from the
    // header it targets to the branch itself.
    for (std::size_t index = 0; index < function.operations().size(); ++index) {
      const Op& op = function.operations()[index];
      if (op.kind != OpKind::Branch && op.kind != OpKind::BranchCond) continue;
      for (int target : {op.label_id, op.true_label, op.false_label}) {
        const auto found = label_index.find(target);
        if (found == label_index.end() || found->second >= index) continue;
        nesting.spans_.emplace_back(found->second, index);
        nesting.span_headers_.push_back(target);
      }
    }
    for (const auto& span : nesting.spans_)
      nesting.enterable_.push_back(enterable(function, label_index, span));
    // Every position a value is read at. A region may only be scoped to a loop
    // when the storage never leaves it, so containment is checked against the
    // uses of the whole family rather than against where the site happens to sit.
    for (std::size_t index = 0; index < function.operations().size(); ++index) {
      const Op& op = function.operations()[index];
      auto note = [&](const Value& value) {
        if (value.is_valid()) nesting.uses_[value.id].push_back(index);
      };
      note(op.operand);
      note(op.lhs);
      note(op.rhs);
      for (const Value& argument : op.arguments) note(argument);
      for (const Value& element : op.aggregate_elements) note(element);
    }
    return nesting;
  }

  // True when a back edge encloses this position: the site runs once per
  // iteration rather than once per activation.
  bool under_back_edge(std::size_t index) const {
    for (const auto& span : spans_)
      if (index >= span.first && index <= span.second) return true;
    return false;
  }

  // The narrowest loop whose span contains `position` and every use of the
  // storage named by `aliases`, or an unscoped answer when no loop does. A wider
  // loop would hold the storage past its last use, and a loop the create cannot
  // enter from exactly one edge cannot host a region at all.
  LoopScope scope_of(std::size_t position,
                     const std::unordered_set<int>& aliases) const {
    LoopScope scope;
    std::size_t width = 0;
    for (std::size_t index = 0; index < spans_.size(); ++index) {
      const auto& span = spans_[index];
      if (position < span.first || position > span.second) continue;
      if (!enterable_[index]) continue;
      const std::size_t candidate = span.second - span.first;
      if (scope.scoped && candidate >= width) continue;
      bool contained = true;
      for (int alias : aliases) {
        const auto uses = uses_.find(alias);
        if (uses == uses_.end()) continue;
        for (std::size_t use : uses->second) {
          if (use >= span.first && use <= span.second) continue;
          contained = false;
          break;
        }
        if (!contained) break;
      }
      if (!contained) continue;
      scope.scoped = true;
      scope.begin = span.first;
      scope.end = span.second;
      scope.header_label = span_headers_[index];
      width = candidate;
    }
    return scope;
  }

 private:
  // Where a loop-scoped region's create can run: on the edge into the header,
  // which is the fall-through from the operation before it. The header therefore
  // needs exactly one way in from outside the loop, and the operation before it
  // must leave its block open for the create.
  static bool enterable(
      const Function& function,
      const std::unordered_map<int, std::size_t>& label_index,
      const std::pair<std::size_t, std::size_t>& span) {
    if (span.first == 0 || span.first >= function.operations().size())
      return false;
    // The edge into the header is the operation before it: either a branch the
    // front end wrote explicitly (that target must be this header) or the
    // fall-through that leaves its block open for the create.
    const Op& before = function.operations()[span.first - 1];
    if (before.kind == OpKind::Branch) {
      const auto target = label_index.find(before.label_id);
      if (target == label_index.end() || target->second != span.first)
        return false;
    } else if (before.kind == OpKind::BranchCond ||
               before.kind == OpKind::Return ||
               before.kind == OpKind::Unreachable) {
      return false;
    }
    for (std::size_t index = 0; index < function.operations().size(); ++index) {
      if (index >= span.first && index <= span.second) continue;
      // The sanctioned entry edge is the create's home, not a second way in.
      if (index + 1 == span.first) continue;
      const Op& op = function.operations()[index];
      if (op.kind != OpKind::Branch && op.kind != OpKind::BranchCond) continue;
      for (int target : {op.label_id, op.true_label, op.false_label}) {
        const auto found = label_index.find(target);
        if (found != label_index.end() && found->second == span.first)
          return false;
      }
    }
    return true;
  }

  std::vector<std::pair<std::size_t, std::size_t>> spans_;
  // The header label of each span, in the same order.
  std::vector<int> span_headers_;
  std::vector<bool> enterable_;
  std::unordered_map<int, std::vector<std::size_t>> uses_;
};

LifetimeAnalysis LifetimeAnalysis::analyze(const Function& function,
                                          const StructFieldTable* struct_types) {
  LifetimeAnalysis analysis;

  const std::unordered_set<int> slot_addresses = collect_slot_addresses(function);
  ValueSets sets;
  std::vector<int> allocation_results;
  std::unordered_set<int> closure_values;
  for (const Op& op : function.operations()) {
    if (!is_allocation_site(op)) continue;
    allocation_results.push_back(op.result.id);
    sets.add(op.result.id);
    if (op.callee == "closure.alloc_env" ||
        op.callee == "closure.alloc_cell" ||
        op.callee == "interface.box")
      closure_values.insert(op.result.id);
  }
  if (allocation_results.empty()) return analysis;

  // Identity propagation. The body is a flat operation stream over slots, so the
  // four relations below are enough to follow one allocation: a store binds its
  // slot to the stored pointer, a load reads a binding back, a move renames, a
  // cast reinterprets, and an element index offsets into the same object.
  // Stores can bind a slot after a load of it was already seen, so the relations
  // are closed to a fixpoint rather than resolved in one pass.
  auto propagate_closure_tag = [&](int a, int b) {
    if (closure_values.count(a) != 0 || closure_values.count(b) != 0) {
      bool added = false;
      added |= closure_values.insert(a).second;
      added |= closure_values.insert(b).second;
      return added;
    }
    return false;
  };
  // Directed field-storage map so reading a field back (`(*parent).next`) joins
  // the stored child's family without merging `parent` and `child` into one
  // family (which would falsely classify acyclic `parent->child = child` as a
  // cycle or hide `StoredOutsideActivation` on external destinations).
  std::unordered_map<int, std::pair<int, int>> gep_source;
  for (const Op& op : function.operations())
    if (op.kind == OpKind::GetElementPtr && op.result.is_valid() &&
        op.lhs.is_valid())
      gep_source.emplace(op.result.id, std::make_pair(op.lhs.id, op.field_index));
  auto field_slot = [&](int value) -> std::pair<int, int> {
    const auto found = gep_source.find(value);
    if (found == gep_source.end() || found->second.second < 0)
      return std::make_pair(-1, -1);
    int base = found->second.first;
    const auto inner = gep_source.find(base);
    if (inner != gep_source.end() && inner->second.second < 0)
      base = inner->second.first;
    if (!sets.contains(base)) return std::make_pair(-1, -1);
    return std::make_pair(sets.find(base), found->second.second);
  };
  auto object_base = [&](int value) -> int {
    int base = value;
    const auto found = gep_source.find(value);
    if (found != gep_source.end() && found->second.second < 0)
      base = found->second.first;
    return sets.contains(base) ? base : -1;
  };
  std::map<std::pair<int, int>, std::unordered_set<int>> field_storage;
  std::unordered_map<int, int> loaded_aggregate_source;
  auto record_field_store = [&](int container_root, int field_index,
                                int stored_id) {
    return field_storage[std::make_pair(container_root, field_index)]
        .insert(stored_id)
        .second;
  };
  auto unite_field_reads = [&](int container_root, int field_index,
                               int result_id) {
    bool updated = false;
    const auto stored =
        field_storage.find(std::make_pair(container_root, field_index));
    if (stored == field_storage.end()) return false;
    for (int stored_id : stored->second) {
      if (!sets.contains(stored_id)) continue;
      updated |= sets.unite(stored_id, result_id);
      updated |= propagate_closure_tag(stored_id, result_id);
    }
    return updated;
  };

  for (bool changed = true; changed;) {
    changed = false;
    for (const Op& op : function.operations()) {
      switch (op.kind) {
        case OpKind::GetElementPtr:
        case OpKind::Cast:
        case OpKind::Move:
        case OpKind::ClosureNew: {
          const int src = op.lhs.is_valid() ? op.lhs.id : op.operand.id;
          if (sets.contains(src) && op.result.is_valid()) {
            changed |= sets.unite(src, op.result.id);
            changed |= propagate_closure_tag(src, op.result.id);
          }
          break;
        }
        case OpKind::Load:
          // A load through a frame slot reads a name back. A load through a
          // field GEP (or whole aggregate + AggregateExtract) reads back the
          // stored child family without merging the container into it.
          if (sets.contains(op.lhs.id) && op.result.is_valid() &&
              slot_addresses.count(op.lhs.id) != 0) {
            changed |= sets.unite(op.lhs.id, op.result.id);
            changed |= propagate_closure_tag(op.lhs.id, op.result.id);
          } else if (op.result.is_valid()) {
            const auto slot = field_slot(op.lhs.id);
            if (slot.first >= 0) {
              changed |=
                  unite_field_reads(slot.first, slot.second, op.result.id);
            } else if (const int base = object_base(op.lhs.id); base >= 0) {
              if (op.result.type.is_struct() || op.result.type.is_tuple() ||
                  op.result.type.is_adt()) {
                // Keep the loaded aggregate value outside `sets` so extracting
                // fields from it does not falsely mark the container pointer as
                // escaping, while still resolving extracted pointer fields.
                auto [it, inserted] =
                    loaded_aggregate_source.emplace(op.result.id, base);
                if (inserted) changed = true;
              } else if (op.result.type.is_pointer()) {
                changed |=
                    unite_field_reads(sets.find(base), -1, op.result.id);
              }
            }
          }
          break;
        case OpKind::AggregateExtract:
        case OpKind::AdtProject: {
          if (!op.operand.is_valid() || !op.result.is_valid()) break;
          const auto src = loaded_aggregate_source.find(op.operand.id);
          if (src != loaded_aggregate_source.end() &&
              sets.contains(src->second)) {
            changed |= unite_field_reads(sets.find(src->second), op.field_index,
                                         op.result.id);
          }
          break;
        }
        case OpKind::Store:
          // A store of a pointer into a slot binds that name to the storage.
          // For closure environments storing captured cells or inner closures,
          // keep the two closure allocations in separate families so acyclic
          // containment propagates escape without misclassifying as a cycle.
          if (op.operand.is_valid() && sets.contains(op.operand.id)) {
            // A slot store names the pointer, so the slot joins the family. A
            // store through a pointer puts the pointer inside another object:
            // the two stay separate families and the containment edge records
            // the relation. Uniting them made the destination look like the same
            // storage, which hid `StoredOutsideActivation` for destinations this
            // frame does not own and turned an acyclic `parent->child = child`
            // into a false cycle.
            if (slot_addresses.count(op.lhs.id) != 0) {
              changed |= sets.unite(op.lhs.id, op.operand.id);
              changed |= propagate_closure_tag(op.lhs.id, op.operand.id);
            } else if (const auto slot = field_slot(op.lhs.id);
                       slot.first >= 0) {
              changed |=
                  record_field_store(slot.first, slot.second, op.operand.id);
            } else if (const int base = object_base(op.lhs.id); base >= 0) {
              changed |=
                  record_field_store(sets.find(base), -1, op.operand.id);
            }
          }
          break;
        default:
          break;
      }
    }
  }

  std::unordered_map<int, FamilyState> families;
  for (int id : allocation_results) sets.add(id);
  // Every value that shares storage with an allocation, grouped by root.
  std::unordered_map<int, std::unordered_set<int>> members;
  {
    // The union-find owns the value numbering, so walk the allocation's own
    // value space rather than asking it for its keys.
    for (std::size_t id = 0; id < function.value_count(); ++id) {
      const int value = static_cast<int>(id);
      if (!sets.contains(value)) continue;
      members[sets.find(value)].insert(value);
    }
  }

  auto root_of = [&](const Value& value) {
    if (!value.is_valid() || !sets.contains(value.id)) return -1;
    return sets.find(value.id);
  };
  auto state_for = [&](int root) -> FamilyState& { return families[root]; };
  // Storage is "used" when the body touches it through the pointer rather than
  // merely naming it: an element index, a load, or a write into it.
  auto note_use = [&](const Value& address) {
    if (slot_addresses.count(address.id) != 0) return;
    const int root = root_of(address);
    if (root < 0) return;
    state_for(root).used_locally = true;
  };

  for (const Op& op : function.operations()) {
    switch (op.kind) {
      case OpKind::Return: {
        const int root = root_of(op.operand);
        if (root >= 0) record_escape(state_for(root), EscapeReason::Returned);
        break;
      }
      case OpKind::Call: {
        // The allocation itself is the site being classified, not a use of one.
        if (is_allocation_site(op)) break;
        // A hand-written release is not a leak and not an escape: the storage is
        // reclaimed where the programmer said. It does rule the site out for
        // bulk release, because the arena owns storage its frame allocated.
        if (op.callee == "memory.deallocate") {
          for (const Value& argument : op.arguments) {
            const int root = root_of(argument);
            if (root >= 0) state_for(root).manually_released = true;
          }
          break;
        }
        for (const Value& argument : op.arguments) {
          const int root = root_of(argument);
          if (root >= 0)
            record_escape(state_for(root), EscapeReason::PassedToCallee);
        }
        break;
      }
      case OpKind::Store: {
        // Writing a value through one of the allocation's own element pointers
        // is the ordinary use of the storage. Writing the pointer into storage
        // the family does not own publishes it.
        //
        // A store into a frame slot is neither: the slot is a name for the
        // pointer, not memory inside the object, so it is already part of the
        // family and says nothing about where the storage goes.
        if (slot_addresses.count(op.lhs.id) != 0) break;
        note_use(op.lhs);
        const int destination = root_of(op.lhs);
        const int source = root_of(op.operand);
        if (destination >= 0) {
          if (source >= 0 && source != destination) {
            if (closure_values.count(destination) != 0 &&
                closure_values.count(source) == 0) {
              // An owned heap pointer moved into a closure environment is
              // released by the closure env's synthesized destructor via
              // `memory.deallocate`, so it must stay on the checked heap
              // rather than being absorbed into a frame arena/pool.
              record_escape(state_for(source), EscapeReason::PassedToCallee);
            } else {
              state_for(source).containers.insert(destination);
              state_for(destination).contained.insert(source);
            }
          } else if (source >= 0) {
            record_escape(state_for(destination), EscapeReason::CyclicGraph);
          }
          break;
        }
        if (source >= 0)
          record_escape(state_for(source), EscapeReason::StoredOutsideActivation);
        break;
      }
            case OpKind::GetElementPtr:
        // Indexing the storage is the ordinary way it is used.
        note_use(op.lhs);
        break;
      case OpKind::SoaColumnPtr:
      case OpKind::Move:
      case OpKind::Cast:
      case OpKind::Borrow:
      case OpKind::EndBorrow:
      case OpKind::Drop:
      // The walk names the storage but changes nothing about how long it lives:
      // what it destroys is the fields, at the address it was given.
      case OpKind::AggregateFieldDestroy:
      case OpKind::ConstantInt:
      case OpKind::ConstantNull:
      case OpKind::ConstantFloat:
      case OpKind::ConstantString:
      case OpKind::Alloca:
      case OpKind::ArrayAlloca:
      case OpKind::Label:
      case OpKind::Branch:
      case OpKind::BranchCond:
      case OpKind::Unreachable:
      case OpKind::Length:
      case OpKind::AdtTag:
        break;
      case OpKind::Load:
        // A load through the storage reads data out of it; a load of the slot
        // reads the pointer back and is not a use of the storage itself.
        note_use(op.lhs);
        break;
      case OpKind::ClosureNew:
      case OpKind::FunctionRef:
        break;
      case OpKind::CallIndirect: {
        // Calling a closure invokes its own body with its env_ptr; the env
        // stays inside this frame unless the call returns a function/pointer
        // that could retain a nested reference to it. Arguments passed to an
        // indirect callee conservatively escape.
        note_use(op.operand);
        if (op.result.is_valid() &&
            (op.result.type.is_function() || op.result.type.is_pointer())) {
          const int callee_root = root_of(op.operand);
          if (callee_root >= 0)
            record_escape(state_for(callee_root), EscapeReason::PassedToCallee);
        }
        for (const Value& argument : op.arguments) {
          const int root = root_of(argument);
          if (root >= 0)
            record_escape(state_for(root), EscapeReason::PassedToCallee);
        }
        break;
      }
      case OpKind::Binary: {
        // A comparison only reads its operands. `if (p != nullptr)` must not
        // publish the allocation, or every null check would defeat promotion.
        const bool comparison = op.binary_op == BinaryOp::Equal ||
                                op.binary_op == BinaryOp::NotEqual;
        if (comparison &&
            (op.lhs.type.is_pointer() || op.rhs.type.is_pointer()))
          break;
        for (const Value& value : {op.lhs, op.rhs})
          if (root_of(value) >= 0)
            record_escape(state_for(root_of(value)),
                          EscapeReason::StoredOutsideActivation);
        break;
      }
      case OpKind::Print:
      case OpKind::PrintString:
        // Printing reads a value; it never retains it. An address on stdout is
        // not a reference the collector or the caller can hold.
        break;
      default: {
        // Anything this analysis does not model conservatively publishes every
        // pointer it reads: a construct it does not understand must never be
        // able to produce a "bounded" answer.
        for (const Value& value :
             {op.operand, op.lhs, op.rhs, op.result})
          if (root_of(value) >= 0 && value.id != op.result.id)
            record_escape(state_for(root_of(value)),
                          EscapeReason::StoredOutsideActivation);
        for (const Value& argument : op.arguments)
          if (root_of(argument) >= 0)
            record_escape(state_for(root_of(argument)),
                          EscapeReason::StoredOutsideActivation);
        for (const Value& element : op.aggregate_elements)
          if (root_of(element) >= 0)
            record_escape(state_for(root_of(element)),
                          EscapeReason::StoredOutsideActivation);
        break;
      }
    }
  }

  // A self-referential object graph is a cycle. Arena storage would hold it
  // happily, but a cycle means the storage is in the program's object graph
  // rather than being a private scratch object, so it is treated as escaping.
  // Detect cycles before propagating containment so any non-cyclic child stored
  // inside a cyclic container also inherits escape.
  for (auto& entry : families) {
    std::unordered_set<int> visited;
    std::vector<int> pending(entry.second.contained.begin(),
                             entry.second.contained.end());
    bool cyclic = false;
    while (!pending.empty()) {
      const int current = pending.back();
      pending.pop_back();
      if (current == entry.first) {
        cyclic = true;
        break;
      }
      if (!visited.insert(current).second) continue;
      const auto found = families.find(current);
      if (found == families.end()) continue;
      for (int next : found->second.contained) pending.push_back(next);
    }
    if (cyclic) record_escape(entry.second, EscapeReason::CyclicGraph);
  }

  // Containment propagates: a pointer stored inside an object that escapes
  // leaves with it. The relation is monotone, so a fixed point over the edges is
  // both sound and enough.
  for (bool changed = true; changed;) {
    changed = false;
    for (auto& entry : families) {
      if (entry.second.reason != EscapeReason::None) continue;
      for (int container : entry.second.containers) {
        const auto found = families.find(container);
        if (found == families.end()) continue;
        if (found->second.reason == EscapeReason::None) continue;
        entry.second.reason = EscapeReason::ContainedInEscapingObject;
        changed = true;
        break;
      }
    }
  }

  // Repeated work. A site runs once per call unless a back edge encloses it, and
  // sites that allocate one layout can share a pool. Both facts come from the
  // operation stream, and the payload type plus its byte count name a layout.
  std::unordered_map<int, std::uint64_t> integer_constants;
  for (std::size_t index = 0; index < function.operations().size(); ++index) {
    const Op& op = function.operations()[index];
    if (op.kind == OpKind::ConstantInt && op.result.is_valid())
      integer_constants.emplace(op.result.id,
                                static_cast<std::uint64_t>(op.integer_value));
  }
  const LoopNesting nesting = LoopNesting::analyze(function);

  std::unordered_map<int, std::size_t> operation_index;
  std::unordered_map<std::string, std::size_t> layout_counts;
  for (std::size_t index = 0; index < function.operations().size(); ++index) {
    const Op& op = function.operations()[index];
    if (!is_allocation_site(op)) continue;
    operation_index.emplace(op.result.id, index);
    const auto bytes = op.arguments.empty()
                           ? integer_constants.end()
                           : integer_constants.find(op.arguments[0].id);
    std::string key = op.result.type.element_type().mangle();
    key += bytes == integer_constants.end()
               ? ":dynamic"
               : ":" + std::to_string(bytes->second);
    ++layout_counts[key];
  }

  for (int id : allocation_results) {
    const int root = sets.find(id);
    AllocationSite site;
    const auto found = families.find(root);
    if (found != families.end()) {
      site.reason = found->second.reason;
      site.manually_released = found->second.manually_released;
      site.used_locally = found->second.used_locally;
    }
    site.lifetime = site.reason == EscapeReason::None
                        ? AllocationLifetime::Bounded
                        : AllocationLifetime::Escaping;
    const auto shared = members.find(root);
    if (shared != members.end()) site.aliases = shared->second;
    site.aliases.insert(id);

    const Op* allocation = nullptr;
    const auto position = operation_index.find(id);
    if (position != operation_index.end()) {
      allocation = &function.operations()[position->second];
      site.in_loop = nesting.under_back_edge(position->second);
      // Loop scope: the narrowest loop whose span contains the site, every use
      // of its storage, and every use of any container holding it. A child
      // stored inside an outer-scope container must outlive that container
      // rather than being reset at the inner loop boundary.
      std::unordered_set<int> lifetime_uses = site.aliases;
      {
        std::unordered_set<int> visited_containers;
        std::vector<int> pending_containers;
        if (found != families.end())
          pending_containers.assign(found->second.containers.begin(),
                                    found->second.containers.end());
        while (!pending_containers.empty()) {
          const int container = pending_containers.back();
          pending_containers.pop_back();
          if (!visited_containers.insert(container).second) continue;
          const auto container_members = members.find(container);
          if (container_members != members.end())
            lifetime_uses.insert(container_members->second.begin(),
                                 container_members->second.end());
          const auto container_state = families.find(container);
          if (container_state != families.end())
            for (int outer : container_state->second.containers)
              pending_containers.push_back(outer);
        }
      }
      const LoopScope scope = nesting.scope_of(position->second, lifetime_uses);
      site.loop_scoped = scope.scoped;
      site.scope_begin = scope.begin;
      site.scope_end = scope.end;
      site.scope_header = scope.header_label;
    }
    if (allocation != nullptr) {
      site.layout_key = allocation->result.type.element_type().mangle();
      if (!allocation->arguments.empty()) {
        const auto bytes = integer_constants.find(allocation->arguments[0].id);
        if (bytes != integer_constants.end()) {
          site.constant_payload = true;
          site.payload_bytes = bytes->second;
          site.layout_key += ":" + std::to_string(bytes->second);
        } else {
          site.layout_key += ":dynamic";
        }
      }
      const auto count = layout_counts.find(site.layout_key);
      site.identical_sites = count == layout_counts.end() ? 1 : count->second;
    }
    // The pooling shape: storage that dies with its activation - the pool is
    // destroyed on the way out - is plain enough to hold, is actually used, has
    // a slot size the compiler knows, and is handed out repeatedly. Anything the
    // stack or the arena descends on first keeps that cheaper answer; this flag
    // only says the site is a candidate.
    site.pool_eligible =
        site.lifetime == AllocationLifetime::Bounded && site.used_locally &&
        !site.manually_released && site.constant_payload &&
        site.payload_bytes > 0 && allocation != nullptr &&
        is_arena_eligible_payload(allocation->result.type.element_type()) &&
        (site.in_loop || site.identical_sites >= kPoolSiteThreshold);
    // The type decides whether deterministic ownership can describe this payload
    // at all. The site is the allocation's payload, not the pointer the site hands
    // back, so the pointer is unwrapped first.
    if (struct_types != nullptr && allocation != nullptr) {
      const Type& result_type = allocation->result.type;
      const Type& payload = result_type.is_pointer()
                                ? result_type.element_type()
                                : result_type;
      site.cyclic_payload = is_structurally_cyclic(payload, *struct_types);
    }

    analysis.sites_.emplace(id, std::move(site));
  }
  return analysis;
}

const AllocationSite* LifetimeAnalysis::site(int allocation_result) const {
  const auto found = sites_.find(allocation_result);
  return found == sites_.end() ? nullptr : &found->second;
}

namespace {

// Every value in `function` that names the same storage as `seed`: the pointer,
// the slot that receives it, the values read back out of that slot and the
// addresses derived from any of them. A release is recognised by this set, which
// is why a binding slot joins it: the release reads the pointer back out of the
// slot, and that read is a different value number from the pointer itself.
std::unordered_set<int> storage_alias_closure(const Function& function, int seed) {
  std::unordered_set<int> aliases{seed};
  bool changed = true;
  while (changed) {
    changed = false;
    for (const Op& op : function.operations()) {
      // A store publishes the pointer into a slot; the slot then names the same
      // storage for every later read.
      if (op.kind == OpKind::Store && op.lhs.is_valid() && op.operand.is_valid() &&
          aliases.count(op.operand.id) != 0 && aliases.count(op.lhs.id) == 0) {
        aliases.insert(op.lhs.id);
        changed = true;
      }
      if (!op.result.is_valid() || aliases.count(op.result.id) != 0) continue;
      bool derived = (op.operand.is_valid() && aliases.count(op.operand.id) != 0) ||
                     (op.lhs.is_valid() && aliases.count(op.lhs.id) != 0) ||
                     (op.rhs.is_valid() && aliases.count(op.rhs.id) != 0);
      for (const Value& argument : op.arguments)
        derived = derived || (argument.is_valid() && aliases.count(argument.id) != 0);
      for (const Value& element : op.aggregate_elements)
        derived = derived || (element.is_valid() && aliases.count(element.id) != 0);
      if (!derived) continue;
      aliases.insert(op.result.id);
      changed = true;
    }
  }
  return aliases;
}

// True when nothing in `function` lets the storage out: no return hands it back,
// no call receives it, and no store writes it into memory this activation does not
// own. Everything else - a binding, an element access, a read, a release - keeps
// it where it is.
bool storage_stays_in_frame(const Function& function,
                            const std::unordered_set<int>& aliases,
                            const std::unordered_set<int>& arena_roots) {
  std::unordered_set<int> local_slots;
  for (const Op& op : function.operations())
    if (op.kind == OpKind::Alloca && op.result.is_valid())
      local_slots.insert(op.result.id);

  for (const Op& op : function.operations()) {
    if (op.kind == OpKind::Return) {
      if (op.operand.is_valid() && aliases.count(op.operand.id) != 0) return false;
      continue;
    }
    if (op.kind == OpKind::Call || op.kind == OpKind::CallIndirect) {
      // A callee that receives the pointer may keep or free it; nothing here
      // can prove it does not.
      for (const Value& argument : op.arguments)
        if (argument.is_valid() && aliases.count(argument.id) != 0) return false;
      if ((op.lhs.is_valid() && aliases.count(op.lhs.id) != 0) ||
          (op.operand.is_valid() && aliases.count(op.operand.id) != 0))
        return false;
      continue;
    }
    if (op.kind == OpKind::AggregatePack && op.result.type.is_struct() &&
        op.result.type.struct_name().rfind("__iface_", 0) == 0) {
      // Packing a returned heap pointer into an interface fat pointer hands it
      // to the interface's vtable drop (`memory.deallocate`), so it cannot live
      // in a caller-frame arena.
      for (const Value& element : op.aggregate_elements)
        if (element.is_valid() && aliases.count(element.id) != 0) return false;
      continue;
    }
    if (op.kind == OpKind::Store) {
      if (!op.operand.is_valid() || aliases.count(op.operand.id) == 0) continue;
      // Publishing the pointer into a slot this activation owns is the binding,
      // not an escape. A field of the storage this activation returns is the same
      // answer for a different reason: that storage is in this activation's arena,
      // so a child published there is in the same chunk - the shape of a linked
      // list built from the inside out. Any other destination can outlive both.
      if (!op.lhs.is_valid()) return false;
      if (local_slots.count(op.lhs.id) != 0) continue;
      if (arena_roots.count(op.lhs.id) == 0) return false;
    }
  }
  return true;
}

bool release_touches_storage(const Op& op,
                             const std::unordered_set<int>& aliases) {
  if (op.kind == OpKind::Drop) {
    return (op.operand.is_valid() && aliases.count(op.operand.id) != 0) ||
           (op.lhs.is_valid() && aliases.count(op.lhs.id) != 0);
  }
  if (op.kind == OpKind::AggregateFieldDestroy) {
    return (op.operand.is_valid() && aliases.count(op.operand.id) != 0) ||
           (op.lhs.is_valid() && aliases.count(op.lhs.id) != 0);
  }
  return false;
}

// A release of bounded-call storage is only safe to fold into the region's bulk
// teardown when nothing observable happens after it before the region ends.
// Otherwise the region would keep the storage alive past the point the program
// asked for it to be destroyed, and the suppression of the Drop would change the
// observed lifetime of its fields.
bool storage_releases_are_epilogue(
    const Function& function, const std::unordered_set<int>& aliases,
    const LoopScope& scope) {
  const auto& operations = function.operations();
  if (operations.empty()) return true;
  std::unordered_set<int> local_slots;
  for (const Op& op : operations)
    if ((op.kind == OpKind::Alloca || op.kind == OpKind::ArrayAlloca) &&
        op.result.is_valid())
      local_slots.insert(op.result.id);

  const std::size_t scope_end =
      scope.scoped ? scope.end + 1 : operations.size();
  for (std::size_t index = 0; index < operations.size(); ++index) {
    const Op& op = operations[index];
    if (!release_touches_storage(op, aliases)) continue;
    if (index >= scope_end) return false;
    for (std::size_t next = index + 1; next < scope_end; ++next) {
      const Op& following = operations[next];
      switch (following.kind) {
        case OpKind::Call:
        case OpKind::CallIndirect:
        case OpKind::Print:
        case OpKind::PrintString:
          return false;
        case OpKind::Store:
          if (following.lhs.is_valid() &&
              local_slots.count(following.lhs.id) == 0)
            return false;
          break;
        default:
          break;
      }
    }
  }
  return true;
}

// True when the only way this storage leaves the frame is the return: no callee
// receives it, the programmer wrote no release for it, and no store puts it where
// the frame does not own it. That is the shape a direct recursive call has when
// its result becomes the result of the function, and it is what makes forwarding
// sound: the callee fills the storage this activation is already returning, so
// both belong to the arena this activation was given.
bool storage_leaves_only_through_return(
    const Function& function, const std::unordered_set<int>& aliases,
    const std::unordered_set<int>& arena_roots) {
  std::unordered_set<int> local_slots;
  for (const Op& op : function.operations())
    if (op.kind == OpKind::Alloca && op.result.is_valid())
      local_slots.insert(op.result.id);

  bool returned = false;
  for (const Op& op : function.operations()) {
    if (op.kind == OpKind::Return) {
      if (op.operand.is_valid() && aliases.count(op.operand.id) != 0)
        returned = true;
      continue;
    }
    if (op.kind == OpKind::Call || op.kind == OpKind::CallIndirect) {
      // A callee may keep the pointer or free it. Either takes the storage out of
      // the arena's control, so this is not a chain the handle may travel down.
      for (const Value& argument : op.arguments)
        if (argument.is_valid() && aliases.count(argument.id) != 0) return false;
      if ((op.lhs.is_valid() && aliases.count(op.lhs.id) != 0) ||
          (op.operand.is_valid() && aliases.count(op.operand.id) != 0))
        return false;
      continue;
    }
    if (op.kind == OpKind::AggregatePack && op.result.type.is_struct() &&
        op.result.type.struct_name().rfind("__iface_", 0) == 0) {
      // Packing a returned heap pointer into an interface fat pointer hands it
      // to the interface's vtable drop (`memory.deallocate`), so it cannot live
      // in a caller-frame arena.
      for (const Value& element : op.aggregate_elements)
        if (element.is_valid() && aliases.count(element.id) != 0) return false;
      continue;
    }
    if (op.kind == OpKind::Store) {
      if (!op.operand.is_valid() || aliases.count(op.operand.id) == 0) continue;
      // Binding it to a slot this activation owns is bookkeeping, not an escape,
      // and neither is publishing it into the storage this activation returns:
      // both live in the arena the chain shares.
      if (!op.lhs.is_valid()) return false;
      if (local_slots.count(op.lhs.id) != 0) continue;
      if (arena_roots.count(op.lhs.id) == 0) return false;
    }
  }
  return returned;
}

}  // namespace

CallSiteArenaPlan analyze_call_site_arenas(const Module& module) {
  CallSiteArenaPlan plan;

  // Functions whose address is taken as a closure or C function pointer must
  // never receive a hidden trailing arena parameter, because indirect callers
  // invoke them through a fixed ABI.
  std::unordered_set<std::string> address_taken;
  for (const auto& function : module.functions()) {
    if (function == nullptr) continue;
    for (const Op& op : function->operations()) {
      if ((op.kind == OpKind::ClosureNew || op.kind == OpKind::FunctionRef) &&
          !op.callee.empty()) {
        address_taken.insert(op.callee);
      } else if (op.kind == OpKind::VtableRef) {
        // A method the table names is reached through the table, which was built
        // for a fixed signature: slot 0 is the drop entry and the rest are the
        // interface's methods. An indirect caller cannot supply a hidden arena
        // handle, so these entries keep the signature the table was built for.
        for (const std::string& entry : op.release_callees)
          if (!entry.empty()) address_taken.insert(entry);
      }
    }
  }

  // A function that hands fresh storage back to its caller: at least one
  // allocation site whose first escaping rule is the return.
  std::unordered_set<std::string> returns_storage;
  for (const auto& function : module.functions()) {
    if (function == nullptr || function->name() == "main") continue;
    if (address_taken.count(function->name()) != 0) continue;
    if (!function->return_type().is_pointer()) continue;
    const LifetimeAnalysis analysis = LifetimeAnalysis::analyze(*function);
    for (const auto& entry : analysis.sites()) {
      if (entry.second.reason != EscapeReason::Returned) continue;
      returns_storage.insert(function->name());
      break;
    }
  }
  if (returns_storage.empty()) return plan;

  struct CalleeState {
    bool called = false;
    // At least one call site keeps the result in its own frame, so the callee is
    // worth giving an arena handle to.
    bool any_bounded = false;
    // At least one call site lets the result out, so the same body must also be
    // able to fill it from the general allocator.
    bool any_escaping = false;
  };
  std::unordered_map<std::string, CalleeState> callees;
  std::unordered_map<std::string, std::vector<BoundedCallResult>> collected;
  // Sites that stay off the arena, with the callee they call: that callee needs
  // the fallback there, and the report names the decision at the call site.
  std::unordered_map<std::string, std::vector<std::pair<int, std::string>>> escaped;
  // Direct self-calls whose storage is this function's own returned storage. The
  // handle that gets forwarded is this activation's, so the site only counts once
  // promotion gives that activation a handle.
  std::unordered_map<std::string, std::unordered_set<int>> forwarded;
  // Functions whose activation is guaranteed to receive a non-null arena handle
  // from every caller. They may publish bounded child calls into their returned
  // storage; a function that can also be called with null may not, because a local
  // arena would die while the returned heap object kept pointing into it. Start
  // from every returning function and shrink to the greatest fixpoint.
  std::unordered_set<std::string> guaranteed = returns_storage;

  for (;;) {
  callees.clear();
  collected.clear();
  escaped.clear();
  forwarded.clear();
  plan.promoted_callees.clear();
  plan.partially_promoted.clear();

  for (const auto& function : module.functions()) {
    if (function == nullptr) continue;
    const std::string& caller = function->name();
    // A caller that named its own allocator has already decided where its storage
    // comes from; an arena this pass invented would override that decision.
    bool caller_chooses_allocator = false;
    for (const Op& op : function->operations())
      if (op.kind == OpKind::Call && op.callee == "memory.use_allocator")
        caller_chooses_allocator = true;
    // The same loop nesting the allocation classifier uses, so a call site and a
    // local allocation that sit together in one loop describe the same span.
    const LoopNesting nesting = LoopNesting::analyze(*function);
    // The storage this activation's arena owns: everything it returns. A value
    // published into a field of that storage is inside the same chunk, so a child
    // stored into the node being built is bounded rather than escaping.
    std::unordered_set<int> arena_roots;
    {
      const LifetimeAnalysis lifetimes = LifetimeAnalysis::analyze(*function);
      for (const Op& op : function->operations()) {
        if (!is_allocation_site(op)) continue;
        const AllocationSite* site = lifetimes.site(op.result.id);
        if (site == nullptr || site->reason != EscapeReason::Returned) continue;
        arena_roots.insert(site->aliases.begin(), site->aliases.end());
      }
    }
    // Only a guaranteed handle can own children published into returned storage.
    // A partial activation may have arrived with null and allocated its returned
    // storage on the heap; placing a child in a frame-local arena would leave the
    // parent pointing at memory that dies before it does.
    std::unordered_set<int> effective_roots;
    if (guaranteed.count(caller) != 0) effective_roots = arena_roots;

    for (std::size_t index = 0; index < function->operations().size();
         ++index) {
      const Op& op = function->operations()[index];
      if (op.kind != OpKind::Call || op.external_call) continue;
      if (!op.result.is_valid()) continue;
      if (returns_storage.count(op.callee) == 0) continue;

      CalleeState& state = callees[op.callee];
      state.called = true;
      // An arena holds plain data only, so a payload with an owner, a managed
      // reference or a destructor is rejected here rather than at lowering.
      const bool arena_payload =
          op.result.type.is_pointer() &&
          is_arena_eligible_payload(op.result.type.element_type());
      if (arena_payload && !caller_chooses_allocator && op.callee == caller) {
        // A direct self-call. Recursion has no other caller's frame to bound it,
        // but it does have this activation's arena: when the storage it returns is
        // the storage this function returns, the whole chain is one allocation and
        // the handle can travel down it instead of a null.
        const std::unordered_set<int> aliases =
            storage_alias_closure(*function, op.result.id);
        if (storage_leaves_only_through_return(*function, aliases, arena_roots)) {
          forwarded[caller].insert(op.result.id);
          // The callee still has a call site that does not bound the result, so
          // its body keeps the null arm for whatever caller arrives without a
          // handle.
          state.any_escaping = true;
          continue;
        }
        if (!storage_stays_in_frame(*function, aliases, effective_roots)) {
          state.any_escaping = true;
          escaped[caller].emplace_back(op.result.id, op.callee);
          continue;
        }
        // The result is attached inside this activation's own returned storage,
        // so it is bounded like any other local: the bounded path below decides
        // its scope.
      }

      if (!arena_payload || caller_chooses_allocator) {
        state.any_escaping = true;
        escaped[caller].emplace_back(op.result.id, op.callee);
        continue;
      }

      BoundedCallResult site;
      site.result = op.result.id;
      site.callee = op.callee;
      site.aliases = storage_alias_closure(*function, op.result.id);
      if (!storage_stays_in_frame(*function, site.aliases, effective_roots)) {
        state.any_escaping = true;
        escaped[caller].emplace_back(site.result, site.callee);
        continue;
      }
      // The narrowest loop that holds the call and every use of what it returns.
      // A site outside any loop, or one whose value outlives its loop, keeps the
      // frame's arena: the region cannot be released before its last read.
      const LoopScope scope = nesting.scope_of(index, site.aliases);
      if (!storage_releases_are_epilogue(*function, site.aliases, scope)) {
        // A real Drop before later observable work cannot be folded into the
        // region's bulk teardown: the arena outlives the release, and suppressing
        // the Drop would keep fields alive past the point the program released
        // them. Leave this site on the general allocator so its cleanup runs.
        state.any_escaping = true;
        escaped[caller].emplace_back(site.result, site.callee);
        continue;
      }
      site.loop_scoped = scope.scoped;
      site.scope_begin = scope.begin;
      site.scope_end = scope.end;
      site.scope_header = scope.header_label;
      state.any_bounded = true;
      collected[caller].push_back(std::move(site));
    }
  }

  // One bounded call site is enough to give the callee a handle: the other callers
  // do not have to agree any more, because they pass null and the callee checks.
  std::unordered_set<std::string> next_guaranteed;
  for (const auto& entry : callees) {
    if (!entry.second.called || !entry.second.any_bounded) continue;
    plan.promoted_callees.insert(entry.first);
    if (entry.second.any_escaping) {
      plan.partially_promoted.insert(entry.first);
    } else {
      next_guaranteed.insert(entry.first);
    }
  }
  if (next_guaranteed == guaranteed) break;
  guaranteed = std::move(next_guaranteed);
  }

  for (auto& entry : collected) {
    std::vector<BoundedCallResult> kept;
    for (BoundedCallResult& site : entry.second)
      if (plan.promoted_callees.count(site.callee) != 0)
        kept.push_back(std::move(site));
    if (!kept.empty()) plan.call_sites.emplace(entry.first, std::move(kept));
  }
  for (auto& entry : escaped) {
    std::unordered_set<int> kept;
    for (const auto& site : entry.second)
      if (plan.promoted_callees.count(site.second) != 0)
        kept.insert(site.first);
    if (!kept.empty())
      plan.escaping_call_results.emplace(entry.first, std::move(kept));
  }
  // Forwarding needs a handle to forward. A function with no bounded caller keeps
  // the general allocator and its self-call keeps passing null.
  for (auto& entry : forwarded)
    if (plan.promoted_callees.count(entry.first) != 0)
      plan.forwarded_call_results.emplace(entry.first, std::move(entry.second));
  return plan;
}

}  // namespace tir

}  // namespace nirq
