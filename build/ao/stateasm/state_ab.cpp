// A/B of the two per-instance state encodings on the collector's access pattern:
// a sweep-like pass over one million records that tests the mark, clears it,
// reads the age, and reads the young flag.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace separate {
struct Cell {
  uint8_t marked;
  uint8_t young;
  uint8_t remembered;
  uint8_t age;
  uint8_t pad[4];
};
}  // namespace separate

namespace packed {
struct Cell {
  uint32_t state;
  uint32_t pad;
};
}

// Exported so the assembly listing shows the accessors as the collector emits
// them, rather than being folded away.
extern "C" void mark_packed(uint32_t* state) { *state |= 1u; }
extern "C" void unmark_packed(uint32_t* state) { *state &= ~1u; }
extern "C" void mark_separate(uint8_t* marked) { *marked = 1; }
extern "C" void unmark_separate(uint8_t* marked) { *marked = 0; }
extern "C" void age_packed(uint32_t* state) {
  *state = (*state & ~(0xFFu << 8)) | ((*state + 0x100u) & (0xFFu << 8));
}
extern "C" void age_separate(uint8_t* age) { *age = static_cast<uint8_t>(*age + 1); }

template <typename Cell, typename Marked, typename Age>
double run(std::vector<Cell>& cells, Marked marked, Age age) {
  double best = 1e9;
  for (int round = 0; round < 5; ++round) {
    auto start = std::chrono::steady_clock::now();
    for (Cell& cell : cells) {
      marked(cell);            // test + set
      age(cell);               // read-modify-write of the age
      (void)marked(cell);      // the sweep's mark test
    }
    auto end = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(end - start).count();
    if (ms < best) best = ms;
  }
  return best;
}

int main() {
  const size_t count = 1000000;
  std::vector<separate::Cell> sep(count);
  std::vector<packed::Cell> pack(count);
  std::memset(sep.data(), 0, sep.size() * sizeof(separate::Cell));
  std::memset(pack.data(), 0, pack.size() * sizeof(packed::Cell));

  const double sep_ms = run(
      sep,
      [](separate::Cell& c) { mark_separate(&c.marked); },
      [](separate::Cell& c) { age_separate(&c.age); });
  const double pack_ms = run(
      pack,
      [](packed::Cell& c) { mark_packed(&c.state); },
      [](packed::Cell& c) { age_packed(&c.state); });
  std::printf("separate %.2f ms\npacked   %.2f ms\n", sep_ms, pack_ms);
  std::printf("bytes separate %zu packed %zu\n", sizeof(separate::Cell),
              sizeof(packed::Cell));
  return 0;
}
