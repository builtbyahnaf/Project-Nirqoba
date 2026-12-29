# NVE Phase S3 Qualification Report: Secret Ownership, Lifecycle and Secure Memory Completion (`1.242-beta`)

## Scope and commit range

- **Phase:** S3 only (no S4 cryptography, no completed S5 or unrelated phase work).
- **Baseline:** `5babc090` (`1.234-beta` S2 qualification report) on `main`.
- **Delivery:** **58 S3 commits from `5babc090` through the original
  qualification report `7a60d1cf`**, plus the S3 gap-review remediation
  commits listed below (no push, tag or release). The range
  `5babc090..HEAD` also includes merge commit `0103eb1e` and three unrelated
  commits brought in from remote `main` (`6aa1f714`, `e4fd6849`, `18592588`
  README/banner edits); excluding those, every S3 commit is a conventional
  atomic commit with explicit paths only. This report was refreshed by the
  final documentation commit of the remediation set.
- **Version label:** `1.234-beta` -> `1.242-beta` (`nirqoba version` reports
  `Nirqoba version 1.242-beta`); numeric project version remains `0.431.0`.
- **Architecture reuse:** S3 completes secret storage ownership and lifecycle
  on the existing HMMM/CDMM owned-pointer model, existing cleanup machinery,
  existing `memory.secure_allocate`/`secure_zero`/`secure_release` runtime
  family and existing Phase 8.2 secret provenance engine. No parallel
  ownership category, storage class, verifier or allocator was introduced.
- **Working tree preservation:** the approximately 105 pre-existing
  modified/untracked lines were left untouched; only explicit S3 paths were
  staged. `docs/nve/THREAT_MODEL.md` was not modified, staged or committed.

## Delivered semantics

### Explicit storage API (`lib/std/secret.nrqba`)

- `secret.acquire<T>(bytes) -> owned secure T*` returns zero-initialized
  storage from `memory.secure_allocate`; allocation failure returns a null
  owner.
- `secret.zero<T>(borrow mut secure T*, bytes)` clears the requested prefix
  through the validated runtime entry point; the borrow ends before a later
  release.
- `secret.release<T>(owned secure T*)` consumes the owner through
  `memory.secure_release`, which zeroes the full tracked allocation before
  deallocating it. Local owners also receive automatic lexical cleanup on scope
  exit and early return.
- `secret.duplicate<T>(borrow secure T*, bytes) -> owned secure T*` is always
  explicit. It allocates a second independent owner and returns null for a null
  source or a failed destination allocation; zeroing or releasing one owner
  never affects the other.

### Domains, ownership and lifecycle rules

- Resource-domain forms are `owned secure T*`, `borrow mut secure T*` and
  `borrow secure T*`. Sema tracks explicit release and move state on existing
  symbols and aggregate fields; branch joins retain only facts that hold on
  every path.
- Rejected with `NRQ3075`: real use after release, distinct secure
  use-after-move, double release, release through a borrow, release while a
  borrow is live, wrong-domain release, resizing, implicit duplication, and
  access to a released secure field.
- `memory.secure_zero` requires a live secure allocation or mutable borrowed
  secure pointer; `memory.secure_release` is the only release family for secure
  allocations and rejects plain, shared or borrowed pointers.
- Aggregate fields keep their secure resource domain. Explicit field release
  transfers the pointer out and nulls the slot, so automatic aggregate drop does
  not release the same storage twice.
- Ownership transfers through `owned secure` parameters/returns, generics,
  struct/aggregate fields, containers and closures follow existing move,
  borrow and escape checks. Secure storage cannot cross FFI/variadic/external
  boundaries (`NRQ3076`), cannot remain owned across an `await` (`NRQ3039`), and
  capturing closures passed to `thread.spawn` are rejected (`NRQ3015`).

### Secret-flow propagation through storage

- Acquired, duplicated, returned, wrapper, generic, aggregate-field, list
  container, closure-capture and direct thread-closure actuals retain secret
  origin and fail closed under `--nve-policy=enforce` with `NRQ3060`
  (`NRQ4110` advisory by default where applicable). Reviewed
  `secret.declassify` clears the obligation; it remains capability-gated and
  fails closed under `--capability-runtime=require` (`NRQ3072`).
