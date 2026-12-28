# NVE 1.207-beta Qualification Report — Phase 8.4: Resource Guarantees

**Starting baseline:** `aa54bc6d` (`1.202-beta`)  
**Target version:** `1.207-beta`  
**Branch:** `main`  
**Platform qualified:** Windows x64 (`x86_64-pc-windows-msvc`, `build/msvc-dev` RelWithDebInfo)

## Summary

NVE Phase 8.4 introduces an opt-in resource verification model integrating `Budget`, `Deadline`, and `tmr<T>` (`lib/std/resource.nrqba`), zero-keyword declaration annotations (`@budget`, `@deadline`, `@lock_order`), `nve::ResourceGuaranteesVerifier`, and additive overflow-safe runtime resource enforcement in `runtime/include/nirqoba/runtime/nve.h` and `runtime/src/nve_runtime.cpp`.

## Implemented Semantics and APIs

- **Standard library (`lib/std/resource.nrqba`, `lib/std/nve.nrqba`):**
  - `Budget`, `Deadline`, `tmr<T>` plain value structs with status codes `0..6` (ok, memory/alloc exhausted, exec exhausted, deadline expired, recursion exceeded, lock-order/deadlock violation, invalid/overflow).
  - Pure/helper functions: `budget_alloc`, `budget_stack`, `budget_heap`, `budget_exec`, `budget_recursion`, `budget_remaining`, `budget_ok`, `budget_consume`, `budget_require`, `deadline_ms`, `deadline_remaining_ms`, `deadline_expired`, `deadline_ok`, `deadline_narrow`, `deadline_require`, `tmr_ok<T>`, `tmr_exhausted<T>`, `tmr_is_ok<T>`, `tmr_status<T>`, `tmr_unwrap_or<T>`.
  - Runtime bridge helpers calling the 14 new `extern "C" __cdecl` runtime functions.
- **Annotations & Parser (`Ast.h`, `Parser.h`, `Parser.cpp`):**
  - `@budget("<kind>", N)` for `alloc`, `heap`, `stack`, `exec`, `recursion`.
  - `@deadline(ms)` non-negative integer literal.
  - `@lock_order("<lock1>", "<lock2>", ...)` (at least 2 unique non-empty names).
  - Usable at module scope and on functions/methods; composes with `@capability` and `@requires`.
- **Diagnostics (`Diagnostic.h`, `DiagnosticEngine.cpp`):**
  - `NRQ3064` (`kResourceViolation`): contradicted explicit resource guarantees always fail closed regardless of policy or `--ignore-warnings`; unproven/unsupported obligations fail under `--nve-policy=enforce`.
  - `NRQ4112` (`kSecurityAdvisoryResourceGuarantee`): High-severity security advisory under default `advisory` mode.
- **Static Verifier (`ResourceGuarantees.h`, `ResourceGuarantees.cpp`):**
  - Fast opt-in gate skips ordinary programs completely.
  - Saturating `uint64_t` arithmetic for stack/alloc/heap/exec accounting.
  - Module ceiling enforcement, interprocedural deadline propagation checks, direct and mutual recursion cycle detection, strict `@lock_order` and non-reentrant duplicate lock checks.
  - Propagates annotations through generic instantiations, closures, and thunks.
- **Runtime ABI (`nve.h`, `nve_runtime.cpp`):**
  - Optional env vars: `NIRQOBA_NVE_MAX_ALLOC_BYTES`, `NIRQOBA_NVE_MAX_EXEC_OPS`, `NIRQOBA_NVE_MAX_RECURSION_DEPTH` (parsed once under `std::call_once`, latching `config_error` on malformed values).
  - Atomic overflow-safe CAS counters for global alloc/exec budgets; thread-local recursion depth and strict ascending lock-ID stack.

## Static vs Runtime Enforcement

| Property | Static Proof / Check | Runtime Enforcement |
|---|---|---|
| Module/function budget ceiling | Proven/contradicted (`NRQ3064`) | N/A |
| Constant stack/alloc/heap/exec overruns | Contradicted (`NRQ3064`) | Atomic CAS budget charge (`nrq_nve_alloc_charge`, `nrq_nve_exec_charge`) |
| Dynamic alloc / unbounded loop / indirect call | Unproven (`NRQ4112` advisory / `NRQ3064` enforce) | Explicit `resource.runtime_*` helpers |
| Caller deadline tighter than callee | Contradicted (`NRQ3064`) | Monotonic window (`nrq_nve_resource_deadline_ok`) |
| Direct/mutual recursion with `recursion=0` | Contradicted (`NRQ3064`) | Thread-local depth counter (`nrq_nve_recursion_enter`/`leave`) |
| Static `@lock_order` inversion / duplicate lock | Contradicted (`NRQ3064`) | Thread-local strict ascending stack (`nrq_nve_lock_acquire`/`release`) |

## Qualification Test Results

- **Unit tests (`nirqoba_unit_tests.exe Nve`):** **155 / 155 passed** (includes 23 new `NveResource.*` tests).
- **`nve_resource` integration fixtures:** **28 / 28 passed** (12 positive including native `-O2` execution `nve_resource_runtime_o2`, 16 negative/adversarial).
- **Regression suites:**
  - `nve_capability`: **37 / 37 passed**
  - `nve_secret`: **32 / 32 passed**
  - `nve_memory`: **17 / 17 passed**
- **Zero unrequested overhead on ordinary code:**
  - `NIRQOBA_RESOURCE_STATS=1 nirqoba.exe check tests/integration/positive/nve_resource_ordinary_zero_tax/main.nrqba`
  - Output: `NVE-RESOURCE-STATS functions=0 contradictions=0 advisories=0 recursion_cycles=0 lock_violations=0 elapsed_ms=0.000`

## Explicit Guarantees, Assumptions, and Limitations

- **Does guarantee:** opt-in enforcement of declared `@budget`, `@deadline`, `@lock_order` constraints within the modeled AST/call-graph subset, overflow-safe runtime accounting via the additive `nrq_nve_*` API, fail-closed `NRQ3064` on contradicted explicit guarantees, and zero resource verifier cost on ordinary unannotated code.
- **Does NOT claim:** general termination, liveness, universal deadlock freedom, OS scheduling or hard real-time deadlines, or universal resource bounds across arbitrary FFI, external allocators, or unmodeled synchronization primitives.
- **Platform notes:** Windows x64 (`RelWithDebInfo`) qualified; native Linux qualification remains deferred in `TODO_FOR_LINUX.md`; Debug builds remain unsupported by design due to the pinned Release-CRT MLIR SDK.
