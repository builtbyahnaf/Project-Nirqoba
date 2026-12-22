#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#include "nirqoba/runtime/allocator.h"

namespace {

uint64_t current_process_id() {
#if defined(_WIN32)
  return static_cast<uint64_t>(_getpid());
#else
  return static_cast<uint64_t>(getpid());
#endif
}

std::string path_to_utf8(const std::filesystem::path& path) {
  const std::u8string utf8 = path.u8string();
  return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

std::filesystem::path unique_temp_path(const char* stem) {
  static std::atomic<uint64_t> sequence{0};
  const uint64_t stamp = static_cast<uint64_t>(
      std::chrono::steady_clock::now().time_since_epoch().count());
  const uint64_t ordinal = sequence.fetch_add(1, std::memory_order_relaxed);
  return std::filesystem::temp_directory_path() /
         ("nrq_" + std::string(stem) + "_" +
          std::to_string(current_process_id()) + "_" + std::to_string(stamp) +
          "_" + std::to_string(ordinal) + ".bin");
}

}  // namespace

TEST(MappingTest, ConcurrentSizeQueriesRemainSafeDuringUnmap) {
  namespace fs = std::filesystem;
  const fs::path path = unique_temp_path("mapping_unit_file");
  constexpr char contents[] = "map";
  {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(out.good());
    out.write(contents, sizeof(contents));
  }

  const std::string utf8_path = path_to_utf8(path);
  void* mapping = nrq_memory_map_file(utf8_path.c_str(), 0);
  ASSERT_NE(mapping, nullptr);
  ASSERT_EQ(nrq_memory_mapping_size(mapping),
            static_cast<uint64_t>(sizeof(contents)));

  constexpr int kWorkers = 4;
  std::atomic<int> ready = 0;
  std::atomic<bool> start = false;
  std::atomic<int> invalid_sizes = 0;
  std::vector<std::thread> workers;
  for (int worker = 0; worker < kWorkers; ++worker) {
    workers.emplace_back([&] {
      ++ready;
      while (!start.load()) std::this_thread::yield();
      for (int attempt = 0; attempt < 2000; ++attempt) {
        const uint64_t size = nrq_memory_mapping_size(mapping);
        if (size != 0 && size != sizeof(contents)) ++invalid_sizes;
      }
    });
  }
  while (ready.load() != kWorkers) std::this_thread::yield();
  start = true;
  const int32_t unmap_result = nrq_memory_unmap_file(mapping);
  for (std::thread& worker : workers) worker.join();

  ASSERT_EQ(unmap_result, int32_t{1});
  ASSERT_EQ(invalid_sizes.load(), 0);
  ASSERT_EQ(nrq_memory_mapping_size(mapping), uint64_t{0});
  ASSERT_EQ(nrq_memory_unmap_file(mapping), int32_t{0});
  std::error_code ec;
  fs::remove(path, ec);
  ASSERT_FALSE(ec);
}
