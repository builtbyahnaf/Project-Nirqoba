# Known Defects

Defects that are understood well enough to describe, measured well enough to
bound, and not yet verified closed. Each entry records the symptom as the
tooling reports it, what was tried and rejected, what remains unknown, and what
the current mitigation is. An entry leaves this file only when a fix is verified
by the gate the entry itself states. Sections below may also record unreleased
fixes applied in the working tree; those are validated by the recorded
Windows x64 and/or native Linux x86_64 validation runs, while their residual
limits remain open.

> Note for `1.1-stable`: `KD-001` and `KD-002` remain resolved and
> gate-verified in `0.957-beta`. `1.1-stable` is the stable release
> consolidating `1.0-stable` with V2 work and the `1.089-psi`–`1.098-psi`
> hardening passes, including the post-1.098 follow-ups recorded below: TIR
> null-arena and nested owned-array element teardown, physical file-identity
> same-path GZIP rejection, destination-local archive rollback backups, the
> `read_owned_text` allocation-failure sentinel, JSON/SHA-256 fast paths, and
> the direct >4 GiB text-reader allocation verification on Windows x64.
> Validation: Windows x64 build parity `452`, unit `992/992`,
> integration/memory-model `1520/1520` (`0` skipped), and native Linux x86_64
> unit `1010/1010`, integration/memory-model `1504/1520` (`0` failed, `16`
> platform/Vulkan skips; skips not counted as passes), stress `3/3` and PGO
> `2/2`. No confirmed critical or high-severity defect or release blocker
> remains in the audited scope; residual limits are documented below and in
> `TODO.md`/`TODO_FOR_LINUX.md`. macOS remains unvalidated.
>
> Note for `1.098-psi`: `KD-001` and `KD-002` remain resolved and gate-verified
> in `0.957-beta`. `1.098-psi` closed the verified parser speculative-state,
> TIR ownership, archive extraction TOCTOU, GZIP file-helper, large-file probe
> and PGO runtime findings recorded in `docs/releases/VERSION_LOG_v2.md`; the
> `1.097-psi` deferred list was either fixed or disproven and is removed. The
> confirmed audit findings are listed under "Deferred audit findings
> (`1.098-psi`)" below; that section includes post-1.098 follow-up fixes
> (validated on Windows x64 and natively on Linux x86_64) as well as the
> direct >4 GiB text-reader allocation verification on Windows x64. Native Linux
> x86_64 validation of the merged tree with post-1.098 follow-ups passed unit
> `1010/1010`, integration/memory-model `1504/1520` (`0` failed, `16`
> platform/Vulkan skips; skips not counted as passes), stress `3/3` and PGO
> `2/2`; Windows-only fixtures skipped on Linux are not counted as passes.
> `LNX-01` (Linux executable lookup/exec race) is fixed on Linux in `1.095-psi`
> (see the note below).
>
> Note for `1.097-psi`: `KD-001` and `KD-002` remain resolved and
> gate-verified in `0.957-beta`. `1.097-psi` fixed the confirmed
> compiler, stdlib and Windows text-read defects recorded in
> `docs/releases/VERSION_LOG_v2.md`; its deferred leads are superseded by the
> `1.098-psi` note above.
>
>
> Note for `1.095-psi`: `KD-001` and `KD-002` remain resolved and
> gate-verified in `0.957-beta`; `KD-003` is now resolved on Linux in
> `1.095-psi` (`bd6b8420`, deadline-aware DNS with a bounded worker pool) with
> its unavoidable uninterruptible-platform-resolver limit documented below.
> `1.095-psi` also fixed the confirmed findings from
> `docs/audits/1.095-psi-security-audit.md` on Linux (process resolution/LNX-01,
> stream caps, SIGPIPE-safe file writes, env serialization, EOF/error file
> reads, pending-SIGPIPE preservation, condvar publication-time classification,
> print validation), fixed F-11 sync token generations (`6d4de954`), and added
> eager async waiter pruning (`64d4f1b2`) plus complex-resource rollback capture
> (`cb9fe5c1`). Portable source fixes were mirrored on Windows but were not
> compiled or tested on this Linux host. Linux x86_64 native validation was
> performed for `1.095-psi` (unit `1008/1008`, integration/memory-model
> `1481/1492` with `0` failed and `11` skips, stress `3/3`, PGO `2/2`); Windows
> x64 and macOS were not validated on this host. `LNX-01` is fixed on Linux
> and no longer deferred. No confirmed open correctness defect remains in this
> file; remaining work is platform validation and documented limits.

