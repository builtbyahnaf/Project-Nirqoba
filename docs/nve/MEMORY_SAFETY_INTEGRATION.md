# NVE Memory Safety Integration (Phase 8.1, 1.189-beta; Phase 8.2, 1.197-beta; Phase 8.3, 1.202-beta)

This document records the Phase 8.1 integration between NVE and Nirqoba's
Hybrid Memory Management Model (HMMM) / CDMM ownership model, the Phase 8.2
reuse of that ownership model for sensitive allocations and zeroization, and
the Phase 8.3 opt-in capability model that leaves the memory-safety model
untouched. The Phase 8.1 qualification report is `reports/nve-1.189-beta.md`;
Phase 8.2 secret handling is designed in
`docs/nve/SECRET_HANDLING_DESIGN.md` and qualified in
`reports/nve-1.197-beta.md`; Phase 8.3 capabilities are designed in
`docs/nve/CAPABILITY_SECURITY_DESIGN.md` and qualified in
`reports/nve-1.202-beta.md`.

## Baseline audit (starting commit 9f419ccd)

- Branch `main`, baseline `9f419ccd` (Phase 7 completion commit).
- Pre-existing unstaged user edits to `docs/TODO.md` and
  `docs/compiler/cli.md` were preserved untouched; the pre-existing
  `stash@{0}` was preserved untouched.
- No native Linux host or WSL distribution is available on this machine
  (`wsl.exe -l -v` reports that the Windows Subsystem for Linux is not
  installed). Native Linux qualification of 1.185-beta and 1.189-beta is
  therefore deferred with the exact steps recorded in `TODO_FOR_LINUX.md`.

### Existing memory-model mechanisms reused (no competing ownership model)

| Layer | Mechanism | Location |
|---|---|---|
| Ownership vocabulary | `ValueOwnership` categories `Trivial`, `Owned`, `Manual`, `Borrowed`, `MutableBorrowed`, `Shared`, `GcManaged`, `Raw`, `ArenaBound`, `Weak` | `compiler/include/nirqoba/Common/Type.h` |
| Expression ownership | `Expr::ownership()`, `Expr::transfers_ownership()` set by Sema | `compiler/include/nirqoba/Frontend/Ast.h` |
| Tracked bindings and diagnostics | Move/borrow/use-after-free checking, `NRQ3033` | `compiler/lib/Sema/TypeChecker.cpp` |
| TIR ownership records | `tir.move`, `tir.borrow`, `tir.end_borrow`, `tir.drop`, `tir.address_of`, lifetime and destruction obligations | `compiler/include/nirqoba/TIR/IR.h`, `compiler/lib/TIR/Builder.cpp` |
| Borrow and lifetime analyses | `verify_borrow_flow`, `LifetimeAnalysis` | `compiler/lib/TIR/BorrowFlow.cpp`, `compiler/lib/TIR/LifetimeAnalysis.cpp` |
| Memory API surface | `memory.allocate`, `memory.deallocate`, `memory.manual_allocate`, `memory.manual_release`, `memory.shared_allocate`, `memory.shared_release`, `memory.arena`, `memory.pool`, arena-scoped allocation | `compiler/lib/Sema/TypeChecker.cpp`, docs/memory* |
| NVE proof model | `ProofState`, `Obligation`, `FunctionVerification`, manifest V4 encoding | `compiler/include/nirqoba/NVE/VerificationIR.h`, `compiler/lib/NVE/VerificationIR.cpp` |
| NVE static engine | Clause analysis, stable obligation ids, diagnostics `NRQ3050`-`NRQ3053` | `compiler/lib/NVE/StaticVerifier.cpp` |
| NVE runtime ABI | `nrq_nve_guard(int32_t, const char*, const char*, const char*)`, deterministic exit 70 with `NRQ3061` | `runtime/include/nirqoba/runtime/nve.h`, `runtime/src/nve_runtime.cpp` |

### Integration point

`TypeChecker::run_static_verification` runs `nve::StaticVerifier` and
`nve::ProvenanceEngine` over the typed AST. Phase 8.1 adds
`nve::MemorySafetyVerifier` to this same pipeline. It analyses only
functions that already carry an NVE verification record (functions containing
at least one verify clause), appends memory-safety obligations to that same
`FunctionVerification` table, and uses the existing proof-state vocabulary.
Ordinary programs without NVE clauses are not analysed and receive no new
obligations, metadata or diagnostics.

