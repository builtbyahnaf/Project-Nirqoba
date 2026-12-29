// Branch states now transfer the scope stack instead of copying it in place.
// These tests pin the semantics of the transfer helpers: copies are independent,
// take_state() empties the source, and a taken state can be restored and grown.

#include "test_harness.h"

#include "nirqoba/Common/Type.h"
#include "nirqoba/Sema/SymbolTable.h"

using nirq::BindingKind;
using nirq::SourceLocation;
using nirq::Symbol;
using nirq::SymbolTable;
using nirq::Type;

namespace {

Symbol make_symbol(const std::string& name) {
  return Symbol{name, Type::int_type(), BindingKind::Var, SourceLocation{}};
}

void declare(SymbolTable& table, const std::string& name) {
  ASSERT_TRUE(table.declare(make_symbol(name)));
}

}  // namespace

TEST(SymbolTableTest, CopyAndMoveKeepVisibleBindings) {
  SymbolTable original;
  original.push_scope();
  declare(original, "outer");
  original.push_scope();
  declare(original, "inner");

  SymbolTable copy = original;
  ASSERT_NE(copy.lookup("outer"), nullptr);
  ASSERT_NE(copy.lookup("inner"), nullptr);

  // Changing the copy must not leak into the source or the other way round.
  copy.mark_name_moved("outer");
  ASSERT_FALSE(original.lookup("outer")->moved);
  ASSERT_TRUE(copy.lookup("outer")->moved);

  SymbolTable moved = std::move(original);
  ASSERT_NE(moved.lookup("outer"), nullptr);
  ASSERT_NE(moved.lookup("inner"), nullptr);
  ASSERT_TRUE(moved.lookup("outer")->moved == false);
}

TEST(SymbolTableTest, TakeStateEmptiesSourceAndCanBeRestored) {
  SymbolTable table;
  table.push_scope();
  declare(table, "x");

  SymbolTable taken = table.take_state();
  ASSERT_EQ(table.lookup("x"), nullptr);
  ASSERT_NE(taken.lookup("x"), nullptr);

  // The emptied table is still a valid, growable scope stack.
  table.push_scope();
  declare(table, "branch_local");
  ASSERT_NE(table.lookup("branch_local"), nullptr);
  ASSERT_EQ(table.lookup("x"), nullptr);
  table.pop_scope();

  // Restoring the taken state brings the saved binding back and lets the next
  // nested block push a scope without disturbing it.
  table = std::move(taken);
  ASSERT_NE(table.lookup("x"), nullptr);
  table.push_scope();
  declare(table, "restored_local");
  ASSERT_NE(table.lookup("x"), nullptr);
  ASSERT_NE(table.lookup("restored_local"), nullptr);
}

TEST(SymbolTableTest, CopyAssignmentIsIndependentForBranchMerges) {
  SymbolTable incoming;
  incoming.push_scope();
  declare(incoming, "owner");

  SymbolTable branch = incoming;
  branch.mark_name_moved("owner");

  const SymbolTable other = incoming;
  branch.merge_conditional_ownership(incoming, other);
  ASSERT_TRUE(branch.lookup("owner") != nullptr);
  ASSERT_FALSE(incoming.lookup("owner")->moved);
}

TEST(SymbolTableTest, ReleasedFieldInvalidatesContainingSubaggregates) {
  SymbolTable table;
  table.push_scope();
  declare(table, "root");

  table.mark_field_released("root", ".inner.buffer");
  ASSERT_TRUE(table.field_is_released("root", ".inner.buffer"));
  ASSERT_TRUE(table.field_is_released("root", ".inner"));
  ASSERT_TRUE(table.field_is_released("root", ""));
  ASSERT_FALSE(table.field_is_released("root", ".inner.other"));
  ASSERT_FALSE(table.field_is_released("root", ".inner2"));

  // Releasing an ancestor still invalidates descendant projections.
  table.mark_field_released("root", ".outer");
  ASSERT_TRUE(table.field_is_released("root", ".outer.buffer"));

  // Tuple and fixed-array paths follow the same boundary rules.
  declare(table, "values");
  table.mark_field_released("values", ".0.1");
  ASSERT_TRUE(table.field_is_released("values", ".0"));
  ASSERT_FALSE(table.field_is_released("values", ".1"));
  ASSERT_FALSE(table.field_is_released("values", ".0.0"));

  declare(table, "items");
  table.mark_field_released("items", ".items.[0].buffer");
  ASSERT_TRUE(table.field_is_released("items", ".items.[0]"));
  ASSERT_TRUE(table.field_is_released("items", ".items"));
  ASSERT_FALSE(table.field_is_released("items", ".items.[1]"));
  ASSERT_FALSE(table.field_is_released("items", ".items.[10]"));

  // Clearing a subtree also clears released descendants.
  table.clear_field_moved("items", ".items.[0]");
  ASSERT_FALSE(table.field_is_released("items", ".items.[0].buffer"));
  ASSERT_FALSE(table.field_is_released("items", ".items.[0]"));
}
