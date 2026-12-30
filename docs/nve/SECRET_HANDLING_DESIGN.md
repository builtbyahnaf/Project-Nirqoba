# NVE Phase 8.2 Secret Handling Design (`1.197-beta`)

Starting baseline: `ce1513f3` (`1.195-beta`). Branch: `main`. Target:
Windows x64 (`x86_64-pc-windows-msvc`). This is the Phase 0 design record for
the secret-handling milestone required by the NVE roadmap. It describes the
implemented contract; qualification evidence, measured benchmark values and
final status are recorded in `reports/nve-1.197-beta.md`.

## 1. Scope and design principles

Phase 8.2 adds opt-in secret classification, compile-time secret-flow
propagation and modeled disclosure checking, explicit public-value guarantees,
and documentation/tests for the existing sensitive memory allocation and
zeroization API. It does **not** add a language keyword, a new storage class,
runtime metadata or secret-specific runtime instrumentation.

The design follows the NVE principles:

- Ordinary code needs no annotation and is accepted unchanged.
- Classification is explicit and compile-time only; it is not a proof that a
  program is secure.
- Under the default `advisory` policy a modeled secret disclosure produces an
  advisory warning (`NRQ4110`); under `enforce` it is a compile error
  (`NRQ3060`). No silent policy escalation or downgrade is performed.
- Explicit source guarantees are enforced independently of policy and
  `--ignore-warnings`: `secret.require_public` fails with `NRQ3062` when a
  value is still secret-classified.
- Performance is protected by compile-time-only provenance with zero runtime
  metadata, zero secret-specific guards and existing initialization-time
  lowering for memory operations.
- No universal secret erasure, constant-time behavior, encryption, hardware
  protection or complete leakage-prevention claim is made.

## 2. Classification and declassification API

The opt-in surface is the standard-library module `lib/std/secret.nrqba`,
imported with `import secret;` in the usual module style. Four generic functions are recognized by the provenance catalog:

| Function | Runtime body | Compile-time meaning |
|---|---|---|
| `secret.classify<T>(value)` | identity | Marks the value and every reachable nested field/element as secret. Removes constant-origin trust. |
| `secret.declassify<T>(value)` | identity | Explicit controlled disclosure decision: clears only the secret classification, preserving independent untrusted-input origins and their context requirements. |
| `secret.require_public<T>(value)` | identity | Explicit guarantee that the value is public at this point. Fails compilation with `NRQ3062` if the value remains secret-classified, independently of policy and `--ignore-warnings`. |
| `secret.redact(value)` | builds `"[REDACTED]"` | Constant replacement for a string; carries no secret classification and is the preferred output path when the value must not be revealed. |

There is no secret keyword, annotation, capability type or unchecked scope.
The functions are library declarations with special contracts; their emitted
runtime behavior remains the ordinary identity or constant-replacement body.
`secret.require_public` is not a sanitizer and not a policy override:
independent SQL, path, shell, network or other untrusted-input obligations
remain in force.

A reviewed disclosure uses both steps only when intended:

```nrqba
import secret;

int function main() {
    var string_owned token = secret.classify("example-token" + "");
    print(secret.redact(token));            // no disclosure
    var string_owned public_value =
        secret.require_public(secret.declassify(token));
    print(public_value);                    // explicit reviewed disclosure
    return 0;
}
```

## 3. Provenance representation and propagation

The existing Phase 6 provenance engine
(`compiler/include/nirqoba/NVE/Provenance.h`,
`compiler/lib/NVE/Provenance.cpp`) is extended rather than replaced:

- **Origin bit.** `Origin::Secret` is set by `secret.classify` and by the
  reviewed environment source `env.get` when the requested variable name
  contains a secret-like marker (case-insensitive `SECRET`, `TOKEN`,
  `PASSWORD`, `PASSWD`, `CREDENTIAL` or `PRIVATE`). This is name-based
  detection, not inspection of the runtime value or environment.
