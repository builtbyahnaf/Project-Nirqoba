#include "nirqoba/TIR/Verifier.h"

#include "nirqoba/TIR/BorrowFlow.h"

#include <string>
#include <unordered_map>
#include <unordered_set>

namespace nirq {
using namespace std;
namespace {

constexpr const char* kStructure = "NRQ4003";
constexpr const char* kType = "NRQ4004";
// Phase 1 ownership diagnostics. They are deliberately separate from the
// structural/type codes so a failure names the ownership rule that was broken.
constexpr const char* kOwnership = "NRQ4006";
constexpr const char* kBorrow = "NRQ4007";
constexpr const char* kDestruction = "NRQ4008";
constexpr const char* kVerification = "NRQ3053";
constexpr const char* kVerificationInvariant = "NRQ3078";

std::string_view transfer_name(tir::TransferKind kind) {
  switch (kind) {
    case tir::TransferKind::Local: return "local";
    case tir::TransferKind::Return: return "return";
    case tir::TransferKind::Argument: return "argument";
    case tir::TransferKind::Field: return "field";
    case tir::TransferKind::Element: return "element";
  }
  return "unknown";
}

bool value_in_range(const tir::Function& function, tir::Value value) {
  return value.is_valid() && value.id < static_cast<int>(function.value_count());
}

bool is_borrowed(ValueOwnership ownership) {
  return ownership == ValueOwnership::Borrowed ||
         ownership == ValueOwnership::MutableBorrowed;
}

bool is_aggregate_type(const Type& type) {
  return type.is_array() || type.is_dynamic_array() || type.is_tuple() ||
         type.is_struct() || type.is_adt();
}

// A sealed value may be copied only when its representation is plain data:
// pointer, owning, borrowed, shared, managed, view, task and ADT storage can
// expose mutable state or a second owner and is never copyable out of sealed
// state. Struct fields are inspected recursively.
bool sealed_type_has_alias_storage(const Type& type,
                                   std::unordered_set<std::string>& active) {
  if (!type.is_valid()) return true;
  if (type.is_pointer() || type.is_owned_pointer() ||
      type.is_shared_pointer() || type.is_managed_pointer() ||
      type.is_array_view() || type.is_dynamic_array() ||
      type.is_owned_array() || type.is_string() || type.is_owned_string() ||
      type.is_function() || type.is_c_function_pointer() ||
      type.is_task() || type.is_channel() || type.is_stream() ||
      type.is_async_mutex() || type.is_async_semaphore() || type.is_soa() ||
      type.is_adt())
    return true;
  if (type.is_array())
    return sealed_type_has_alias_storage(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (sealed_type_has_alias_storage(element, active)) return true;
    return false;
  }
  if (type.is_struct()) {
    const std::string& name = type.struct_name();
    if (!active.insert(name).second) return true;
    bool alias = false;
    for (const auto& field : type.struct_fields()) {
      if (sealed_type_has_alias_storage(field.second, active)) {
        alias = true;
        break;
      }
    }
    active.erase(name);
    return alias;
  }
  return false;
}

// A TIR allocation contract must reject a tracked arena/pool block whose
// payload needs collector roots, because bulk reset/destroy has no root
// unregistration. This mirrors the Sema rule and keeps a malformed or
// hand-built TIR module from silently reintroducing a stale typed root.
bool contains_managed_reference(const Type& type,
                                std::unordered_set<std::string>& active) {
  if (!type.is_valid()) return false;
  if (type.is_managed_pointer() || type.is_soa() || type.is_function()) return true;
  if (type.is_array() || type.is_dynamic_array() || type.is_owned_array() ||
      type.is_array_view())
    return contains_managed_reference(type.element_type(), active);
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_managed_reference(element, active)) return true;
  }
  if (type.is_struct()) {
    const std::string& name = type.struct_name();
    if (!active.insert(name).second) return false;
    bool found = false;
    for (const auto& field : type.struct_fields())
      if (contains_managed_reference(field.second, active)) {
        found = true;
        break;
      }
    active.erase(name);
    return found;
  }
  if (type.is_adt()) {
    const std::string& key = "adt:" + type.adt_name();
    if (!active.insert(key).second) return false;
    bool found = false;
    for (const AdtVariant& variant : type.adt_variants()) {
      for (const Type& payload : variant.payload_types) {
        if (contains_managed_reference(payload, active)) {
          found = true;
          break;
        }
      }
      if (found) break;
    }
    active.erase(key);
    return found;
  }
  return false;
}

bool contains_managed_reference(const Type& type) {
  std::unordered_set<std::string> active;
  return contains_managed_reference(type, active);
}

bool ownership_compatible_with_type(const Type& type, ValueOwnership ownership) {
  if (!type.is_valid() || ownership == ValueOwnership::Trivial) return true;
  switch (ownership) {
    case ValueOwnership::Trivial:
      return true;
    case ValueOwnership::Owned:
      // An owned string is pointer-shaped at runtime (mangled `ptr`), so carrying
      // Owned ownership for it is representable; a borrowed `string` is not, and
      // the distinction is what keeps `Owned` from leaking into ordinary text.
      // A dynamic array is an aggregate that owns one element buffer, so the same
      // category applies: the value is destroyed once, at its lexical scope exit.
      // Naming it explicitly keeps the rule readable even though is_aggregate_type
      // already covers the kind.
      return type.is_pointer() || type.is_owned_array() ||
             type.is_dynamic_array() || type.is_owned_string() ||
             type.is_soa() || is_aggregate_type(type);
    case ValueOwnership::Manual:
      return type.is_pointer();
    case ValueOwnership::Borrowed:
    case ValueOwnership::MutableBorrowed:
      // A non-owning view may also be an aggregate copied out of storage someone
      // else owns (for example a stored list element): it is never released.
      return type.is_pointer() || type.is_array_view() || type.is_string() ||
             is_aggregate_type(type);
    // TIR represents owned, shared, raw and managed pointers with the same
    // pointer shape; the ownership field is what distinguishes them.
    case ValueOwnership::Shared:
      return type.is_pointer() || type.is_soa() || is_aggregate_type(type);
    case ValueOwnership::GcManaged:
      return type.is_managed_pointer() || type.is_pointer() || type.is_soa() ||
             type.is_function() || is_aggregate_type(type);
    case ValueOwnership::Raw:
      return type.is_pointer();
    case ValueOwnership::ArenaBound:
      // Arena-bound storage is a pointer, array or aggregate owned by an arena.
      return type.is_pointer() || type.is_owned_array() || type.is_soa() ||
             is_aggregate_type(type);
    case ValueOwnership::Weak:
      return type.is_pointer() || type.is_managed_pointer();
  }
  return false;
}

bool is_consuming_release(const std::string& callee) {
  static const std::unordered_set<std::string> releases = {
      "memory.deallocate",    "memory.manual_release", "array.owned_release",
      "soa.owned_release",
      "memory.pool_release",
      "aggregate.owned_drop", "memory.shared_release", "memory.secure_release",
      "file.close",           "socket.close",         "mutex.destroy",
      "memory.unmap_file",
  };
  return releases.count(callee) != 0;
}

// Allocation strategy is part of the TIR contract, not just a callee spelling.
// An ordinary owned allocation cannot be represented as a GC-managed value, and
// a collector allocation cannot be represented as ordinary owned storage. This
// keeps a future pass from changing the allocation path by rewriting one name.
enum class AllocationStorage {
  OrdinaryPointer,
  OwnedArray,
  ManagedPointer,
  SharedPointer,
};

struct AllocationContract {
  const char* callee;
  ValueOwnership ownership;
  AllocationStorage storage;
};

const AllocationContract* allocation_contract(const std::string& callee) {
  static const AllocationContract contracts[] = {
      {"memory.allocate", ValueOwnership::Owned, AllocationStorage::OrdinaryPointer},
      {"memory.manual_allocate", ValueOwnership::Manual,
       AllocationStorage::OrdinaryPointer},
      {"memory.reallocate", ValueOwnership::Owned, AllocationStorage::OrdinaryPointer},
      {"memory.secure_allocate", ValueOwnership::Owned,
       AllocationStorage::OrdinaryPointer},
      {"memory.secure_duplicate", ValueOwnership::Owned,
       AllocationStorage::OrdinaryPointer},
      {"memory.owned_array", ValueOwnership::Owned, AllocationStorage::OwnedArray},
      {"memory.owned_array_aligned", ValueOwnership::Owned,
       AllocationStorage::OwnedArray},
      {"array.allocate", ValueOwnership::GcManaged,
       AllocationStorage::ManagedPointer},
      {"memory.shared_allocate", ValueOwnership::Shared,
       AllocationStorage::SharedPointer},
      {"memory.shared_retain", ValueOwnership::Shared,
       AllocationStorage::SharedPointer},
  };
  for (const AllocationContract& contract : contracts)
    if (callee == contract.callee) return &contract;
  return nullptr;
}

bool storage_matches_type(AllocationStorage storage, const Type& type) {
  switch (storage) {
    case AllocationStorage::OrdinaryPointer:
      return type.is_pointer() && !type.is_managed_pointer();
    case AllocationStorage::OwnedArray:
      return type.is_owned_array();
    case AllocationStorage::ManagedPointer:
      return type.is_managed_pointer();
    case AllocationStorage::SharedPointer:
      return type.is_pointer();
  }
  return false;
}

std::string allocation_storage_name(AllocationStorage storage) {
  switch (storage) {
    case AllocationStorage::OrdinaryPointer: return "ordinary owned pointer";
    case AllocationStorage::OwnedArray: return "owned array";
    case AllocationStorage::ManagedPointer: return "GC-managed pointer";
    case AllocationStorage::SharedPointer: return "shared pointer";
  }
  return "unknown";
}

