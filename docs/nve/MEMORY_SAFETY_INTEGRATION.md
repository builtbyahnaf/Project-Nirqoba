# NVE Memory Safety Integration (Phase 8.1, 1.189-beta)

This document records the Phase 8.1 integration between NVE and Nirqoba's
Hybrid Memory Management Model (HMMM) / CDMM ownership model. It is updated as
the milestone is implemented; the authoritative qualification report is
`reports/nve-1.189-beta.md`.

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
