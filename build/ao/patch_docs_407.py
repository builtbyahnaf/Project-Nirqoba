import io, pathlib

def edit(path, pairs):
    raw = io.open(path, encoding='utf-8', newline='').read()
    crlf = '\r\n' in raw
    s = raw.replace('\r\n', '\n')
    for old, new in pairs:
        if s.count(old) != 1:
            raise SystemExit('%s: %d matches for %r' % (path, s.count(old), old[:120]))
        s = s.replace(old, new, 1)
    io.open(path, 'w', encoding='utf-8', newline='').write(
        s.replace('\n', '\r\n') if crlf else s)
    print('updated', path)

edit('CMakeLists.txt', [
    ('project(nirqoba VERSION 0.403.0 LANGUAGES C CXX)',
     'project(nirqoba VERSION 0.407.0 LANGUAGES C CXX)'),
    ('set(NIRQOBA_VERSION_LABEL "0.403-beta")',
     'set(NIRQOBA_VERSION_LABEL "0.407-beta")'),
])

entry = '''## Version 0.407-beta (working build)

### Summary of Changes (since `0.403-beta`):

*Opened after the allocation layout memo grew from one entry to four.*

- **Four descriptors, round-robin replacement.** The single-entry memo became a
  fixed four-slot array with a rotating insertion index. Interleaved typed
  workloads no longer evict every shape on the next allocation.
- **Each entry is proved against its own table.** `layout_memo_matches` compares
  the request field by field with the descriptor's `reference_offsets`, so a
  slot is never trusted by address and the caller's `offsets` pointer is never
  cached or retained.
- **Miss behavior is unchanged.** A miss still calls `nrq_gc_layout_intern`, and
  a null result is not cached. The change adds no heap allocation, lock,
  dynamic growth or other GC behavior.
- **Per-thread hit/miss counters** (`nrq_gc_layout_memo_hits/misses`) expose the
  memo to tests; they are plain thread-local words.
- **Measured on one machine.** 800,000 typed allocations cycling four layouts:
  median 106.676 ns/allocation before, 57.640 after (about 1.85x). The harness
  is a microbenchmark with collection disabled; see
  `reports/performance/0.407-layout-memo.md` for method and caveats.

'''
edit('docs/VERSION_LOG.md', [
    ('---\n\n## Version 0.403-beta (working build)',
     '---\n\n' + entry + '## Version 0.403-beta (working build)'),
])

report = '''# 0.407-beta: four-entry allocation layout memo

**Date:** 2026-11-11
**Change:** `LayoutMemo` in `runtime/src/gc.cpp` now holds four descriptor pointers
instead of one, with a round-robin insertion index.

## Why

Typed allocation proves a requested layout by comparing it with the descriptor's
immutable `reference_offsets`; a hit avoids the interning table and its lock. The
previous memo held one descriptor. A program that interleaved four layouts therefore
missed on every allocation, because each shape replaced the previous one.

## What changed

- `LayoutMemo` stores `const nrq_object_layout* layouts[4]` and `size_t next`.
- A lookup scans all non-null slots with the existing field-by-field match against
  descriptor-owned offsets.
- A miss calls `nrq_gc_layout_intern`; only a non-null descriptor is cached, in
  `layouts[next]`, and `next` advances modulo four.
- No caller-owned `offsets` pointer is stored or compared by address. No heap
  allocation, mutex, dynamic growth, or other GC change was added.
- `nrq_gc_layout_memo_hits` and `nrq_gc_layout_memo_misses` are per-thread
  diagnostics used by the unit test.

## Correctness

- `GcTest.LayoutMemoHitsMultipleLayoutsAndEvictsRoundRobin` fills five distinct
  shapes, checks four hits across the cached entries, verifies that the first shape
  was evicted, that reusing it misses once and then hits, and that the next
  evicted shape is rebuilt with its own reference count and offsets.
- Clean build succeeded. Unit suite: **211/211** (one new test). Integration suite:
  **337/337**.
- Existing tests that rebuild a stack offset table with different contents still
  pass: the memo compares descriptor tables, never the caller pointer.

## Benchmark

Method: a native C++ harness links the production runtime, disables collection, and
performs 200,000 rounds of four typed array allocations (one per layout), 800,000
allocations total. Each layout describes a 16-byte element with one to four
reference words. Three runs per binary, same machine and build configuration.

| Build | Runs (ns/allocation) | Median |
|---|---|---|
| Single-entry memo (0.403-beta) | 106.218, 132.038, 106.676 | 106.676 |
| Four-entry memo (0.407-beta) | 54.722, 57.618, 57.640 | 57.640 |

Median improvement: 49.0 ns/allocation, about **1.85x** on this harness. The
single-entry run at 132.038 ns is an outlier; even the best baseline run (106.218)
is well above every four-entry run.

## Caveats

- This is a microbenchmark, not a full application workload. It isolates layout
  lookup and allocation; it does not claim a whole-program speedup.
- One machine, one build configuration, three runs per binary. The medians are
  stable enough to show the direction, not a precise general factor.
- The socket runtime remains unlinked in this phase; unrelated to this change.
'''

path = pathlib.Path('reports/performance/0.407-layout-memo.md')
path.parent.mkdir(parents=True, exist_ok=True)
path.write_text(report, encoding='utf-8')
print('wrote', path)
print('docs patch complete')