- Direct secret arguments to capture-free thread closures propagate into the
  closure's disclosure obligation; a declassified actual is clean while a
  direct secret actual to a disclosure sink is rejected. Propagation through a
  nested call inside that closure was not confirmed in this milestone and is
  recorded as a clear limitation.

### Diagnostics added by S3

- **`NRQ3075`** (`kSecretLifecycleViolation`): secure lifecycle misuse (use or
  double use after release, distinct secure use-after-move, released
  aggregate-field access, double release, release/zero violations expressed as
  secure-allocation state).
- **`NRQ3076`** (`kSecureMemoryViolation`): secure memory crossing a forbidden
  boundary or violating its secure domain (FFI/variadic/external escape,
  `secure_zero` on a plain pointer or immutable borrow, resizing, release
  through the wrong memory family).
- `NRQ3075`/`NRQ3076` are policy-independent compile-time errors, not
  advisories; `NRQ3060`, `NRQ3039`, `NRQ3015` and `NRQ3072` retain their
  existing roles.

### Runtime validation and zeroization

Windows runtime (`runtime/src/allocator_windows.cpp`), with the Linux source
(`runtime/src/allocator_linux.cpp`) structurally mirrored:

- `nrq_memory_secure_allocate` rejects zero-length, zero/unaligned/overflowing
  requests with null, creates no registry entry, and leaves a selected
  allocator usable after callback failure.
- `nrq_memory_secure_zero` rejects null, overflowing, untracked/interior,
  non-secure, shared and concurrently racing pointers or oversized ranges;
  zero-byte requests are accepted after validation; partial prefix zeroing is
  supported.
- `nrq_memory_secure_release` accepts null as a harmless no-op, validates a
  live tracked secure allocation, zeroes the full original allocation size even
  after a partial prefix zero, then deallocates. Invalid, shared, non-secure,
  double, racing and non-LIFO stack release paths fail closed through the
  runtime fatal path. The global allocator registry lock is not held during
  the deallocation callback.

## Key files

- `lib/std/secret.nrqba`: `acquire`, `zero`, `release`, `duplicate` wrappers
  over the secure-allocation family.
- `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/NVE/Provenance.cpp`,
  `compiler/include/nirqoba/Diagnostics/Diagnostic.h`: resource-domain pointer
  checks, release/move state tracking including aggregate fields, boundary and
  lifecycle diagnostics `NRQ3075`/`NRQ3076`, monomorphized generic-call
  resolution fix, secret-flow propagation through storage/wrappers/containers
  and direct thread-closure payloads.
- `runtime/src/allocator_windows.cpp`, `runtime/src/allocator_linux.cpp`,
  `runtime/include/nirqoba/runtime/allocator.h`: validated secure allocation,
  zero and release implementation.
- `tests/integration/{positive,negative}/nve_secret_*`: 85 fixtures (45
  positive, 40 negative), including 29 original S3 lifecycle fixtures and 20
  gap-review remediation fixtures.
- `tests/unit/allocator_test.cpp`: S3 allocator failure/zeroization/duplicate
  unit tests; `tests/unit/symbol_table_test.cpp`: released-subaggregate
  invalidation unit test.
- `benchmarks/nve/run_secret_benchmark.py`,
  `benchmarks/nve/results-secret-1.242-beta.json`, `benchmarks/nve/README.md`:
  S3 workload additions, IR retention checks, handle-ownership fix and saved
  measurements.
- `docs/nve/SECRET_HANDLING_DESIGN.md` (section 10), `docs/nve/SEMANTICS.md`,
  `docs/nve/MEMORY_SAFETY_INTEGRATION.md`, `docs/nve/VERIFICATION_MATRIX.md`,
  `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/nve/OPT_IN_POLICY.md`,
  `docs/memory/management.md`, `docs/memory/allocators.md`,
  `docs/releases/VERSION_LOG_v2.md`, `CMakeLists.txt`.

