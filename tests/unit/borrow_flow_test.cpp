// CFG-level borrow-flow checks.
//
// These tests build raw TIR instead of Nirqoba source: the front end rejects
// most of these shapes before lowering, and the cases here are the ones a
// transformation can still create. They pin the pass itself, not the parser.

#include "test_harness.h"

#include "nirqoba/Common/Type.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/TIR/BorrowFlow.h"
#include "nirqoba/TIR/IR.h"

using namespace nirq;

namespace {

Type pointer_type() { return Type::pointer_type(Type::i64_type()); }

tir::Value alloca_slot(tir::Function& function, const std::string& name,
                       Type type) {
  tir::Op op;
  op.kind = tir::OpKind::Alloca;
  op.slot_name = name;
  op.result = function.allocate_value(type);
  function.add_operation(op);
  return op.result;
}

tir::Value address_of(tir::Function& function, tir::Value slot,
                      ValueOwnership ownership) {
  tir::Op op;
  op.kind = tir::OpKind::AddressOf;
  op.operand = slot;
  op.result = function.allocate_value(pointer_type(), ownership);
  function.add_operation(op);
  return op.result;
}

void borrow(tir::Function& function, tir::Value address, tir::Value owner,
            bool mutable_access) {
  tir::Op op;
  op.kind = tir::OpKind::Borrow;
  op.operand = address;
  op.lhs = owner;
  op.mutable_borrow = mutable_access;
  op.borrow_path = "";
  function.add_operation(op);
}

void store(tir::Function& function, tir::Value slot, tir::Value value) {
  tir::Op op;
  op.kind = tir::OpKind::Store;
  op.lhs = slot;
  op.operand = value;
  op.result = function.allocate_value(slot.type);
  function.add_operation(op);
}

tir::Value load(tir::Function& function, tir::Value slot) {
  tir::Op op;
  op.kind = tir::OpKind::Load;
  op.lhs = slot;
  op.result = function.allocate_value(pointer_type());
  function.add_operation(op);
  return op.result;
}

int label(tir::Function& function) {
  const int id = function.allocate_label();
  tir::Op op;
  op.kind = tir::OpKind::Label;
  op.label_id = id;
  function.add_operation(op);
  return id;
}

void branch(tir::Function& function, int target) {
  tir::Op op;
  op.kind = tir::OpKind::Branch;
  op.label_id = target;
  function.add_operation(op);
}

void branch_cond(tir::Function& function, tir::Value condition, int if_true,
                 int if_false) {
  tir::Op op;
  op.kind = tir::OpKind::BranchCond;
  op.operand = condition;
  op.true_label = if_true;
  op.false_label = if_false;
  function.add_operation(op);
}

tir::Value constant_int(tir::Function& function, Type type) {
  tir::Op op;
  op.kind = tir::OpKind::ConstantInt;
  op.integer_value = 0;
  op.result = function.allocate_value(type);
  function.add_operation(op);
  return op.result;
}

void return_value(tir::Function& function, tir::Value value) {
  tir::Op op;
  op.kind = tir::OpKind::Return;
  op.operand = value;
  function.add_operation(op);
}

tir::Value field_pointer(tir::Function& function, tir::Value owner,
                         const std::string& field) {
  tir::Op op;
  op.kind = tir::OpKind::GetElementPtr;
  op.lhs = owner;
  op.string_value = field;
  op.result = function.allocate_value(pointer_type());
  function.add_operation(op);
  return op.result;
}

tir::Value move_value(tir::Function& function, tir::Value value) {
  tir::Op op;
  op.kind = tir::OpKind::Move;
  op.operand = value;
  op.result = function.allocate_value(value.type, value.ownership);
  function.add_operation(op);
  return op.result;
}

void borrow_path(tir::Function& function, tir::Value address, tir::Value storage,
                 const std::string& path, bool mutable_access) {
  tir::Op op;
  op.kind = tir::OpKind::Borrow;
  op.operand = address;
  op.lhs = storage;
  op.mutable_borrow = mutable_access;
  op.borrow_path = path;
  function.add_operation(op);
}

void end_borrow(tir::Function& function, tir::Value address) {
  tir::Op op;
  op.kind = tir::OpKind::EndBorrow;
  op.operand = address;
  function.add_operation(op);
}

Type box_type() {
  return Type::struct_type(
      "Box", {{"p", pointer_type()}, {"tag", Type::i64_type()}});
}

}  // namespace

