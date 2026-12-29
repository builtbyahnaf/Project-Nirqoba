# NVE Phase S2 Qualification Report: Explicit Runtime Capability Enforcement and Authority Isolation (`1.234-beta`)

## Scope and commit range

- **Phase:** S2 only (no S3 or unrelated phase work).
- **Baseline:** `8621cf14` on `main`.
- **Delivery:** 63 atomic conventional commits from `8621cf14` through the
  commit containing this report (no push, tag or release).
- **Version label:** `1.231-beta` -> `1.234-beta`; numeric project version
  remains `0.431.0`.
- **Architecture reuse:** S2 extends the existing NVE compile-time capability
  model and provenance engine. It does not introduce a parallel verifier,
  capability catalog or runtime permission framework.

## Delivered semantics

### Two explicit paths

- **Static path (default, unchanged):** `@capability` ceilings,
  `@requires` annotations, `Capability` tokens, attenuation and revocation
  remain compile-time only. Static-only capability programs receive no runtime
  guard, registry lookup or hidden metadata.
- **Runtime path (explicit):** source obtains a `capability.RuntimeCapability`
  handle through `capability.bind` or
  `capability.use runtime(token, "op", resource[, ttl])` (desugared to
  `capability.use_runtime`) and passes it to a mediated standard-library
  operation adjacent to the protected OS operation. There is no silent
  upgrade or downgrade; unsupported platforms and denied grants fail closed.

### Policy selection

- Modes: `optional` (default) and `require`.
- Precedence: CLI `--capability-runtime` > root manifest
  `[capability] runtime` > default `optional`.
- `require` rejects static-only catalog calls, FFI boundaries and unresolved
  indirect calls with `NRQ3072`, and unqualified targets with `NRQ3073`.
- Reserved `nrq_cap_*` declarations/calls outside shipped libraries and invalid
  runtime sugar/API use are rejected with `NRQ3074`.
- Static capability mismatch remains `NRQ3063`.

### Runtime authority model

- Opaque registry-backed handles issued by `nrq_cap_bind`; handles are not
  derived from caller-chosen identifiers, integers or strings. A handle is
  returned even for denied/invalid/unsupported bind requests, and every
  mediated operation fails closed with a negative `NRQ_CAP_ERR_*` code.
- Operation- and resource-bound grants for the reviewed runtime catalog:
  `fs.read_text` -> `fs.read`, `fs.write_text` -> `fs.write`,
  `env.var`/`env.exists` -> `env.read`,
  `env.set`/`env.remove` -> `env.write`,
  `net.tcp_connect` -> `net.connect`, `process.run` -> `process.exec`.
- Monotonic millisecond TTL leases (`<0` none, `0` immediate expiry, `>0`
  bounded lease); attenuation only narrows and cannot extend the parent
  deadline; children share the authority root.
- Operation start and revocation are linearized by the authority-root mutex:
  an operation that began before revocation completes; an operation beginning
  after revocation fails with `-2`. Revoking a root revokes attenuated
  children.
- Release leaves a non-reusable tombstone (`-10`); repeated release returns
  `0`; stale copies do not alias future grants.
- Filesystem grants capture the file identity at bind time and verify identity
  on the opened handle at use time, returning `-9` on replacement, deletion
  or mismatch.
- Handoff bridges (`runtime_handle`, `from_handle`, `runtime_token`,
  `from_token`) transport a handle through pointer/integer APIs without
  conferring authority; the registry validates every recovered handle and
  rejects forged, null and stale values. Thread closures must be capture-free
  and receive the token via `thread.spawn`.
- Deployment allow-list `NIRQOBA_NVE_CAPABILITIES` is read once per process;
  absent capabilities produce denied grants (`-1`) and never fall back.

### Error classes

`DENIED=-1`, `REVOKED=-2`, `EXPIRED=-3`, `INVALID=-4`,
`UNSUPPORTED=-5`, `WRONG_OPERATION=-6`, `WRONG_RESOURCE=-7`,
`CONFIG=-8`, `RESOURCE_CHANGED=-9`, `RELEASED=-10`.

## Key files

- `runtime/include/nirqoba/runtime/capability.h`,
  `runtime/src/capability_runtime.cpp`: runtime ABI, registry, leases,
  attenuation, revocation linearization, tombstones, TOCTOU identity checks,
  token bridge and mediated operations.