## Validation (Windows x64, MSVC developer build)

### Focused test commands and results

- `python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe
  --skip-memory-model --filter "nve_secret_"`: **85/85 passed** (45 positive,
  40 negative). Coverage includes direct and stdlib lifecycle runtime,
  partial prefix zeroing, allocation-failure cleanup, generic-owner safety,
  scope-exit and early-return cleanup, struct-field lifecycle, allocation/zero/
  release validation failures, use-after-release, use-after-move, double
  release, release-through-borrow/live-borrow/wrong-domain/resizing/implicit-
  duplication rejection, FFI/variadic/external boundary rejection, async-await
  storage rejection, capturing thread-closure rejection, declassify
  capability-require rejection, flow-disclosure rejections through acquire,
  duplicate, wrapper, returned allocation, struct field, generic, container,
  closure and thread-closure paths, declassified thread safety, and optimized
  IR retention. Gap-review additions cover partial/zero-length/dynamic zero
  classification retention, full-zero clearing, cast/conditional FFI and
  reallocate/deallocate rejection, secure-field and released-source rejection,
  list-clear provenance fallback, validated bounded duplication, duplicate
  lifecycle/type rejection, nested released-field aggregate rejection and
  optimized duplicate/release IR retention.
- `python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe
  --skip-memory-model --filter
  "nve_secret_|nve_capability_runtime|resource_fields|secure_allocation|collections_list"`:
  **124/124 passed** (0 failed, 0 skipped), confirming existing S2 capability
  runtime, resource-field, secure-allocation and list fixtures remain intact.
- `build/msvc-dev/tests/nirqoba_unit_tests.exe AllocatorTest`: **74/74 passed**,
  including the original S3 tests and three secure-duplication tests (bounded
  copy into independent owner with profiler counts and null/zero behavior;
  fatal rejection of oversized, interior, non-secure, shared and released
  sources; allocation failure clears source in-flight state and leaves the
  source usable/releasable).
- `build/msvc-dev/tests/nirqoba_unit_tests.exe SymbolTableTest`: **4/4 passed**,
  including `ReleasedFieldInvalidatesContainingSubaggregates`.
- Focused NVE/compiler unit suites (`AllocatorTest`, `SymbolTableTest`,
  `MlirPipelineTest`, `TirTest`, `NveMemoryAnalyzer`, `NveMemoryManifest`,
  `NveRejection`, `NveRuntimeMode`, `NveStaticVerifier`, `NveTirIntegrity`,
  `NveContractVerification`, `NveVerificationIR`): **all passed**
  (74, 4, 31, 47, 8, 1, 15, 12, 26, 4, 22 and 10 tests respectively).
- `build/msvc-dev/bin/nirqoba.exe version`: `Nirqoba version 1.242-beta`
  (x86_64-pc-windows-msvc, LLVM/MLIR 23.1.4).
- **IR inspection:** raw and `-O2 --ipo=aggressive` fixtures retain
  `nrq_memory_secure_zero` and `nrq_memory_secure_release` for explicit
  lifecycle calls, scope-exit cleanup, early-return cleanup and stdlib
  ownership transfer; LTO fixture confirms retention. Non-secret values emit
  no secret runtime metadata or guards.
- **S3 benchmark harness:** full run completed cleanly (`PYEXIT=0`); all
  workload output checks, expected warning/rejection outcomes and optimized-IR
  call-retention invariants passed in both optimization modes.

Focused suites were used rather than rerunning the full unit and integration
suites; the baseline suites recorded for prior milestones remain as previously
qualified.

## S3 gap-review remediation

An independent S3 gap review confirmed five defects; each was fixed with
focused regression tests before final qualification:

1. **Provenance reset count.** `Provenance::secure_allocation_bytes` tracks
   literal allocation sizes and propagates through comparisons, joins,
   parameter-dependent summary instantiation and summary effects. A reset
   clears secure provenance only when a literal count equals the tracked
   allocation size; partial, zero-length, dynamic, oversized and unknown
   resets preserve provenance and `Origin::Secret` (`NRQ3060` under enforce).
   Regression fixtures: `negative/nve_secret_{partial_zero,zero_length,dynamic_zero}_keeps_classification`
   and `positive/nve_secret_full_zero_clears_classification`.
