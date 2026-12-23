#include "test_harness.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

#include "nirqoba/runtime/atomic.h"

TEST(AtomicTest, LoadStoreExchangeAcrossWidths) {
  uint8_t u8 = 0;
  nrq_atomic_store(&u8, 1, 0xa5u, NRQ_ATOMIC_RELEASE);
  ASSERT_EQ(nrq_atomic_load(&u8, 1, NRQ_ATOMIC_ACQUIRE), uint64_t{0xa5});
  ASSERT_EQ(nrq_atomic_exchange(&u8, 1, 0x3cu, NRQ_ATOMIC_ACQ_REL),
            uint64_t{0xa5});
  ASSERT_EQ(u8, uint8_t{0x3c});

  uint16_t u16 = 0;
  nrq_atomic_store(&u16, 2, 0xbeefu, NRQ_ATOMIC_RELAXED);
  ASSERT_EQ(nrq_atomic_load(&u16, 2, NRQ_ATOMIC_SEQ_CST), uint64_t{0xbeef});
  ASSERT_EQ(nrq_atomic_exchange(&u16, 2, 0x1234u, NRQ_ATOMIC_SEQ_CST),
            uint64_t{0xbeef});
  ASSERT_EQ(u16, uint16_t{0x1234});

  uint32_t u32 = 0;
  nrq_atomic_store(&u32, 4, 0xdeadbeefu, NRQ_ATOMIC_RELEASE);
  ASSERT_EQ(nrq_atomic_load(&u32, 4, NRQ_ATOMIC_CONSUME), uint64_t{0xdeadbeef});
  ASSERT_EQ(nrq_atomic_exchange(&u32, 4, 7u, NRQ_ATOMIC_ACQ_REL), uint64_t{0xdeadbeef});
  ASSERT_EQ(u32, uint32_t{7});

  uint64_t u64 = 0;
  nrq_atomic_store(&u64, 8, 0x0123456789abcdefull, NRQ_ATOMIC_SEQ_CST);
  ASSERT_EQ(nrq_atomic_load(&u64, 8, NRQ_ATOMIC_SEQ_CST),
            uint64_t{0x0123456789abcdefull});
  ASSERT_EQ(nrq_atomic_exchange(&u64, 8, 42ull, NRQ_ATOMIC_ACQ_REL),
            uint64_t{0x0123456789abcdefull});
  ASSERT_EQ(u64, uint64_t{42});
}

TEST(AtomicTest, CompareExchangeSucceedsAndFails) {
  uint32_t value = 10;
  // Failure: expected (11) does not match; location is unchanged and the
  // observed value is returned.
  ASSERT_EQ(nrq_atomic_compare_exchange(&value, 4, 11, 99, NRQ_ATOMIC_SEQ_CST,
                                        NRQ_ATOMIC_ACQUIRE),
            uint64_t{10});
  ASSERT_EQ(value, uint32_t{10});

  // Success: expected matches, desired is stored, previous value returned.
  ASSERT_EQ(nrq_atomic_compare_exchange(&value, 4, 10, 99, NRQ_ATOMIC_ACQ_REL,
                                        NRQ_ATOMIC_RELAXED),
            uint64_t{10});
  ASSERT_EQ(value, uint32_t{99});

  uint8_t byte = 7;
  ASSERT_EQ(nrq_atomic_compare_exchange(&byte, 1, 7, 8, NRQ_ATOMIC_SEQ_CST,
                                        NRQ_ATOMIC_RELAXED),
            uint64_t{7});
  ASSERT_EQ(byte, uint8_t{8});

  uint16_t half = 0xffff;
  ASSERT_EQ(nrq_atomic_compare_exchange(&half, 2, 0xffff, 0, NRQ_ATOMIC_SEQ_CST,
                                        NRQ_ATOMIC_RELAXED),
            uint64_t{0xffff});
  ASSERT_EQ(half, uint16_t{0});

  uint64_t wide = 0xffffffffffffffffull;
  ASSERT_EQ(nrq_atomic_compare_exchange(&wide, 8, 0xffffffffffffffffull, 1,
                                        NRQ_ATOMIC_SEQ_CST, NRQ_ATOMIC_RELAXED),
            uint64_t{0xffffffffffffffffull});
  ASSERT_EQ(wide, uint64_t{1});
}

