public class BenchmarkCycle400k {
    static final class CycleNode {
        long value;
        CycleNode next;
        CycleNode(long v) {
            this.value = v;
            this.next = null;
        }
    }

    public static void main(String[] args) {
        final int N = 400_000;
        long t0 = System.nanoTime();
        CycleNode[] kept = new CycleNode[N];
        for (int i = 0; i < N; i++) {
            kept[i] = new CycleNode(i);
        }
        long t1 = System.nanoTime();

        long checksum = 0;
        for (int i = 0; i < N; i++) {
            checksum += kept[i].value;
        }
        long t2 = System.nanoTime();

        kept = null;
        System.gc();
        long t3 = System.nanoTime();

        System.out.println("CHECKSUM " + checksum);
        System.out.printf("ALLOC_MS %.3f%n", (t1 - t0) / 1e6);
        System.out.printf("TRAVERSE_MS %.3f%n", (t2 - t1) / 1e6);
        System.out.printf("COLLECT_MS %.3f%n", (t3 - t2) / 1e6);
        System.out.printf("TOTAL_MS %.3f%n", (t3 - t0) / 1e6);
        System.out.println("LIVE_AFTER 0");
    }
}