// A block that ends without a terminator falls into the block that follows it.
// The borrow taken before the label is still active inside that block, so the
// second, conflicting borrow has to be reported. Without the fallthrough edge
// the second block was never reached and the check was skipped.
TEST(BorrowFlowTest, RejectsFallthroughBlockBorrowConflict) {
  tir::Function function("fallthrough", Type::i64_type());
  const tir::Value owner = alloca_slot(function, "x", Type::i64_type());
  const tir::Value first_borrow =
      address_of(function, owner, ValueOwnership::Borrowed);
  borrow(function, first_borrow, owner, /*mutable_access=*/true);
  const tir::Value slot = alloca_slot(function, "view", pointer_type());
  store(function, slot, first_borrow);

  label(function);

  const tir::Value loaded = load(function, slot);
  const tir::Value second_borrow =
      address_of(function, owner, ValueOwnership::Borrowed);
  borrow(function, second_borrow, owner, /*mutable_access=*/false);
  store(function, alloca_slot(function, "keep", pointer_type()), loaded);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_TRUE(diagnostics.has_errors());
}

// Two branches reach one block. The first one leaves a mutable borrow of the
// owner active, so the write in the merged block has to be rejected: the merge
// keeps the borrow instead of dropping it.
TEST(BorrowFlowTest, MergedBranchStateKeepsActiveBorrow) {
  tir::Function function("merge", Type::i64_type());
  const tir::Value owner = alloca_slot(function, "x", Type::i64_type());
  const tir::Value slot = alloca_slot(function, "view", pointer_type());
  const int borrow_path = function.allocate_label();
  const int clear_path = function.allocate_label();
  const int merged = function.allocate_label();

  branch_cond(function, constant_int(function, Type::bool_type()), borrow_path,
              clear_path);

  tir::Op enter_borrow_path;
  enter_borrow_path.kind = tir::OpKind::Label;
  enter_borrow_path.label_id = borrow_path;
  function.add_operation(enter_borrow_path);
  const tir::Value active = address_of(function, owner, ValueOwnership::Borrowed);
  borrow(function, active, owner, /*mutable_access=*/true);
  store(function, slot, active);
  branch(function, merged);

  tir::Op enter_clear_path;
  enter_clear_path.kind = tir::OpKind::Label;
  enter_clear_path.label_id = clear_path;
  function.add_operation(enter_clear_path);
  branch(function, merged);

  tir::Op enter_merged;
  enter_merged.kind = tir::OpKind::Label;
  enter_merged.label_id = merged;
  function.add_operation(enter_merged);
  const tir::Value loaded = load(function, slot);
  store(function, owner, constant_int(function, Type::i64_type()));
  store(function, alloca_slot(function, "keep", pointer_type()), loaded);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_TRUE(diagnostics.has_errors());
}