- **Dedicated context.** `Context::SecretDisclosure` is context bit 17;
  `kContextCount` is 18, with a compile-time assertion tying the index to the
  mask size. The context is an additional modeled disclosure boundary, not a
  replacement for the existing SQL, filesystem, network, process, shell,
  deserialization, dynamic-code, FFI and memory-index contexts.
- **Unsatisfiable classified requirement.** Marking a value sets an
  unsatisfiable `SecretDisclosure` requirement in addition to the
  `secret` origin. Joins, copies and transforms therefore preserve it
  unless `secret.declassify` explicitly clears it.
- **Deep aggregate marking.** Explicit classification recursively marks
  reachable nested fields/elements and the whole value, so later field
  extraction, aggregate copy, nested struct access, array element assignment,
  struct construction/return, or pointer/alias read cannot silently drop the
  classification. `is_secret_value` checks the origin, the per-context
  requirement and nested fields.
- **Propagation surface.** Existing provenance flow handles assignments,
  function parameters/returns and summaries, structs and nested aggregates,
  list/container elements, pointer/borrow aliases and target slots,
  `string_builder` mutation, closures (captured values), branches and loop
  fixed points, `attempt`/defer, cross-module declarations and FFI calls.
  Reviewed transforms including string concatenation/formatting, hashing and
  digest rendering, encoding, serialization and context-specific sanitizers
  do not declassify an explicitly classified secret.
- **Sanitizers do not clear secret classification.** The catalog's
  `sanitize.*` implementations satisfy only their own untrusted-input
  context. `sanitize_value` preserves `SecretDisclosure` unchanged, so a
  classified secret passed through a path/URL/etc. sanitizer can still be
  reported at a disclosure sink and can never satisfy
  `secret.require_public`. Only `secret.declassify` clears the secret
  requirement (or `secret.redact` replaces the value with a constant).
- **Context-specific sinks and mutations.** Disclosure sinks are catalog
  entries with `Context::SecretDisclosure` on their modeled data
  arguments. Mutating APIs propagate stored secret provenance into receiver
  or container state: HTTP `Request_set_header`, `Request_add_header`,
  `Request_add_query`, `Headers_set`, `Headers_add` and `Headers_set`
  field mutations reach the later `http.Client_send` sink; list/string
  builder appends and JSON document mutation are also tracked.