TIR lowering emits one `VerifyObligation` marker per obligation record (the
TIR verifier enforces this one-to-one invariant), and pipeline manifest
integrity compares the AST-level and TIR-level manifests. Memory obligations
therefore travel through the existing Phase 5-7 metadata pipeline unchanged.


## Implemented mechanisms (`1.189-beta`)

### Components

- `compiler/include/nirqoba/NVE/MemorySafety.h` and
  `compiler/lib/NVE/MemorySafety.cpp` implement
  `nve::MemorySafetyVerifier`.
- `compiler/lib/Sema/TypeChecker.cpp` copies the typed symbols, declarations
  and program pointers into the verifier and runs it in
  `TypeChecker::run_static_verification` after `StaticVerifier` and
  `ProvenanceEngine`, only when no earlier diagnostic has failed. Setting
  `NIRQOBA_MEMORY_STATS=1` prints one deterministic stderr line:
  `NVE-MEMORY-STATS functions=<n> obligations=<n> runtime_enforced=<n> elapsed_ms=<ms>`.
- `compiler/lib/NVE/VerificationIR.cpp` adds eight memory obligation kinds and
  the `static_bound` field, encoded as manifest `NVE-MANIFEST-V5`. V5 appends
  the new kinds and the field after the existing V4 24-field record, so existing
  records keep their positions and only the header constant changes.
- `compiler/lib/TIR/Builder.cpp` binds eligible runtime-enforced memory
  obligations to the protected operation and emits the existing
  `nve.runtime_guard` call; see "Runtime guard binding" below.

### Obligation kinds and record fields

| Obligation kind | Meaning | Failure category(s) |
|---|---|---|
| `MemoryNullability` | dereference or index requires a non-null pointer | `null_dereference` |
| `MemoryBounds` | index is within the fixed array length or known allocation capacity | `out_of_bounds` |
| `MemoryLifetime` | the pointed-to object or borrow is live at the access, and returned pointers do not outlive their storage | `use_after_free`, `lifetime_unknown`, `borrow_escape` |
| `MemoryOwnership` | ownership/borrow transfer across calls and moves is valid; external or unverified pointer-argument calls are unsupported | `unverified_call`, `use_after_move`, `ownership_violation` |
| `MemoryAliasing` | taking an address or writing through a pointer does not create a conflicting exclusive alias | `aliasing_violation` |
| `MemoryInitialization` | aggregate fields are initialized before they are read | `uninitialized_read` |
| `MemoryDeallocation` | release matches allocation family, is not duplicated, and does not release borrows or stack locals | `double_free`, `release_family_mismatch`, `release_of_borrow`, `release_of_stack_local` |
| `MemoryPermission` | writes go through mutable storage, not a read-only borrow or immutable binding | `write_to_readonly`, `permission_unknown` |

Memory obligations use `contract_scope = "memory"`, `trust = Verified`, a stable
`contract_id` of the form `nve-<fnv1a64 hex>` derived from function identity,
kind, source location and source text, and a control-flow context such as
`entry`, `/if-then`, `/if-else`, `/while-body` or `/for-body`.
`static_bound` is the statically known element count for a bounds obligation
and `-1` when unknown. Duplicate emissions for the same kind, location and
source are merged, keeping the worst proof state and the maximum known bound.

### Proof-state mapping

| Situation | State | Diagnostic |
|---|---|---|
| analysis proves the obligation | `Proven` | none |
| analysis finds a definite violation | `Contradicted` | `NRQ3051` |
| analysis cannot establish the condition and it is not runtime-eligible | `Unproven` | `NRQ3050` |
| construct or call is outside the verified model | `Unsupported` | `NRQ3052` |
| unproven obligation eligible for runtime enforcement under `verify runtime`/`verify hybrid` | `RuntimeEnforced` | none; guard emitted |

Only two memory cases are runtime-eligible: unproven `MemoryNullability`
(guard `pointer != null`, category `null_dereference`) and unproven
`MemoryBounds` with a known `static_bound >= 0` (guard
`index >= 0 && index < static_bound`, category `out_of_bounds`). Every
other unproven, contradicted or unsupported memory obligation remains a
compile-time error. Unknown aliasing, unknown lifetime, unknown bounds, and
unknown permissions are never treated as safe. A function opts into these
runtime guards only through a `verify runtime` or `verify hybrid` statement
(`StaticVerifier`/the verifier sees a non-static `VerifyStmt` or clause
mode); in a static `verify` function even nullability and bounds unproven
states fail with `NRQ3050`.