- `lib/std/capability.nrqba`: `RuntimeCapability`, `bind`,
  `use_runtime`, `attenuate_runtime`, `revoke_runtime`, `release`,
  `status`, `runtime_supported` and handoff bridges.
- `lib/std/{fs,env,net,process}.nrqba`: mediated `*_runtime` wrappers.
- `compiler/lib/Frontend/Parser.cpp`: explicit runtime sugar with correct
  default-only TTL desugaring.
- `compiler/lib/Sema/TypeChecker.cpp`: runtime API opt-in and require-mode
  target qualification.
- `compiler/lib/NVE/Provenance.cpp`: runtime operation catalog, capability
  mapping, require-mode static-only/FFI/indirect checks and reserved-symbol
  enforcement.
- `compiler/lib/NVE/CapabilityRuntime.{h,cpp}`,
  `compiler/lib/Project/Manifest.cpp`, `compiler/lib/CLI/Driver.cpp`:
  policy parsing, manifest key and CLI precedence.
- `tests/unit/capability_runtime_behavior_test.cpp`,
  `tests/unit/nve_capability_test.cpp`: registry behavior and parser sugar unit
  tests.
- `tests/integration/{positive,negative}/nve_capability_runtime_*`: 24
  integration fixtures.
- `benchmarks/capability_runtime/`: reproducible Windows x64 benchmark.
- `docs/nve/RUNTIME_CAPABILITY_API.md`,
  `docs/nve/OPT_IN_POLICY.md`, `docs/nve/IMPLEMENTATION_STATUS.md`,
  `docs/releases/VERSION_LOG_v2.md`.

## Validation (Windows x64, MSVC `RelWithDebInfo`)

### Focused test commands and results

- `nirqoba_capability_runtime_test.exe`: **15/15 passed** (support detection,
  forged/null handles, invalid bind inputs, filesystem round-trip/scope and
  replacement detection, environment mediation/scope, network destination
  binding, process program binding, lease expiry, attenuation/no escalation,
  child deadline inheritance, release tombstone, token round-trip/forgery,
  concurrent use/revoke determinism, concurrent revoke of attenuated children).
- `nirqoba_unit_tests.exe NveCapability`: **8/8 passed** (including runtime
  sugar default TTL synthetic callee and explicit TTL preservation).
- `python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe
  --skip-memory-model --filter "nve_capability_runtime"`: **24/24 passed**
  (12 positive, 12 negative).
- Existing runtime fixtures
  `nve_capability_runtime_mediated_fs` and
  `nve_capability_runtime_use_sugar`: **2/2 passed** after scoping
  Windows-only hosts.
- **IR inspection:**
  - `nve_capability_zero_overhead` emits no `nrq_cap_`, `nrq_nve_guard` or
    `nve.runtime_guard` in optimized IR; the fixture asserts this.
  - `nve_capability_runtime_ir_preserved` retains `nrq_cap_bind`,
    `nrq_cap_fs_read_text` and `nrq_cap_fs_write_text` in raw and
    `-O2 --ipo=aggressive` optimized IR; the fixture asserts both.
- **Targeted integration coverage:** allow-list denial, attenuation and root
  revocation, TTL expiry and inheritance, environment/network/process
  mediation, closure/thread handoff via token, sugar invalid operation,
  capability mismatch, reserved ABI misuse, require-mode static-only/FFI/
  indirect/unsupported-target rejection, and runtime deny/sugar/default/ttl
  behavior.

Full unit-suite and full integration-suite reruns were not repeated for S2;
focused suites above and the previously recorded baseline suites were used.

## Performance findings

Reproducible benchmark: `benchmarks/capability_runtime/` (links production
`nirqoba_runtime`, 5 samples per path after warmup; Windows x64
`RelWithDebInfo`, shared host). Latest representative run:

