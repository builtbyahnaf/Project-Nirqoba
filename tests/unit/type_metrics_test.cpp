// Chi-5b-i-b-2a: frontend type metrics.
//
// The dynamic array initializer needs an element size and alignment to emit its
// allocator call, and the value itself must be three words. This pins the numbers
// the lowering will use, and pins the refusal case: a type whose layout is not
// fixed reports zero rather than a plausible-looking wrong answer.

#include "test_harness.h"

#include "nirqoba/Common/Type.h"
#include "nirqoba/Lowering/DataLayout.h"

using nirq::Type;

TEST(TypeMetricsTest, ADynamicArrayIsThreeWordsAndPointerAligned) {
  const Type array = Type::dynamic_array_type(Type::int_type());
  ASSERT_EQ(array.byte_size(), 24u);
  ASSERT_EQ(array.alignment(), 8u);
}

TEST(TypeMetricsTest, APointerIsOneWord) {
  ASSERT_EQ(Type::pointer_type(Type::int_type()).byte_size(), 8u);
  ASSERT_EQ(Type::pointer_type(Type::int_type()).alignment(), 8u);
}

TEST(TypeMetricsTest, ScalarSizesAndAlignmentFollowTheirWidth) {
  ASSERT_EQ(Type::i8_type().byte_size(), 1u);
  ASSERT_EQ(Type::i8_type().alignment(), 1u);
  ASSERT_EQ(Type::i32_type().byte_size(), 4u);
  ASSERT_EQ(Type::i32_type().alignment(), 4u);
  ASSERT_EQ(Type::i64_type().byte_size(), 8u);
  ASSERT_EQ(Type::i64_type().alignment(), 8u);
  ASSERT_EQ(Type::int_type().byte_size(), 8u);
}

TEST(TypeMetricsTest, ACharIsItsFourByteI32Representation) {
  ASSERT_EQ(Type::char_type().byte_size(), 4u);
  ASSERT_EQ(Type::char_type().alignment(), 4u);
}

TEST(TypeMetricsTest, AnOwnedStringIsAWord) {
  ASSERT_EQ(Type::owned_string_type().byte_size(), 8u);
  ASSERT_EQ(Type::owned_string_type().alignment(), 8u);
}

TEST(TypeMetricsTest, SoaEqualityComparesTheStructItPresents) {
  const Type point = Type::struct_type("Point");
  const Type enemy = Type::struct_type("Enemy");
  ASSERT_TRUE(Type::soa_type(point) == Type::soa_type(point));
  ASSERT_FALSE(Type::soa_type(point) == Type::soa_type(enemy));
}

TEST(TypeMetricsTest, A24BitScalarUsesLlvmFourByteLayout) {
  ASSERT_EQ(Type::int24_type().byte_size(), 4u);
  ASSERT_EQ(Type::int24_type().alignment(), 4u);
  ASSERT_EQ(Type::float24_type().byte_size(), 4u);
  ASSERT_EQ(Type::float24_type().alignment(), 4u);
  ASSERT_EQ(Type::int12_type().byte_size(), 2u);
  ASSERT_EQ(Type::int12_type().alignment(), 2u);
  ASSERT_EQ(Type::float12_type().alignment(), 2u);
}

TEST(TypeMetricsTest, DataLayoutAgreesWithTypeMetricsFor24BitScalars) {
  ASSERT_EQ(nirq::type_size(Type::int24_type()), 4u);
  ASSERT_EQ(nirq::type_alignment(Type::int24_type()), 4u);
  ASSERT_EQ(nirq::type_size(Type::float24_type()), 4u);
  ASSERT_EQ(nirq::type_alignment(Type::float24_type()), 4u);
}

TEST(TypeMetricsTest, ATypeWithoutAFixedLayoutReportsZero) {
  // A tuple's size depends on its element list, which this metric does not walk;
  // answering zero keeps callers from treating an unknown layout as known.
  const Type tuple = Type::tuple_type({Type::int_type(), Type::i8_type()});
  ASSERT_EQ(tuple.byte_size(), 0u);
  ASSERT_EQ(tuple.alignment(), 0u);
  ASSERT_EQ(Type::error().byte_size(), 0u);
}

TEST(TypeMetricsTest, AMessageElementMustNotOwnItsReferent) {
  ASSERT_TRUE(Type::is_message_element(Type::int_type()));
  ASSERT_TRUE(Type::is_message_element(Type::pointer_type(Type::int_type())));
  ASSERT_TRUE(Type::is_message_element(
      Type::managed_pointer_type(Type::int_type())));
  ASSERT_FALSE(Type::is_message_element(
      Type::owned_pointer_type(Type::int_type())));
  ASSERT_FALSE(Type::is_message_element(
      Type::shared_pointer_type(Type::int_type())));
}

TEST(TypeMetricsTest, AnArenaPayloadRejectsManagedReferencesInsideContainers) {
  ASSERT_TRUE(nirq::arena_eligible_payload(
      Type::dynamic_array_type(Type::int_type())));
  ASSERT_FALSE(nirq::arena_eligible_payload(
      Type::dynamic_array_type(Type::shared_pointer_type(Type::int_type()))));
  ASSERT_FALSE(nirq::arena_eligible_payload(
      Type::owned_array_type(Type::managed_pointer_type(Type::int_type()))));
}

TEST(TypeMetricsTest, ACycleCountsOnlyCountedEdgesInsideTheLoop) {
  const Type a = Type::struct_type("A");
  const Type b = Type::struct_type("B");
  const Type c = Type::struct_type("C");
  nirq::StructFieldTable table;
  table["A"] = {{"b", Type::shared_pointer_type(b)}};
  table["B"] = {{"c", Type::owned_pointer_type(c)}};
  table["C"] = {{"b", Type::owned_pointer_type(b)}};
  // A -> shared B, then the B <-> C loop is unique owners only. The shared edge
  // entering the loop from outside must not make it a reference-count cycle.
  ASSERT_FALSE(nirq::is_structurally_cyclic(a, table));
  // Moving the reference count onto an edge inside the loop does close one.
  table["B"] = {{"c", Type::shared_pointer_type(c)}};
  ASSERT_TRUE(nirq::is_structurally_cyclic(a, table));
}
