// Local probe (not part of the build, not committed): cost of the syscalls the GC
// pays when it takes and returns page storage, and what a page-run carve would save.
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

namespace {

constexpr size_t kPageBytes = size_t{1} << 16;   // 64 KiB GC page
// One reservation big enough for every page this probe hands out, rounded up
// to the allocation granularity the OS reports.


double now_ms() {
  using clock = std::chrono::steady_clock;
  return std::chrono::duration<double, std::milli>(
             clock::now().time_since_epoch()).count();
}

// One VirtualAlloc(MEM_COMMIT | MEM_RESERVE) + one VirtualFree per page, which is
// exactly what the runtime does today.
double measure_individual(size_t pages) {
  std::vector<unsigned char*> taken;
  taken.reserve(pages);
  const double start = now_ms();
  for (size_t index = 0; index < pages; ++index) {
    auto* storage = static_cast<unsigned char*>(
        ::VirtualAlloc(nullptr, kPageBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!storage) return -1.0;
    storage[0] = 1;  // fault the first page in, as an object store would
    taken.push_back(storage);
  }
  for (unsigned char* storage : taken) ::VirtualFree(storage, 0, MEM_RELEASE);
  return now_ms() - start;
}

// One reservation for a run of pages, one MEM_COMMIT per 1 MiB chunk as pages from
// that chunk are handed out, and one release at the end.
double measure_run(size_t pages) {
  std::vector<unsigned char*> taken;
  taken.reserve(pages);
  const double start = now_ms();
  SYSTEM_INFO info{};
  ::GetSystemInfo(&info);
  const size_t granularity = info.dwAllocationGranularity ? info.dwAllocationGranularity : 65536;
  const size_t run_bytes =
      ((pages * kPageBytes) + granularity - 1) & ~(granularity - 1);
  auto* run = static_cast<unsigned char*>(
      ::VirtualAlloc(nullptr, run_bytes, MEM_RESERVE, PAGE_READWRITE));
  if (!run) return -1.0;
  constexpr size_t kChunkBytes = size_t{1} << 20;
  size_t committed = 0;
  for (size_t index = 0; index < pages; ++index) {
    const size_t offset = index * kPageBytes;
    if (offset + kPageBytes > committed) {
      const size_t room = run_bytes - committed;
      const size_t chunk = kChunkBytes < room ? kChunkBytes : room;
      if (!::VirtualAlloc(run + committed, chunk, MEM_COMMIT, PAGE_READWRITE))
        return -1.0;
      committed += chunk;
    }
    unsigned char* storage = run + offset;
    storage[0] = 1;
    taken.push_back(storage);
  }
  ::VirtualFree(run, 0, MEM_RELEASE);
  return now_ms() - start;
}

}  // namespace

int main() {
  constexpr size_t kPages = 1833;  // the page count the 1M-object probe reaches
  std::vector<double> individual;
  std::vector<double> run;
  for (int round = 0; round < 9; ++round) {
    individual.push_back(measure_individual(kPages));
    run.push_back(measure_run(kPages));
  }
  auto report = [](const char* name, std::vector<double> samples) {
    std::sort(samples.begin(), samples.end());
    std::printf("%s n=%zu min=%.2f ms median=%.2f ms max=%.2f ms  (per page %.0f ns)\n",
                name, samples.size(), samples.front(),
                samples[samples.size() / 2], samples.back(),
                samples[samples.size() / 2] * 1e6 / static_cast<double>(kPages));
  };
  report("individual", individual);
  report("run", run);
  return 0;
}