### Abstract domain

The analyzer is flow-sensitive and intraprocedural over the typed AST. Its
state contains:

- `Tri { No, Maybe, Yes }` for three-valued facts (nullability, liveness,
  writability, move state);
- a stack of lexical scopes mapping names to `Binding` records (type, pointer
  flag, nullability, writability, alias place, target object, unknown-lifetime
  flag, known capacity, allocation/release family, origin parameter, owned
  pointer flag, borrow-parameter flag, move state, immutability, uninitialized
  flag, uninitialized/initialized field sets, local-array flag);
- a map of tracked objects keyed `local:<name>`, `alloc:<N>` or
  `borrow:<name>` with liveness and family; and
- a `terminated` flag so statements after a definite return/break/continue are
  not analysed as reachable.

Parameters are seeded from their language ownership form: borrowed parameters
become live `borrow:<name>` objects in the `borrowed` family; owned and shared
parameters become live `alloc:<N>` objects in their family; raw pointer
parameters have unknown target lifetime. Locals leave scope at block exit
(`leave_scope` kills their objects and drops their bindings). Calls to
external or unverified functions that receive pointer-like arguments havoc
pointer state so no stale proof survives. Branch states are merged with a
join that keeps a target only when both sides agree, except that a definitely
null side adopts the other side's target identity so the non-null path's
lifetime remains usable while nullability is joined to `Maybe`. Loops are
analysed conservatively (the body runs under joined state; `do-while` uses two
iterations) and unsupported control flow havocs state. Recursion depth of
nested blocks is capped at 48 and deeper blocks become `Unsupported`.

### Statement and expression coverage

Analysed statements: blocks, variable declarations (including `uninit`
aggregates, fixed arrays, allocation calls), assignments (including move-out
tracking), compound assignments (havocing pointer target state), `if`/`else`
with null-fact refinement, `while`, `for`, `for-in`, `break`,
`continue`, `do-while`, `return`, expression statements, and `verify`
blocks (synchronisation skipped). Destructuring declarations, `switch`,
`match`, `goto`, `fallback`, `resolve`, `task_scope`, stream loops and
`timeout` blocks are reported as `Unsupported` (`MemoryOwnership` when the
construct contains a memory operation) and havoc pointer state.

Analysed expressions: literals, names (pointer use, move checks, ownership
diagnostics), indexing (read and write), member access (read and write,
including uninitialized aggregate fields and pointer-base member access), calls
(allocation, reallocation, release families, verified calls with borrow-origin
return summaries, external/indirect calls), casts, conditional expressions
(both arms joined), short-circuit logical operators with literal folding,
unary address-of (unique-alias check), dereference (read and write),
struct/array/tuple literals, closures (pointer capture is `Unsupported`
`MemoryLifetime`), `readonly` and `old` wrappers. Other expression forms are
`Unsupported`.

Null-fact refinement mirrors the expression language: `x is nullptr`,
`x is not nullptr`, equality/inequality with `nullptr`, negation and
short-circuit `&&`/`||` establish branch-local non-null or null facts used by
`if`/`while` conditions. Dereference nullability is checked by the analyzer
for all dereference forms, including conditional-expression operands, whereas
Sema's earlier Name-only check rejects simple `*p` before NVE runs.

### Runtime guard binding

TIR lowering adds `VerifyObligation` markers for every memory obligation and,
for each `RuntimeEnforced` one, a guard bound to the protected operation:

- dereference read (`*p` rvalue) and dereference lvalue write;
- index read (`a[i]` rvalue) and index lvalue write (`a[i] = ...`);
- member read through a pointer base (`p.field`) and member lvalue write;
- before-terminator markers for non-runtime obligations whose operation has
  no dedicated hook, emitted immediately before the function's terminator.

At each hooked location the TIR builder looks up un-emitted pending memory
obligations for that exact file/line/column/offset, emits their markers, and
for `RuntimeEnforced` obligations constructs the guard condition from the
same lowered pointer or index value used by the protected operation. The
condition and the operation therefore share one evaluation of side-effecting
expressions; there is no second evaluation and no gap between check and use.
The conjunction is emitted with `tir.binary.bitwise_and` on boolean operands
(the TIR/MLIR binary lowering has no separate non-short-circuit logical-and
op). The call is `@nve.runtime_guard(passed, message, contract_id,
failure_category)`, lowering to the existing `nrq_nve_guard(i32, ptr, ptr,
ptr)` runtime ABI with `failure_category` `null_dereference` or
`out_of_bounds` and the stable `contract_id` as the obligation id.