bool release_matches_type(const std::string& callee, const Type& type) {
  if (!type.is_valid()) return true;
  if (callee == "array.owned_release") return type.is_owned_array();
  // The container owns a buffer but is not a pointer itself, so its release
  // takes the dynamic array value and frees one of its fields.
  if (callee == "nrq_array_free") return type.is_dynamic_array();
  if (callee == "soa.owned_release") return type.is_soa();
  // The walk also runs the destructor of the payload an owned pointer names, so
  // a hoisted `List<T>` is released by the same callee as a tuple of owning
  // elements.
  if (callee == "aggregate.owned_drop")
    return is_aggregate_type(type) || type.is_owned_pointer();
  // Resource domains and shared/managed pointer kinds live in Sema and in the
  // TIR ownership/domain fields, not in the MLIR-visible pointer shape. The
  // runtime identity check here is therefore the pointer/array/aggregate shape;
  // the ownership check below distinguishes the release families.
  if (callee == "memory.shared_release" || callee == "memory.secure_release" ||
      callee == "memory.manual_release" ||
      callee == "file.close" || callee == "socket.close" ||
      callee == "mutex.destroy" || callee == "memory.unmap_file" ||
      callee == "memory.deallocate")
    return type.is_pointer();
  return true;
}

const tir::Function::Parameter* find_parameter(const tir::Function& function,
                                               const std::string& name) {
  for (const tir::Function::Parameter& parameter : function.parameters())
    if (parameter.name == name) return &parameter;
  return nullptr;
}

std::string function_value(const tir::Function& function, int id) {
  return "internal: function '" + function.name() + "', value %" +
         to_string(id) + ": ";
}

}  // namespace