TEST(AtomicTest, FetchOperationsReturnPreviousValue) {
  uint32_t value = 20;
  ASSERT_EQ(nrq_atomic_fetch_add(&value, 4, 5, NRQ_ATOMIC_RELAXED), uint64_t{20});
  ASSERT_EQ(value, uint32_t{25});
  ASSERT_EQ(nrq_atomic_fetch_sub(&value, 4, 7, NRQ_ATOMIC_RELAXED), uint64_t{25});
  ASSERT_EQ(value, uint32_t{18});

  uint32_t bits = 0x0f0f;
  ASSERT_EQ(nrq_atomic_fetch_or(&bits, 4, 0xf000u, NRQ_ATOMIC_RELAXED),
            uint64_t{0x0f0f});
  ASSERT_EQ(bits, uint32_t{0xff0f});
  ASSERT_EQ(nrq_atomic_fetch_and(&bits, 4, 0x0f00u, NRQ_ATOMIC_RELAXED),
            uint64_t{0xff0f});
  ASSERT_EQ(bits, uint32_t{0x0f00});
  ASSERT_EQ(nrq_atomic_fetch_xor(&bits, 4, 0xffffu, NRQ_ATOMIC_RELAXED),
            uint64_t{0x0f00});
  ASSERT_EQ(bits, uint32_t{0xf0ff});

  uint8_t byte = 250;
  ASSERT_EQ(nrq_atomic_fetch_add(&byte, 1, 10, NRQ_ATOMIC_RELAXED), uint64_t{250});
  // Wraps modulo 2^8 as raw bits.
  ASSERT_EQ(byte, uint8_t{4});

  uint16_t half = 1;
  ASSERT_EQ(nrq_atomic_fetch_sub(&half, 2, 2, NRQ_ATOMIC_RELAXED), uint64_t{1});
  ASSERT_EQ(half, uint16_t{0xffff});

  uint64_t wide = 1ull << 40;
  ASSERT_EQ(nrq_atomic_fetch_add(&wide, 8, 1ull << 40, NRQ_ATOMIC_RELAXED),
            uint64_t{1ull << 40});
  ASSERT_EQ(wide, uint64_t{1ull << 41});
}

TEST(AtomicTest, LockFreeQueriesAndFences) {
  ASSERT_EQ(nrq_atomic_is_lock_free(1), int32_t{1});
  ASSERT_EQ(nrq_atomic_is_lock_free(2), int32_t{1});
  ASSERT_EQ(nrq_atomic_is_lock_free(4), int32_t{1});
  ASSERT_EQ(nrq_atomic_is_lock_free(8), int32_t{1});
  ASSERT_EQ(nrq_atomic_is_lock_free(3), int32_t{0});
  ASSERT_EQ(nrq_atomic_is_lock_free(16), int32_t{0});

  nrq_atomic_fence(NRQ_ATOMIC_ACQUIRE);
  nrq_atomic_fence(NRQ_ATOMIC_RELEASE);
  nrq_atomic_fence(NRQ_ATOMIC_ACQ_REL);
  nrq_atomic_fence(NRQ_ATOMIC_SEQ_CST);
}

TEST(AtomicTest, RejectsZeroWidth) {
  uint64_t value = 0;
  EXPECT_FATAL(nrq_atomic_load(&value, 0, NRQ_ATOMIC_RELAXED));
}

TEST(AtomicTest, RejectsNonPowerOfTwoWidths) {
  uint64_t value = 0;
  EXPECT_FATAL(nrq_atomic_store(&value, 3, 1, NRQ_ATOMIC_RELAXED));
  EXPECT_FATAL(nrq_atomic_exchange(&value, 5, 1, NRQ_ATOMIC_RELAXED));
  EXPECT_FATAL(nrq_atomic_fetch_add(&value, 16, 1, NRQ_ATOMIC_RELAXED));
  EXPECT_FATAL(nrq_atomic_compare_exchange(&value, 6, 0, 1,
                                           NRQ_ATOMIC_SEQ_CST,
                                           NRQ_ATOMIC_RELAXED));
}