// Two paths borrow the same address, the first immutably and the second
// mutably. After the merge the mutable access has to survive: the following
// immutable borrow conflicts with it. Keeping the first path's entry as it was
// silently downgraded the merged state to a read-only borrow.
TEST(BorrowFlowTest, MergedMutableBorrowIsNotDowngraded) {
  tir::Function function("merge_mutability", Type::i64_type());
  const tir::Value owner = alloca_slot(function, "x", Type::i64_type());
  const tir::Value shared_address =
      address_of(function, owner, ValueOwnership::Borrowed);
  const tir::Value slot = alloca_slot(function, "view", pointer_type());
  const int mutable_path = function.allocate_label();
  const int read_path = function.allocate_label();
  const int merged = function.allocate_label();

  branch_cond(function, constant_int(function, Type::bool_type()), mutable_path,
              read_path);

  // The read-only path is reached first, so it seeds the merged entry.
  tir::Op enter_read_path;
  enter_read_path.kind = tir::OpKind::Label;
  enter_read_path.label_id = read_path;
  function.add_operation(enter_read_path);
  borrow(function, shared_address, owner, /*mutable_access=*/false);
  branch(function, merged);

  tir::Op enter_mutable_path;
  enter_mutable_path.kind = tir::OpKind::Label;
  enter_mutable_path.label_id = mutable_path;
  function.add_operation(enter_mutable_path);
  borrow(function, shared_address, owner, /*mutable_access=*/true);
  store(function, slot, shared_address);
  branch(function, merged);

  tir::Op enter_merged;
  enter_merged.kind = tir::OpKind::Label;
  enter_merged.label_id = merged;
  function.add_operation(enter_merged);
  // A second, distinct address of the same owner: only the merged mutability
  // decides whether this read-only borrow conflicts.
  const tir::Value another_address =
      address_of(function, owner, ValueOwnership::Borrowed);
  // The load keeps the first borrow's alias live at the new borrow, so the
  // conflict is decided by the merged mutability alone.
  const tir::Value loaded = load(function, slot);
  borrow(function, another_address, owner, /*mutable_access=*/false);
  store(function, alloca_slot(function, "keep", pointer_type()), loaded);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_TRUE(diagnostics.has_errors());
}

// A borrow that sits inside an aggregate is still inside it after the aggregate
// goes into a slot and is loaded back out. Returning the loaded aggregate
// escapes the borrow, even though the aggregate's own ownership is plain.
TEST(BorrowFlowTest, ReturningLoadedAggregateHoldingABorrowIsRejected) {
  tir::Function function("returns_loaded", Type::i64_type());
  const tir::Value owner = alloca_slot(function, "x", Type::i64_type());
  const tir::Value borrowed =
      address_of(function, owner, ValueOwnership::Borrowed);
  const Type pair = Type::struct_type(
      "Pair", {{"pointer", pointer_type()}, {"count", Type::i64_type()}});
  tir::Op pack;
  pack.kind = tir::OpKind::AggregatePack;
  pack.result = function.allocate_value(pair);
  pack.aggregate_elements.push_back(borrowed);
  pack.aggregate_elements.push_back(constant_int(function, Type::i64_type()));
  function.add_operation(pack);

  const tir::Value slot = alloca_slot(function, "stored", pair);
  store(function, slot, pack.result);
  tir::Op reload;
  reload.kind = tir::OpKind::Load;
  reload.lhs = slot;
  reload.result = function.allocate_value(pair);
  function.add_operation(reload);
  return_value(function, reload.result);

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_TRUE(diagnostics.has_errors());
}

// The guard on the load: a slot that holds a borrowed pointer gives back the
// pointee when it is loaded, not the borrow. Marking the loaded value would
// reject an ordinary read through a pointer kept in a slot.
TEST(BorrowFlowTest, ReadingThroughASlotHeldBorrowedPointerIsNotABorrow) {
  tir::Function function("reads_pointer_slot", Type::i64_type());
  const tir::Value owner = alloca_slot(function, "x", Type::i64_type());
  const tir::Value borrowed =
      address_of(function, owner, ValueOwnership::Borrowed);
  const tir::Value slot = alloca_slot(function, "view", pointer_type());
  store(function, slot, borrowed);
  const tir::Value read = load(function, slot);
  return_value(function, read);

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_TRUE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_FALSE(diagnostics.has_errors());
}

// A write through a parameter pointer names the whole storage. It has no dotted
// path of its own, and the pass used to skip the conflict check for exactly that
// reason, so a write through `out` went through while a borrow of the same
// storage was live.
TEST(BorrowFlowTest, WritingThroughAParameterConflictsWithItsBorrow) {
  tir::Function function("write_parameter", Type::i64_type());
  const tir::Value out = function.allocate_value(pointer_type());
  function.add_parameter("out", pointer_type(), out);
  const tir::Value borrowed =
      address_of(function, out, ValueOwnership::Borrowed);
  borrow(function, borrowed, out, /*mutable_access=*/false);
  store(function, out, constant_int(function, Type::i64_type()));
  // The borrow is still in use, so it restricts the write.
  store(function, alloca_slot(function, "keep", pointer_type()), borrowed);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_TRUE(diagnostics.has_errors());
}