| Workload | Median wall | CPU cycles/op (approx) | C++ new/op | Observed I/O ops/op (read/write/other) |
|---|---:|---:|---:|---:|
| `env.exists` direct | 56.8 ms / 100k (568 ns) | 1546 | 2.0 | 0 / 0 / 0 |
| `env.exists` mediated | 63.1 ms / 100k (631 ns) | 1780 | 2.0 | 0 / 0 / 0 |
| `capability.status` mediated | 5.0 ms / 100k (50 ns) | 119 | 0.0 | 0 / 0 / 0 |
| `env.var` direct | 6.1 ms / 10k (610 ns) | 1507 | 2.0 | 0 / 0 / 0 |
| `env.var` mediated | 7.1 ms / 10k (715 ns) | 1782 | 2.0 | 0 / 0 / 0 |
| `fs.read_text` direct | 25.2 ms / 500 (50.5 us) | 137715 | 1.0 | 1 / 0 / 2 |
| `fs.read_text` mediated | 28.6 ms / 500 (57.2 us) | 136766 | 2.0 | 2 / 0 / 4 |
| `bind` + `release` | 1.06 ms / 2k (529 ns) | 1186 | 4.0 | 0 / 0 / 0 |

- **Static-only overhead:** zero runtime capability calls or guards confirmed
  in source semantics and IR inspection; the static-only path does not touch
  the registry.
- **Guard/registry overhead:** roughly 15-18% on short environment operations
  dominated by the existing Win32 environment backend, and about 50 ns per
  `status` lookup. An earlier benchmark run exposed an unintended per-operation
  heap allocation when comparing resources longer than SSO; the comparison now
  uses `std::string_view` and the mediated path matches the direct path's
  measured C++ allocation count (2 per `env.exists`/`env.var` call).
- **OS mediation cost:** filesystem mediation is dominated by OS file I/O.
  Mediated text reads add a second file-open/metadata-identity verification
  path and one extra C++ allocation; observed I/O operation counts increased
  from 1 read + 2 other to 2 reads + 4 other per operation, consistent with
  identity capture/verification.
- **Allocation accounting:** C++ `operator new` counts only. C `malloc` output
  buffers (env/fs/process returned strings) and OS allocations are excluded and
  documented in the benchmark README.
- **Contention/throughput:** over 5 runs, 1-thread 200k-operation mediated
  `env.exists` median throughput was ~1.55M ops/s; 4-thread 50k-each total
  200k operations was ~1.54M ops/s. No throughput scaling was observed under
  the shared authority-root mutex and process-wide environment backend; values
  were noisy on the shared host (roughly 1.37-1.90M ops/s across runs) and are
  not a scalability guarantee.
- **Revocation visibility:** `nrq_cap_revoke` call took ~0.7-1.0 microseconds
  in sampled runs; worst worker observation of the revoked state ranged from
  ~0.005 ms to ~0.15 ms across runs on the shared host (scheduling-dependent,
  not a real-time bound). Operation start/revoke linearization is deterministic
  by the authority-root mutex.

## Platform qualification

- **Qualified:** Windows x86_64 MSVC `RelWithDebInfo` (the existing developer
  build); runtime capability behavior tests and integration fixtures are
  restricted to `win32` hosts where appropriate.
- **Not qualified:** Linux/non-Windows runtime capability enforcement is not
  implemented in this phase. `runtime_supported()` returns false there and
  explicit runtime operations fail closed with `-5`; `require` mode fails
  compilation with `NRQ3073`. Debug builds remain unsupported by design.
- **Platform limits:** only the reviewed mediated operation catalog is covered.
  This is not an OS sandbox and does not constrain hostile native code, FFI,
  devices/sensors/actuators, cryptographic key or protected storage, network
  listeners/bind permissions, process arguments/environment/working directory/
  inherited handles, or filesystem operations outside the mediated read/write
  APIs. Runtime handles are process-local registry entries, not portable
  credentials; copying aliases the same grant and revocation/release affect
  all copies. No universal security, isolation or performance guarantee is
  claimed.

## Documentation and security workpaper handling

User-facing runtime capability API, operation catalog, error codes, platform
limits, opt-in policy, implementation status, release log entry and this
qualification report are committed in the repository. Security workpapers were
kept outside the repository under
`D:\Actual Project Files\My Top Tier\Mine\For Nirqoba\Confidential\`;
**no threat-model, attack-matrix, vulnerability-inventory, exploit-note or
equivalent threat-related document was created, copied, staged or committed
inside this repository during S2.** Existing tracked documentation such as
`docs/nve/THREAT_MODEL.md` was not modified by S2.