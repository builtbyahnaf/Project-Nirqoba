#include "test_harness.h"

#include <cstdint>
#include <limits>

#include "nirqoba/runtime/resilience.h"

namespace {

NrqDeadline present_deadline(int64_t ns) {
  NrqDeadline d{};
  d.deadline_ns = ns;
  d.flags = NRQ_RESILIENCE_DEADLINE_FLAG_HAS;
  return d;
}

}  // namespace

TEST(ResilienceDeadlineTest, MonotonicClockAdvances) {
  int64_t first = 0;
  int64_t second = 0;
  ASSERT_EQ(nrq_resilience_monotonic_ns(&first), int32_t{0});
  ASSERT_EQ(nrq_resilience_monotonic_ns(&second), int32_t{0});
  ASSERT_TRUE(first > 0);
  ASSERT_TRUE(second >= first);
  ASSERT_EQ(nrq_resilience_monotonic_ns(nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_available(), int32_t{1});
  ASSERT_TRUE(nrq_resilience_guarantees() != 0u);
}

TEST(ResilienceDeadlineTest, NoneSpellingAndQueries) {
  NrqDeadline d{};
  d.flags = 99;
  ASSERT_EQ(nrq_deadline_none(nullptr), -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_deadline_none(&d), int32_t{0});
  ASSERT_EQ(d.flags, uint32_t{0});
  ASSERT_EQ(d.deadline_ns, int64_t{0});
  ASSERT_EQ(d.reserved, uint32_t{0});
  ASSERT_EQ(nrq_deadline_remaining_ms(&d), int64_t{-1});
  ASSERT_EQ(nrq_deadline_expired(&d), int32_t{0});
  ASSERT_EQ(nrq_deadline_remaining_ms(nullptr), int64_t{-2});
  ASSERT_EQ(nrq_deadline_expired(nullptr), -NRQ_RESILIENCE_ERR_INVALID);
}

TEST(ResilienceDeadlineTest, AfterMsSaturatesWithoutOverflow) {
  NrqDeadline small{};
  ASSERT_EQ(nrq_deadline_after_ms(40, &small), int32_t{0});
  ASSERT_EQ(small.flags, uint32_t{NRQ_RESILIENCE_DEADLINE_FLAG_HAS});
  ASSERT_TRUE(small.deadline_ns > 0);
  const int64_t remaining = nrq_deadline_remaining_ms(&small);
  ASSERT_TRUE(remaining > 0 && remaining <= 40);

  NrqDeadline huge{};
  ASSERT_EQ(nrq_deadline_after_ms(std::numeric_limits<int64_t>::max(), &huge),
            int32_t{0});
  ASSERT_EQ(huge.flags, uint32_t{NRQ_RESILIENCE_DEADLINE_FLAG_HAS});
  ASSERT_EQ(huge.deadline_ns, std::numeric_limits<int64_t>::max());
  ASSERT_TRUE(nrq_deadline_remaining_ms(&huge) > 0);
  ASSERT_EQ(nrq_deadline_expired(&huge), int32_t{0});

  ASSERT_EQ(nrq_deadline_after_ms(-1, &small),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_deadline_after_ms(10, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
}

TEST(ResilienceDeadlineTest, FromNsAndInherit) {
  NrqDeadline d{};
  ASSERT_EQ(nrq_deadline_from_ns(-1, &d), -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_deadline_from_ns(0, &d), int32_t{0});
  ASSERT_EQ(d.flags, uint32_t{NRQ_RESILIENCE_DEADLINE_FLAG_HAS});
  ASSERT_EQ(d.deadline_ns, int64_t{0});
  ASSERT_EQ(nrq_deadline_expired(&d), int32_t{1});
  ASSERT_EQ(nrq_deadline_remaining_ms(&d), int64_t{0});

  NrqDeadline parent{};
  ASSERT_EQ(nrq_deadline_from_ns(5000, &parent), int32_t{0});
  NrqDeadline inherited{};
  ASSERT_EQ(nrq_deadline_inherit(&parent, &inherited), int32_t{0});
  ASSERT_EQ(inherited.flags, parent.flags);
  ASSERT_EQ(inherited.deadline_ns, parent.deadline_ns);
  // A null parent means no inherited bound; it produces a present-none value.
  ASSERT_EQ(nrq_deadline_inherit(nullptr, &inherited), int32_t{0});
  ASSERT_EQ(inherited.flags, uint32_t{0});
  ASSERT_EQ(nrq_deadline_inherit(&parent, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
}

TEST(ResilienceDeadlineTest, NarrowNeverExtendsParent) {
  NrqDeadline parent{};
  ASSERT_EQ(nrq_deadline_after_ms(1000, &parent), int32_t{0});

  NrqDeadline longer{};
  ASSERT_EQ(nrq_deadline_narrow_ms(&parent, 5000, &longer), int32_t{0});
  ASSERT_EQ(longer.deadline_ns, parent.deadline_ns);

  NrqDeadline shorter{};
  ASSERT_EQ(nrq_deadline_narrow_ms(&parent, 10, &shorter), int32_t{0});
  ASSERT_TRUE(shorter.deadline_ns <= parent.deadline_ns);
  ASSERT_TRUE(shorter.flags == NRQ_RESILIENCE_DEADLINE_FLAG_HAS);

  NrqDeadline none{};
  ASSERT_EQ(nrq_deadline_none(&none), int32_t{0});
  NrqDeadline from_none{};
  ASSERT_EQ(nrq_deadline_narrow_ms(&none, 1000, &from_none), int32_t{0});
  ASSERT_EQ(from_none.flags, uint32_t{NRQ_RESILIENCE_DEADLINE_FLAG_HAS});

  NrqDeadline expired = present_deadline(1);
  NrqDeadline after_expired{};
  ASSERT_EQ(nrq_deadline_narrow_ms(&expired, 5000, &after_expired),
            int32_t{0});
  ASSERT_EQ(after_expired.deadline_ns, int64_t{1});
  ASSERT_EQ(nrq_deadline_expired(&after_expired), int32_t{1});

  ASSERT_EQ(nrq_deadline_narrow_ms(&parent, -1, &shorter),
            -NRQ_RESILIENCE_ERR_INVALID);
  NrqDeadline no_parent{};
  ASSERT_EQ(nrq_deadline_narrow_ms(nullptr, 10, &no_parent), int32_t{0});
  ASSERT_EQ(no_parent.flags, uint32_t{NRQ_RESILIENCE_DEADLINE_FLAG_HAS});
  ASSERT_EQ(nrq_deadline_narrow_ms(nullptr, -1, &no_parent),
            -NRQ_RESILIENCE_ERR_INVALID);
}

TEST(ResilienceDeadlineTest, NarrowTwoDeadlines) {
  NrqDeadline a = present_deadline(100);
  NrqDeadline b = present_deadline(200);
  NrqDeadline none{};
  ASSERT_EQ(nrq_deadline_none(&none), int32_t{0});
  NrqDeadline out{};
  ASSERT_EQ(nrq_deadline_narrow(&a, &b, &out), int32_t{0});
  ASSERT_EQ(out.deadline_ns, int64_t{100});
  ASSERT_EQ(nrq_deadline_narrow(&b, &a, &out), int32_t{0});
  ASSERT_EQ(out.deadline_ns, int64_t{100});
  ASSERT_EQ(nrq_deadline_narrow(&none, &b, &out), int32_t{0});
  ASSERT_EQ(out.deadline_ns, int64_t{200});
  ASSERT_EQ(nrq_deadline_narrow(&a, &none, &out), int32_t{0});
  ASSERT_EQ(out.deadline_ns, int64_t{100});
  ASSERT_EQ(nrq_deadline_narrow(&none, &none, &out), int32_t{0});
  ASSERT_EQ(out.flags, uint32_t{0});
  ASSERT_EQ(nrq_deadline_narrow(nullptr, &b, &out), int32_t{0});
  ASSERT_EQ(out.deadline_ns, int64_t{200});
  ASSERT_EQ(nrq_deadline_narrow(&a, nullptr, &out), int32_t{0});
  ASSERT_EQ(out.deadline_ns, int64_t{100});
  ASSERT_EQ(nrq_deadline_narrow(nullptr, nullptr, &out), int32_t{0});
  ASSERT_EQ(out.flags, uint32_t{0});
  ASSERT_EQ(nrq_deadline_narrow(&a, nullptr, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  NrqDeadline invalid = present_deadline(10);
  invalid.reserved = 7;
  ASSERT_EQ(nrq_deadline_narrow(&invalid, &b, &out),
            -NRQ_RESILIENCE_ERR_INVALID);
}

TEST(ResilienceDeadlineTest, InvalidFieldsAreRejected) {
  NrqDeadline bad = present_deadline(100);
  bad.reserved = 1;
  ASSERT_EQ(nrq_deadline_remaining_ms(&bad), int64_t{-2});
  ASSERT_EQ(nrq_deadline_expired(&bad), -NRQ_RESILIENCE_ERR_INVALID);
  NrqDeadline bad_flags{};
  bad_flags.deadline_ns = 100;
  bad_flags.flags = 4;
  ASSERT_EQ(nrq_deadline_remaining_ms(&bad_flags), int64_t{-2});
  NrqDeadline negative{};
  negative.deadline_ns = -5;
  negative.flags = NRQ_RESILIENCE_DEADLINE_FLAG_HAS;
  ASSERT_EQ(nrq_deadline_remaining_ms(&negative), int64_t{-2});
  ASSERT_EQ(nrq_deadline_expired(&negative), -NRQ_RESILIENCE_ERR_INVALID);
}