2. **Recursive secure-source facts.** `collect_root_symbols`,
   `find_root_symbol`, `secure_source_facts` and
   `cleanup_for_owned_expression` follow casts, both conditional branches,
   secure pointer/pointee and cleanup domains, producers/returns, symbol roots
   and released fields. FFI, `memory.reallocate` and `memory.deallocate`
   reject secure pointers, roots, call-produced owners, released targets and
   both conditional branches. Regression fixtures:
   `negative/nve_secret_{ffi_cast,ffi_conditional,reallocate_cast,reallocate_conditional,reallocate_secure_field,deallocate_cast,deallocate_conditional,deallocate_released_source}_rejected`.
3. **Pointee-only reset/invalidate.** `MutationSpec::pointee_target` skips the
   pointer variable's own lvalue slot for `secure_zero`/`secure_release`;
   non-pointee `list.list_clear` keeps its fallback behavior. Regression
   fixture: `positive/nve_secret_list_clear_provenance_runtime`, with existing
   `positive/collections_list` and `positive/collections_list_owned_strings`
   passing.
4. **Validated secure duplication.** Added
   `nrq_memory_secure_duplicate(const void*, size_t, size_t)` to Windows and
   Linux allocator sources; compiler Sema/Parser/TIR verifier/lowering,
   runtime attribute policy (`nounwind`, `return_noalias`, read-only captured
   source), memory-safety, resource-guarantee and provenance integration; and
   `lib/std/secret.nrqba` `duplicate<T>` delegates to
   `memory.secure_duplicate<T>`. Null source, zero bytes or allocation failure
   returns null and clears source in-flight state; invalid/interior/
   non-secure/shared/released/oversized sources fail closed; non-secure source
   is `NRQ3076`, released/moved source is `NRQ3075`, and deterministic-cleanup
   or managed payloads are rejected. Regression coverage:
   `negative/nve_secret_duplicate_{plain_source,released_source}_rejected`,
   `positive/nve_secret_duplicate_{bounded_runtime,lto_ir_preserved_runtime}`
   (the latter asserts `nrq_memory_secure_duplicate` and
   `nrq_memory_secure_release` survive `-O2 --ipo=aggressive`), and three
   `AllocatorTest.SecureDuplicate*` unit tests.
5. **Released secure-field descendants.** `field_is_released` is
   descendant-aware; tuple/member checks ignore aggregate-base probing; whole
   aggregate references and aggregate/array field moves containing a released
   secure field are rejected with `NRQ3075`. Regression coverage:
   `SymbolTableTest.ReleasedFieldInvalidatesContainingSubaggregates`,
   `negative/nve_secret_nested_field_use_after_release_rejected`,
   `negative/nve_secret_aggregate_whole_use_after_field_release_rejected` and
   `positive/nve_secret_nested_sibling_field_after_release_runtime`.

## Performance findings

Reproducible benchmark: `benchmarks/nve/run_secret_benchmark.py` (median of 5
compile runs / 7 runtime runs after 1 warmup; Windows AMD64 shared host;
200,000 allocation iterations; `-O2` vs `-O2 --ipo=aggressive`; saved record
`benchmarks/nve/results-secret-1.242-beta.json`).

### Compile-time workloads

| Workload | `-O2` median | `-O2 --ipo=aggressive` median | Result |
|---|---:|---:|---|
| Ordinary unannotated | 160.7 ms | 159.7 ms | 0 warnings, 0 guards, 0 secret metadata |
| Advisory secret-sensitive | 154.6 ms | 158.9 ms | 15 `NRQ4110`, 0 errors, 0 guards |
| Explicit compile-time analysis | 167.4 ms | 173.4 ms | accepted, 0 guards, 0 secret metadata |
| Enforce-rejected disclosure | 39.1 ms | 39.9 ms | `NRQ3060`, no `NRQ4110` fallback, no executable |