TEST(AtomicTest, RejectsNullAndMisalignedAddresses) {
  EXPECT_FATAL(nrq_atomic_load(nullptr, 4, NRQ_ATOMIC_RELAXED));
  alignas(8) uint8_t storage[16] = {};
  EXPECT_FATAL(nrq_atomic_load(storage + 1, 2, NRQ_ATOMIC_RELAXED));
  EXPECT_FATAL(nrq_atomic_store(storage + 2, 4, 1, NRQ_ATOMIC_RELAXED));
  EXPECT_FATAL(nrq_atomic_exchange(storage + 4, 8, 1, NRQ_ATOMIC_RELAXED));
  EXPECT_FATAL(nrq_atomic_fetch_or(storage + 1, 2, 1, NRQ_ATOMIC_RELAXED));
  EXPECT_FATAL(nrq_atomic_compare_exchange(storage + 2, 4, 0, 1,
                                           NRQ_ATOMIC_SEQ_CST,
                                           NRQ_ATOMIC_RELAXED));
}

TEST(AtomicTest, RejectsLoadOrderingsThatStore) {
  uint32_t value = 0;
  EXPECT_FATAL(nrq_atomic_load(&value, 4, NRQ_ATOMIC_RELEASE));
  EXPECT_FATAL(nrq_atomic_load(&value, 4, NRQ_ATOMIC_ACQ_REL));
}

TEST(AtomicTest, RejectsStoreOrderingsThatLoad) {
  uint32_t value = 0;
  EXPECT_FATAL(nrq_atomic_store(&value, 4, 1, NRQ_ATOMIC_CONSUME));
  EXPECT_FATAL(nrq_atomic_store(&value, 4, 1, NRQ_ATOMIC_ACQUIRE));
  EXPECT_FATAL(nrq_atomic_store(&value, 4, 1, NRQ_ATOMIC_ACQ_REL));
}

TEST(AtomicTest, RejectsUnknownMemoryOrderings) {
  uint32_t value = 0;
  EXPECT_FATAL(nrq_atomic_load(&value, 4, -1));
  EXPECT_FATAL(nrq_atomic_store(&value, 4, 1, 6));
  EXPECT_FATAL(nrq_atomic_exchange(&value, 4, 1, 7));
  EXPECT_FATAL(nrq_atomic_fetch_xor(&value, 4, 1, 100));
  nrq_atomic_fence(NRQ_ATOMIC_SEQ_CST);
  EXPECT_FATAL(nrq_atomic_fence(NRQ_ATOMIC_CONSUME));
  EXPECT_FATAL(nrq_atomic_fence(9));
}

TEST(AtomicTest, RejectsInvalidCompareExchangeFailureOrderings) {
  uint32_t value = 5;
  // Failure ordering can never ask to store.
  EXPECT_FATAL(nrq_atomic_compare_exchange(&value, 4, 5, 9,
                                           NRQ_ATOMIC_SEQ_CST,
                                           NRQ_ATOMIC_RELEASE));
  EXPECT_FATAL(nrq_atomic_compare_exchange(&value, 4, 5, 9,
                                           NRQ_ATOMIC_SEQ_CST,
                                           NRQ_ATOMIC_ACQ_REL));
  // Failure ordering may not be stronger than the success ordering.
  EXPECT_FATAL(nrq_atomic_compare_exchange(&value, 4, 5, 9,
                                           NRQ_ATOMIC_RELAXED,
                                           NRQ_ATOMIC_ACQUIRE));
  EXPECT_FATAL(nrq_atomic_compare_exchange(&value, 4, 5, 9,
                                           NRQ_ATOMIC_ACQUIRE,
                                           NRQ_ATOMIC_SEQ_CST));
  // Invalid failure ordering is diagnosed even when expected is out of width
  // and the operation would otherwise take the mismatch path.
  EXPECT_FATAL({
    uint8_t byte = 5;
    (void)nrq_atomic_compare_exchange(&byte, 1, 0x105, 9,
                                      NRQ_ATOMIC_SEQ_CST,
                                      NRQ_ATOMIC_RELEASE);
  });
}

