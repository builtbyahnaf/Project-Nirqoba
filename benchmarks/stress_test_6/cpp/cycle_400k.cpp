#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

struct CycleNode {
    int64_t value;
    CycleNode* next;
};

int main() {
    constexpr size_t N = 400000;
    using clock = std::chrono::steady_clock;

    auto t0 = clock::now();
    std::vector<CycleNode*> kept;
    kept.reserve(N);
    for (size_t i = 0; i < N; ++i) {
        kept.push_back(new CycleNode{static_cast<int64_t>(i), nullptr});
    }
    auto t1 = clock::now();

    int64_t checksum = 0;
    for (size_t i = 0; i < N; ++i) {
        checksum += kept[i]->value;
    }
    auto t2 = clock::now();

    for (size_t i = 0; i < N; ++i) {
        delete kept[i];
    }
    kept.clear();
    kept.shrink_to_fit();
    auto t3 = clock::now();

    auto ms = [](auto d) {
        return std::chrono::duration<double, std::milli>(d).count();
    };
    std::printf("CHECKSUM %lld\n", static_cast<long long>(checksum));
    std::printf("ALLOC_MS %.3f\n", ms(t1 - t0));
    std::printf("TRAVERSE_MS %.3f\n", ms(t2 - t1));
    std::printf("COLLECT_MS %.3f\n", ms(t3 - t2));
    std::printf("TOTAL_MS %.3f\n", ms(t3 - t0));
    std::printf("LIVE_AFTER 0\n");
    return 0;
}