If a `RuntimeEnforced` memory obligation is not bound to any hooked
operation, TIR lowering reports `internal: runtime-enforced memory obligation
<id> (<kind>) in function '<name>' was not bound to a guarded operation` and
fails compilation; it never silently drops the guard. Statically proven paths
emit no guard call and no guard-related runtime data.

The runtime guard implementation is the existing Phase 7 `nrq_nve_guard`:
non-`willreturn`, side-effecting, fail-closed policy limits, deterministic
`NRQ3061` diagnostic with `kind=memory_*`, the failure category and the
obligation id, fatal exit code 70, and no user cleanup.


## Semantics

### Nullability

A pointer binding is seeded `non_null = Yes` unless its type or initializer is
`nullptr`; assignment from `nullptr` sets `non_null = No`. A call result
without a verified ownership/borrow contract is `Maybe` when pointer-typed.
`check_pointer_access` classifies every dereference or pointer index:
non-null -> `Proven` (`non_null_pointer`); definitely null -> `Contradicted`
(`null_pointer_dereference`); otherwise `Unproven` (`nullability_unknown`).
Only the unproven case is runtime-eligible, and only in runtime/hybrid mode;
the guard tests the same pointer value the access uses, immediately before the
access. A `@Nullable` pointer whose storage is known still has a proven
lifetime, so in runtime mode a nullable conditional dereference compiles to a
nullability guard with a proven lifetime marker, not a lifetime error.

### Bounds

- Fixed arrays: bound = `array_length()`; a constant index in
  `[0, bound)` is `Proven` (`constant_index_in_bounds`), out of range is
  `Contradicted` (`constant_index_out_of_bounds`, `index=<i> bound=<n>`);
  an unknown index is `Unproven` (`bounds_unknown_index`) with
  `static_bound = bound`.
- Allocated pointers: bound = known allocation capacity
  (`bytes / sizeof(element)` for a constant byte count and known element
  type). The same constant/unknown rules apply; a pointer with unknown
  capacity yields `Unproven` `bounds_unknown` with `static_bound = -1` and is
  not runtime-eligible.
- Array views, owned arrays and other descriptor-backed storage without a
  static element count yield `Unproven` `bounds_runtime_capacity` with
  `static_bound = -1` and remain compile-time errors.
- Runtime bounds guards check both `index >= 0` and `index < static_bound` on
  the lowered index value, then perform the same indexed access. Lower-bound
  failures (for example `a[-1]` with a parameter value) are caught by the
  first comparison.

### Lifetime

Pointer bindings carry a target object key and an `unknown_lifetime` flag.
Address-of a local or place binds `local:<name>`; an allocation call creates a
fresh live `alloc:<N>` object; a borrowed parameter is a live
`borrow:<name>` object; a call to a verified function with a
`return_borrow_parameter` summary propagates the argument's target, alias,
capacity, family and nullability. At an access, a tracked target that is live
is `Proven` (`live_object`); a dead or out-of-scope target is
`Contradicted` (`use_after_free`, `access_to_dead_object`); unknown liveness
is `Unproven` (`lifetime_unknown`), and a pointer with no tracked origin is
`Unproven` (`unknown_pointer_origin`). Returning a pointer expression checks
lifetime and ownership: an owned return must carry owning storage; a borrowed
or raw pointer cannot escape; a local aggregate explicitly promoted by Sema is
recorded `Proven` (`implicit_promotion`); non-pointer returns still evaluate
their expression so nested dereferences/indexes are checked.

### Aliasing

Taking `&place` records `alias_of = place` on the resulting pointer. If
another non-moved pointer binding still aliases the same place, the new
address-of is `Contradicted` (`alias_conflict`, category
`aliasing_violation`, `place=<place>`); otherwise it is `Proven`
(`unique_alias`). Writing through an alias updates pointer/object state, and
assignment to the same name as the current assignment target is excluded so
re-binding a pointer does not conflict with itself. Unknown aliasing from
external calls havocs pointer state instead of assuming disjointness.

### Initialization and permissions

