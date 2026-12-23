// Chi-1b, runtime half: owned text buffers.
//
// The language binding is not wired yet (see the phase report), but the runtime
// contract it will depend on is testable on its own: every successful read hands
// out exactly one buffer, a failed read still hands out an owned empty one so the
// destructor never has a null to special-case, and release returns the live count
// to where it started.

#include "test_harness.h"

#include <cstdint>
#include <cstring>

#include "nirqoba/runtime/allocator.h"
#include "nirqoba/runtime/file.h"

namespace {

constexpr const char* kMissingPath =
    "tests/integration/positive/no-such-file-for-owned-text.txt";
constexpr const char* kOwnedTextFixture =
    "tests/integration/positive/file_owned_annotation/data.txt";

struct FailingAllocatorState {
  int attempts = 0;
  int deallocations = 0;
};

void* failing_allocate(void* context, size_t, size_t) {
  ++static_cast<FailingAllocatorState*>(context)->attempts;
  return nullptr;
}

void failing_deallocate(void* context, void*, size_t, size_t) {
  ++static_cast<FailingAllocatorState*>(context)->deallocations;
}

}  // namespace

TEST(FileOwnedTextTest, AMissingFileStillYieldsAnOwnedEmptyString) {
  const int32_t before = nrq_file_text_live_count();
  char* text = nrq_file_read_text_owned(kMissingPath);
  ASSERT_NE(text, nullptr);
  ASSERT_EQ(text[0], '\0');
  ASSERT_EQ(nrq_file_text_live_count(), before + 1);

  nrq_file_text_release(text);
  ASSERT_EQ(nrq_file_text_live_count(), before);
}

TEST(FileOwnedTextTest, AnEmptyPathAllocatesNothingExtra) {
  const int32_t before = nrq_file_text_live_count();
  char* text = nrq_file_read_text_owned("");
  ASSERT_NE(text, nullptr);
  ASSERT_EQ(std::strlen(text), static_cast<size_t>(0));
  ASSERT_EQ(nrq_file_text_live_count(), before + 1);
  nrq_file_text_release(text);
  ASSERT_EQ(nrq_file_text_live_count(), before);
}

#if defined(__linux__)
TEST(FileOwnedTextTest, ZeroSizeProcfsFileIsReadToEofAndReleased) {
  const int32_t before = nrq_file_text_live_count();
  char* text = nrq_file_read_text_owned("/proc/self/status");
  ASSERT_NE(text, nullptr);
  ASSERT_TRUE(std::strlen(text) > 0);
  ASSERT_TRUE(std::strstr(text, "Name:") != nullptr);
  ASSERT_EQ(nrq_file_text_live_count(), before + 1);
  nrq_file_text_release(text);
  ASSERT_EQ(nrq_file_text_live_count(), before);
}
#endif

TEST(FileOwnedTextTest, ARepeatedReadReleaseCycleDoesNotGrowTheLiveCount) {
  const int32_t before = nrq_file_text_live_count();
  for (int index = 0; index < 2000; ++index) {
    char* text = nrq_file_read_text_owned(kMissingPath);
    ASSERT_NE(text, nullptr);
    nrq_file_text_release(text);
  }
  // The whole point of the owned reader: two thousand reads cost no more live
  // buffers than zero reads did.
  ASSERT_EQ(nrq_file_text_live_count(), before);
}

TEST(FileOwnedTextTest, AllocationFailureYieldsAReleasableSentinel) {
  FailingAllocatorState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, failing_allocate, failing_deallocate, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  void* previous = nrq_memory_use_allocator(allocator);

  const int32_t before = nrq_file_text_live_count();
  char* missing = nrq_file_read_text_owned(kMissingPath);
  char* empty_path = nrq_file_read_text_owned("");
  char* content = nrq_file_read_text_owned(kOwnedTextFixture);
  nrq_file_text_release(missing);
  nrq_file_text_release(empty_path);
  nrq_file_text_release(content);
  const int32_t after = nrq_file_text_live_count();

  // Restore the allocator before asserting so a failed check cannot leave the
  // failing allocator installed for later tests.
  ASSERT_EQ(nrq_memory_use_allocator(previous), allocator);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});

  ASSERT_NE(missing, nullptr);
  ASSERT_EQ(missing[0], '\0');
  ASSERT_NE(empty_path, nullptr);
  ASSERT_EQ(empty_path[0], '\0');
  ASSERT_NE(content, nullptr);
  ASSERT_EQ(content[0], '\0');
  ASSERT_TRUE(state.attempts >= 3);
  ASSERT_EQ(state.deallocations, 0);
  ASSERT_EQ(after, before);
}
