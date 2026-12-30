# NVE S5 structured audit benchmark (`1.254-beta`)

`benchmark.cpp` is a reproducible Windows x64 benchmark for the S5 audit
runtime. It exercises the public audit ABI and the internal trusted-event bridge
against the real platform storage layer (atomic append, durable flush and signed
checkpoint files).

## Scenarios

- `unconfigured_trusted_emit`: fast path cost when no audit sink is configured;
  verifies that unconfigured mandatory events are counted, not silently dropped.
- `generation_sync_none`: event serialization, HMAC chaining and buffered append
  throughput (median of 3 batches of 2,000 application events).
- `persistence_sync_durable`: same path with durable flush per record (median of
  3 batches of 200 events).
- `verification`: full chain + anchor verification over 5,000 records (median of
  5 runs), including key lookup, canonical parsing and HMAC verification.
- `storage_growth`: bytes appended per 1,000 trusted events and total chain file
  size for 5,000 records.
- `concurrency`: 4 worker threads emitting 500 events each through the process
  audit lock (median of 3 runs).
- `checkpoint`: median cost of checkpoint emission (chain record + signed anchor
  write) over 10 runs.
- `export_and_verify_checkpoint`: median cost of exporting a standalone signed
  checkpoint and verifying it with the anchor key over 10 runs.

## Build and run

```powershell
cmake --build build\msvc-dev --target nirqoba_audit_bench
& .\build\msvc-dev\benchmarks\audit_s5\nirqoba_audit_bench.exe
```

The benchmark creates and removes its own temporary directory. The checked-in
result for `1.254-beta` is `results-1.254-beta.json`. These are single-host,
shared-filesystem measurements intended for relative comparison, not portable
performance guarantees; Linux is source-mirrored but unqualified.