`var T x = uninit` records uninitialized fields; assigning a field moves it to
the initialized set; reading an uninitialized field emits `Contradicted`
`MemoryInitialization` (`read_uninitialized_field`), while reading an
initialized tracked field emits `Proven` (`initialized_field`). Writes check
writability: `Proven` (`writable_access`), `Contradicted`
(`write_to_readonly`, `readonly_pointer_write`) or `Unproven`
(`permission_unknown`, category `permission_unknown`). Immutable bindings and
read-only borrows seed `writable = No`; ordinary mutable bindings and allocated
storage are writable.

### Deallocation and ownership transfer

Release calls (`memory.deallocate`, `memory.manual_release`,
`memory.shared_release`, `memory.secure_release`) check the pointer's family
and state: releasing a dead object is `Contradicted` (`double_free` for raw
deallocation, `double_release` for the other families); releasing a pointer of
a mismatched family is `Contradicted` (`release_family_mismatch`); releasing a
borrowed pointer or stack local is `Contradicted` (`release_of_borrow`,
`release_of_stack_local`); a successfully released tracked object becomes
dead and later accesses are contradicted. Passing an owned pointer by name to
an owning parameter records a move and invalidates the source binding; use of
a moved binding is `Contradicted` `MemoryOwnership` (`use_after_move`). A
verified callee with a return-borrow summary propagates its origin; an
external or unverified callee receiving a pointer-like argument emits
`Unsupported` `MemoryOwnership` (`unverified_call`). An indirect call with
pointer-like arguments is likewise `Unsupported`; an unknown closure that
captures a pointer or borrowed reference emits `Unsupported`
`MemoryLifetime` (`closure_pointer_capture`).

### Division of labour with Sema and TIR

Sema runs before NVE and already rejects several classic cases: simple
nullable dereference through a name (`NRQ3015`), use-after-free and double
free in tracked bindings (`NRQ3033`), deallocating a borrowed pointer
(`NRQ3015`), constant fixed-array out-of-range indexing (`NRQ3026`), reading
an uninitialized field or returning a local address (`NRQ3033`/`NRQ3015`),
and crossing FFI boundaries with borrowed pointers. The memory-safety verifier
adds obligations for the constructs that reach the NVE stage and records the
proofs above as obligations in the manifest; it does not replace the earlier
ownership, borrow-flow or lifetime checks. Any earlier diagnostic prevents
the memory verifier from running, so a Sema error is never masked by a memory
obligation diagnostic.

## Threat model and adversarial coverage

| Adversarial case | Expected outcome | Where enforced |
|---|---|---|
| constant pointer index past allocation capacity | `NRQ3051` `out_of_bounds`, rule `constant_index_out_of_bounds` | memory verifier |
| fixed-array index supplied as a runtime parameter | runtime guard, `NRQ3061` exit 70 if out of range; passes for valid index | TIR-bound guard |
| negative runtime index | lower-bound guard fails, `NRQ3061` exit 70, category `out_of_bounds` | TIR-bound guard |
| allocation pointer indexed by runtime parameter | capacity-bound guard passes in range and fails out of range | memory verifier + TIR |
| nullable pointer dereferenced through a conditional expression | runtime guard for nullability, or `NRQ3050` in static `verify` | memory verifier + TIR |
| unknown element count on a borrowed raw pointer | `NRQ3050` `bounds_unknown` even in runtime mode | memory verifier |
| two live exclusive pointers to the same local | `NRQ3051` `aliasing_violation`, rule `alias_conflict` | memory verifier |
| pointer argument passed to an extern/unverified call | `NRQ3052` `unverified_call`; pointer state is havoced afterwards | memory verifier |
| pointer capture in a closure | `NRQ3052` `closure_pointer_capture` | memory verifier |
| statically proven path in runtime mode | no `nrq_nve_guard` call in TIR or optimized IR; same executable size as unverified | memory verifier + TIR |
| runtime guard under `-O2 --ipo=aggressive` | guard call remains in optimized IR and fires deterministically | runtime ABI + optimizer contract |
| `memory.secure_zero`/`memory.secure_release` on a buffer that is never read again under `-O2 --ipo=aggressive` | secure-zero/release calls remain in optimized IR; release zeroes the allocator-tracked range before deallocation | runtime ABI + optimizer contract + `1.197-beta` IR fixtures |

The Phase 8.1 integration is a safety-checking layer, not a sandbox: it does
not claim universal memory erasure, termination or liveness, and it does not
model concurrency races, union/type-punning aliasing, DMA, device memory,
inline assembly, or external code that violates its declared contract.
`Unsupported` is a rejection, not an assumption of safety; unknown aliasing
and unknown lifetime are never merged into a proof. Runtime guards are only
inserted where the static proof cannot conclude and the program explicitly
selects runtime/hybrid verification; they bind to the exact operation and use
the existing fail-closed runtime failure path.