TEST(AtomicTest, CompareExchangeAcceptsFailureOrderAtOrBelowSuccess) {
  uint32_t value = 5;
  // consume failure is normalized to acquire, which equals an acquire success.
  ASSERT_EQ(nrq_atomic_compare_exchange(&value, 4, 5, 6, NRQ_ATOMIC_ACQUIRE,
                                        NRQ_ATOMIC_CONSUME),
            uint64_t{5});
  ASSERT_EQ(value, uint32_t{6});
  ASSERT_EQ(nrq_atomic_compare_exchange(&value, 4, 7, 8, NRQ_ATOMIC_SEQ_CST,
                                        NRQ_ATOMIC_ACQUIRE),
            uint64_t{6});
  ASSERT_EQ(value, uint32_t{6});
  ASSERT_EQ(nrq_atomic_compare_exchange(&value, 4, 6, 8, NRQ_ATOMIC_SEQ_CST,
                                        NRQ_ATOMIC_SEQ_CST),
            uint64_t{6});
  ASSERT_EQ(value, uint32_t{8});
}

TEST(AtomicTest, ConcurrentFetchAddIsAtomic) {
  uint64_t counter = 0;
  std::atomic<bool> go{false};
  std::vector<std::thread> workers;
  for (int worker = 0; worker < 4; ++worker) {
    workers.emplace_back([&] {
      while (!go.load(std::memory_order_acquire)) {
      }
      for (int i = 0; i < 5000; ++i) {
        nrq_atomic_fetch_add(&counter, 8, 1, NRQ_ATOMIC_RELAXED);
      }
    });
  }
  go.store(true, std::memory_order_release);
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(counter, uint64_t{20000});
}

TEST(AtomicTest, ConcurrentCompareExchangeFormsOneWinner) {
  uint32_t state = 0;
  std::atomic<int> winners{0};
  std::vector<std::thread> workers;
  for (int worker = 0; worker < 8; ++worker) {
    workers.emplace_back([&] {
      if (nrq_atomic_compare_exchange(&state, 4, 0, 1, NRQ_ATOMIC_ACQ_REL,
                                      NRQ_ATOMIC_ACQUIRE) == 0) {
        winners.fetch_add(1, std::memory_order_relaxed);
      }
    });
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(state, uint32_t{1});
  ASSERT_EQ(winners.load(std::memory_order_relaxed), 1);
}

TEST(AtomicTest, CompareExchangeRejectsOutOfWidthExpected) {
  uint8_t byte = 5;
  // An expected value with bits outside the location's width can never equal
  // the zero-extended previous value, so no exchange may take place.
  ASSERT_EQ(nrq_atomic_compare_exchange(&byte, 1, 0x105, 9, NRQ_ATOMIC_SEQ_CST,
                                        NRQ_ATOMIC_SEQ_CST),
            uint64_t{5});
  ASSERT_EQ(byte, uint8_t{5});

  uint16_t half = 7;
  ASSERT_EQ(nrq_atomic_compare_exchange(&half, 2, 0x10007, 9, NRQ_ATOMIC_SEQ_CST,
                                        NRQ_ATOMIC_ACQUIRE),
            uint64_t{7});
  ASSERT_EQ(half, uint16_t{7});

  uint32_t word = 11;
  ASSERT_EQ(nrq_atomic_compare_exchange(&word, 4, 0x10000000bull, 9,
                                        NRQ_ATOMIC_ACQ_REL, NRQ_ATOMIC_RELAXED),
            uint64_t{11});
  ASSERT_EQ(word, uint32_t{11});
}