> Note for `1.093-psi`: `KD-001` and `KD-002` remain resolved and
> gate-verified in `0.957-beta`. `1.093-psi` fixed the confirmed
> runtime/concurrency defects (destroy races, shutdown waits, scheduler/timer,
> channel, async-sync, thread-registration and I/O serialization issues)
> recorded in `docs/releases/VERSION_LOG_v2.md`; no new unresolved correctness defect is
> added to this file. The deferred platform defect carried from `1.089-psi` is
> still `LNX-01` (Linux executable lookup/exec race), documented in
> `TODO_FOR_LINUX.md`; it is not listed as fixed. Linux/macOS parity remains
> unvalidated on this Windows x64 host. The source-only borrow-flow candidates
> SC-02 (flow-insensitive alias collection) and SC-03 (backward-branch loop
> spans) remain without a concrete failing repro; SC-01 was promoted and fixed
> in `1.091-psi`. A performance follow-up (condvar ping-pong cost of
> per-waiter wake) is tracked in `TODO.md`, not as a correctness defect.

---

## Deferred audit findings (`1.098-psi`)

The `1.098-psi` audit rechecked the `1.097-psi` deferred leads and inspected
the parser, TIR ownership, archive extraction, Windows filesystem, GZIP file
helpers and large-file read seams. The parser backtracking, TIR
`dynamic_array` overwrite-release, rvalue-index release, archive
check-then-open, GZIP write-count, empty-GZIP-member and skipped-PGO leads were
fixed, disproven or reclassified as recorded in `docs/releases/VERSION_LOG_v2.md`.
The `1.098-psi` audit confirmed the findings below. All of them have since
been addressed or directly verified in the post-1.098 follow-ups on Windows
x64 (full build with `452` runtime-parity checks, integration/memory-model
`1520/1520`, unit `992/992`, `0` failures; the >4 GiB allocation checks ran
as separate temporary probes outside the suite) and validated natively on
Linux x86_64 (unit `1010/1010`, integration/memory-model `1504/1520` with `0`
failed and `16` platform/Vulkan skips, stress `3/3`, PGO `2/2`; Windows-only
fixtures skipped on Linux are not counted as passes). None is a confirmed
critical or high-severity issue or release blocker in the audited scope.

### Fixed in post-1.098 follow-ups

- **TIR call-returned aggregate and owned-pointer temporary teardown (fixed,
  leak-only):** `compiler/lib/TIR/Builder.cpp` and
  `compiler/lib/Lowering/TirToMlir.cpp` register teardown for call-returned
  aggregate assignment (`*p = make_box(1)`), owned-pointer binding and
  temporary pointee teardown, and direct `owned_array<string_owned>` element
  teardown. The null-arena path of `emit_release_unless_arena` now calls the
  same typed pointee teardown as explicit release (user `Drop`, field walk,
  collector-root removal, then deallocation), and aggregate/payload walks
  destroy owned-string elements in `owned_array` (capacity) and
  `dynamic_array` (length) before freeing their buffers. Direct
  `owned_array` teardown still covers only `string_owned` slots; generic
  owning-element teardown remains via container `Drop`/`OwnedSlab<T>`.
  Remaining deliberate limits: foreign-returned nested managed aggregates skip
  cleanup (documented leak to avoid invalid free across allocator provenance);
  borrowed/deferred temporary pointee cleanup stays live until scope exit
  rather than expression exit. Regression coverage: the extended
  `ownership_deref_aggregate_overwrite` fixture, the new
  `owned_pointer_return_cleanup`, `owned_pointer_user_drop_cleanup`,
  `owned_array_string_elements_direct`, `ownership_deref_nested_call_aggregate`,
  `owned_pointer_nested_array_field_teardown` and
  `arena_null_payload_early_release` fixtures.