bool verify_tir_module(const tir::Module& module, DiagnosticEngine& diagnostics) {
  bool ok = true;
  std::unordered_map<std::string, const tir::Function*> functions;
  for (const auto& function : module.functions())
    functions.emplace(function->name(), function.get());

  for (const auto& function : module.functions()) {
    const auto& operations = function->operations();
    if (operations.empty()) {
      diagnostics.error(kStructure, SourceLocation{},
                        "internal: function '" + function->name() + "' has no operations");
      ok = false;
      continue;
    }

    const tir::Op& last = operations.back();
    if (last.kind != tir::OpKind::Return && last.kind != tir::OpKind::Branch &&
        last.kind != tir::OpKind::BranchCond && last.kind != tir::OpKind::Unreachable) {
      diagnostics.error(kStructure, last.location,
                        "internal: function '" + function->name() +
                            "' does not end in a return or branch operation");
      ok = false;
    }

    // Ownership is part of TIR's contract, not a Sema-only annotation. The
    // checks below are deliberately structural: they reject states lowering
    // could not execute correctly, while leaving lexical lifetime paths to the
    // existing Sema borrow analysis.
    for (const tir::Function::Parameter& parameter : function->parameters()) {
      if (!ownership_compatible_with_type(parameter.type, parameter.ownership)) {
        diagnostics.error(kType, SourceLocation{},
                          function_value(*function, parameter.value.id) +
                              "parameter '" + parameter.name +
                              "' has ownership incompatible with type " +
                              parameter.type.mangle());
        ok = false;
      }
    }

    if (!ownership_compatible_with_type(function->return_type(),
                                        function->return_ownership())) {
      diagnostics.error(kType, SourceLocation{},
                        "internal: function '" + function->name() +
                            "' has return ownership incompatible with type " +
                            function->return_type().mangle());
      ok = false;
    }
    // Weak references and arena-bound values cannot escape as ordinary returns:
    // no caller-visible lifetime contract exists for them in Phase 1.
    if (function->return_ownership() == ValueOwnership::Weak ||
        function->return_ownership() == ValueOwnership::ArenaBound) {
      diagnostics.error(kOwnership, SourceLocation{},
                        "internal: function '" + function->name() +
                            "' returns a reserved ownership category '" +
                            std::string(
                                ownership_name(function->return_ownership())) +
                            "'");
      ok = false;
    }

    const std::string& borrow_source = function->return_borrow_parameter();
    if (!borrow_source.empty()) {
      const tir::Function::Parameter* source =
          find_parameter(*function, borrow_source);
      if (source == nullptr) {
        diagnostics.error(kType, SourceLocation{},
                          "internal: function '" + function->name() +
                              "' returns a borrow of unknown parameter '" +
                              borrow_source + "'");
        ok = false;
      } else {
        if (!is_borrowed(source->ownership)) {
          diagnostics.error(kType, SourceLocation{},
                            "internal: function '" + function->name() +
                                "' returns a borrow of non-borrowed parameter '" +
                                borrow_source + "'");
          ok = false;
        }
        if (!is_borrowed(function->return_ownership())) {
          diagnostics.error(kType, SourceLocation{},
                            "internal: function '" + function->name() +
                                "' names a borrow source without borrowed return ownership");
          ok = false;
        }
        const bool source_is_aggregate =
            source->type.is_struct() ||
            (source->type.is_pointer() &&
             source->type.element_type().is_struct());
        const bool projected_field_borrow =
            source_is_aggregate &&
            (function->return_type().is_pointer() ||
             function->return_type().is_array_view());
        if (source->type != function->return_type() && !projected_field_borrow) {
          diagnostics.error(kType, SourceLocation{},
                            "internal: function '" + function->name() +
                                "' borrow source and return types differ");
          ok = false;
        }
      }
    } else if (is_borrowed(function->return_ownership())) {
      diagnostics.error(kType, SourceLocation{},
                        "internal: function '" + function->name() +
                            "' has borrowed return ownership without a source parameter");
      ok = false;
    }

    std::unordered_map<int, std::string> consumed;
    // First-class ownership state derived from Move/Borrow/EndBorrow/Drop.
    std::unordered_map<int, std::string> moved;
    std::unordered_map<int, SourceLocation> moved_at;
    std::unordered_map<int, const tir::Op*> borrows;
    std::unordered_set<int> ended_borrows;
    std::unordered_map<int, SourceLocation> ended_at;
    // Track basic-block CFG reachability for EndBorrow so mutually exclusive
    // exit paths (e.g., an early return inside an `if` vs. the outer
    // fallthrough path) may each end the same outer borrow, while any path
    // that ends a borrow twice still fails verification.
    struct CfgBlock {
      std::size_t begin = 0;
      std::size_t end = 0;
      std::vector<std::size_t> preds;
    };
    std::vector<CfgBlock> cfg_blocks;
    std::unordered_map<int, std::size_t> label_to_block;
    if (!operations.empty()) {
      cfg_blocks.push_back(CfgBlock{0, 0, {}});
      for (std::size_t idx = 0; idx < operations.size(); ++idx) {
        if (operations[idx].kind == tir::OpKind::Label) {
          if (idx > cfg_blocks.back().begin) {
            cfg_blocks.back().end = idx;
            cfg_blocks.push_back(CfgBlock{idx, idx, {}});
          }
          label_to_block[operations[idx].label_id] = cfg_blocks.size() - 1;
        }
      }
      cfg_blocks.back().end = operations.size();
      for (std::size_t b = 0; b < cfg_blocks.size(); ++b) {
        if (cfg_blocks[b].begin >= cfg_blocks[b].end) continue;
        const tir::Op& tail = operations[cfg_blocks[b].end - 1];
        if (tail.kind == tir::OpKind::Branch) {
          if (const auto it = label_to_block.find(tail.label_id);
              it != label_to_block.end())
            cfg_blocks[it->second].preds.push_back(b);
        } else if (tail.kind == tir::OpKind::BranchCond) {
          if (const auto it = label_to_block.find(tail.true_label);
              it != label_to_block.end())
            cfg_blocks[it->second].preds.push_back(b);
          if (const auto it = label_to_block.find(tail.false_label);
              it != label_to_block.end())
            cfg_blocks[it->second].preds.push_back(b);
        } else if (tail.kind != tir::OpKind::Return &&
                   tail.kind != tir::OpKind::Unreachable &&
                   b + 1 < cfg_blocks.size()) {
          cfg_blocks[b + 1].preds.push_back(b);
        }
      }
    }
    // ---- Sealed immutable state verification -------------------------------
    // Track the storage slot behind every address/derived pointer value. A
    // pointer field, GEP result or cast inherits its root storage slot so a
    // write or escape through any alias is attributed to the sealed slot.
    std::unordered_map<int, int> storage_root;
    std::unordered_map<int, std::string> slot_names;
    std::unordered_set<int> storage_slot_values;
    std::unordered_set<int> constant_null_values;
    for (const tir::Op& op : operations) {
      if (op.kind == tir::OpKind::ConstantNull && op.result.is_valid())
        constant_null_values.insert(op.result.id);
      if ((op.kind == tir::OpKind::Alloca ||
           op.kind == tir::OpKind::ArrayAlloca) &&
          op.result.is_valid()) {
        storage_root[op.result.id] = op.result.id;
        storage_slot_values.insert(op.result.id);
        slot_names[op.result.id] = op.slot_name;
      } else if (op.kind == tir::OpKind::Seal && op.operand.is_valid() &&
                 !op.slot_name.empty()) {
        const auto root = storage_root.find(op.operand.id);
        if (root != storage_root.end()) slot_names[root->second] = op.slot_name;
      }
    }
    for (const tir::Op& op : operations) {
      if (!op.result.is_valid()) continue;
      auto inherit = [&](const tir::Value& source) {
        if (!source.is_valid()) return;
        const auto found = storage_root.find(source.id);
        if (found != storage_root.end())
          storage_root[op.result.id] = found->second;
      };
      switch (op.kind) {
        case tir::OpKind::GetElementPtr:
        case tir::OpKind::AddressOf:
        case tir::OpKind::SoaColumnPtr:
          inherit(op.kind == tir::OpKind::AddressOf ? op.operand : op.lhs);
          break;
        case tir::OpKind::Cast:
          inherit(op.operand);
          break;
        default:
          break;
      }
    }
    const std::size_t sealed_block_count = cfg_blocks.size();
    std::vector<std::unordered_set<int>> sealed_entry(sealed_block_count);
    std::vector<std::unordered_set<int>> sealed_exit(sealed_block_count);
    if (sealed_block_count > 0) {
      bool changed = true;
      std::size_t guard = 0;
      const std::size_t max_rounds =
          sealed_block_count * (storage_slot_values.size() + 1) + 4;
      while (changed && guard++ < max_rounds) {
        changed = false;
        for (std::size_t b = 0; b < sealed_block_count; ++b) {
          std::unordered_set<int> in;
          for (std::size_t pred : cfg_blocks[b].preds)
            in.insert(sealed_exit[pred].begin(), sealed_exit[pred].end());
          std::unordered_set<int> cur = in;
          for (std::size_t idx = cfg_blocks[b].begin;
               idx < cfg_blocks[b].end; ++idx) {
            const tir::Op& op = operations[idx];
            if ((op.kind == tir::OpKind::Alloca ||
                 op.kind == tir::OpKind::ArrayAlloca) &&
                op.result.is_valid())
              cur.erase(op.result.id);
            if (op.kind == tir::OpKind::Seal && op.operand.is_valid()) {
              const auto root = storage_root.find(op.operand.id);
              if (root != storage_root.end()) cur.insert(root->second);
            }
          }
          if (in != sealed_entry[b] || cur != sealed_exit[b]) {
            sealed_entry[b] = std::move(in);
            sealed_exit[b] = std::move(cur);
            changed = true;
          }
        }
      }
    }
    // Must-initialization dataflow: a slot becomes initialized by a Store into
    // it (or a derived field pointer). A Seal is accepted only when its slot is
    // initialized on every path that reaches the marker, so partial or missing
    // initialization can never be observed as sealed.
    std::vector<std::unordered_set<int>> initialized_entry(sealed_block_count);
    std::vector<std::unordered_set<int>> initialized_exit(sealed_block_count);
    if (sealed_block_count > 0) {
      bool changed = true;
      std::size_t guard = 0;
      const std::size_t max_rounds =
          sealed_block_count * (storage_slot_values.size() + 1) + 4;
      while (changed && guard++ < max_rounds) {
        changed = false;
        for (std::size_t b = 0; b < sealed_block_count; ++b) {
          std::unordered_set<int> in;
          if (!cfg_blocks[b].preds.empty()) {
            in = initialized_exit[cfg_blocks[b].preds.front()];
            for (std::size_t p = 1; p < cfg_blocks[b].preds.size(); ++p) {
              const auto& pred = initialized_exit[cfg_blocks[b].preds[p]];
              for (auto it = in.begin(); it != in.end();) {
                if (pred.count(*it) == 0)
                  it = in.erase(it);
                else
                  ++it;
              }
            }
          }
          std::unordered_set<int> cur = in;
          for (std::size_t idx = cfg_blocks[b].begin;
               idx < cfg_blocks[b].end; ++idx) {
            const tir::Op& op = operations[idx];
            if ((op.kind == tir::OpKind::Alloca ||
                 op.kind == tir::OpKind::ArrayAlloca) &&
                op.result.is_valid())
              cur.erase(op.result.id);
            if (op.kind == tir::OpKind::Store && op.lhs.is_valid()) {
              const auto root = storage_root.find(op.lhs.id);
              if (root != storage_root.end()) cur.insert(root->second);
            }
          }
          if (in != initialized_entry[b] || cur != initialized_exit[b]) {
            initialized_entry[b] = std::move(in);
            initialized_exit[b] = std::move(cur);
            changed = true;
          }
        }
      }
    }
    std::unordered_map<int, int> sealed_loaded_root;
    std::unordered_set<int> current_sealed =
        sealed_entry.empty() ? std::unordered_set<int>{} : sealed_entry[0];
    std::unordered_set<int> current_initialized =
        initialized_entry.empty() ? std::unordered_set<int>{}
                                  : initialized_entry[0];
    // Sealed roots that have already entered compiler-generated destruction in
    // the current basic block. A generated null store may clear such a slot only
    // after its destructor/release ran; generated writes cannot alter sealed
    // storage at any other point.
    std::unordered_set<int> sealed_cleanup_roots;
    std::vector<std::unordered_set<int>> block_ended_out(cfg_blocks.size());
    std::size_t current_cfg_block = 0;
    std::unordered_set<int> discharged_obligations;
    std::unordered_map<int, SourceLocation> discharged_at;
    std::unordered_set<int> address_of_results;
    // Consumers that give a transfer reason its meaning. A move marked Return
    // must actually feed a return, and an Argument move must feed a call.
    std::unordered_set<int> returned_values;
    std::unordered_set<int> passed_arguments;
    // Values that denote a storage location an obligation can be attached to.
    std::unordered_set<int> storage_locations;
    std::unordered_map<int, std::vector<int>> value_inputs;
    for (const tir::Op& op : operations) {
      if (op.kind == tir::OpKind::Return && op.operand.is_valid())
        returned_values.insert(op.operand.id);
      if (op.kind == tir::OpKind::Call || op.kind == tir::OpKind::CallIndirect)
        for (const tir::Value argument : op.arguments)
          if (argument.is_valid()) passed_arguments.insert(argument.id);
      if (!op.result.is_valid()) continue;
      std::vector<int>& inputs = value_inputs[op.result.id];
      if (op.operand.is_valid()) inputs.push_back(op.operand.id);
      if (op.lhs.is_valid()) inputs.push_back(op.lhs.id);
      if (op.rhs.is_valid()) inputs.push_back(op.rhs.id);
      for (const tir::Value argument : op.arguments)
        if (argument.is_valid()) inputs.push_back(argument.id);
      for (const tir::Value element : op.aggregate_elements)
        if (element.is_valid()) inputs.push_back(element.id);
      for (const tir::Value guard : op.drop_guard_values)
        if (guard.is_valid()) inputs.push_back(guard.id);
    }
    // A value contributes to a return or call through dataflow, not only through
    // direct use: a field moved into a returned aggregate is still an argument
    // or return transfer by the time the aggregate is consumed.
    auto close_over_inputs = [&](std::unordered_set<int>& seed) {
      std::vector<int> worklist(seed.begin(), seed.end());
      while (!worklist.empty()) {
        const int id = worklist.back();
        worklist.pop_back();
        for (const int input : value_inputs[id])
          if (seed.insert(input).second) worklist.push_back(input);
      }
    };
    close_over_inputs(returned_values);
    close_over_inputs(passed_arguments);

    auto check_value = [&](tir::Value value, const SourceLocation& location,
                           const std::string& role) {
      if (!value.is_valid()) return;
      if (const auto found = moved.find(value.id); found != moved.end()) {
        diagnostics.error(kOwnership, location,
                          function_value(*function, value.id) + role +
                              " used after it was moved by '" + found->second + "'");
        if (const auto at = moved_at.find(value.id); at != moved_at.end())
          diagnostics.note(kOwnership, at->second,
                           "value was transferred to a new owner here");
        ok = false;
      }
      if (const auto found = consumed.find(value.id); found != consumed.end()) {
        diagnostics.error(kType, location,
                          function_value(*function, value.id) + role +
                              " used after it was consumed by '" + found->second +
                              "'");
        ok = false;
      }
      if (value_in_range(*function, value) &&
          !ownership_compatible_with_type(value.type, value.ownership)) {
        diagnostics.error(kType, location,
                          function_value(*function, value.id) + role +
                              " has ownership incompatible with type " +
                              value.type.mangle());
        ok = false;
      }
    };

    for (std::size_t op_index = 0; op_index < operations.size(); ++op_index) {
      const tir::Op& op = operations[op_index];
      while (current_cfg_block + 1 < cfg_blocks.size() &&
             op_index >= cfg_blocks[current_cfg_block].end) {
        block_ended_out[current_cfg_block] = ended_borrows;
        ++current_cfg_block;
        current_sealed = sealed_entry[current_cfg_block];
        current_initialized = initialized_entry[current_cfg_block];
        sealed_cleanup_roots.clear();
        ended_borrows.clear();
        for (std::size_t pred : cfg_blocks[current_cfg_block].preds) {
          if (pred < current_cfg_block) {
            ended_borrows.insert(block_ended_out[pred].begin(),
                                 block_ended_out[pred].end());
          }
        }
      }
      // Operand numbering: every referenced value must exist in this function.
      // An operation that names a value this function never allocated has no
      // meaning to check further, so the per-kind checks below are skipped for
      // it: those checks read the value records and would index past them.
      bool references_undefined = false;
      for (const tir::Value value : {op.result, op.operand, op.lhs, op.rhs}) {
        if (value.is_valid() && !value_in_range(*function, value)) {
          diagnostics.error(kStructure, op.location,
                            "internal: operation references undefined value %" +
                                to_string(value.id));
          ok = false;
          references_undefined = true;
        }
      }
      for (const tir::Value arg : op.arguments) {
        if (arg.is_valid() && !value_in_range(*function, arg)) {
          diagnostics.error(kStructure, op.location,
                            "internal: call operation references undefined argument value %" +
                                to_string(arg.id));
          ok = false;
          references_undefined = true;
        }
      }
      for (const tir::Value element : op.aggregate_elements) {
        if (element.is_valid() && !value_in_range(*function, element)) {
          diagnostics.error(kStructure, op.location,
                            "internal: aggregate operation references undefined element value %" +
                                to_string(element.id));
          ok = false;
          references_undefined = true;
        }
      }
      for (const tir::Value guard : op.drop_guard_values) {
        if (guard.is_valid() && !value_in_range(*function, guard)) {
          diagnostics.error(kStructure, op.location,
                            "internal: operation references undefined guard value %" +
                                to_string(guard.id));
          ok = false;
          references_undefined = true;
        }
      }
      if (references_undefined) continue;

      if ((op.kind == tir::OpKind::Alloca ||
           op.kind == tir::OpKind::ArrayAlloca) &&
          op.result.is_valid()) {
        // Entering a fresh lifetime for a stack slot clears any sealed state
        // carried on a loop backedge; only the new object's own Seal applies.
        current_sealed.erase(op.result.id);
        current_initialized.erase(op.result.id);
      }

      if (op.result.is_valid() && value_in_range(*function, op.result) &&
          op.result.ownership != function->value_ownership(op.result.id)) {
        diagnostics.error(kType, op.location,
                          function_value(*function, op.result.id) +
                              "operation result ownership disagrees with the value record");
        ok = false;
      }

      if (op.kind == tir::OpKind::AddressOf && op.result.is_valid())
        address_of_results.insert(op.result.id);
      switch (op.kind) {
        case tir::OpKind::Alloca:
        case tir::OpKind::ArrayAlloca:
        case tir::OpKind::GetElementPtr:
        case tir::OpKind::AddressOf:
        case tir::OpKind::SoaColumnPtr:
          if (op.result.is_valid()) storage_locations.insert(op.result.id);
          break;
        default:
          break;
      }

      check_value(op.operand, op.location, "operand");
      check_value(op.lhs, op.location, "lhs");
      check_value(op.rhs, op.location, "rhs");
      for (const tir::Value argument : op.arguments)
        check_value(argument, op.location, "argument");
      for (const tir::Value element : op.aggregate_elements)
        check_value(element, op.location, "aggregate element");

      {
        auto root_of = [&](const tir::Value& value) -> int {
          if (!value.is_valid()) return -1;
          const auto found = storage_root.find(value.id);
          return found != storage_root.end() ? found->second : -1;
        };
        auto sealed_root_of = [&](const tir::Value& value) -> int {
          const int root = root_of(value);
          return root >= 0 && current_sealed.count(root) != 0 ? root : -1;
        };
        auto loaded_root_of = [&](const tir::Value& value) -> int {
          if (!value.is_valid()) return -1;
          const auto found = sealed_loaded_root.find(value.id);
          return found != sealed_loaded_root.end() ? found->second : -1;
        };
        auto slot_display = [&](int root) -> std::string {
          const auto found = slot_names.find(root);
          return found != slot_names.end() && !found->second.empty()
                     ? "'" + found->second + "' (slot %" +
                           std::to_string(root) + ")"
                     : "slot %" + std::to_string(root);
        };
        auto has_alias_storage = [&](const Type& type) {
          std::unordered_set<std::string> active;
          return sealed_type_has_alias_storage(type, active);
        };

        if (op.compiler_generated) {
          auto mark_cleanup = [&](const tir::Value& value) {
            if (!value.is_valid()) return;
            int root = sealed_root_of(value);
            if (root < 0) root = loaded_root_of(value);
            if (root >= 0) sealed_cleanup_roots.insert(root);
          };
          if (op.kind == tir::OpKind::Drop ||
              op.kind == tir::OpKind::AggregateFieldDestroy)
            mark_cleanup(op.operand);
          if (op.kind == tir::OpKind::Call ||
              op.kind == tir::OpKind::CallIndirect)
            for (const tir::Value argument : op.arguments)
              mark_cleanup(argument);
        }
        switch (op.kind) {
          case tir::OpKind::Store: {
            const int lhs_root = root_of(op.lhs);
            const bool cleanup_null_store =
                op.compiler_generated && op.operand.is_valid() &&
                constant_null_values.count(op.operand.id) != 0 &&
                sealed_cleanup_roots.count(lhs_root) != 0;
            if (lhs_root >= 0 && current_sealed.count(lhs_root) != 0 &&
                !cleanup_null_store) {
              diagnostics.error(
                  kOwnership, op.location,
                  "cannot write to sealed storage " + slot_display(lhs_root) +
                      " after its seal transition");
              ok = false;
            }
            const int operand_address_root = sealed_root_of(op.operand);
            if (operand_address_root >= 0) {
              diagnostics.error(
                  kOwnership, op.location,
                  "cannot store an address or alias derived from sealed storage " +
                      slot_display(operand_address_root));
              ok = false;
            }
            const int operand_loaded_root = loaded_root_of(op.operand);
            if (operand_loaded_root >= 0 &&
                (has_alias_storage(op.operand.type) ||
                 op.operand.ownership == ValueOwnership::Owned ||
                 op.operand.ownership == ValueOwnership::Shared ||
                 op.operand.ownership == ValueOwnership::MutableBorrowed)) {
              diagnostics.error(
                  kOwnership, op.location,
                  "cannot copy pointer, owning or mutable state out of sealed "
                  "storage " + slot_display(operand_loaded_root));
              ok = false;
            }
            if (lhs_root >= 0 && current_sealed.count(lhs_root) == 0)
              current_initialized.insert(lhs_root);
            break;
          }
          case tir::OpKind::Seal: {
            const int root = root_of(op.operand);
            if (!op.operand.is_valid() || root < 0 ||
                root != op.operand.id ||
                storage_slot_values.count(op.operand.id) == 0) {
              diagnostics.error(
                  kOwnership, op.location,
                  "sealed marker must name a storage slot allocated by the "
                  "function");
              ok = false;
              break;
            }
            if (current_sealed.count(root) != 0) {
              diagnostics.error(
                  kOwnership, op.location,
                  "storage " + slot_display(root) +
                      " is already sealed; sealing is a one-time transition");
              ok = false;
              break;
            }
            if (current_initialized.count(root) == 0) {
              diagnostics.error(
                  kOwnership, op.location,
                  "cannot seal uninitialized storage " + slot_display(root) +
                      "; initialize the complete value before sealing");
              ok = false;
              break;
            }
            current_sealed.insert(root);
            break;
          }
          case tir::OpKind::ArrayAppend:
          case tir::OpKind::PackedArrayStore: {
            const int root = root_of(op.lhs);
            if (root >= 0 && current_sealed.count(root) != 0) {
              diagnostics.error(
                  kOwnership, op.location,
                  "cannot append or write elements in sealed storage " +
                      slot_display(root));
              ok = false;
            }
            break;
          }
          case tir::OpKind::Move: {
            const int address_root = sealed_root_of(op.operand);
            const int loaded_root = loaded_root_of(op.operand);
            if (address_root >= 0 || loaded_root >= 0) {
              diagnostics.error(
                  kOwnership, op.location,
                  "cannot move sealed state " +
                      slot_display(address_root >= 0 ? address_root
                                                     : loaded_root));
              ok = false;
            }
            break;
          }
          case tir::OpKind::Load: {
            const int root = sealed_root_of(op.lhs);
            if (root >= 0 && op.result.is_valid()) {
              sealed_loaded_root[op.result.id] = root;
              if (op.result.type.is_pointer() ||
                  op.result.type.is_owned_pointer() ||
                  op.result.type.is_shared_pointer() ||
                  op.result.type.is_managed_pointer() ||
                  op.result.type.is_array_view() ||
                  op.result.type.is_string() ||
                  op.result.type.is_owned_string() ||
                  op.result.type.is_function() ||
                  op.result.type.is_c_function_pointer())
                storage_root[op.result.id] = root;
            }
            break;
          }
          case tir::OpKind::GetElementPtr:
          case tir::OpKind::SoaColumnPtr:
          case tir::OpKind::Cast: {
            const tir::Value source =
                op.kind == tir::OpKind::Cast ? op.operand : op.lhs;
            if (source.is_valid() && op.result.is_valid()) {
              const int root = root_of(source);
              if (root >= 0) storage_root[op.result.id] = root;
              const int loaded = loaded_root_of(source);
              if (loaded >= 0) sealed_loaded_root[op.result.id] = loaded;
            }
            break;
          }
          case tir::OpKind::AggregateExtract:
          case tir::OpKind::AdtProject: {
            const int root = loaded_root_of(op.operand);
            if (root >= 0 && op.result.is_valid()) {
              if (has_alias_storage(op.result.type)) {
                diagnostics.error(
                    kOwnership, op.location,
                    "cannot extract pointer or owning field from sealed storage " +
                        slot_display(root));
                ok = false;
              } else {
                sealed_loaded_root[op.result.id] = root;
              }
            }
            break;
          }
          case tir::OpKind::Borrow: {
            const int root = sealed_root_of(op.operand);
            if (root >= 0) {
              if (op.mutable_borrow ||
                  op.operand.ownership == ValueOwnership::MutableBorrowed) {
                diagnostics.error(
                    kOwnership, op.location,
                    "cannot create a mutable borrow of sealed storage " +
                        slot_display(root));
                ok = false;
              } else if (op.result.is_valid()) {
                storage_root[op.result.id] = root;
              }
            }
            break;
          }
          case tir::OpKind::Call:
          case tir::OpKind::CallIndirect: {
            for (std::size_t ai = 0; ai < op.arguments.size(); ++ai) {
              const tir::Value& argument = op.arguments[ai];
              if (!argument.is_valid()) continue;
              const int address_root = sealed_root_of(argument);
              const int loaded_root = loaded_root_of(argument);
              if (address_root >= 0) {
                bool allowed = false;
                if (op.kind == tir::OpKind::Call && !op.external_call) {
                  const auto callee = functions.find(op.callee);
                  if (callee != functions.end()) {
                    const auto& parameters = callee->second->parameters();
                    if (ai < parameters.size()) {
                      const ValueOwnership parameter_ownership =
                          parameters[ai].ownership;
                      allowed =
                          (parameter_ownership == ValueOwnership::Borrowed &&
                           argument.ownership != ValueOwnership::MutableBorrowed) ||
                          // Compiler-generated scope-exit destruction runs the
                          // value's own destructor at the end of its lifetime;
                          // it is not a source-level mutation of sealed state.
                          (op.compiler_generated &&
                           is_borrowed(parameter_ownership));
                    }
                  }
                }
                if (!allowed) {
                  diagnostics.error(
                      kOwnership, op.location,
                      "cannot pass an address or alias of sealed storage " +
                          slot_display(address_root) + " to call '" + op.callee +
                          "'; calls may only receive it as an immutable borrow");
                  ok = false;
                }
              } else if (loaded_root >= 0) {
                if (has_alias_storage(argument.type) ||
                    argument.ownership == ValueOwnership::Owned ||
                    argument.ownership == ValueOwnership::Shared ||
                    argument.ownership == ValueOwnership::MutableBorrowed) {
                  diagnostics.error(
                      kOwnership, op.location,
                      "cannot pass pointer, owning or mutable state copied "
                      "from sealed storage " + slot_display(loaded_root) +
                          " to call '" + op.callee + "'");
                  ok = false;
                }
              }
            }
            break;
          }
          case tir::OpKind::Return: {
            if (!op.operand.is_valid()) break;
            const int address_root = sealed_root_of(op.operand);
            const int loaded_root = loaded_root_of(op.operand);
            if (address_root >= 0) {
              diagnostics.error(
                  kOwnership, op.location,
                  "cannot return an address or alias of sealed storage " +
                      slot_display(address_root));
              ok = false;
            } else if (loaded_root >= 0 &&
                       (has_alias_storage(op.operand.type) ||
                        (op.operand.ownership != ValueOwnership::Trivial &&
                         op.operand.ownership != ValueOwnership::Borrowed))) {
              diagnostics.error(
                  kOwnership, op.location,
                  "cannot return pointer, owning or mutable state copied from "
                  "sealed storage " + slot_display(loaded_root));
              ok = false;
            }
            break;
          }
          default:
            break;
        }
      }

      if (op.kind == tir::OpKind::Call) {
        // A shared retain or count query is meaningful only on a shared token.
        // Allowing an ordinary or borrowed operand here would make the runtime
        // lookup decide ownership by accident, bypassing Sema's contract.
        if (op.callee == "memory.shared_retain" ||
            op.callee == "memory.shared_count") {
          if (op.arguments.size() != 1 || !op.arguments[0].is_valid()) {
            diagnostics.error(kType, op.location,
                              "internal: '" + op.callee +
                                  "' requires one shared argument");
            ok = false;
          } else if (op.arguments[0].ownership != ValueOwnership::Shared &&
                     !op.arguments[0].type.is_shared_pointer()) {
            diagnostics.error(
                kOwnership, op.location,
                function_value(*function, op.arguments[0].id) +
                    " is passed to '" + op.callee +
                    "' with ownership '" +
                    std::string(ownership_name(op.arguments[0].ownership)) +
                    "' and non-shared type '" +
                    op.arguments[0].type.mangle() + "'");
            ok = false;
          }
        }

        if (op.callee == "memory.manual_release") {
          if (op.arguments.size() != 1 || !op.arguments[0].is_valid() ||
              op.arguments[0].ownership != ValueOwnership::Manual) {
            diagnostics.error(
                kOwnership, op.location,
                "internal: manual release requires one manual allocation");
            ok = false;
          }
        } else if (op.callee == "memory.deallocate" ||
                   op.callee == "memory.reallocate" ||
                   op.callee == "memory.secure_release" ||
                   op.callee == "memory.shared_release") {
          for (const tir::Value argument : op.arguments) {
            if (argument.is_valid() &&
                argument.ownership == ValueOwnership::Manual) {
              diagnostics.error(
                  kOwnership, op.location,
                  "internal: manual allocation passed to '" + op.callee +
                      "'; use memory.manual_release");
              ok = false;
            }
          }
        }

        if (const AllocationContract* contract = allocation_contract(op.callee)) {
          if (!op.result.is_valid()) {
            diagnostics.error(kOwnership, op.location,
                              "internal: allocation '" + op.callee +
                                  "' produced no value");
            ok = false;
          } else {
            const bool arena_allocation =
                op.callee == "memory.allocate" &&
                op.result.ownership == ValueOwnership::ArenaBound;
            if (arena_allocation) {
              if (op.result.arena_id == 0) {
                diagnostics.error(kOwnership, op.location,
                                  "internal: arena-bound allocation has no arena identity");
                ok = false;
              } else if (op.arguments.size() != 2 ||
                         op.arguments[1].arena_id != op.result.arena_id) {
                diagnostics.error(kOwnership, op.location,
                                  "internal: arena-bound allocation does not match its arena handle");
                ok = false;
              }
              if (!op.result.type.is_pointer() || op.result.type.is_managed_pointer()) {
                diagnostics.error(kOwnership, op.location,
                                  "internal: arena-bound allocation must produce ordinary pointer storage");
                ok = false;
              }
              if (op.result.type.is_pointer() &&
                  contains_managed_reference(op.result.type.element_type())) {
                diagnostics.error(
                    kOwnership, op.location,
                    "internal: arena-bound allocation payload contains a "
                    "managed reference, but arena reset/destroy cannot "
                    "unregister its root");
                ok = false;
              }
            } else if (op.result.ownership != contract->ownership) {
              diagnostics.error(
                  kOwnership, op.location,
                  "internal: allocation strategy '" + op.callee +
                      "' requires ownership '" +
                      std::string(ownership_name(contract->ownership)) +
                      "', not '" +
                      std::string(ownership_name(op.result.ownership)) + "'");
              ok = false;
            }
            if (!storage_matches_type(contract->storage, op.result.type)) {
              diagnostics.error(
                  kOwnership, op.location,
                  "internal: allocation strategy '" + op.callee +
                      "' requires " +
                      allocation_storage_name(contract->storage) +
                      " storage, not type " + op.result.type.mangle());
              ok = false;
            }
          }
        }
        const auto callee = functions.find(op.callee);
        if (callee != functions.end()) {
          const auto& parameters = callee->second->parameters();
          for (std::size_t index = 0;
               index < op.arguments.size() && index < parameters.size();
               ++index) {
            const tir::Value& argument = op.arguments[index];
            const tir::Function::Parameter& parameter = parameters[index];
            if (!argument.is_valid() || argument.ownership == ValueOwnership::Trivial)
              continue;
            const bool argument_borrows = is_borrowed(argument.ownership);
            const bool parameter_borrows = is_borrowed(parameter.ownership);
            // An owning value may be borrowed implicitly for a borrowed
            // parameter. The reverse is a move out of a borrow and is invalid.
            if (!parameter_borrows && argument_borrows) {
              diagnostics.error(kType, op.location,
                                function_value(*function, argument.id) +
                                    "borrowed value passed to owning parameter '" +
                                    parameter.name + "' of '" + op.callee + "'");
              ok = false;
            }
            if (!parameter_borrows &&
                argument.ownership == ValueOwnership::ArenaBound) {
              diagnostics.error(kOwnership, op.location,
                                function_value(*function, argument.id) +
                                    "arena-bound value passed to owning parameter '" +
                                    parameter.name + "' of '" + op.callee + "'");
              ok = false;
            }
            if (parameter.ownership == ValueOwnership::MutableBorrowed &&
                argument.ownership == ValueOwnership::Borrowed) {
              diagnostics.error(kType, op.location,
                                function_value(*function, argument.id) +
                                    "immutable borrow passed to mutable parameter '" +
                                    parameter.name + "' of '" + op.callee + "'");
              ok = false;
            }
            if (parameter.ownership == ValueOwnership::Shared &&
                argument.ownership != ValueOwnership::Shared) {
              diagnostics.error(kType, op.location,
                                function_value(*function, argument.id) +
                                    "non-shared value passed to shared parameter '" +
                                    parameter.name + "' of '" + op.callee + "'");
              ok = false;
            }
            if (parameter.ownership == ValueOwnership::Owned &&
                argument.ownership == ValueOwnership::Shared) {
              diagnostics.error(kType, op.location,
                                function_value(*function, argument.id) +
                                    "shared value passed to owned parameter '" +
                                    parameter.name + "' of '" + op.callee + "'");
              ok = false;
            }
          }
        }
      }

      if (op.kind == tir::OpKind::Call && is_consuming_release(op.callee)) {
        for (const tir::Value argument : op.arguments) {
          if (!argument.is_valid()) continue;
          if (is_borrowed(argument.ownership)) {
            diagnostics.error(kType, op.location,
                              function_value(*function, argument.id) +
                                  "borrowed value passed to releasing call '" +
                                  op.callee + "'");
            ok = false;
          }
          if (!release_matches_type(op.callee, argument.type)) {
            diagnostics.error(kType, op.location,
                              function_value(*function, argument.id) +
                                  "release '" + op.callee +
                                  "' does not match value type " +
                                  argument.type.mangle());
            ok = false;
          }
          if (op.callee == "memory.shared_release" &&
              argument.ownership != ValueOwnership::Trivial &&
              argument.ownership != ValueOwnership::Shared) {
            diagnostics.error(kType, op.location,
                              function_value(*function, argument.id) +
                                  "shared release requires a shared value");
            ok = false;
          }
          if (op.callee == "memory.deallocate" &&
              argument.ownership == ValueOwnership::Shared) {
            diagnostics.error(kType, op.location,
                              function_value(*function, argument.id) +
                                  "shared value passed to memory.deallocate");
            ok = false;
          }
          const bool ordinary_release =
              op.callee == "memory.deallocate" ||
              op.callee == "memory.secure_release" ||
              op.callee == "array.owned_release";
          if (ordinary_release && op.callee != "memory.pool_release" &&
              argument.ownership == ValueOwnership::ArenaBound) {
            diagnostics.error(
                kDestruction, op.location,
                function_value(*function, argument.id) +
                    "arena-bound value passed to ordinary release '" +
                    op.callee + "'; release the arena instead");
            ok = false;
          }
          if (ordinary_release &&
              argument.ownership == ValueOwnership::GcManaged) {
            diagnostics.error(
                kDestruction, op.location,
                function_value(*function, argument.id) +
                    "collector-managed value passed to ordinary release '" +
                    op.callee + "'");
            ok = false;
          }
          if (op.callee == "array.owned_release" &&
              argument.ownership != ValueOwnership::Trivial &&
              argument.ownership != ValueOwnership::Owned) {
            diagnostics.error(kDestruction, op.location,
                              function_value(*function, argument.id) +
                                  "owned-array release requires an owned array, not '" +
                                  std::string(ownership_name(argument.ownership)) +
                                  "'");
            ok = false;
          }
        }
      }

      switch (op.kind) {
        case tir::OpKind::ConstantInt:
        case tir::OpKind::ConstantNull:
        case tir::OpKind::ConstantFloat:
        case tir::OpKind::ConstantString:
        case tir::OpKind::Alloca:
        case tir::OpKind::Store:
        case tir::OpKind::PrintString:
        case tir::OpKind::Print:
        case tir::OpKind::Label:
        case tir::OpKind::Branch:
        case tir::OpKind::BranchCond:
        case tir::OpKind::Call:
        case tir::OpKind::ArrayAlloca:
        case tir::OpKind::GetElementPtr:
        case tir::OpKind::AddressOf:
        case tir::OpKind::SoaColumnPtr:
        case tir::OpKind::AggregatePack:
        case tir::OpKind::AggregateExtract:
        case tir::OpKind::Length:
        case tir::OpKind::DynamicIndex:
        case tir::OpKind::Unreachable:
        case tir::OpKind::ClosureNew:
        case tir::OpKind::FunctionRef:
        case tir::OpKind::CallIndirect:
        case tir::OpKind::AdtConstruct:
        case tir::OpKind::AdtTag:
        case tir::OpKind::AdtProject:
        case tir::OpKind::PackedArrayLoad:
        case tir::OpKind::PackedArrayStore:
        case tir::OpKind::Seal:
        case tir::OpKind::VerifyObligation:
          // A packed element lives in the byte a plain load or store of the same
          // array would touch, so the operation names storage the array
          // operations already cover and needs no contract of its own.
          break;
        case tir::OpKind::VtableRef:
          // The table is built at compile time, so the operation produces a
          // pointer to immutable globals and moves no value across an ownership
          // boundary.
          break;
        case tir::OpKind::AggregateFieldDestroy:
          break;
        case tir::OpKind::ArrayAppend: {
          // The operation mutates the array in place, so the slot stays the
          // owner: appending must not discharge an obligation.
          if (!op.lhs.is_valid() || !op.lhs.type.is_dynamic_array()) {
            diagnostics.error(kOwnership, op.location,
                              "array append requires a dynamic array slot");
            ok = false;
          }
          if (!op.operand.is_valid() ||
              op.operand.type != op.lhs.type.element_type()) {
            diagnostics.error(kOwnership, op.location,
                              "array append element type " +
                                  op.operand.type.mangle() +
                                  " does not match the array's element type " +
                                  op.lhs.type.element_type().mangle());
            ok = false;
          }
          break;
        }
        case tir::OpKind::Move: {
          if (!is_transferable_ownership(op.operand.ownership)) {
            diagnostics.error(kOwnership, op.location,
                              "internal: move source must be owned or shared, not '" +
                                  std::string(ownership_name(op.operand.ownership)) +
                                  "'");
            ok = false;
          }
          if (op.result.is_valid() && value_in_range(*function, op.result)) {
            if (op.result.id == op.operand.id) {
              diagnostics.error(kOwnership, op.location,
                                "internal: move must produce a distinct value number");
              ok = false;
            }
            if (op.result.type != op.operand.type) {
              diagnostics.error(kOwnership, op.location,
                                "internal: move result type " +
                                    op.result.type.mangle() +
                                    " does not match source type " +
                                    op.operand.type.mangle());
              ok = false;
            }
            if (op.result.ownership != op.operand.ownership) {
              diagnostics.error(kOwnership, op.location,
                                "internal: move result ownership '" +
                                    std::string(ownership_name(op.result.ownership)) +
                                    "' does not match source ownership '" +
                                    std::string(ownership_name(op.operand.ownership)) +
                                    "'");
              ok = false;
            }
          }
          if (op.result.is_valid()) {
            if (op.transfer_kind == tir::TransferKind::Return &&
                returned_values.count(op.result.id) == 0) {
              diagnostics.error(kOwnership, op.location,
                                "internal: return transfer does not feed a return operation");
              ok = false;
            }
            if (op.transfer_kind == tir::TransferKind::Argument &&
                passed_arguments.count(op.result.id) == 0) {
              diagnostics.error(kOwnership, op.location,
                                "internal: argument transfer does not feed a call argument");
              ok = false;
            }
          }
          if (op.operand.is_valid()) {
            moved[op.operand.id] = std::string(tir::op_name(op.kind)) + " (" +
                                   std::string(transfer_name(op.transfer_kind)) + ")";
            moved_at[op.operand.id] = op.location;
          }
          break;
        }
        case tir::OpKind::Borrow: {
          const bool borrow_is_mutable =
              op.operand.ownership == ValueOwnership::MutableBorrowed;
          if (!is_borrowing_ownership(op.operand.ownership) ||
              op.operand.ownership == ValueOwnership::Weak) {
            diagnostics.error(kBorrow, op.location,
                              "internal: borrow value must have borrowed ownership, not '" +
                                  std::string(ownership_name(op.operand.ownership)) +
                                  "'");
            ok = false;
          } else if (borrow_is_mutable != op.mutable_borrow) {
            diagnostics.error(kBorrow, op.location,
                              "internal: borrow mutability disagrees with value ownership '" +
                                  std::string(ownership_name(op.operand.ownership)) +
                                  "'");
            ok = false;
          }
          if (is_borrowing_ownership(op.lhs.ownership)) {
            diagnostics.error(kBorrow, op.location,
                              "internal: a borrowed value cannot be the owner of another borrow");
            ok = false;
          }
          if (op.operand.is_valid() &&
              address_of_results.count(op.operand.id) == 0) {
            diagnostics.error(kBorrow, op.location,
                              function_value(*function, op.operand.id) +
                                  "borrow does not originate from an address_of operation");
            ok = false;
          }
          if (borrows.count(op.operand.id) != 0) {
            diagnostics.error(kBorrow, op.location,
                              function_value(*function, op.operand.id) +
                                  "borrowed more than once without an intervening end_borrow");
            ok = false;
          }
          bool has_lifetime = false;
          for (const tir::LifetimeRecord& lifetime : function->lifetimes())
            if (lifetime.borrow.is_valid() && lifetime.borrow.id == op.operand.id &&
                lifetime.source.is_valid() && lifetime.source.id == op.lhs.id &&
                lifetime.kind == tir::LifetimeKind::Lexical)
              has_lifetime = true;
          if (!has_lifetime) {
            diagnostics.error(kBorrow, op.location,
                              function_value(*function, op.operand.id) +
                                  "borrow has no matching lifetime record");
            ok = false;
          }
          borrows[op.operand.id] = &op;
          break;
        }
        case tir::OpKind::EndBorrow: {
          if (!is_borrowing_ownership(op.operand.ownership)) {
            diagnostics.error(kBorrow, op.location,
                              "internal: end_borrow operand is not a borrowed value");
            ok = false;
          }
          if (borrows.count(op.operand.id) == 0) {
            diagnostics.error(kBorrow, op.location,
                              function_value(*function, op.operand.id) +
                                  "ended a borrow that was never created");
            ok = false;
          } else if (ended_borrows.count(op.operand.id) != 0) {
            diagnostics.error(kBorrow, op.location,
                              function_value(*function, op.operand.id) +
                                  "borrow ended more than once");
            if (const auto at = ended_at.find(op.operand.id); at != ended_at.end())
              diagnostics.note(kBorrow, at->second,
                               "borrow was first ended here");
            ok = false;
          } else {
            ended_borrows.insert(op.operand.id);
            ended_at[op.operand.id] = op.location;
          }
          break;
        }
        case tir::OpKind::Drop: {
          if (!is_owning_ownership(op.operand.ownership)) {
            diagnostics.error(kDestruction, op.location,
                              "internal: drop operand must be owning, not '" +
                                  std::string(ownership_name(op.operand.ownership)) +
                                  "'");
            ok = false;
          }
          const tir::DestructionObligation* obligation =
              function->obligation(op.obligation_id);
          if (obligation == nullptr) {
            diagnostics.error(kDestruction, op.location,
                              "internal: drop names unknown obligation " +
                                  std::to_string(op.obligation_id));
            ok = false;
          } else {
            if (obligation->transferred) {
              diagnostics.error(kDestruction, op.location,
                                "internal: drop discharges an obligation already transferred to a new owner");
              ok = false;
            }
            if (discharged_obligations.count(obligation->id) != 0) {
              diagnostics.error(kDestruction, op.location,
                                "internal: obligation " +
                                    std::to_string(obligation->id) +
                                    " is discharged more than once");
              if (const auto at = discharged_at.find(obligation->id);
                  at != discharged_at.end())
                diagnostics.note(kDestruction, at->second,
                                 "obligation was first discharged here");
              ok = false;
            } else {
              discharged_obligations.insert(obligation->id);
              discharged_at[obligation->id] = op.location;
            }
            if (obligation->type != op.operand.type) {
              diagnostics.error(kDestruction, op.location,
                                "internal: drop type " + op.operand.type.mangle() +
                                    " does not match obligation type " +
                                    obligation->type.mangle());
              ok = false;
            }
            if (obligation->release != op.string_value) {
              diagnostics.error(kDestruction, op.location,
                                "internal: drop release '" + op.string_value +
                                    "' does not match obligation release '" +
                                    obligation->release + "'");
              ok = false;
            }
            if (!release_matches_type(op.string_value, op.operand.type)) {
              diagnostics.error(kDestruction, op.location,
                                "internal: release '" + op.string_value +
                                    "' does not match drop type " +
                                    op.operand.type.mangle());
              ok = false;
            }
          }
          break;
        }
        case tir::OpKind::Load: {
          if (op.lhs.is_valid() && function->value_type(op.lhs.id) != op.result.type) {
            diagnostics.error(kType, op.location,
                              "internal: load type " + op.result.type.mangle() +
                                  " does not match slot type " +
                                  function->value_type(op.lhs.id).mangle());
            ok = false;
          }
          break;
        }
        case tir::OpKind::Unary: {
          if (op.operand.is_valid() && !value_in_range(*function, op.operand)) {
            diagnostics.error(kType, op.location, "internal: unary operand invalid");
            ok = false;
          }
          break;
        }
        case tir::OpKind::Cast: {
          if (op.operand.is_valid() && !value_in_range(*function, op.operand)) {
            diagnostics.error(kType, op.location, "internal: cast operand invalid");
            ok = false;
          }
          break;
        }
        case tir::OpKind::Binary: {
          for (const tir::Value operand : {op.lhs, op.rhs}) {
            if (operand.is_valid() && !value_in_range(*function, operand)) {
              diagnostics.error(kType, op.location, "internal: binary operand invalid");
              ok = false;
            }
          }
          break;
        }
        case tir::OpKind::Return: {
          if (op.operand.is_valid()) {
            if (function->return_type().is_void()) {
              diagnostics.error(kType, op.location,
                                "internal: void function returns a value");
              ok = false;
            } else if (function->return_type() != function->value_type(op.operand.id)) {
              diagnostics.error(kType, op.location,
                                "internal: return type does not match function type");
              ok = false;
            } else if (function->return_ownership() != ValueOwnership::Trivial &&
                       op.operand.ownership != ValueOwnership::Trivial &&
                       function->return_ownership() != op.operand.ownership) {
              diagnostics.error(kType, op.location,
                                "internal: return ownership does not match operand ownership");
              ok = false;
            }
          } else if (!function->return_type().is_void()) {
            diagnostics.error(kType, op.location,
                                "internal: non-void function returns no value");
            ok = false;
          }
          break;
        }
      }

      if (op.kind == tir::OpKind::Call && is_consuming_release(op.callee)) {
        for (const tir::Value argument : op.arguments)
          if (argument.is_valid()) consumed.emplace(argument.id, op.callee);
      }
    }

    // Lifetime table validation. The operation stream is authoritative for the
    // borrow itself; the table preserves the source relationship across any
    // transformation that does not understand the new operations.
    for (const tir::LifetimeRecord& lifetime : function->lifetimes()) {
      if (lifetime.kind == tir::LifetimeKind::Lexical) {
        if (!value_in_range(*function, lifetime.borrow) ||
            !value_in_range(*function, lifetime.source)) {
          diagnostics.error(kBorrow, lifetime.location,
                            "internal: lexical lifetime record references an undefined value");
          ok = false;
          continue;
        }
        if (!is_borrowing_ownership(lifetime.borrow.ownership)) {
          diagnostics.error(kBorrow, lifetime.location,
                            "internal: lexical lifetime borrow is not borrowed");
          ok = false;
        }
        if (is_borrowing_ownership(lifetime.source.ownership)) {
          diagnostics.error(kBorrow, lifetime.location,
                            "internal: lexical lifetime source is itself borrowed");
          ok = false;
        }
      } else if (lifetime.kind == tir::LifetimeKind::Parameter) {
        if (!value_in_range(*function, lifetime.borrow)) {
          diagnostics.error(kBorrow, lifetime.location,
                            "internal: parameter lifetime references an undefined value");
          ok = false;
          continue;
        }
        const tir::Function::Parameter* parameter =
            find_parameter(*function, lifetime.source_parameter);
        if (parameter == nullptr) {
          diagnostics.error(kBorrow, lifetime.location,
                            "internal: parameter lifetime names unknown parameter '" +
                                lifetime.source_parameter + "'");
          ok = false;
        } else if (!is_borrowed(parameter->ownership)) {
          diagnostics.error(kBorrow, lifetime.location,
                            "internal: parameter lifetime names non-borrowed parameter '" +
                                lifetime.source_parameter + "'");
          ok = false;
        }
      } else if (lifetime.kind == tir::LifetimeKind::Return) {
        const tir::Function::Parameter* parameter =
            find_parameter(*function, lifetime.source_parameter);
        if (parameter == nullptr || !is_borrowed(parameter->ownership)) {
          diagnostics.error(kBorrow, lifetime.location,
                            "internal: return lifetime must name a borrowed parameter");
          ok = false;
        }
      }
    }

    // A Drop now owns its release: lowering expands it into the call. A drop
    // without a release name, or one immediately followed by a duplicate release
    // of the same value, would destroy twice or not at all.
    for (std::size_t index = 0; index < operations.size(); ++index) {
      const tir::Op& drop = operations[index];
      if (drop.kind != tir::OpKind::Drop) continue;
      if (drop.string_value.empty()) {
        diagnostics.error(kDestruction, drop.location,
                          "internal: drop for obligation " +
                              std::to_string(drop.obligation_id) +
                              " has no release operation");
        ok = false;
        continue;
      }
      if (index + 1 >= operations.size()) continue;
      const tir::Op& next = operations[index + 1];
      if (next.kind == tir::OpKind::Call && next.callee == drop.string_value &&
          !next.arguments.empty() &&
          next.arguments.front().id == drop.operand.id) {
        diagnostics.error(kDestruction, next.location,
                          "internal: drop is followed by a second '" +
                              drop.string_value + "' release of the same value");
        ok = false;
      }
    }

    // A value cannot be used after its destruction on the same straight-line
    // path. Labels start a different path, so the set is cleared there; this is
    // deliberately local and does not pretend to be full path-sensitive analysis.
    {
      std::unordered_set<int> destroyed;
      auto reject_destroyed_use = [&](const tir::Value& value,
                                      const tir::Op& op) {
        if (!value.is_valid() || destroyed.count(value.id) == 0) return;
        diagnostics.error(kDestruction, op.location,
                          "internal: value " + std::to_string(value.id) +
                              " is used after its destruction");
        ok = false;
      };
      for (const tir::Op& op : operations) {
        if (op.kind == tir::OpKind::Label) {
          destroyed.clear();
          continue;
        }
        reject_destroyed_use(op.operand, op);
        reject_destroyed_use(op.lhs, op);
        reject_destroyed_use(op.rhs, op);
        for (const tir::Value argument : op.arguments)
          reject_destroyed_use(argument, op);
        for (const tir::Value element : op.aggregate_elements)
          reject_destroyed_use(element, op);
        if (op.kind == tir::OpKind::Drop && op.operand.is_valid())
          destroyed.insert(op.operand.id);
      }
    }

    // Arena identity is a TIR property. Every ArenaBound value names the arena
    // lifetime that owns its storage; a missing id would make reset/destroy
    // verification impossible. The id must also come from an actual handle
    // creation, not an arbitrary integer annotation.
    std::unordered_set<int> declared_arenas;
    for (const tir::Op& op : operations) {
      if (op.kind == tir::OpKind::Call &&
          (op.callee == "memory.arena" || op.callee == "memory.pool") &&
          op.result.is_valid())
        declared_arenas.insert(op.result.arena_id);
    }
    for (std::size_t index = 0; index < function->value_count(); ++index) {
      const int value_id = static_cast<int>(index);
      if (function->value_ownership(value_id) == ValueOwnership::ArenaBound &&
          function->value_arena_id(value_id) == 0) {
        diagnostics.error(kOwnership, SourceLocation{},
                          "internal: value " + std::to_string(value_id) +
                              " is arena-bound but has no arena identity");
        ok = false;
      } else if (function->value_ownership(value_id) ==
                     ValueOwnership::ArenaBound &&
                 declared_arenas.count(function->value_arena_id(value_id)) == 0) {
        diagnostics.error(kOwnership, SourceLocation{},
                          "internal: value " + std::to_string(value_id) +
                              " names an arena with no handle in this function");
        ok = false;
      }
    }

    // Reset and destroy invalidate the arena's whole storage. Any ArenaBound
    // value defined before the call and used after it is a use-after-reset that
    // no ownership path may hide.
    {
      std::unordered_map<int, std::size_t> defined_at;
      for (std::size_t index = 0; index < operations.size(); ++index)
        if (operations[index].result.is_valid())
          defined_at[operations[index].result.id] = index;
      for (std::size_t index = 0; index < operations.size(); ++index) {
        const tir::Op& reset = operations[index];
        if (reset.kind != tir::OpKind::Call ||
            (reset.callee != "memory.arena_reset" &&
             reset.callee != "memory.arena_destroy" &&
             reset.callee != "memory.pool_reset" &&
             reset.callee != "memory.pool_destroy"))
          continue;
        if (reset.arguments.empty() || reset.arguments[0].arena_id == 0) {
          diagnostics.error(kOwnership, reset.location,
                            "internal: reset/destroy targets an untracked arena handle");
          ok = false;
          continue;
        }
        const int arena_id = reset.arguments[0].arena_id;
        std::unordered_set<int> live_borrows;
        for (std::size_t prior = 0; prior < index; ++prior) {
          const tir::Op& earlier = operations[prior];
          if (earlier.kind == tir::OpKind::Borrow &&
              (earlier.operand.arena_id == arena_id ||
               earlier.lhs.arena_id == arena_id)) {
            live_borrows.insert(earlier.operand.id);
          } else if (earlier.kind == tir::OpKind::EndBorrow) {
            live_borrows.erase(earlier.operand.id);
          }
        }
        if (!live_borrows.empty()) {
          diagnostics.error(kBorrow, reset.location,
                            "internal: arena is reset or destroyed while a borrow is live");
          ok = false;
        }
        std::unordered_set<int> reported;
        auto reject = [&](const tir::Value& value) {
          if (!value.is_valid() || !value_in_range(*function, value)) return;
          if (function->value_ownership(value.id) != ValueOwnership::ArenaBound ||
              function->value_arena_id(value.id) != arena_id) return;
          const auto definition = defined_at.find(value.id);
          if (definition == defined_at.end() || definition->second >= index) return;
          if (!reported.insert(value.id).second) return;
          diagnostics.error(kOwnership, reset.location,
                            "internal: arena-bound value " +
                                std::to_string(value.id) +
                                " is used after its arena was reset or destroyed");
          ok = false;
        };
        for (std::size_t later = index + 1; later < operations.size(); ++later) {
          const tir::Op& use = operations[later];
          reject(use.operand);
          reject(use.lhs);
          reject(use.rhs);
          for (const tir::Value argument : use.arguments) reject(argument);
          for (const tir::Value element : use.aggregate_elements) reject(element);
        }
      }
    }

    // Borrow state is a CFG property, not a property of the linear operation
    // stream. The pass below computes active borrows at every block entry so a
    // merge or loop back-edge cannot hide a conflict.
    if (!verify_borrow_flow(*function, module, diagnostics)) ok = false;

    // Obligation table validation. Phase 2 requires every registered obligation
    // to end somewhere: either discharged at a cleanup point or transferred to a
    // new owner. An obligation that is neither is a leak the compiler created.
    for (const tir::DestructionObligation& obligation : function->obligations()) {
      if (!value_in_range(*function, obligation.owner)) {
        diagnostics.error(kDestruction, obligation.location,
                          "internal: destruction obligation names an undefined owner");
        ok = false;
        continue;
      }
      if (obligation.release.empty()) {
        diagnostics.error(kDestruction, obligation.location,
                          "internal: destruction obligation has no release operation");
        ok = false;
      }
      if (storage_locations.count(obligation.owner.id) == 0) {
        diagnostics.error(kDestruction, obligation.location,
                          "internal: destruction obligation owner is not a storage location");
        ok = false;
      }
      if (!release_matches_type(obligation.release, obligation.type)) {
        diagnostics.error(kDestruction, obligation.location,
                          "internal: obligation release '" + obligation.release +
                              "' does not match owner type " +
                              obligation.type.mangle());
        ok = false;
      }
      if (!obligation.discharged && !obligation.transferred) {
        diagnostics.error(kDestruction, obligation.location,
                          "internal: destruction obligation " +
                              std::to_string(obligation.id) +
                              " is never discharged or transferred");
        ok = false;
      }
    }

    // NVE verification integrity. Every table record must pair with exactly one
    // VerifyObligation marker in the operation stream, and the marker must name
    // the same kind, proof state and source expression as the table record. A
    // marker without a record, a record without a marker, or a disagreement is
    // an integrity failure rather than a silently dropped obligation.
    const nve::FunctionVerification* verification = function->verification();
    std::unordered_map<int, const nve::Obligation*> verification_table;
    if (verification != nullptr) {
      if (verification->obligations.empty()) {
        diagnostics.error(kVerification, SourceLocation{},
                          "internal: function '" + function->name() +
                              "' carries an empty NVE verification record");
        ok = false;
      }
      if (verification->function_symbol != function->name()) {
        diagnostics.error(kVerification, SourceLocation{},
                          "internal: NVE record symbol '" +
                              verification->function_symbol +
                              "' does not match TIR function '" +
                              function->name() + "'");
        ok = false;
      }
      for (const nve::Obligation& obligation : verification->obligations) {
        const int id = static_cast<int>(obligation.id);
        if (!verification_table.emplace(id, &obligation).second) {
          diagnostics.error(kVerification, obligation.location,
                            "internal: duplicate NVE obligation id " +
                                std::to_string(obligation.id) + " in function '" +
                                function->name() + "'");
          ok = false;
        }
        if (obligation.function_symbol != function->name()) {
          diagnostics.error(kVerification, obligation.location,
                            "internal: NVE obligation " +
                                std::to_string(obligation.id) +
                                " names function '" +
                                obligation.function_symbol +
                                "' inside TIR function '" + function->name() +
                                "'");
          ok = false;
        }
        if (obligation.source_text.empty()) {
          diagnostics.error(kVerification, obligation.location,
                            "internal: NVE obligation " +
                                std::to_string(obligation.id) +
                                " has no source expression");
          ok = false;
        }
        if (obligation.contract_id.empty() ||
            obligation.contract_scope.empty()) {
          diagnostics.error(kVerification, obligation.location,
                            "internal: NVE obligation " +
                                std::to_string(obligation.id) +
                                " has no contract identity or scope");
          ok = false;
        }
      }
      // Structural and classification invariants over the whole record.
      // NRQ3053 remains the table/marker staging integrity diagnostic; a
      // record that is structurally inconsistent on its own is reported here
      // as NRQ3078 so the two failure classes stay distinct.
      std::vector<nve::VerificationInvariantViolation> violations;
      nve::validate_verification_record(*verification, violations);
      for (const nve::VerificationInvariantViolation& violation : violations) {
        diagnostics.error(
            kVerificationInvariant, SourceLocation{},
            "internal: NVE verification invariant violation in function '" +
                function->name() + "' (" +
                nve::invariant_field_name(violation.field) + "): " +
                violation.message);
        ok = false;
      }
    }
    std::unordered_map<int, int> verification_markers;
    for (const tir::Op& op : operations) {
      if (op.kind != tir::OpKind::VerifyObligation) continue;
      if (verification == nullptr) {
        diagnostics.error(kVerification, op.location,
                          "internal: verify obligation marker #" +
                              std::to_string(op.verification_id) +
                              " appears in function '" + function->name() +
                              "' without an NVE verification table");
        ok = false;
        continue;
      }
      ++verification_markers[op.verification_id];
      const auto found = verification_table.find(op.verification_id);
      if (found == verification_table.end()) {
        diagnostics.error(kVerification, op.location,
                          "internal: verify obligation marker #" +
                              std::to_string(op.verification_id) +
                              " has no NVE table record in function '" +
                              function->name() + "'");
        ok = false;
        continue;
      }
      const nve::Obligation& obligation = *found->second;
      if (op.verification_kind != nve::obligation_kind_name(obligation.kind) ||
          op.verification_state != nve::proof_state_name(obligation.state) ||
          op.verification_source != obligation.source_text ||
          op.verification_contract != obligation.contract_id ||
          op.verification_scope != obligation.contract_scope ||
          op.verification_trust !=
              nve::trust_classification_name(obligation.trust)) {
        diagnostics.error(kVerification, op.location,
                          "internal: verify obligation marker #" +
                              std::to_string(op.verification_id) +
                              " disagrees with its NVE table record in function '" +
                              function->name() + "'");
        ok = false;
      }
    }
    if (verification != nullptr) {
      for (const nve::Obligation& obligation : verification->obligations) {
        const int id = static_cast<int>(obligation.id);
        const int count = verification_markers[id];
        if (count == 0) {
          diagnostics.error(kVerification, obligation.location,
                            "internal: NVE obligation " +
                                std::to_string(obligation.id) +
                                " has no VerifyObligation marker in function '" +
                                function->name() + "'");
          ok = false;
        } else if (count > 1) {
          diagnostics.error(kVerification, obligation.location,
                            "internal: NVE obligation " +
                                std::to_string(obligation.id) +
                                " has duplicate VerifyObligation markers in function '" +
                                function->name() + "'");
          ok = false;
        }
      }
    }
  }

  // Every obligation id referenced by a Drop is checked above; additionally
  // reject ids that are duplicated in the table, because a duplicate id makes
  // discharge attribution ambiguous.
  for (const auto& function : module.functions()) {
    std::unordered_set<int> ids;
    for (const tir::DestructionObligation& obligation : function->obligations())
      if (!ids.insert(obligation.id).second) {
        diagnostics.error(kDestruction, obligation.location,
                          "internal: duplicate destruction obligation id " +
                              std::to_string(obligation.id));
        ok = false;
      }
  }

  return ok;
}

}  // namespace nirq