// Appending to the array a borrow names writes its header. The append was not a
// store, so it never reached the conflict check.
TEST(BorrowFlowTest, AppendingToABorrowedArrayConflicts) {
  tir::Function function("append_borrowed", Type::i64_type());
  const tir::Value array = function.allocate_value(pointer_type());
  function.add_parameter("array", pointer_type(), array);
  const tir::Value borrowed =
      address_of(function, array, ValueOwnership::Borrowed);
  borrow(function, borrowed, array, /*mutable_access=*/false);
  tir::Op append;
  append.kind = tir::OpKind::ArrayAppend;
  append.lhs = array;
  append.operand = constant_int(function, Type::i64_type());
  append.result = function.allocate_value(Type::i64_type());
  function.add_operation(append);
  // The borrow is still in use, so it restricts the append.
  store(function, alloca_slot(function, "keep", pointer_type()), borrowed);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_TRUE(diagnostics.has_errors());
}

// An element pointer addresses storage inside the object its base names, so the
// borrow of the object is still in use while the element pointer is, and a write
// to the object conflicts even though the borrow value is not named again.
TEST(BorrowFlowTest, AnElementPointerKeepsItsBorrowLive) {
  tir::Function function("element_pointer", Type::i64_type());
  const tir::Value owner = alloca_slot(function, "x", Type::i64_type());
  const tir::Value borrowed =
      address_of(function, owner, ValueOwnership::Borrowed);
  borrow(function, borrowed, owner, /*mutable_access=*/false);
  tir::Op element;
  element.kind = tir::OpKind::GetElementPtr;
  element.lhs = borrowed;
  element.string_value = "field";
  element.result = function.allocate_value(pointer_type());
  function.add_operation(element);
  // The write comes while the element pointer still names the storage.
  store(function, owner, constant_int(function, Type::i64_type()));
  store(function, alloca_slot(function, "keep", pointer_type()), element.result);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_TRUE(diagnostics.has_errors());
}

// A struct that packs a borrowed value holds that borrow wherever the struct
// goes, so packing it does not end the borrow's use.
TEST(BorrowFlowTest, APackedBorrowStaysLiveThroughTheAggregate) {
  tir::Function function("packed_borrow", Type::i64_type());
  const tir::Value owner = alloca_slot(function, "x", Type::i64_type());
  const tir::Value borrowed =
      address_of(function, owner, ValueOwnership::Borrowed);
  borrow(function, borrowed, owner, /*mutable_access=*/false);
  const Type pair = Type::struct_type(
      "Pair", {{"pointer", pointer_type()}, {"count", Type::i64_type()}});
  tir::Op pack;
  pack.kind = tir::OpKind::AggregatePack;
  pack.result = function.allocate_value(pair);
  pack.aggregate_elements.push_back(borrowed);
  pack.aggregate_elements.push_back(constant_int(function, Type::i64_type()));
  function.add_operation(pack);
  // The write comes while the aggregate still holds the borrow.
  store(function, owner, constant_int(function, Type::i64_type()));
  store(function, alloca_slot(function, "keep", pair), pack.result);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_TRUE(diagnostics.has_errors());
}

// Moving one field out of an aggregate invalidates only that storage path. A
// later borrow of a disjoint field of the same owner is still valid.
TEST(BorrowFlowTest, MovingAFieldKeepsDisjointFieldBorrowable) {
  tir::Function function("disjoint_after_move", Type::i64_type());
  const tir::Value owner = alloca_slot(function, "b", box_type());
  const tir::Value field_p = field_pointer(function, owner, "p");
  const tir::Value loaded = load(function, field_p);
  move_value(function, loaded);
  const tir::Value field_tag = field_pointer(function, owner, "tag");
  const tir::Value address =
      address_of(function, field_tag, ValueOwnership::Borrowed);
  borrow_path(function, address, field_tag, "b.tag",
              /*mutable_access=*/false);
  end_borrow(function, address);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_TRUE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_FALSE(diagnostics.has_errors());
}

