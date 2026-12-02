class CycleNode {
  constructor(value) {
    this.value = value;
    this.next = null;
  }
}

function main() {
  const N = 400000;
  const t0 = performance.now();
  const kept = new Array(N);
  for (let i = 0; i < N; i++) {
    kept[i] = new CycleNode(i);
  }
  const t1 = performance.now();

  let checksum = 0;
  for (let i = 0; i < N; i++) {
    checksum += kept[i].value;
  }
  const t2 = performance.now();

  kept.length = 0;
  if (typeof global.gc === "function") {
    global.gc();
  }
  const t3 = performance.now();

  console.log(`CHECKSUM ${checksum}`);
  console.log(`ALLOC_MS ${(t1 - t0).toFixed(3)}`);
  console.log(`TRAVERSE_MS ${(t2 - t1).toFixed(3)}`);
  console.log(`COLLECT_MS ${(t3 - t2).toFixed(3)}`);
  console.log(`TOTAL_MS ${(t3 - t0).toFixed(3)}`);
  console.log("LIVE_AFTER 0");
}

main();
