#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

typedef struct CycleNode {
    int64_t value;
    struct CycleNode* next;
} CycleNode;

static double now_ms(LARGE_INTEGER freq) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

int main(void) {
    const size_t N = 400000;
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);

    double t0 = now_ms(freq);
    CycleNode** kept = (CycleNode**)malloc(N * sizeof(CycleNode*));
    for (size_t i = 0; i < N; ++i) {
        CycleNode* node = (CycleNode*)malloc(sizeof(CycleNode));
        node->value = (int64_t)i;
        node->next = NULL;
        kept[i] = node;
    }
    double t1 = now_ms(freq);

    int64_t checksum = 0;
    for (size_t i = 0; i < N; ++i) {
        checksum += kept[i]->value;
    }
    double t2 = now_ms(freq);

    for (size_t i = 0; i < N; ++i) {
        free(kept[i]);
    }
    free(kept);
    double t3 = now_ms(freq);

    printf("CHECKSUM %lld\n", (long long)checksum);
    printf("ALLOC_MS %.3f\n", t1 - t0);
    printf("TRAVERSE_MS %.3f\n", t2 - t1);
    printf("COLLECT_MS %.3f\n", t3 - t2);
    printf("TOTAL_MS %.3f\n", t3 - t0);
    printf("LIVE_AFTER 0\n");
    return 0;
}