## Limitations and unresolved issues

- Analysis is intraprocedural except for the existing verified-call summaries
  (pure summaries, return-borrow parameter summaries and the provenance
  catalog). Interprocedural heap/borrow contracts beyond those are not
  inferred; an unverified pointer-argument call is `Unsupported`.
- Sema rejects several memory errors before NVE runs, so their NVE memory
  obligations are not separately reported in those programs. The memory
  verifier is a second, flow-sensitive check over the NVE-enabled subset, not
  a replacement for Sema's tracked-binding rules.
- Destructuring, `switch`, `match`, `goto`, `fallback`, `resolve`,
  `task_scope`, stream loops and `timeout` blocks are unsupported for
  memory-safety analysis and are rejected with `Unsupported` when they carry
  memory operations; they are not silently analyzed.
- Closures that capture pointers or borrowed references are rejected as
  `Unsupported`. Escaping closures, higher-order pointer passing and
  concurrency/shared-ownership transfer are not modelled.
- Only nullability and bounded indexing with a known static bound can be
  runtime-enforced. In particular, an unknown allocation size, descriptor-backed
  array capacity and unknown permission/lifetime/aliasing never become runtime
  guards; they stay compile-time `NRQ3050`/`NRQ3051`/`NRQ3052` errors.
- Aggregate field initialization tracking covers the `uninit` form and direct
  field assignments; it is not a general definite-assignment dataflow for
  every aggregate construction. Sema's own initialization rules cover the
  ordinary cases.
- The runtime guard uses the existing process-wide guard budget/deadline
  policy; memory guards are not separately budgeted. A guard failure exits
  with code 70 and performs no user cleanup, as in Phase 7.
- Native Linux validation of `1.189-beta` and `1.197-beta` is deferred because
  no Linux host or WSL distribution is available; see `TODO_FOR_LINUX.md`.
  Windows x64 is the only qualified platform. macOS is out of scope.
- These limitations are not defects against Phase 8.1 scope; they define its
  exact boundary and are recorded so later phases do not infer unsupported
  guarantees.

## Phase 8.2 secret lifecycle and zeroization integration (`1.197-beta`)

Phase 8.2 does **not** add a secret storage type, a secret ownership category,
a memory obligation kind, manifest fields or a runtime guard ABI. Compile-time
secret classification (`lib/std/secret.nrqba`) is a provenance fact; sensitive
storage remains the existing owned secure-allocation family so HMMM/CDMM
ownership, Sema borrow/move rules, early-return cleanup and the Phase 8.1
memory verifier keep their single model.

- `memory.secure_allocate<T>(bytes)` creates an owned raw allocation whose
  requested bytes are zero-initialized through
  `nrq_memory_secure_allocate`. `memory.secure_zero(pointer, bytes)` calls
  `nrq_memory_secure_zero` for the requested range, and
  `memory.secure_release(pointer)` queries the allocator-tracked byte count,
  zeroes that entire tracked range through the same primitive and then
  deallocates it. The verifier treats `secure_release` as its own release
  family; a mismatched family, borrow or stack local is rejected as before.
  Ordinary `memory.deallocate` is not converted into secure release, and
  `secret.classify` does not move an ordinary value into secure storage or
  inject cleanup for it.
- The zeroization entry points live in the runtime library and lower as calls
  with observable side effects. On Windows they use `SecureZeroMemory`; the
  Linux runtime uses a volatile byte loop followed by a sequential-consistency
  fence. The `1.197-beta` fixtures check that optimized IR retains
  `nrq_memory_secure_zero` and `nrq_memory_secure_release` under `-O2` and
  `-O2 --ipo=aggressive`, including a dead-store probe where the buffer is not
  read after clearing, and check cleanup on early return. The benchmark harness
  measures sensitive allocation/cleanup and explicit zeroization separately
  from ordinary allocation and compile-time analysis.
- Limits remain explicit: zeroing a tracked allocation erases only bytes in
  that allocation. Copies made before or during the allocation's lifetime,
  aliases, registers, stack spills, allocator caches, temporary buffers,
  unmodeled external libraries, OS/syscall effects and hardware are outside the
  claim. There is no universal erasure, encryption, constant-time or
  side-channel protection, and no automatic erasure of ordinary strings or
  aggregates. Early-return and deferred cleanups follow the existing lexical
  cleanup semantics; this milestone does not prove every possible allocation
  or copy strategy.