// Reinitializing the exact moved field restores its storage path, so a borrow
// of that field after the store is valid again.
TEST(BorrowFlowTest, ReinitializingAMovedFieldRestoresItsBorrow) {
  tir::Function function("reinit_restores", Type::i64_type());
  const tir::Value owner = alloca_slot(function, "b", box_type());
  const tir::Value field_p = field_pointer(function, owner, "p");
  const tir::Value loaded = load(function, field_p);
  move_value(function, loaded);
  store(function, field_p, constant_int(function, pointer_type()));
  const tir::Value address =
      address_of(function, field_p, ValueOwnership::Borrowed);
  borrow_path(function, address, field_p, "b.p", /*mutable_access=*/false);
  end_borrow(function, address);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_TRUE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_FALSE(diagnostics.has_errors());
}

// Storing one field does not restore an owner whose whole storage was moved.
// The ancestor path stays invalid, so borrowing any field is still rejected.
TEST(BorrowFlowTest, StoringAFieldDoesNotClearWholeOwnerInvalidation) {
  tir::Function function("partial_restore_stays_invalid", Type::i64_type());
  const tir::Value owner = alloca_slot(function, "b", box_type());
  const tir::Value loaded = load(function, owner);
  move_value(function, loaded);
  const tir::Value field_p = field_pointer(function, owner, "p");
  store(function, field_p, constant_int(function, pointer_type()));
  const tir::Value field_tag = field_pointer(function, owner, "tag");
  const tir::Value address =
      address_of(function, field_tag, ValueOwnership::Borrowed);
  borrow_path(function, address, field_tag, "b.tag",
              /*mutable_access=*/false);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_TRUE(diagnostics.has_errors());
}

// A function without any borrow operations has no borrow aliases, so the
// liveness fixed point is skipped. It must still verify a body with many
// values instead of dropping the structural walk.
TEST(BorrowFlowTest, BorrowFreeFunctionWithManyValuesVerifies) {
  tir::Function function("many_values", Type::i64_type());
  tir::Value last;
  for (int i = 0; i < 300; ++i)
    last = constant_int(function, Type::i64_type());
  return_value(function, last);

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_TRUE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_FALSE(diagnostics.has_errors());
}

// Liveness sets cover every value id in the function. With more than one
// bitset word, an alias loaded on one branch must still be seen as live at the
// write in the merged block so the conflict is reported.
TEST(BorrowFlowTest, LivenessTracksBorrowPastTheFirstBitsetWord) {
  tir::Function function("wide_liveness", Type::i64_type());
  for (int i = 0; i < 90; ++i)
    constant_int(function, Type::i64_type());
  const tir::Value owner = alloca_slot(function, "x", Type::i64_type());
  const tir::Value slot = alloca_slot(function, "view", pointer_type());
  const int borrow_path = function.allocate_label();
  const int clear_path = function.allocate_label();
  const int merged = function.allocate_label();
  branch_cond(function, constant_int(function, Type::bool_type()), borrow_path,
              clear_path);

  tir::Op enter_borrow_path;
  enter_borrow_path.kind = tir::OpKind::Label;
  enter_borrow_path.label_id = borrow_path;
  function.add_operation(enter_borrow_path);
  const tir::Value active =
      address_of(function, owner, ValueOwnership::Borrowed);
  borrow(function, active, owner, /*mutable_access=*/true);
  store(function, slot, active);
  branch(function, merged);

  tir::Op enter_clear_path;
  enter_clear_path.kind = tir::OpKind::Label;
  enter_clear_path.label_id = clear_path;
  function.add_operation(enter_clear_path);
  branch(function, merged);

  tir::Op enter_merged;
  enter_merged.kind = tir::OpKind::Label;
  enter_merged.label_id = merged;
  function.add_operation(enter_merged);
  const tir::Value loaded = load(function, slot);
  store(function, owner, constant_int(function, Type::i64_type()));
  store(function, alloca_slot(function, "keep", pointer_type()), loaded);
  return_value(function, constant_int(function, Type::i64_type()));

  tir::Module module;
  DiagnosticEngine diagnostics;
  ASSERT_FALSE(verify_borrow_flow(function, module, diagnostics));
  ASSERT_TRUE(diagnostics.has_errors());
}