- **Same-path GZIP compression (fixed, data loss on misuse):**
  `lib/std/compression.nrqba` rejects a source and destination that resolve to
  the same lexically normalized absolute path or the same physical file
  identity with `ERR_INVALID_ARGUMENT` before opening or truncating either
  file. `nrq_fs_same_file` / `fs.same_file` compares volume serial plus file
  index on Windows and `st_dev`/`st_ino` on POSIX, covering hard links,
  junctions, symlinks, 8.3 short names, `\\?\` prefixes, trailing dot/space
  aliases and non-ASCII case variants. Covered by the extended
  `std_compression_gzip_file` fixture, the new
  `std_compression_gzip_same_path_alias` fixture and unit test
  `FsStreamRuntimeTest.SameFileComparesPhysicalIdentity`; documented in
  `docs/stdlib/compression.md`. Residual limits: an inherent TOCTOU window between
  the check and the open; the lexical check still conservatively rejects ASCII
  case variants on case-sensitive filesystems; the identity check returns
  `Err` when either path is missing and leaves the normal open error to report
  it.
- **`read_owned_text` OOM contract (fixed):**
  `runtime/src/file_windows.cpp`, `runtime/src/file_linux.cpp` and
  `runtime/include/nirqoba/runtime/file.h` now return a process-lifetime
  static empty sentinel instead of `nullptr` on allocation failure (including
  `empty_owned_text` and the Linux resize catch); `nrq_file_text_release`
  recognizes the sentinel and `nullptr` without deallocation or live-count
  change. Unit test `AllocationFailureYieldsAReleasableSentinel` added in
  `tests/unit/file_owned_text_test.cpp` and passing in the Windows x64 full
  validation run described above and in the native Linux x86_64 unit run
  (`1010/1010`).
- **Archive non-ASCII case collision and rollback (fixed with residual
  limits):** `lib/std/archive.nrqba` preflight rejects non-ASCII case aliases
  of existing overwrite targets with `ERR_EXISTS` and rejects archive entries
  named `nrqba_archive_backup` or under it with `ERR_UNSAFE_PATH`. Overwrite
  targets are backed up under the destination-local reserved directory
  `<destination>/nrqba_archive_backup/` in exclusive `backup_<n>.tmp` files,
  copied through one secure source handle and one secure backup handle in
  64 KiB chunks, and restored on rollback; removal, restore and
  backup-cleanup errors surface as `ERR_IO`. Documented in `docs/stdlib/archive.md`;
  covered by the extended `std_archive_overwrite_rollback` fixture. Residual
  limits: backups require read access to the target and create/write access
  inside the destination root; rollback failure returns only `ERR_IO` with no
  failed path; failed restore or backup cleanup may leave `backup_<n>.tmp`
  files in the known `<destination>/nrqba_archive_backup/` directory;
  backup-cleanup failure after a successful extraction returns `ERR_IO` while
  extracted files remain; overwriting a pre-existing file requires
  directory-listing permission (`fs.list_dir`) on the destination and existing
  parent directories, and listing failure returns `ERR_IO`; non-existing
  non-ASCII duplicate targets are caught only at the exclusive-create
  recheck/rollback; no recovery for process kill, power loss or concurrent
  external modification; restore reads the backup through a secure path copy,
  so another actor with destination write access could change backup bytes
  before restore; hard-link targets are still overwritten through the link.
- **JSON and SHA-256 performance follow-ups (fixed; no universal speedup
  claimed):** `lib/std/json.nrqba` adds a per-document
  object key index with `prev_sibling`, direct integer accumulation in
  `parse_number`, and a bulk column advance/valid-UTF-8 escaping fast path;
  `lib/std/hash.nrqba` moves SHA-256 state, schedule and round arithmetic to
  native `uint32` (digests still expose `uint64[8]` with 32-bit words in the
  low bits; 320-byte context buffers). `docs/stdlib/serialization.md` documents the
  JSON object key index and doubly linked sibling pointers and the new
  index-invariants fixture; `docs/stdlib/hashing.md` documents the native `uint32`
  SHA-256 arithmetic and 320-byte context buffers. Neither doc records the A/B
  figures below; `docs/stdlib/hashing.md` also notes the byte-wise `update` block copy
  and per-round `sha256_k` switch as remaining SHA-256 follow-ups. Covered by
  the new `std_json_index_invariants` fixture and
  extended `std_json_conformance` / `std_hash_sha256_conformance` fixtures.
  Existing-compiler A/B measurements reported by the optimizer (pre-change vs
  post-change on a shared host with the prebuilt compiler; the validated tree
  now includes these fixes, but the figures remain prebuilt-compiler A/B
  measurements and are not recorded in the docs benchmark tables): 30k lookups on a
  3k-key object 232-397 ms -> 5.9-7.1 ms, 10k reverse-order lookups on a
  12k-key object 604 ms -> 2.8 ms, 12k-entry/4k-distinct parse 7.74 s ->
  6.52 s (~16%), 12k-unique parse 7.95 s -> 7.80 s (~2%), and SHA-256
  1 MiB x4 21.1-26.4 ms -> 17.4-21.5 ms (~17.5-19%). The tree passed the
  Windows x64 full build and test validation described above.
- **Full >4 GiB text destination allocation (verified by direct run; no
  defect found):** temporary Windows x64 probes ran the real
  `file.read_text_owned`, `file.read_text`, `nrq_fs_read_text_copy` (the
  runtime allocation behind `fs.read_text`) and `fs.read_text` paths in
  separate processes against a genuine `4,294,975,488`-byte sparse file on a
  host with ~15.7 GiB RAM (~6.0 GiB physical and ~12.0 GiB commit free). Each
  path completed with exit 0 in 3.9-4.5 s and verified `HEAD` at `0`,
  `BOUND2GB` at `2,147,483,644`, `BOUND4GB` at `4,294,967,292`, `TAIL` at
  `file_size - 4` and a NUL terminator at `file_size`; the owned-text live
  count was `1` during the read and `0` before and after scope exit, and the
  sparse file was deleted on close. The probes were temporary and are not a
  committed suite fixture. The existing memory-light
  `qa_large_file_text_read_windows` fixture remains unchanged.

### Still unfixed or open

- **Residual performance follow-ups:** JSON `at`/`key_at`/`value_at` still
  walk the sibling list; the JSON index retains stale slots and can grow with
  replace/remove churn (currently doubles capacity then rebuilds; consider
  rebuilding in place before doubling when live entries are well below half
  capacity); per-document 64-slot index overhead applies to tiny
  documents; checked serialization formats floats twice
  (`node_is_serializable` and `write_node` via `string.from_float`);
  `alloc_node` appends ~13 parallel lists per node; `parse_raw_string` and
  escaping allocate one slice per plain segment; SHA-256 `update` copies into
  the 64-byte block byte-by-byte and `sha256_k` is a per-round switch
  (possible 64-entry `uint32` table); SHA-512 is untouched. The `1.098-psi`
  archive secure-open path keeps its measured extraction cost (about 1.57x
  for ZIP/TAR and 2.81x for directory ZIP; see `docs/releases/VERSION_LOG_v2.md`)
  because the security requirement is retained; table-driven CRC-32 variants
  were slower or neutral and were reverted in `1.097-psi`; the TOML key index
  retained in `1.097-psi` remains in place.

Explicitly out of scope for the `1.098-psi` audit and only noted, not
investigated or fixed: networking, TLS, process/child I/O, console,
threads/synchronization/futures/schedulers/channels/async, runtime lifecycle
and runtime performance owned by parallel work, macOS, and unrelated feature
work. Linux x86_64 was subsequently validated natively for the merged tree
(see above); macOS was not built, tested or benchmarked for `1.098-psi`.

---

## KD-003: Blocking DNS resolution runs outside operation deadlines

**Status:** resolved on Linux in `1.095-psi`; Windows source mirrored
(untested). Confirmed by source inspection in the `1.095-psi` security audit
(finding F-09) and fixed in `bd6b8420`.
**Affects:** `runtime/src/tls_openssl.cpp`, `runtime/src/net_linux.cpp`,
`runtime/src/dns_deadline.*`, `runtime/src/socket_windows.cpp`.

### Symptom and root cause

Connect/HTTP/TLS paths formerly called blocking `getaddrinfo` on Linux/POSIX
and `GetAddrInfoW` on Windows before entering the deadline-aware socket wait.
A slow or unreachable resolver could hold a network operation well past its
requested deadline.

### Resolution (`1.095-psi`)

Finite-deadline Linux TCP connect, UDP send-to and TLS connect now resolve
hostnames through a fixed 4-worker process-lifetime resolver pool and wait
only until the operation deadline; timeout returns `NRQ_NET_ERR_TIMEOUT` with
`ETIMEDOUT`. Queued timed-out requests are removed, and abandoned in-flight
lookups free their results when the worker returns. Windows source mirrors the
same bounded worker-pool design around `GetAddrInfoW` (uncompiled/untested on
this Linux host). Regression:
`NetTest.LinuxDeadlinesCoverBlockedDnsResolution` in `tests/unit/net_test.cpp`
blocks a debug resolver hook and asserts the bounded timeout and pending-count
drain.

### Remaining limits

The platform resolver call itself cannot be interrupted, so a permanently hung
lookup may continue occupying one bounded pool worker after the caller has
timed out; callers still receive their deadline, but repeated hangs can
consume the pool. `nrq_net_resolve`, `tcp_listen`, `udp_bind` and
`timeout_ms < 0` connect/send/TLS have no deadline and remain synchronous as
documented in `runtime/include/nirqoba/runtime/net.h`.


---

## KD-001: Headerless mark-loss race (cycle - 1 newborns)

**Status:** resolved and gate-verified in `0.957-beta`.
**First observed:** Phase 14w, before `0.695-beta`
**Resolved in:** Phase `0.957-beta`
**Affects:** full collections only. Minor collections have never shown it.

### Resolution (`0.957-beta`)

Root cause analysis identified the exact sequence behind the `bornep == cycle - 1`,
`full = 1`, `mark_word = 0x50000000`, `seen = 0`, `pushed = 0` failure signature:

1. **Preparing-phase mark poisoning (`mark_value_locked`, `store_root_value_locked`,
   `nrq_gc_root_copy`):** `begin_cycle` published `CollectionPhase::Preparing`
   and released `gc_mutex` before parking mutators. Any mutator calling
   `nrq_gc_root_store` or `nrq_gc_root_copy` in that window failed
   `begin_fast_barrier()`, took `gc_mutex`, and called `mark_value_locked(value)`.
   Because `mark_value_locked` checked `phase != Idle` (instead of
   `Marking || Sweeping`) and `finish_cycle_locked` had reset `active_mark.epoch`
   to `0`, the barrier set mark bits on parent objects before
   `prepare_cycle_locked` ran `active_mark.reset()`. When `enqueue_roots_locked`
   subsequently visited that pre-marked parent, `enqueue_object_locked` saw the
   mark bit already set and returned early without pushing the parent onto the
   worklist—leaving its child (a cycle *N-1* newborn, rescued on minor cycles by
   `remembered_young` but unrescued on full cycles) with `seen = 0, pushed = 0`.
2. **Dekker store-load ordering & `nrq_gc_root_store` bypass:** Upgraded
   `begin_fast_barrier()` and `begin_cycle()` from `acq_rel` (a compiler barrier
   only on x86-64) to `seq_cst`, removed the unfenced `Idle` bypass in
   `nrq_gc_root_store`, and restricted the `*slot == value` early-return to
   `Idle` with the generational barrier lowered.
3. **Pre-snapshot epoch stamping & sweep start-bit materialization:** Stopped
   stamping pre-snapshot TLAB objects flushed during `Preparing` with
   `cycle - 1` birth bits, materialized `page->starts_pending` before reading
   `page->object_starts` in `sweep_chunk_locked`, preserved overwritten slots
   and newborn children during `Sweeping`, synchronized `nrq_gc_mutator_leave`
   against stop-the-world handshakes, cleared stale H0 TLAB cursors on
   generation rollover, and converted `mark_bits`, `born_bits`, `object_starts`,
   and `h0_states` updates to `std::atomic_ref`.

4. **Whole-page `all_dead` vs active-cycle TLAB reservations:** Added
   `GcPage::tlab_reserved_cycle` stamped under `gc_mutex` whenever a mutator
   reserves a TLAB slab or spare run during an active cycle, preventing
   `sweep_chunk_locked`'s `all_dead` fast path from wiping free spans and
   re-releasing `[0..used)` underneath an active mutator reservation.

### Historical Symptom Record

`GcThreadStressTest.MixedAllocationUnderConcurrentCollection` fails on
`failure.stamp_mismatch`, having walked its cell chain and found a cell whose
stamp is no longer the one it wrote. The collector's own record for the cell it
freed is the evidence:

```
NRQ_FREED cell=... cycle=32 born=0 marked=0 whole_page=0 kind=0 layout=16
          live=41 gen=0 full=1 mark_word=50000000 bit=26 pagemarks=2
          seen=0 pushed=0 pending=0 after=0 clears=39 site=2
          nokids=0 below=0 bornep=31 bornnow=0 brefs=0 bnull=0