## Phase 8.3 capability integration (`1.202-beta`)

Phase 8.3 does **not** change HMMM/CDMM ownership, allocation families, memory
obligation kinds, `NVE-MANIFEST-V5` or the runtime guard ABI. Capability
ceilings (`@capability`), function requirements (`@requires`) and token
authority are compile-time provenance/declaration facts checked by the
existing provenance engine; they add no memory obligations, guards,
allocations or runtime metadata. `Capability` tokens in
`lib/std/capability.nrqba` are ordinary opaque value structs (a single
`int tag`) with trivial identity/constant runtime stubs, so Sema
ownership/move rules continue to apply to the struct values. `memory.
secure_allocate`/`secure_zero`/`secure_release` and the Phase 8.1
memory-safety verifier are untouched. `secret.declassify` requires the
`secret.declassify` capability in a capability-aware compilation, while
tokens and secret provenance remain independent dimensions: using a token
never declassifies a secret and a bearer token is not automatically
secret-classified. Optimized/LTO fixtures confirm explicit
`verify runtime { assert capability(...); }` guards survive and compile-time
capability programs emit zero `nrq_nve` IR.

## S3 secret ownership and secure memory completion (`1.242-beta`)

S3 keeps the single HMMM/CDMM ownership model and secure-allocation family. It
adds explicit `secret.acquire`/`zero`/`release`/`duplicate` wrappers over
`memory.secure_allocate`/`secure_zero`/`secure_release` and resource-domain
pointer types (`owned secure T*`, `borrow mut secure T*`, `borrow secure T*`)
instead of introducing a parallel storage class or allocator.

- **Lifecycle and domains.** Sema tracks release and move state on symbols and
  aggregate fields, merges only facts that hold on every branch, and rejects
  use after release, secure use after move, double release, release through a
  borrow, release while a borrow is live, wrong-domain release, resizing and
  implicit duplication. Reading or writing a released secure field is rejected;
  explicit field release transfers and nulls the slot so aggregate automatic
  drop does not release it twice. Local owned secure pointers receive automatic
  lexical cleanup on scope exit and early return, using the existing cleanup
  machinery.
- **Boundaries.** Secure storage cannot cross FFI/variadic/external boundaries
  (`NRQ3076`) or remain owned across an `await` (`NRQ3039`); capturing closures
  passed to `thread.spawn` are rejected (`NRQ3015`). Direct secret actuals into
  capture-free thread closures are propagated to the closure's disclosure
  obligation and are clean only after explicit declassification; `declassify`
  remains subject to the `secret.declassify` capability and fails closed under
  `--capability-runtime=require` (`NRQ3072`).
- **Diagnostics.** `NRQ3075` reports secure lifecycle violations and
  `NRQ3076` reports secure-memory boundary/domain violations. `NRQ3060` under
  enforce remains the disclosure diagnostic and now covers acquired, duplicated,
  returned, aggregate-field, wrapper, generic, container, closure and direct
  thread-closure flows.
- **Runtime validation.** Secure allocation rejects zero/bad-alignment/
  overflowing requests with null and no registry entry; allocation callback
  failure leaves the allocator usable. `secure_zero` validates null, range
  overflow, tracked ownership, non-shared and non-racing state and supports
  partial prefixes. `secure_duplicate` validates a live tracked secure source,
  rejects interior/non-secure/shared/released/oversized ranges, copies into an
  independent tracked owner, leaves the source unchanged/classified and clears
  source in-flight state after allocation failure; null source or zero bytes
  return null. `secure_release(nullptr)` is a no-op; release zeroes the full
  tracked allocation after partial prefix zeroing, rejects invalid/shared/
  non-secure/double/racing/non-LIFO stack release paths, and releases the
  global allocator registry lock before the deallocation callback.
- **Provenance and Sema hardening.** Literal allocation sizes are tracked
  through provenance joins, summary instantiation and parameter-dependent
  effects; only a full literal reset clears secure classification, while
  partial/zero/dynamic/oversized resets preserve provenance and
  `Origin::Secret`. Secure-source facts follow casts, both conditional
  branches, secure pointer/pointee and cleanup domains, producers/returns,
  symbol roots and released fields for FFI, `memory.reallocate` and
  `memory.deallocate`; only non-pointee container mutations keep lvalue
  fallback. Field release invalidates containing subaggregates, and moves of
  aggregates or array elements containing a released secure field are
  rejected.