- **Explicit-secret scope.** `Context::SecretDisclosure` is considered for a
  value only when `Origin::Secret` is present on the value, a reachable nested
  field, or an actual passed to a function/closure parameter (instantiated
  summaries and closures use the actual's origin). Ordinary untrusted input
  without `Origin::Secret` keeps its existing operation-specific contexts and
  diagnostics; it is not relabeled as an explicit secret disclosure merely by
  reaching a sink.

## 4. Modeled disclosure boundaries

A disclosure boundary is a reviewed catalog function whose modeled argument
carries `Context::SecretDisclosure`. Confirming a flow of an explicitly
secret-origin value at one of these entries reports `NRQ4110` under `advisory`
or `NRQ3060` under `enforce`. Ordinary untrusted input without `Origin::Secret`
retains its operation-specific classification; on a mixed sink such as
`process.Command_new`, it still reports the process-program advisory/error.
The reviewed families are:

| Boundary family | Examples in the catalog | Notes |
|---|---|---|
| Console/log output | `print`, debugging/log formatting APIs | Console disclosure is modeled directly. |
| Filesystem and file streams | `fs.write_text` and related file write/chunk APIs | Writing classified content to a file is a disclosure. |
| Network / HTTP / TLS | HTTP request body, headers, query parameters and send; TLS write APIs | Request mutation through methods or `.headers` propagates to `http.Client_send`. |
| Process and environment | Process program/argv/environment set, stdin text/timeout writes | Passing a secret as a program or environment value is disclosure. Directly invoked argv is still ordinary argument data for injection checks, but secret exposure is modeled separately. |
| Terminal | ANSI/terminal output API | Treated as a display disclosure boundary. |
| FFI / external | Reviewed FFI call boundaries and unmodeled extern calls receiving a classified argument | Unknown external code is not trusted to protect a secret. |
| Generic sensitive sinks | Any reviewed sink carrying secret-origin disclosure context | Secret-disclosure classification takes precedence over generic injection classification for the advisory family. |

Not every library function is a sink. `secret.redact` is a constant and never
triggers disclosure; `secret.declassify` clears secret classification at the
explicit point chosen by the author; hashing and serialization into in-memory
values are transforms that preserve classification until output. Modeled
pointer/borrow sink arguments join the pointee and target-storage provenance,
so mutating a request field before sending it is not a bypass. Unmodeled
library calls use conservative transforms, and unmodeled external/indirect
calls remain conservative/unknown rather than becoming safe.

## 5. Diagnostics, policy and presentation

- **`NRQ4110`** is the dedicated High-severity security warning for explicit
  secret disclosure, in category `security`. It carries the NVE baseline
  message, operation-specific risk, recommendation and suggestion, the
  operation-specific coverage limit and the exact AI-agent directive. It is
  advisory only: compilation continues with no runtime guard, metadata, TIR
  obligation, manifest entry or source edit.
- **`NRQ3060`** is the existing provenance violation error; under
  `--nve-policy=enforce` or root manifest `[nve] policy = "enforce"` a
  confirmed secret disclosure fails compilation with an explicit-secret
  disclosure hint. Policy precedence is unchanged: command line overrides root
  manifest, which overrides default `advisory`.
- **`NRQ3062`** is the explicit guarantee failure for
  `secret.require_public` applied to a still-secret value. It is an error
  regardless of advisory/enforce policy, warning filters or
  `--ignore-warnings`, because it is a source-level guarantee, not an
  advisory finding.
- **`--ignore-warnings`** suppresses only Warning-severity human stderr
  presentation for that invocation. Secret analysis, warning recording,
  `--verbose`/policy counts, JSON diagnostic records, `NRQ3060`,
  `NRQ3062`, runtime guards and the fixed `NRQ_NVE: Operation rejected.`
  runtime event are unaffected. JSON output continues to contain
  `category`, `ai_agent_directive` and `limits`.
- **No runtime leakage in diagnostics.** Compiler diagnostics describe the
  modeled source, trace, sink and missing clearance; they do not read or print
  secret values. The existing fixed runtime rejection event remains exactly
  `NRQ_NVE: Operation rejected.\n` and is unchanged by secret classification.
  Secret analysis adds no runtime guard, so there is no secret-specific runtime
  diagnostic path that could print classified data.

## 6. Sensitive memory lifecycle and zeroization

Phase 8.2 reuses the existing memory API and HMMM/CDMM ownership model rather
than adding a competing secret-storage type:

- `memory.secure_allocate<T>(bytes)` allocates an owned raw allocation and
  zero-initializes the requested bytes through `nrq_memory_secure_allocate`
  (Windows: `SecureZeroMemory`; Linux runtime: volatile byte loop followed by
  a `seq_cst` fence).
- `memory.secure_zero(pointer, bytes)` clears the requested range through
  `nrq_memory_secure_zero`; on Windows it calls `SecureZeroMemory`, and on
  Linux it uses a volatile write loop plus a sequential-consistency fence so
  the compiler cannot optimize the clearing away as a dead store.
- `memory.secure_release(pointer)` looks up the allocator's tracked byte
  count, zeroes the entire tracked allocation through the same primitive, then
  deallocates it. Invalid pointers, shared allocations and concurrent
  race/ownership failures terminate through the existing runtime fatal path.
  Ordinary `memory.deallocate` is not converted into secure release.
- Ownership and cleanup rules are the existing Sema/ownership rules: secure
  allocations are owned pointers with `memory.secure_release` as their
  release family; early returns and deferred cleanup follow existing lexical
  cleanup semantics. Secret classification itself does not change ownership
  or automatically add cleanup to ordinary strings/collections.
- **Optimization resistance.** The runtime entry points are defined in the
  runtime library and lowered as external calls; their side effects keep the
  calls observable. The `1.197-beta` fixtures compile zeroization examples at
  `-O2` and `-O2 --ipo=aggressive` and assert that optimized IR still
  contains `call void @nrq_memory_secure_zero` and
  `call void @nrq_memory_secure_release` (including when the zeroed buffer is
  not read again, the DCE probe). The benchmark harness independently records
  call counts for `nrq_memory_secure_allocate`, `nrq_memory_secure_zero` and
  `nrq_memory_secure_release` and reports `zeroization_survives_ir`.
- **Explicit boundary.** Calling `secret.classify` on an ordinary
  `string_owned` or numeric value does not move it into secure storage and
  does not erase copies. Programs that need erasure of a byte buffer must use
  secure allocation/zeroization and account for their own copies; classification
  and erasure are complementary, not interchangeable.

## 7. Trust boundaries and adversaries

| Boundary | Untrusted input / adversary | Expected behavior |
|---|---|---|
| Source and stdlib | Secret-bearing source, crafted imports, fake user functions named like `secret.*` | Catalog entries apply to library declarations; user declarations with the same name are analyzed from their own bodies; ordinary code remains accepted. |
| Provenance analysis | Attempts to move, copy, alias, nest, close over, serialize, hash, sanitize or return a classified value past a sink without declassification | Classification travels through all modeled operations; transforms and context sanitizers preserve it; unknown/unmodeled external calls stay conservative. |
| Disclosure boundary | Accidentally printing/logging, writing, sending, exposing in process/TLS/HTTP or passing to FFI | Confirmed flow warns (`NRQ4110`) or fails closed (`NRQ3060` under enforce) at the modeled boundary. |
| Explicit guarantee | Mistaken belief that a value was declassified or sanitized | `secret.require_public` fails with `NRQ3062` unless `secret.declassify` actually cleared the marking (or `redact` replaced it). |
| Policy/CLI | Trying to hide warnings, override policy or rely on suppression to bypass enforcement | Precedence is unchanged and strict; `--ignore-warnings` hides human warnings only; errors and `NRQ3062` remain; JSON keeps records. |
| Sensitive memory | Trying to rely on optimization to remove clearing, or releasing an invalid/shared pointer | Explicit zeroize/release calls survive optimization; release zeroes tracked bytes and validates ownership under the existing runtime checks. |
| Runtime | Attempts to leak classified values through runtime errors or rejection messages | Secret analysis adds no runtime metadata/guard; existing fatal/rejection events do not print operand values and the rejection event is fixed text. |
| Ecosystem boundary | NCA/Altair expectations | Only documented integration contracts are provided; external tool implementations are separate repository work. |

Out of scope as adversaries: a malicious compiler binary, tampered runtime or
toolchain, malicious OS/hardware, and code that intentionally writes classified
bytes to memory it controls or bypasses the modeled standard-library catalog.

## 8. Explicit limitations and non-claims

- **No universal secret erasure or complete leakage prevention.** Secret
  classification is a compile-time property of modeled values and flows. Copies,
  aliases, registers, stack spills, allocator caches, temporary buffers,
  unmodeled external libraries, syscall/OS behavior and hardware can retain or
  observe secret bytes outside any designated secure region. Zeroization of a
  tracked allocation does not erase copies elsewhere, and neither the compiler
  nor runtime claims otherwise.
- **No encryption, constant-time execution, side-channel protection, enclaves
  or memory encryption.** These are outside Phase 8.2.
- **No runtime secret metadata or dynamic taint tracking.** `secret.*`
  functions have identity/constant runtime bodies; provenance, policy and
  disclosure checking are compile-time only. There is no secret-specific
  runtime guard or runtime secret type.
- **Detection is modeled and name-based where applicable.** Environment
  detection examines variable names for secret-like markers; values from other
  sources are not automatically recognized as secrets. Classification is
  explicit. Unknown or unmodeled library calls are conservative transforms,
  and unmodeled external/indirect/FFI internals cannot be inspected. Arbitrary
  loops, allocations, concurrency, dynamic libraries and native code are not
  fully modeled.
- **Ordinary values are not automatically erased.** Classification does not
  change ownership or inject cleanup; only the existing explicit secure memory
  API provides tracked zeroization. Early-return tests cover the documented
  ownership paths, not every possible copy or allocation strategy.
- **No capabilities/resources.** Phase 8.2 does not implement least-privilege
  capabilities/effects, `budget`, `deadline`, `tmr<T>` integration or full
  resource lifetime accounting. Those remain later Phase 8 work.
- **NCA/Altair are not implemented here.** Advisory/report integration
  contracts are documented; the external tools must implement and qualify
  their own behavior.
- **No proof of whole-program security.** A clean advisory build is not a
  safety certificate, and enforce-mode success means only that no modeled
  provenance finding was confirmed for the analysis catalog.

## 9. Platform and validation status

- Windows x64 MSVC is the only qualified target. The runtime contains both
  Windows and Linux secure-zero implementations, but native Linux execution
  and tests have not been performed for this milestone (no Linux host/WSL
  available; `TODO_FOR_LINUX.md` records deferred work), so no Linux result
  is claimed. macOS and other architectures are out of scope.
- Debug configuration is unsupported by design because the pinned MLIR SDK is
  a Release build with the dynamic Release CRT; `scripts/build.ps1` accepts
  only `Release` and `RelWithDebInfo`.
- The Phase 8.2 integration suite has 32 `nve_secret_*` fixtures: 27 positive
  and 5 negative. Positive coverage includes classification, propagation
  through functions/copies/aggregates/nested aggregates/containers/aliases/
  closures/serialization/hashing, cross-module and FFI boundaries, disclosure
  at filesystem/network/HTTP/TLS/process/environment/terminal boundaries,
  declassification/redaction, sanitizer non-declassification, policy rejection,
  exact fixed runtime rejection, `--ignore-warnings` behavior for check/JSON/
  enforce/`require_public`, lifecycle cleanup on early return and optimized
  zeroization survival. Negative coverage includes enforce rejection,
  `require_public` single and nested aggregate failures, and `require_public`
  with `--ignore-warnings`.
- Measured evidence is recorded in `benchmarks/nve/results-secret-1.197-beta.json`
  with methodology in `benchmarks/nve/README.md`; full qualification commands
  and results are in `reports/nve-1.197-beta.md`.

## 10. Phase S3 secret ownership and lifecycle completion (`1.242-beta`)

Starting baseline: `5babc090` (`1.234-beta`). Phase S3 completes the secret
storage ownership, lifecycle and secure-memory boundary work on top of Phase
8.2 without introducing a parallel ownership system or allocator. The existing
HMMM/CDMM owned-pointer model, `memory.secure_allocate`/`secure_zero`/
`secure_release` runtime family, and Phase 8.2 provenance engine remain the
single implementation.

### 10.1 Explicit storage API

`lib/std/secret.nrqba` now exposes the explicit storage wrappers
`secret.acquire<T>(bytes)`, `secret.zero<T>(storage, bytes)`,
`secret.release<T>(storage)` and `secret.duplicate<T>(source, bytes)`:

- `acquire` returns an `owned secure T*` zero-initialized through
  `memory.secure_allocate`; runtime allocation failure returns a null owner.
- `zero` takes a mutable borrow (`borrow mut secure T*`) and clears the
  requested prefix through the validated runtime entry point; the borrow ends
  before a later release.
- `release` consumes the owner through `memory.secure_release`, which zeroes
  the full tracked allocation before deallocating it. Local owners also receive
  automatic lexical cleanup on scope exit and early return.
- `duplicate` is always explicit. It takes a read-only secure borrow and an
  exact byte count, delegates to `memory.secure_duplicate<T>`, allocates a
  second independent owner for the requested bytes, and returns null for a
  null source, zero byte count or failed destination allocation. The runtime
  validates the source allocation and rejects a byte count larger than the
  source; zeroing or releasing one owner never affects the other.

### 10.2 Domains, ownership and lifecycle rules

Secure allocations use the resource-domain forms `owned secure T*`,
`borrow mut secure T*` and `borrow secure T*`. Sema tracks explicit release
state and moves on the existing symbol allocations; branch joins keep only
release/move facts that hold on every path. Rules include:

- real use after release, use after move, double release, release through a
  borrow, release while a borrow is live, wrong-domain release, resizing, and
  implicit duplication are rejected;
- `memory.secure_zero` requires a live secure allocation or a mutable borrowed
  secure pointer; `memory.secure_release` is the only release family for secure
  allocations and rejects plain, shared or borrowed pointers;
- aggregate fields keep their secure resource domain. Indexing or reading a
  released field is rejected, releasing a field also invalidates containing
  subaggregates, moving an aggregate or array that contains a released secure
  field is rejected, explicit field release transfers the pointer out and
  nulls the slot, and automatic aggregate drop therefore does not release the
  same storage twice;
- a reset of secure storage clears provenance only when the literal byte count
  matches the allocation size tracked from the allocation or duplication call.
  Partial, zero-length, oversized, dynamic and unknown counts preserve the
  prior secret classification; full-literal clearing continues to declassify
  the allocation for reviewed output;
- ownership transfers through `owned secure` parameters/returns, generics,
  struct/aggregate fields, containers and closures follow the existing move,
  borrow and escape checks; secure storage cannot cross FFI/unsafe/external
  boundaries (`NRQ3076`), cannot be resized or freed through ordinary
  `memory.reallocate`/`memory.deallocate`, and an owned secure pointer cannot
  be kept across an `await` (`NRQ3039`). Secure-source detection follows cast
  and conditional expressions, both conditional branches, secure pointer and
  pointee domains, cleanup domains, secure producers/returns, symbol roots and
  released fields, so these restrictions are not bypassed by a cast, a
  conditional or an untracked pointee;
- a capturing closure passed to `thread.spawn` is rejected (`NRQ3015`).
  Direct secret arguments to a capture-free thread closure are tracked as
  actuals into the closure obligation; passing a declassified value is clean,
  while passing a secret value directly to a disclosure sink is rejected with
  `NRQ3060`. `secret.declassify` remains capability-gated and fails closed
  under `--capability-runtime=require` (`NRQ3072`).

### 10.3 Runtime validation and zeroization

The Windows runtime (`runtime/src/allocator_windows.cpp`) and structurally
mirrored Linux source perform the following checks:

- `nrq_memory_secure_allocate` rejects zero-length, zero/unaligned/overflowing
  requests with null, leaves no registry entry and leaves a selected allocator
  usable after callback failure.
- `nrq_memory_secure_zero` rejects null, overflowing, untracked/interior,
  non-secure, shared and concurrently racing pointers or oversized ranges;
  zero-byte requests are accepted after validation. Partial prefix zeroing is
  supported.
- `nrq_memory_secure_release` accepts null as a harmless no-op, validates the
  pointer is a live tracked secure allocation, zeroes the full original
  allocation size even after a partial prefix zero, and then deallocates it.
  Invalid, shared, non-secure, double, racing and non-LIFO stack release paths
  fail closed through the runtime fatal path. The global allocator registry
  lock is not held during the deallocation callback.
- `nrq_memory_secure_duplicate` returns null for a null source, zero byte count
  or failed destination allocation; after allocation failure the source
  in-flight state is cleared so the source remains usable and releasable.
  It validates a live tracked secure source, rejects interior, untracked,
  non-secure, shared, released, racing and oversized ranges through the runtime
  fatal path, copies bytes with a volatile loop plus a `seq_cst` fence into an
  independent tracked owner, and leaves the source unchanged and classified.
  Compiler lowering marks the call `nounwind`, `return_noalias`, read-only
  source with `nocapture` on the source argument; the call and the matching
  release calls survive `-O2 --ipo=aggressive` lowering.

Zeroization remains an external runtime call with observable side effects.
Focused raw and LTO fixtures (`-O2 --ipo=aggressive`) retain
`nrq_memory_secure_zero`, `nrq_memory_secure_duplicate` and
`nrq_memory_secure_release` for explicit lifecycle calls, scope-exit cleanup,
early-return cleanup and stdlib ownership transfer. Non-secret values receive
no secret runtime metadata or overhead.

### 10.4 Diagnostics added by S3

- **`NRQ3075`** (`kSecretLifecycleViolation`) reports secure lifecycle misuse:
  use/double use after release, distinct secure use-after-move, released
  aggregate-field access, double release, and release/zero violations expressed
  in terms of the secure allocation's state.
- **`NRQ3076`** (`kSecureMemoryViolation`) reports secure memory crossing a
  forbidden boundary or violating its secure domain: FFI/variadic/external
  escape, `secure_zero` on a plain pointer or immutable borrow, resizing, and
  release through the wrong memory family.
- **`NRQ3060`** remains the existing provenance disclosure error under
  `--nve-policy=enforce`; S3 extends it through acquired/duplicated storage,
  wrapper and generic calls, returned allocations, aggregate fields, list
  containers, closure captures and direct thread-closure payloads. Declassify
  or redact at a reviewed boundary to clear it.
- Existing **`NRQ3039`** (async storage across await), **`NRQ3015`**
  (capturing closure to C function pointer / owned-field reinitialization) and
  **`NRQ3072`** (runtime capability require-mode failure) remain fail-closed
  where they apply.

### 10.5 S3 gap-review remediation (`1.242-beta`)

An independent S3 gap review confirmed five defects; each is fixed with focused
regression coverage in the same `1.242-beta` milestone:

1. Literal allocation sizes are tracked through provenance joins, summary
   instantiation and parameter-dependent effects; only a full literal reset
   clears secure classification. Partial, zero-length, dynamic, unknown and
   oversized resets preserve provenance and `Origin::Secret` (`NRQ3060` under
   enforce). Full-zero clearing remains unchanged.
2. Secure-source facts follow casts, both conditional branches, secure
   pointer/pointee domains, cleanup domains, producers/returns, symbol roots
   and released fields. `memory.reallocate` and `memory.deallocate` reject
   secure pointer types, roots, call-produced owners, released targets and
   both conditional branches; FFI argument checks use the same recursive facts.
3. Pointee operations (`secure_zero`/`secure_release`) no longer fall back to
   the pointer variable's own lvalue slot when the tracked pointee is unknown;
   non-pointee container mutations such as `list.list_clear` keep their
   existing fallback behavior.
4. Explicit duplication is a runtime primitive: `nrq_memory_secure_duplicate`
   in Windows/Linux allocator sources with compiler `memory.secure_duplicate<T>`
   Sema/verifier/lowering integration, runtime-attribute policy, memory-safety
   and provenance tracking, and a thin `secret.duplicate` wrapper. Non-secure
   sources are rejected with `NRQ3076`, released/moved sources with `NRQ3075`,
   and managed/deterministic-cleanup payloads with `NRQ3015`/type errors.
5. Releasing a secure field invalidates containing subaggregates for reads and
   moves; tuple/member release checks ignore aggregate-base probing, and
   whole-aggregate and aggregate/array field moves containing a released secure
   field fail with `NRQ3075`.

Validation on the Windows x64 MSVC developer build: `nve_secret_*` **85/85**
(45 positive, 40 negative; 20 new remediation fixtures), focused
`nve_secret_|nve_capability_runtime|resource_fields|secure_allocation|collections_list`
**124/124**, `AllocatorTest` **74/74** (three new duplication tests) and
`SymbolTableTest` **4/4**. See `reports/nve-1.242-beta.md` for commands and
counts.

### 10.6 Limits and non-claims

- **No universal erasure.** Zeroing and release cover only bytes in the tracked
  secure allocation. Copies made before/during its life, aliases, compiler
  values, registers, stack spills, temporary buffers, allocator caches, external
  libraries, OS/syscall behavior and hardware remain outside the claim.
- There is no encryption, constant-time execution, side-channel protection,
  memory encryption or runtime taint tracking. Classification remains an
  explicit compile-time property; `classify` does not move ordinary values into
  secure storage or inject cleanup.
- Linux runtime source mirrors the checks but is not compiled or qualified in
  this milestone; Windows x86_64 remains the only qualified target. Debug is
  unsupported by design.
- Known clear-failure limitations: the parser does not accept a resource-domain
  qualifier on a `borrow source` return type; generic `secret.*` wrappers over
  aggregate-owned secure pointer fields can fail with a borrow/lifetime
  `NRQ3015` mismatch; and reinitializing an owned field after explicit release
  is rejected by `NRQ3015` rather than accepted. These fail closed and do not
  silently weaken ownership. Direct secret payload flow into a capture-free
  thread closure is tracked, but propagation through a nested call inside that
  closure was not confirmed in this milestone; capturing thread closures are
  rejected outright.

## 11. Phase S4 cryptographic key material integration (`1.247-beta`)

S4 adds provider-backed cryptographic primitives, CSPRNG output and key
handles without replacing the S3 ownership model. Secret provenance and secure
storage connect to cryptography at three explicit boundaries:

- **Secret sources:** `crypto.random_bytes`, `crypto.random_nonce`,
  `crypto.new_aead_nonce`, `crypto.random_u64`, `random.secure_bytes`,
  `random.secure_nonce`, `random.secure_u64`, `crypto.Key.generate`,
  `crypto.Key.from_bytes`, `crypto.Key.derive_hkdf` and `crypto.Key.rotate`
  produce secret-classified values. Unwrapping a CSPRNG result or key handle
  retains `Origin::Secret`; provider metadata queries and error enums are
  ordinary public values.
- **Transforms:** one-shot HMAC/HKDF/AEAD, constant-time equality,
  certificate/signature verification and key-bound export, fingerprint, HMAC,
  HKDF and AEAD methods preserve secret origin through receiver and argument
  flows. They are never declassification sanitizers; disclosure to a sink
  reports `NRQ4110` in advisory mode and fails with `NRQ3060` under
  `--nve-policy=enforce`. `secret.declassify` remains the only explicit
  reviewed disclosure boundary, and `secret.require_public` still rejects
  secret-classified values even in advisory mode.
- **Secure storage bridge:** `lib/std/secret.nrqba` adds
  `secret.copy_bytes(borrow mut secure uint8*, capacity, borrow ptr list.List<uint8>)`
  to copy ordinary byte lists (for example `key.export_bytes()` or CSPRNG
  output) into a caller-owned S3 secure allocation. The copy rejects sources
  larger than the declared capacity with `false` and does not modify the
  source list. Callers own zeroing and releasing the secure buffer; the
  ordinary source list must be cleared separately and remains outside the
  secure-allocation erasure claim.

Provider-backed key handles remain inside the runtime/provider key registry.
Key destroy waits for in-flight operations and best-effort zeroes runtime
copies; this does not change the S3 non-claims about registers, stack spills,
caller copies or external/provider-internal copies. The added bridge is
qualified on Windows x64 only, with Linux source mirroring continuing to be
unqualified. No threat-related document was created, copied, staged or
committed in this repository.

## 12. References

- NVE roadmap: `project_context/NVE_ROADMAP_REVISED.md`
- Semantics: `docs/nve/SEMANTICS.md`
- Architecture: `docs/nve/ARCHITECTURE.md`
- Threat model: `docs/nve/THREAT_MODEL.md`
- Opt-in policy: `docs/nve/OPT_IN_POLICY.md`
- Memory safety integration: `docs/nve/MEMORY_SAFETY_INTEGRATION.md`
- Verification matrix: `docs/nve/VERIFICATION_MATRIX.md`
- Implementation status: `docs/nve/IMPLEMENTATION_STATUS.md`
- Warning suppression: `docs/nve/WARNING_SUPPRESSION.md`
- NCA/Altair boundaries: `docs/nca/INTEGRATION.md`, `docs/altair/INTEGRATION.md`