### Runtime lifecycle workloads (`--nve-policy=enforce`)

| Workload | `-O2` ns/iter | `-O2 --ipo=aggressive` ns/iter | Delta vs control (`-O2` / IPO) |
|---|---:|---:|---:|
| Ordinary `memory.allocate`/`deallocate` control | 128.0 | 133.4 | — |
| `secret.acquire` + explicit zero + `secret.release` | 405.1 | 413.2 | +277.2 / +279.8 |
| `secret.acquire` + `secret.duplicate` + zero copy + release both | 618.4 | 694.6 | +490.5 / +561.2 |
| `owned secure byte*` helper transfer + zero + release | 420.4 | 422.0 | +292.4 / +288.6 |

- Secure release added **233.0/228.4 ns** per iteration over ordinary
  allocation/release; the extra explicit zero pass added **56.9/62.5 ns** on
  this host.
- All secure-lifecycle workloads retained the expected optimized-IR
  `nrq_memory_secure_allocate`/`nrq_memory_secure_zero`/
  `nrq_memory_secure_release` call sites (duplicate: two allocation and at
  least two release call sites).
- The secure-runtime call counter was fixed to include tail-call forms, and
  the benchmark harness now leaves process-handle ownership to `Popen` so
  Python 3.12 no longer emits duplicate-close exceptions.
- These are single-host relative measurements, not portable performance
  guarantees. They do not imply zero cost or universal erasure.

## Platform qualification and limits

- **Qualified:** Windows x86_64 MSVC developer build (`RelWithDebInfo`);
  allocator unit tests and integration fixtures covering Windows-specific
  behavior are restricted to `win32` hosts where appropriate.
- **Not qualified:** Linux runtime source is structurally mirrored but not
  compiled or qualified in this milestone; non-Windows targets remain
  unqualified. Debug builds remain unsupported by design because the pinned
  MLIR SDK is a Release build with the dynamic Release CRT.
- **No universal erasure.** Zeroization and release cover only bytes in the
  tracked secure allocation. Copies made before/during its life, aliases,
  compiler values, registers, stack spills, temporary buffers, allocator
  caches, external libraries, OS/syscall behavior and hardware remain outside
  the erasure claim. Validated secure duplication copies only the requested
  bytes into one tracked owner and does not claim to erase source copies,
  prior copies, temporaries, registers or backing memory.
- **No added protection classes:** no encryption, constant-time execution,
  side-channel protection, memory encryption or runtime taint tracking.
  Classification remains an explicit compile-time property; `classify` does
  not move ordinary values into secure storage or inject cleanup.
- **Known clear-failure limitations:** the parser does not accept a
  resource-domain qualifier on a `borrow source` return type; generic
  `secret.*` wrappers over aggregate-owned secure pointer fields can fail with
  a borrow/lifetime `NRQ3015` mismatch; reinitializing an owned field after
  explicit release is rejected with `NRQ3015` rather than accepted; and nested
  call propagation inside a capture-free thread closure was not confirmed
  (capturing thread closures are rejected outright). These fail closed and do
  not silently weaken ownership or disclosure checking.
- **Existing S2 behavior preserved:** Windows x86_64-qualified runtime
  capability behavior remains unchanged; non-Windows fails closed; static-only
  capability paths retain zero runtime overhead.

## Documentation and security workpaper handling

User-facing secret handling design, semantics, memory-safety integration,
verification matrix, implementation status, opt-in policy, ordinary memory
management/allocator documentation, release log entry and this qualification
report are committed in the repository. Security workpapers were kept only
outside the repository under
`D:\Actual Project Files\My Top Tier\Mine\For Nirqoba\Confidential\`;
**no threat-model, attack-matrix, vulnerability-inventory, exploit-note or
equivalent threat-related document was created, copied, staged or committed
inside this repository during S3.** Existing tracked documentation such as
`docs/nve/THREAT_MODEL.md` was not modified by S3. S3 was not pushed, tagged or
released, and S4 cryptography / S5 work was not started.