- **Optimization evidence.** Raw IR and `-O2 --ipo=aggressive` fixtures confirm
  secure-zero, secure-duplicate and secure-release calls remain for scope exit,
  early return, direct lifecycle calls, stdlib ownership transfer and LTO
  builds. Non-secret values carry no secret metadata or secret-specific guard
  overhead, and the existing Phase 8.1 memory obligations and
  `NVE-MANIFEST-V5` are unchanged.
- **Limits.** No new erasure proof ABI, erasure obligation kind or manifest
  field is added. Zeroization covers only bytes in the tracked allocation;
  copies, registers, stack spills, temporaries, allocator caches, external
  libraries, OS and hardware remain outside the claim. Linux runtime source is
  structurally mirrored but unqualified; Windows x64 is the only qualified
  target. Parser resource-domain qualifiers on `borrow source` returns and some
  generic/aggregate-field reinitialization cases remain clear-failure
  limitations (`NRQ3015`). No threat-related document was created, copied,
  staged or committed in this repository.
## Phase 8 boundary and prerequisites for later milestones

Phase 8.1 provides memory-safety verification integrated with HMMM/CDMM
ownership, Phase 8.2 adds compile-time secret classification/disclosure
handling plus the secure allocation/zeroization integration above, and Phase
8.3 adds opt-in compile-time capability ceilings, requirements and tokens
without changing the memory model. The following subsystems remain **not**
implemented here and are only identified by their integration points:

| Later Phase 8 area | Required prerequisite and exact integration point |
|---|---|
| Secrets / erasure | **Implemented for storage ownership/lifecycle in `1.242-beta` (S3) on the existing memory family:** explicit `secret.acquire`/`zero`/`release`/`duplicate`, `owned secure`/`borrow [mut] secure` pointer domains, lifecycle diagnostics `NRQ3075`/`NRQ3076`, validated runtime allocation/zero/release checks and optimized-IR evidence. Phase 8.2 (`1.197-beta`) supplies compile-time classification/disclosure. Still absent: automatic erasure of ordinary values, compiler-proved erasure obligations or memory obligation kinds for erasure, runtime zeroization proof ABI, encryption, constant-time execution and universal erasure. |
| Capabilities | **Partially implemented in `1.202-beta` (Phase 8.3)**: opt-in compile-time `@capability` ceilings, `@requires` function requirements, a reviewed operation catalog, compile-time capability tokens (`acquire`/`use`/`attenuate`/`revoke`) with delegation, narrowing and revocation analysis across functions, returns, aggregates, containers, closures, generics, cross-module calls and FFI, plus `NRQ4111`/`NRQ3063` findings. Still absent: unforgeable runtime tokens, capability memory protection or hardware enforcement, Sema-level capability types/ownership categories, a global permission registry, OS sandboxing and broad effect inference beyond the catalog. Runtime enforcement remains explicit `verify` clauses with the existing fail-closed allow-list. |
| Resources | Resource handles with deterministic close/lease semantics in HMMM/CDMM and Sema's destruction rules; NVE obligations for acquire/release pairing, double close, use-after-close and cleanup on early exit, plus a runtime close-guard contract. Phase 8.1 only checks generic allocation/deallocation families; arena/pool region lifetimes are left to the existing HMMM checks. |
| Full secrecy / threat guarantees | Constant-time or side-channel guarantees, hardware enclaves, encrypted memory and universal erasure are outside this milestone and are not claimed. |

All later work must reuse the same `FunctionVerification`/`Obligation` table,
the `NVE-MANIFEST-V5` encoder (extending it with an explicit new manifest
version if fields change) and the one-marker-per-obligation TIR invariant. New
obligation kinds must be added to `ObligationKind`, the manifest encoder and
parser, and the TIR marker/guard binding without creating a competing memory
model. Phase 8.3 adds no manifest fields or obligation kinds.

## Preserved worktree state

Pre-existing unstaged user changes in `docs/TODO.md` and
`docs/compiler/cli.md` were preserved untouched throughout Phase 8.1 and are
not part of any Phase 8.1 commit. The pre-existing `stash@{0}` entry was not
applied, popped, dropped or modified. The same preservation rule applies to
all Phase 8.2 (`1.197-beta`) and Phase 8.3 (`1.202-beta`) edits and commits,
which retain the existing user changes and stash untouched.
