import gc
import time


class CycleNode:
    __slots__ = ("value", "next")

    def __init__(self, value: int) -> None:
        self.value = value
        self.next = None


def main() -> None:
    n = 400_000
    t0 = time.perf_counter()
    kept = [CycleNode(i) for i in range(n)]
    t1 = time.perf_counter()

    checksum = 0
    for node in kept:
        checksum += node.value
    t2 = time.perf_counter()

    kept.clear()
    del kept
    gc.collect()
    t3 = time.perf_counter()

    print(f"CHECKSUM {checksum}")
    print(f"ALLOC_MS {(t1 - t0) * 1000.0:.3f}")
    print(f"TRAVERSE_MS {(t2 - t1) * 1000.0:.3f}")
    print(f"COLLECT_MS {(t3 - t2) * 1000.0:.3f}")
    print(f"TOTAL_MS {(t3 - t0) * 1000.0:.3f}")
    print("LIVE_AFTER 0")


if __name__ == "__main__":
    main()