```

Read field by field:

- `gen=0 full=1` - a young object reclaimed by a full collection, not by a minor.
- `born=0 marked=0` - it was neither born in the freeing cycle nor marked.
- `seen=0 pushed=0` - the marker was never offered it, so no resolution could
  have rejected it and no mark could have been lost afterwards. It was simply
  never reached.
- `after=0 pending=0` - nothing was enqueued during the sweep and the worklist
  was empty when the sweep started, so this is not a mark that arrived too late.
- `nokids=0 below=0` - the address was inside a managed page and above its
  header; this is not a malformed-pointer report.
- `brefs=0 bnull=0` - the transition's born pass read no reference field at all
  in that cycle, so no newborn was walked at the marking-to-sweep boundary.
- `bornep=31` against `cycle=32` - **the page's birth stamp is one epoch behind
  the cycle that swept it.** The victim was a newborn of the previous cycle.

That last field is the entry's whole thesis: the lost object is always a newborn
of cycle *N-1* that cycle *N* then failed to reach. Every recorded failure, before
and after the publication-trace fix, shows `bornep == cycle - 1`.

### What the record establishes, and what it does not

Established: the reachability analysis at cycle *N*'s snapshot did not contain the
victim, and the object's birth stamp says it had been published and retained a
full cycle earlier. So this is not a publication visibility problem, not a
too-late mark, and not a born-pass gap in the cycle that frees the object.

Not established: **whether the mutator dropped the object from its roots between
cycles, or the collector's root enumeration missed a registered slot.** Those two
have different owners (test/host code versus collector) and different repairs, and
no instrument built so far separates them. The `NRQ_HOP` chain walk cannot: it
reports the chain as it stands at failure time, after a later cycle's prepare has
cleared the per-cycle provenance bits, so it attributes lanes from a different
instant. Any future attribution has to sample "was this object reachable from a
registered root at the snapshot" *during* the snapshot, not afterwards.

### Attempted and rejected

Each of these was implemented, measured, and reverted because the measurement did
not support it. The numbers are failure counts over the stated run counts.

| Attempt | Result |
| --- | --- |
| Deferred TLAB publication to cycle end | 3/520, no change |
| Marks held until cycle end | 1/150, no change |
| Root-store barrier region rework | 2/500, no change |
| Born-object marking at allocation ("allocation is black") | 200/200, no gain |
| Born-pass drain of the leftover worklist | 2/260, no change |
| All-phase publication tracing (tracing in `Preparing` too) | 37/300, regression |
| Structural traversal audits, preemption-window checks | no reproducible failure |

Two further attempts were retracted rather than kept:

- **Major-promotion asymmetry.** `sweep_object`'s major branch does not call
  `remember_children_locked()` where the minor branch does. Measurement showed a
  child written before publication is marked and promoted with its parent, so the
  asymmetry cannot produce this signature. Not applied.
- **"Premature reclamation at marking".** Reported from a diagnostic that read the
  phase tag before the object state; the two came from different instants. The
  sweep had reclaimed an object that was legitimately unreachable. Retracted.

Kept, because they are contract-correct even though neither moved the rate:
`publish_one_range_locked` and the single-object publication path now trace
published objects during `Marking` as well as `Sweeping` (`5f3d249`), and the
trace-time field provenance lanes exist behind `NRQ_GC_VISIT_TRACK` (`cc168f5`).

### Mitigation: attempted, measured, rejected

A conservative retention rule was implemented at the marking-to-sweep transition:
for every page whose birth stamp was one or two cycles behind the active cycle,
each live object was marked (`retain_previous_cycle_newborns_locked`), so that the
cohort of recent newborns survived the cycle that would otherwise reclaim part of
it. Two generations rather than one were covered because two post-publication-fix
failures showed `bornep == cycle - 2` on pages that had received no births since.

What the measurement said:

- **The stress gate passed.** 500 consecutive `GcThreadStressTest` runs, zero
  failures, against 2 failures in 500 for the same tree without it.
- **The suite did not.** With the rule in place `nirqoba_unit_tests` stalls at
  `GcTest.RootStoreSynchronizesConcurrentMutationAndCollection` (the 66th test):
  it reached 65 passes in 115 s and then made no further progress in the next
  150 s. That test passes in under a second both with and without the rule when run
  alone, so the stall depends on state accumulated by the preceding tests, not on
  the rule misfiring in that one test.
- **Two implementation variants were tried before abandoning it.** Draining the
  worklist the retention created made it worse (draining after mutators resume can
  absorb barrier work without bound); shading children instead of marking objects
  removed that, and the stall remained; removing the shading as well left the stall.

A change that meets the flakiness gate by making the collector stop making progress
in an existing test is not a mitigation, so the rule was reverted and the tree
returned to `5f3d249` behaviour. This candidate remained open during the Phase 14w
investigation and was later resolved and gate-verified in `0.957-beta`; see the
Resolution section above.

### Temporary workaround, verbatim

The reverted code is kept here so it can be reapplied without re-deriving it. It
is safe for the stress test and unsafe for the suite (see above), so it belongs
behind a build or runtime switch if it is ever used again, never unconditional.

```cpp
// Called at the marking-to-sweep transition, immediately after
// mark_born_references_locked(), before the first sweep slice.
void retain_previous_cycle_newborns_locked() {
  if (active_collection_is_minor) return;   // full cycles only: the loss is
                                            // recorded only with full=1, and a
                                            // minor's page-level survivor test
                                            // reads marked_young_objects.
  const uint64_t epoch = active_cycle_epoch;
  if (epoch < 2) return;
  for (auto& entry : gc_pages) {
    GcPage* const page = entry.get();
    if (!page || page->live_objects == 0) continue;
    if (page->born_epoch == 0 || page->born_epoch + 2 < epoch) continue;
    const uint64_t* const start_bits = start_bits_for_scan_locked(*page);
    if (!start_bits) continue;
    for (size_t word = 0; word < page->object_start_words; ++word) {
      uint64_t bits = start_bits[word];
      while (bits != 0) {
        const unsigned index = static_cast<unsigned>(std::countr_zero(bits));
        bits &= bits - 1;
        const ObjectRef object{
            page->storage + (word * 64 + index) * kObjectStartAlignment, page};
        if (object_marked(object)) continue;
        set_object_marked(object, true);
      }
    }
  }
}
```

Three details are load-bearing and each was got wrong once:

1. **Do not push marks onto the worklist.** `trace_children(object,
   mark_reference_value, nullptr)` enqueues, and `pending_at_sweep_start` then
   records a promise the sweep never keeps. Draining afterwards is worse: it runs
   after `resume_mutators()`, so a mutator's barrier work refills the worklist and
   the drain loop absorbs it without bound. If children must be reached, use a
   shade-only callback that calls `set_object_marked` and never `mark_value_locked`.
2. **Do not shade children at all** unless the cost is measured. Every shaded
   reference is a `find_object_locked` under the heap lock; that variant was slower
   and stalled the suite just the same.
3. **Full cycles only.** Marking young objects during a minor invalidates the
   `marked_young_objects == 0` half of the whole-page survivor test.

Measured: 500 consecutive `GcThreadStressTest` runs with this in place, 0 failures,
against 2 in 500 without. `nirqoba_unit_tests` reached 65 passes and then stopped
making progress at `GcTest.RootStoreSynchronizesConcurrentMutationAndCollection`.

### When this is reopened

The workaround treats the symptom: it keeps a cohort alive one extra cycle, which
is enough for the mutator to publish the object, but it never answers why the
snapshot did not contain it. A fix round should not start from the collector.

1. **Instrument the snapshot, not the aftermath.** The decisive missing datum is
   "was this object reachable from a registered root at the instant the snapshot
   was taken". Sample it *during* `prepare_cycle_locked` (root slot to object,
   object to page bit) and stamp the sample with the cycle. Anything read after
   the cycle is a different instant - that mistake produced the retracted
   "premature reclamation at marking" finding in 14w.3.
2. **Separate the two candidate causes with one bit.** If the victim's snapshot
   bit is clear, the mutator did not have the object in a registered slot at that
   instant: look at the host code's root discipline (the stress test's own chain
   window between `allocate` and `nrq_gc_root_copy` is exactly such a window) and
   at whether `nrq_gc_root_store`'s Idle fast path can lag a snapshot. If the bit
   is set, a registered slot held it and `enqueue_roots_locked` missed it: look at
   root enumeration, slot typing, and frame registration.
3. **Reproduce deterministically before changing the collector.** The current
   reproducer is probabilistic at 1 in 250. A test that forces the sequence -
   birth in cycle N, no publication until cycle N's sweep, root store between
   snapshot and marking - is the only thing that can gate a fix. Do not accept a
   test that only observes address reuse, and do not accept a diagnostic whose
   phase label and object-state sample can come from different phases.
4. **Re-measure before trusting any candidate.** Every fix in the table above was
   reverted on measurement; two were retracted after the measurement was shown to
   be invalid. A candidate needs `GcThreadStressTest` 500 runs at 0 failures and
   the full suite (541/541 and 744/744) green *at the same time*, plus a
   production-path timing check against the pre-change binary.
5. **Remove this workaround in the same commit as the fix**, not afterwards. A
   fix verified under retention has not been verified.

### Gate

`GcThreadStressTest`, 500 consecutive runs, `NRQ_GC_VERIFY_MARKS` unset and visit
tracking unset, on the RelWithDebInfo build.

**Current status: MET (`0.957-beta`).** 500/500 consecutive runs of
`GcThreadStressTest` passed with **0 failures** in 81.7 s (covering all 5
concurrent stress tests, 2,500 total test executions), alongside
`nirqoba_unit_tests` **589/589** and `tests/run_tests.py` **951/951** green in
the same RelWithDebInfo build.

---

## KD-002: H0 TLAB performance inversion and refill overhead

**Status:** resolved and gate-verified in `0.957-beta`.
**First observed:** Phase 15e, on `34580f1` (`0.727-beta`)
**Resolved in:** Phase `0.957-beta`

### Resolution (`0.957-beta`)

Root cause analysis identified both halves of the defect:

1. **Unpublished H0 TLAB shared-field fallback (+26.3 MiB RSS, 3.5x wall-clock
   inversion):** Compiled `CycleNode` allocations immediately invoke
   `nrq_gc_register_shared_fields(node, descriptor, count)` while the newly
   allocated H0 object is still unpublished in the mutator's TLAB. Because
   `find_object_locked` returned invalid for unpublished start bits, every
   single H0 TLAB object bypassed the per-page `shared_table` + TLS memo and
   fell back to locking `gc_mutex`, locking `registry.mutex`, and allocating an
   entry in `std::unordered_map<void*, const SharedTable*>`. Resolving the
   owning headerless page directly from the thread's active H0 TLAB (and
   `page_directory.find` on page switches) plus tracking `field_entry_count`
   atomically eliminates all per-object map entries and sweep lock contention.
2. **Clamped H0 bump windows & bounded free-run batching:** Added
   `MutatorState::h0_slab_end` and `clamp_h0_window`, removed double-counting of
   `unflushed_bytes` in `nrq_gc_inline_try_allocate_h0`, and capped reclaimed
   free-run hoarding to one page (`kGcTlabBytes`) while preserving the full-page
   refill profile.
3. **Compiler reachability & inline H0 lowering (`TirToMlir.cpp`):** Extended
   `summarize_mutator_regions` to include functions containing GC-classified
   `memory.allocate` sites (`collector_sites_`) and emitted
   `emit_inline_h0_planned_allocation` directly at `nrq_gc_allocate_planned`
   sites using the `NrqGcFastTls` ABI with cold slow-path fallback.

### Historical Symptom Record

Two facts, measured separately, together explain why Phase 15e could not produce
an optimization.

1. **The inline fast path never ran.** An A/B of the 15e build against `0.727-beta`
   on the 40k-node shape produced 10/25 and 9/25 wins - no effect. The generated
   LLVM contained no `nrq_gc_mutator_enter` call at all, so `thread_mutator.depth`
   was 0, `begin_fast_barrier()` returned false, and every allocation took
   `allocate_locked` under `gc_mutex`. The runtime's per-thread headerless slab was
   never installed (`h0_fast_layout == NULL`), so an inline sequence that tests the
   slab's layout and slot size could only ever fall through to the runtime call.
2. **The regime it optimizes is the slow one.** With the region forced open, the
   runtime's own TLAB diagnostic reports `inline_hits=39995 slow_calls=0` - the
   inline bump is doing all the work - and the result is still slower than the
   locked path.

### Root cause of the unreachability

`function_uses_gc` decides mutator-region membership from *managed types*. A
`memory.allocate<T>` result is a plain `P_...` pointer in TIR, and its tier (H0,
H8, H16) is chosen later by the runtime, so a function that only allocates holds
no managed value and opens no region. `summarize_mutator_regions` therefore omits
it, the emitted function never calls `nrq_gc_mutator_enter`, and the allocator is
correct but permanently on its locked path.

Opening the region for allocation sites (`memory.allocate`,
`memory.shared_allocate`, `array.allocate`) is enough to make the TLAB reachable;
it was implemented, measured, and reverted in 15e because on its own it moves
compiled programs into the slower regime below.

### Measurements

Same compiler, same runtime, same source; only a build-time switch differed.
400,000 nodes of a 16-byte record (`sizeof(CycleNode)`, so the allocation is in
bounds), 15 interleaved pairs, median wall clock and peak working set:

| Route | Wall | Peak RSS |
| --- | ---: | ---: |
| Locked path (what compiled programs use today) | **73.65 ms** | **19.55 MiB** |
| Mutator region + inline H0 bump | 255.85 ms | 45.87 MiB |
| Mutator region + runtime TLAB entry | 1072.72 ms | 45.88 MiB |

Read down the column: inline bump vs runtime TLAB entry is **4.2x** (1072.72 ->
255.85 ms) at the same memory, and TLAB + inline vs locked is **3.5x slower and
26.3 MiB heavier**. At 40k nodes the same ordering holds on a smaller scale (97.0
ms inline off, 31.5 ms inline on), so the direction is not a function of scale.

### Why the regime loses, and why inlining cannot rescue it

Peak RSS is the clearest signal: 400k bindings of 16 bytes is 6.4 MB of live
payload, yet the TLAB routes hold 45.87 MiB against the locked path's 19.55 MiB.
The slab reservation and per-page state (`h0_states`, one byte per slot) are
proportional to reserved span, not to live objects, and a refill reserves a byte
budget that the workload never consumes. The locked path allocates into the page
it is already filling, so its footprint tracks the live set.

The per-object entry is therefore not the problem: making it ~10 ns (inline bump)
still lands 3.5x behind. What remains is slab sizing, reservation policy, and
refill frequency - an allocator design question, not a lowering question.

### Attempted and rejected

| Attempt | Result |
| --- | --- |
| Inline H0 bump for single-object allocations | 4.2x inside the regime, 3.5x behind locked overall; reverted |
| Mutator region for allocation sites | Required for any TLAB work, but routes compiled programs into the slower regime; reverted |

### Mitigation

None is needed for correctness and none is applied: single-object H0 allocation
stays on the locked runtime path, unchanged from `0.727-beta`. The reverted 15e
lowering is not kept behind a switch; it is recorded in this entry only.

### Related observation: the pool tier requires a literal size operand

Found while fixing the `stress_test_5` byte counts. `memory.allocate<Event>(8192)`
classifies as *pool*, while `memory.allocate<Event>(8 * 1024)` - the same value -
classifies as *arena*. Tier selection only considers a literal operand
pool-eligible, which forces a magic byte count into the benchmark. This is a
separate defect with a much smaller blast radius (it changes which tier serves a
site, never whether the program is correct) and is not fixed here.

### When this is reopened

Start from the allocator, not the lowering.

1. **Measure the reservation, not the object.** For a fixed live set, vary slab
   span and byte budget and record peak RSS and refills. The 19.55 vs 45.87 MiB
   gap is the target; a TLAB regime that cannot get within ~10% of the locked
   path's footprint will not win on wall clock either.
2. **Then re-apply the inline bump.** It is worth 4.2x once the regime is
   competitive, and its contract (`nrq_gc_inline_try_allocate_h0`: gate, slab
   layout/slot match, accounting window, state byte, pending counters) is already
   verified at 100% coverage on 40k allocations.
3. **Re-measure both shapes.** The 400k CI shape above (in bounds) and
   `stress_test_5`'s collector phase, interleaved against the same build without
   the region. Do not accept a single-run comparison; the host's spread is
   comparable to the effect this entry is about.

### Gate

A compiled allocation-only program that uses TLABs must reach **wall clock <=
the locked path and peak RSS <= the locked path** on both shapes above, with
`nirqoba_unit_tests` and `tests/run_tests.py` green in the same build.

**Current status: MET (`0.957-beta`).** Measured on the RelWithDebInfo build
(15 runs each, `-O2`):
- **400k 16-byte `CycleNode`:** median wall clock **41.07 ms** (vs `73.65 ms`
  locked baseline, `255.85 ms` 15e inline), median peak RSS **19.12 MiB** (vs
  `19.55 MiB` locked baseline, `45.87 MiB` 15e inline), `NRQ_GC_TLAB_DIAG=1`:
  `inline_hits=399902 slow_calls=98 hit_rate=99.9755% slow_locked=0`.
- **`stress_test_5`:** median wall clock **22.91 ms**, median peak RSS
  **10.32 MiB**.
- Suites in the same build: `nirqoba_unit_tests` **589/589** and
  `tests/run_tests.py` **951/951** green.
