// First-touch cost probe for the stress-test-2 build shape. Not project code:
// it only measures what demand-zeroing a 64 MB slab of 32-byte slots costs on
// this host, cold (fresh pages) versus warm (pages already committed).
#include <windows.h>
#include <cstdio>
#include <cstring>

static double now_s() {
  LARGE_INTEGER f, c;
  QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&c);
  return double(c.QuadPart) / double(f.QuadPart);
}

int main() {
  const size_t kSlots = 2097151;
  const size_t kStride = 24;
  const size_t bytes = kSlots * kStride;
  auto* p = static_cast<unsigned char*>(
      VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  if (!p) { std::printf("alloc failed\n"); return 1; }

  auto touch = [&](int tag) {
    for (size_t i = 0; i < kSlots; ++i) {
      unsigned char* slot = p + i * kStride;
      std::memcpy(slot + 0, &slot, 8);          // left
      std::memcpy(slot + 8, &slot, 8);          // right
      std::memcpy(slot + 16, &tag, 4);          // value (int)
    }
  };

  double t0 = now_s(); touch(1); double t1 = now_s();
  double t2 = now_s(); touch(2); double t3 = now_s();
  double t4 = now_s(); touch(3); double t5 = now_s();
  const double mb = double(bytes) / (1024.0 * 1024.0);
  std::printf("bytes=%.1f MB slots=%zu stride=%zu faults~=%zu\n", mb, kSlots,
              kStride, bytes / 4096);
  std::printf("cold1=%.3f ms (%.2f MB/ms)  warm1=%.3f ms  warm2=%.3f ms\n",
              (t1 - t0) * 1e3, mb / ((t1 - t0) * 1e3), (t3 - t2) * 1e3,
              (t5 - t4) * 1e3);
  std::printf("cold-minus-warm=%.3f ms\n", ((t1 - t0) - (t3 - t2)) * 1e3);
  VirtualFree(p, 0, MEM_RELEASE);
  return 0;
}
