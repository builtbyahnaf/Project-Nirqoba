#include "test_harness.h"

#include <cstdint>
#include <vector>

#include "nirqoba/runtime/readonly.h"

namespace {

struct Payload {
  std::int64_t a;
  std::int64_t b;
  std::int64_t c;
  std::int64_t d;
};

}  // namespace

TEST(ReadonlyRuntimeTest, CleanWorkingSharesSourceAndCopiesOnFirstWrite) {
  const std::int64_t base_handles = nrq_ro_live_handles();
  const std::int64_t base_bytes = nrq_ro_live_owned_bytes();
  std::uint64_t version = 0;
  Payload source{1, 2, 3, 4};
  void* handle = nrq_ro_create(&source, &version, sizeof(Payload));
  ASSERT_NE(handle, nullptr);
  ASSERT_EQ(static_cast<int>(nrq_ro_read_ptr(handle) == &source), 1);
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes);
  ASSERT_EQ(nrq_ro_has_changes(handle), 0);
  ASSERT_EQ(nrq_ro_updated(handle), 1);

  // A clean working value shares the source's live bytes.
  source.a = 10;
  ++version;
  ASSERT_EQ(static_cast<Payload*>(nrq_ro_read_ptr(handle))->a, 10);
  ASSERT_EQ(nrq_ro_updated(handle), 0);

  // The first write copies lazily and adopts the source version it copied.
  void* writable = nrq_ro_write_ptr(handle);
  ASSERT_TRUE(writable != nullptr);
  ASSERT_TRUE(writable != &source);
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes + std::int64_t(sizeof(Payload)));
  ASSERT_EQ(nrq_ro_has_changes(handle), 1);
  ASSERT_EQ(nrq_ro_updated(handle), 0);
  static_cast<Payload*>(writable)->a = 20;
  ASSERT_EQ(source.a, 10);

  ASSERT_EQ(nrq_ro_commit(handle), 1);
  ASSERT_EQ(source.a, 20);
  ASSERT_EQ(version, std::uint64_t{2});
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes);
  ASSERT_EQ(static_cast<Payload*>(nrq_ro_read_ptr(handle))->a, 20);
  ASSERT_EQ(nrq_ro_has_changes(handle), 0);
  ASSERT_EQ(nrq_ro_updated(handle), 1);

  static_cast<Payload*>(nrq_ro_write_ptr(handle))->b = 99;
  ASSERT_EQ(nrq_ro_commit(handle), 1);
  ASSERT_EQ(source.b, 99);
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes);

  nrq_ro_destroy(handle);
  ASSERT_EQ(nrq_ro_live_handles(), base_handles);
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes);
}

TEST(ReadonlyRuntimeTest, RefreshAndCommitReportConflictsWithoutMutation) {
  const std::int64_t base_handles = nrq_ro_live_handles();
  const std::int64_t base_bytes = nrq_ro_live_owned_bytes();
  std::uint64_t version = 0;
  int source = 5;
  void* handle = nrq_ro_create(&source, &version, sizeof(int));
  ASSERT_NE(handle, nullptr);

  int* local = static_cast<int*>(nrq_ro_write_ptr(handle));
  *local = 8;
  ASSERT_EQ(nrq_ro_refresh(handle), 1);
  ASSERT_EQ(*static_cast<int*>(nrq_ro_read_ptr(handle)), 5);
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes);
  ASSERT_EQ(nrq_ro_has_changes(handle), 0);
  ASSERT_EQ(nrq_ro_updated(handle), 1);

  source = 6;
  ++version;
  ASSERT_EQ(nrq_ro_updated(handle), 0);
  ASSERT_EQ(nrq_ro_refresh(handle), 1);
  ASSERT_EQ(*static_cast<int*>(nrq_ro_read_ptr(handle)), 6);
  ASSERT_EQ(nrq_ro_updated(handle), 1);

  local = static_cast<int*>(nrq_ro_write_ptr(handle));
  *local = 9;
  source = 7;
  ++version;
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes + std::int64_t(sizeof(int)));
  ASSERT_EQ(nrq_ro_refresh(handle), 0);
  ASSERT_EQ(nrq_ro_commit(handle), 0);
  ASSERT_EQ(source, 7);
  ASSERT_EQ(*static_cast<int*>(nrq_ro_read_ptr(handle)), 9);
  ASSERT_EQ(nrq_ro_has_changes(handle), 1);

  int detached = -1;
  nrq_ro_detach(handle, &detached, sizeof(int));
  ASSERT_EQ(detached, 9);
  ASSERT_EQ(nrq_ro_live_handles(), base_handles);
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes);
  int zeroed = -1;
  nrq_ro_detach(nullptr, &zeroed, sizeof(int));
  ASSERT_EQ(zeroed, 0);
  nrq_ro_destroy(nullptr);
  ASSERT_EQ(nrq_ro_live_handles(), base_handles);
}

TEST(ReadonlyRuntimeTest, DetachCopiesCurrentBytesAndReleasesHandle) {
  const std::int64_t base_handles = nrq_ro_live_handles();
  const std::int64_t base_bytes = nrq_ro_live_owned_bytes();
  std::uint64_t version = 0;
  int source = 42;
  void* handle = nrq_ro_create(&source, &version, sizeof(int));
  ASSERT_NE(handle, nullptr);
  int out = -1;
  nrq_ro_detach(handle, &out, sizeof(int));
  ASSERT_EQ(out, 42);
  ASSERT_EQ(nrq_ro_live_handles(), base_handles);
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes);
}

TEST(ReadonlyRuntimeTest, LargeValueStaysSharedUntilWriteAndFreesCleanly) {
  const std::int64_t base_handles = nrq_ro_live_handles();
  const std::int64_t base_bytes = nrq_ro_live_owned_bytes();
  constexpr std::size_t kSize = 1024 * 1024;
  std::vector<unsigned char> source(kSize);
  for (std::size_t index = 0; index < kSize; ++index)
    source[index] = static_cast<unsigned char>(index * 31 + 7);
  std::uint64_t version = 0;
  void* handle = nrq_ro_create(source.data(), &version, kSize);
  ASSERT_NE(handle, nullptr);
  ASSERT_EQ(static_cast<int>(nrq_ro_read_ptr(handle) == source.data()), 1);
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes);

  unsigned char* local = static_cast<unsigned char*>(nrq_ro_write_ptr(handle));
  ASSERT_TRUE(local != source.data());
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes + std::int64_t(kSize));
  ASSERT_EQ(local[0], source[0]);
  ASSERT_EQ(local[kSize - 1], source[kSize - 1]);
  local[kSize / 2] = 99;
  ASSERT_EQ(nrq_ro_commit(handle), 1);
  ASSERT_EQ(source[kSize / 2], 99);
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes);
  ASSERT_EQ(version, std::uint64_t{1});
  nrq_ro_destroy(handle);
  ASSERT_EQ(nrq_ro_live_handles(), base_handles);
  ASSERT_EQ(nrq_ro_live_owned_bytes(), base_bytes);
}
