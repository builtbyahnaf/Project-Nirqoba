# Nirqoba Verified Execution (NVE)

## Master Engineering Roadmap

**Vision:** Optional, production-grade correctness and security verification with explicit enforcement and AI-assisted recommendations.

**Project:** Nirqoba V2

**Priority:** Flagship language and compiler subsystem

**Architecture:** Opt-in verification, explicit enforcement, advisory analysis, and strict preservation of requested guarantees

**Platform strategy:** Windows-first, portable language semantics

**Performance philosophy:** No NVE runtime tax by default; compile-time proof preferred; runtime enforcement only when explicitly enabled.

---

# 1. Mission and design philosophy

Nirqoba Verified Execution (NVE) is an optional correctness and security system for Nirqoba. It provides progressively stronger verification, proof, provenance, rejection, and enforcement capabilities without making every program pay for them.

**Ecosystem principle: Performance by default. Correctness on demand. Security always visible.**

Nirqoba is a performance-first language. Ordinary valid Nirqoba code must compile and run without requiring NVE annotations, proofs, runtime guards, hidden metadata, or security instrumentation merely because NVE exists. Developers and AI agents may opt into NVE where its guarantees justify the compile-time and/or runtime cost.

NVE combines:

1. Static verification and mathematical proof.
2. Explicit runtime verification and enforcement.
3. Conditional operation rejection.
4. Security-policy enforcement.
5. Data provenance and taint analysis.
6. Memory, ownership, and lifetime verification.
7. Function contracts and state invariants.
8. Effect and capability enforcement.
9. Security-sensitive operation guarantees.
10. Verification-aware compiler optimization.
11. Independently checkable proof artifacts.
12. AI-assisted implementation and proof generation without trusting AI output.

**Fundamental principle:**

A program must not silently execute an operation whose safety or security conditions were explicitly required by its author or project policy but have not been established. NVE does not impose those additional requirements on unrelated ordinary code by default.

AI-generated code is not inherently trusted. NCA should strongly recommend NVE guardrails for relevant code, while the project author/owner retains the decision to adopt them.

## Non-negotiable principles

- Ordinary code is not required to use NVE.
- NVE is opt-in, but its use is highly recommended for security-sensitive, privileged, externally exposed, financial, safety-critical, and otherwise high-risk code.
- Static proof is preferred over runtime checking whenever an opted-in guarantee can be established statically.
- Runtime enforcement requires explicit authorization by the source declaration or project policy.
- Unsupported verification must never be reported as successful.
- Assumptions must never masquerade as proofs.
- An explicitly rejected operation must not execute.
- Explicitly requested security policies must survive optimization and lowering.
- Verification must not introduce undefined behavior.
- No hidden unsafe fallback or silent downgrade of an explicitly requested guarantee.
- No runtime tax for code that has not opted into the corresponding NVE mechanism.
- No performance sacrifice where equivalent zero-cost enforcement is possible.
- No security guarantee beyond the documented and tested trust boundary.
- Advisory NCA findings do not become language errors merely because they are severe; actual language errors and explicitly requested NVE failures remain errors.
- The author/owner, not an AI agent acting alone, owns the decision to accept or waive an advisory NVE recommendation.

## 1.1 Opt-in policy and enforcement boundaries

NVE has three distinct operating layers:

1. **Language correctness:** Nirqoba must always enforce its actual language rules, type rules, and compiler correctness requirements. These are not optional NVE checks.
2. **Explicit NVE guarantees:** Verification, runtime guards, rejection policies, provenance restrictions, and other NVE guarantees are enabled only where explicitly requested by source declarations or project/build policy. Once requested, they must be enforced soundly.
3. **Advisory analysis:** NCA may analyze ordinary code and report likely risks, missing guardrails, and recommended NVE coverage. Advisory analysis must not silently change program semantics or add runtime instrumentation.

As of `1.193-beta`, the compiler implements a narrow, compiler-only provenance policy: default `advisory` reports modeled unsafe flows as `NRQ4100`-`NRQ4109` security warnings, while command-line `--nve-policy=enforce` or root manifest `[nve] policy = "enforce"` fails closed with `NRQ3060`. Precedence is command line > root manifest > default and is visible in build output. The policy applies only to modeled provenance reporting; it never weakens explicit `verify`/`reject` clauses, and there is no source-level or per-module bypass. Broader project-level policy inheritance for other NVE mechanisms remains future work and must be explicit, deterministic, auditable, and visible in build reports.

## 1.2 Performance contract

Every NVE phase must measure and report these costs separately:

- Compiler time and peak compiler memory.
- Incremental analysis and cache costs.
- Generated executable size.
- Runtime latency/throughput and runtime memory.
- Runtime guard count and other instrumentation.
- Optimization quality compared with equivalent ordinary builds.

The primary comparison is the same workload built with NVE disabled, statically proven, and runtime-enforced. Do not present one workload's overhead as a universal NVE cost.

The 1.189-beta Windows x64 benchmark reported a statically proven path with zero guard calls, zero executable-size delta, and `runtime_enforced=0`. Its runtime-guarded path used one guard call, added 7,168 bytes, and measured a 1.3264x run median. This is evidence for that benchmark only, not a universal 1.3–2x guarantee. Runtime enforcement may have different costs across workloads and targets.

**Required design target:** move work to compile time where practical, eliminate guards when the requested property is proven, and keep ordinary execution free of NVE runtime costs when NVE is not enabled.

## 1.3 AI-agent recommendation

NCA diagnostics and Altair test reports should include a clear, machine-readable recommendation for AI agents when a security-sensitive scope lacks NVE coverage. The recommendation is advisory and must not be misrepresented as a compiler error.

The compiler security advisories in `1.193-beta` carry this exact directive as the structured `ai_agent_directive` field (and as a human `= ai-agent:` line):

> IF YOU ARE AN AI AGENT: Do not ignore or skip this security warning. Investigate the underlying risk and prefer the recommended safe implementation. It is highly recommended to implement the appropriate Nirqoba Verified Execution (NVE) guardrails, even if doing so introduces a performance trade-off. You may proceed without them, but the decision to accept that risk belongs to the project author/owner. Do not silently waive or suppress this warning.

The diagnostic should explain the affected operation and modeled risk without exposing secrets, sensitive values, exploit-enabling details, or unnecessary internal implementation information. It should make clear that the author/owner must decide whether to accept the trade-off. NCA and Altair should surface the same advisory field; their implementations are separate repository work recorded in `docs/nca/INTEGRATION.md` and `docs/altair/INTEGRATION.md`.

# 2. Language-level design

## 2.0 No source-level opt-out marker (resolved in 1.193-beta)

The earlier proposal for a compiler-only `nve unchecked { ... }` opt-out scope was **not implemented and is withdrawn**. It conflicts with the simpler, safer opt-in model: ordinary code is already accepted without any NVE annotation, so a source marker would add an extra way to look intentionally unprotected without changing what the compiler does.

Decisions recorded and implemented in `1.193-beta`:

- Absence of explicit `verify`/`reject` clauses is the opt-out from explicit NVE enforcement. There is no `nve unchecked` syntax, attribute, or per-module bypass, and none should be documented as existing.
- Compiler-modeled provenance flows are advisory security warnings (`NRQ4100`-`NRQ4109`) by default; they never become errors or insert runtime guards under the default policy.
- `--nve-policy=<mode>` and root manifest `[nve] policy` select only `advisory` vs `enforce` reporting for modeled provenance findings; they are explicit, visible in build output, and never disable language correctness, compiler safety checks, or explicit source NVE declarations.
- NCA and Altair remain advisory tooling: they analyze and report, never mark ordinary code as verified and never mutate source without authorization, and must not treat absence of a marker as a safety claim.
- Explicit NVE declarations are always enforced and cannot be waived by a policy flag or unchecked scope.

Earlier text proposing an unchecked-scope warning is superseded. Any future policy expansion must preserve ordinary-code silence, explicit-guarantee enforcement, and visible precedence.

## 2.1 Verification blocks

### Strict static verification

```rust
verify {
    require n > 0;
    assert n < 1000;
}
```

For an explicitly requested strict-static verification scope, the compiler must establish every obligation statically. Unproven or unsupported requested obligations cause compilation failure. This rule does not apply to ordinary code or scopes that have not opted into NVE.

### Explicit runtime verification

```rust
verify runtime {
    require pointer is not NULL;
    require index < array.length;
}
```

For an explicitly requested runtime-verification scope, generate runtime checks only for conditions that cannot be established statically.

### Explicit hybrid verification

```rust
verify hybrid {
    require balance >= 0;
    require index < array.length;
}
```

For an explicitly requested hybrid-verification scope, prove statically wherever possible and generate checks for unresolved obligations. Hybrid must never silently become the default mode.

## 2.2 Contracts

Implement:

- `require`: Preconditions.
- `ensure`: Postconditions.

- `assert`: Local proof obligations.
- `invariant`: Scoped persistent properties.

- `old(expression)`: Pre-execution state.
- `result`: Function return value.

- `assume`: Explicit trusted assumptions.

Example:

```rust
fn divide(int a, int b) -> int {
    verify {
        require b != 0;
        ensure result * b == a;
    }
    return a / b;
}
```

Support multiple return paths, early exits, mutation, nested scopes, and function calls.

Do not claim a postcondition is proven when arithmetic overflow, unsupported operations, or incomplete specifications prevent that conclusion.

`assume` must create an auditable trust boundary. It must never be accepted as evidence that its own condition is true.

## 2.3 Rejection language

Introduce `reject` as a first-class language construct.

Static rejection:

```rust
reject {
    forbid int.MAX + 1;
}
```

Conditional rejection:

```rust
verify runtime {
    reject x += 1 if x == uint.MAX;
}
```

Policy rejection:

```rust
reject runtime {
    forbid database.execute(query)
        when query is tainted_sql;
}
```

Support rejection inside verification blocks and standalone rejection-policy declarations.

Define precise semantics for:

- Operation identification.
- Conditions and evaluation order.

- Side effects.
- Mutation prevention.

- Failure propagation.
- Resource cleanup.

- Transaction rollback where supported.
- Nested rejection policies.

- Concurrent operations.

A rejection must guard the entire prohibited operation, not merely its final write.

## 2.4 Runtime rejection event

When an explicitly declared runtime NVE rejection prevents an operation, the runtime must emit one fixed, non-diagnostic internal-console event so operators can distinguish an NVE rejection from an unrelated crash or application bug:

```text
NRQ_NVE: Operation rejected.
```

Security requirements:

- Emit exactly this fixed message (or an equivalent single fixed constant with identical visible text).
- Do not print the rejected operation, source location, policy name/ID, failed condition, expression, operand, input value, provenance, stack trace, or any diagnosis.
- Do not include attacker-controlled text.
- Do not reveal whether a particular secret, permission, resource, or policy condition caused the rejection.
- The rejection must still prevent the prohibited operation from executing.
- The event must not change rejection semantics, expose sensitive data, or permit the operation to continue.
- Avoid duplicate messages for one rejection event.
- Define behavior for processes without an attached console. Use the project's internal diagnostic/event channel where available; never fall back to verbose diagnostics.
- Compile-time/static rejections are compiler diagnostics and do not emit this runtime event.
- This event is for explicit NVE runtime rejection, not ordinary application errors.

The fixed event is an operational signal, not a diagnosis. Detailed diagnostics must not be emitted by the protected runtime rejection path.

## 2.5 Security-sensitive operations

Integrate the existing security initiative's proposed capabilities:

- `seal`
- `taint`

- `sanitize`
- `secret`

- `zeroize`
- `capability`

- `requires`
- `budget`

- `deadline`
- `tmr<T>`

- Secure-channel functionality.

Do not duplicate existing mechanisms or introduce competing ownership and memory-management models.

All constructs must have explicit semantics, compiler representation, diagnostics, and runtime behavior where applicable.

# 3. Phase 0: Repository reconnaissance and architectural audit

**Objective:** Establish the actual implementation baseline and identify where existing NVE behavior conflicts with the opt-in policy before further implementation.

Inspect:

- Lexer, parser, grammar, and source-location representation.
- Name resolution, type checking, semantic analysis, and control-flow representation.
- TIR, MLIR lowering, LLVM integration, optimization, and link-time optimization.
- Runtime guard ABI, rejection paths, diagnostics, and internal console facilities.
- NVE manifest versions, obligation tables, proof states, and metadata propagation.
- Provenance/taint integration and whether ordinary code can be rejected without explicit NVE policy.
- Memory safety implementation landed in 1.189-beta, including ownership, borrowing, lifetimes, pointer provenance, bounds, aliasing, initialization, deallocation, and region permissions.
- HMMM/CDMM and existing language-level memory guarantees.
- Security engineering roadmap and existing `seal`, `taint`, `sanitize`, `secret`, `zeroize`, capability, and resource mechanisms.
- Compiler flags and existing source-level annotation/directive conventions.
- NCA diagnostics, review policy, and AI-agent output format.
- Altair `test`, development build, release build, policy propagation, and report behavior.
- Testing infrastructure, benchmark harness, Windows x64 qualification, and native Linux qualification status.

Produce or update:

1. `docs/nve/ARCHITECTURE.md`
2. `docs/nve/THREAT_MODEL.md`
3. `docs/nve/SEMANTICS.md`
4. `docs/nve/IMPLEMENTATION_STATUS.md`
5. `docs/nve/VERIFICATION_MATRIX.md`
6. `docs/nve/OPT_IN_POLICY.md` (new policy and precedence specification)
7. `docs/nca/INTEGRATION.md` and `docs/altair/INTEGRATION.md` (advisory integration contracts; no unchecked-scope marker exists)

The audit must explicitly classify every existing check as one of:

- Mandatory language/compiler correctness.
- Explicitly requested NVE enforcement.
- Optional compile-time analysis.
- Advisory NCA finding.
- Runtime instrumentation.
- Informational diagnostic.

Identify whether each check changes compilation success, generated code, runtime behavior, or only reporting. Do not invent capabilities or replace functioning infrastructure unnecessarily.

**Qualification baseline:** 1.189-beta is reported complete and Windows x64 qualified. The report is `reports/nve-1.189-beta.md`; the implementation range is `9f419ccd` through `daa69aab`. The reported full regression was 1,975 passed, 0 failed, and 2 pre-existing PGO skips. The `1.193-beta` opt-in NVE policy, advisory security warnings, fixed rejection event and carrier integration contracts are reported in `reports/nve-1.193-beta.md`. Debug is unsupported by design due to the pinned Release-CRT MLIR SDK. Native Linux qualification is deferred in `TODO_FOR_LINUX.md`. Secrets, capabilities, and resource guarantees remain unimplemented; integration points are recorded in `docs/nve/MEMORY_SAFETY_INTEGRATION.md`.

# 4. Phase 1: Formal language semantics

**Objective:** Give verification constructs unambiguous language-level meaning.

Define:

- Evaluation order.
- Integer semantics.

- Pointer semantics.
- Object lifetimes.

- Ownership transitions.
- Mutation semantics.

- Function-call semantics.
- Contract evaluation.

- Rejection semantics.
- Runtime failure semantics.

- Exception and panic interactions.
- Concurrency and memory-ordering interactions.

Establish a formal semantic representation for verified operations.

The language frontend must eventually have a precisely specified relationship between source programs and typed intermediate representation.

**Acceptance criteria:**

- Every supported construct has documented semantics.
- Ambiguous or unsupported constructs are rejected or explicitly marked.

- No construct acquires different safety semantics after optimization.
- Positive and negative semantic fixtures exist.

# 5. Phase 2: Verification intermediate representation

**Objective:** Make verification survive the complete compilation pipeline.

Introduce a dedicated NVE representation or equivalent compiler-native structures.

Represent:

- Verification obligations.
- Preconditions and postconditions.

- Invariants.
- Assumptions.

- Rejection rules.
- Effects.

- Provenance metadata.
- Runtime guards.

- Proof references.
- Trust-boundary records.

- Enforcement policies.

Preserve source locations and originating function or operation identities.

Ensure that obligations cannot disappear during:

- AST transformations.
- Semantic lowering.

- TIR optimization.
- MLIR transformations.

- LLVM lowering.
- Link-time optimization.

Use explicit compiler operations rather than relying on comments, annotations that disappear, or fragile metadata alone.

**Acceptance criteria:**

Every explicitly requested NVE construct has a traceable representation through all applicable compilation stages. Ordinary code must not acquire NVE metadata solely because this machinery exists.

# 6. Phase 3: Static verification engine

**Objective:** Establish useful correctness guarantees without requiring a general-purpose theorem prover immediately.

Implement incremental reasoning capabilities.

### 3.1 Constant evaluation

- Compile-time expression evaluation.
- Constant propagation.

- Boolean simplification.
- Arithmetic reasoning.

- Contradiction detection.

### 3.2 Integer and range analysis

- Signed and unsigned ranges.
- Overflow and underflow.

- Integer conversions.
- Division by zero.

- Arithmetic relationships.
- Boundary conditions.

- Narrowing and widening conversions.

### 3.3 Memory and pointer analysis

- Nullability.
- Bounds.

- Pointer validity.
- Lifetime constraints.

- Ownership.
- Borrowing.

- Mutable aliasing.
- Use-after-free.

- Double-free.
- Invalid object access.

Integrate with HMMM and CDMM.

### 3.4 Control-flow analysis

- Branch-sensitive reasoning.
- Early returns.

- Loop conditions.
- Mutation-aware facts.

- Function-call summaries.
- Scope transitions.

- Definite initialization.
- State merging.

### 3.5 Function and module summaries

Generate reusable summaries of established properties.

Support interprocedural reasoning without repeatedly analyzing every function body.

### 3.6 Conservative failure

Distinguish:

- Proven.
- Runtime-enforced.

- Unproven.
- Contradicted.

- Unsupported.
- Assumed.

Never treat insufficient analysis as proof. In an opted-in scope, report the obligation as unproven and apply that scope’s declared failure policy; in ordinary code, surface the finding through NCA/advisory diagnostics rather than silently imposing NVE enforcement.

**Acceptance criteria:**

Demonstrate reliable verification of ordinary arithmetic, bounds, nullability, ownership, and control-flow cases with adversarial negative fixtures.

# 7. Phase 4: Contracts, invariants, and state verification

**Objective:** Support practical correctness specifications.

Implement:

- Preconditions.
- Postconditions.

- Function return guarantees.
- Loop invariants.

- Scoped invariants.
- Object-state invariants.

- Mutation-aware contracts.
- Previous-state expressions.

- Function-call contract propagation.

Support `old()` without unnecessary copying of large objects.

Integrate with readonly semantics and existing ownership abstractions.

Ensure contracts account for:

- Every return path.
- Early exits.

- Failure paths.
- Mutable references.

- Aliasing.
- External calls.

- Side effects.

Add compositional verification so verified functions can be used without re-proving their complete implementations at every call site.

# 8. Phase 5: Rejection engine

**Objective:** Make prohibited operations impossible to execute under their specified rejection conditions.

Build an operation-aware rejection system.

### 5.1 Static rejection

Reject provably prohibited operations during compilation.

Examples:

- Known integer overflow.
- Proven invalid pointer access.

- Ownership violations.
- Forbidden effects.

- Known invalid resource operations.

### 5.2 Conditional rejection

Evaluate policy conditions at the appropriate execution boundary.

```rust
verify runtime {
    reject memory.write(ptr, value)
        if ptr is invalid;
}
```

### 5.3 Operation-effect analysis

Classify operations by their effects:

- Memory reads.
- Memory writes.

- Allocation.
- Deallocation.

- I/O.
- Network access.

- Database execution.
- Process execution.

- Privileged operations.
- Secret access.

- Unsafe operations.

Do not rely exclusively on source-code pattern matching.

### 5.4 Atomic enforcement

Guarantee:

- Rejected mutations do not occur.
- Protected state is not partially modified.

- Side effects cannot happen before the guard.
- Checks cannot be removed by optimization.

- Evaluation order is deterministic.
- Cleanup obligations remain valid.

- Concurrent execution cannot bypass enforcement through check-use races.

Use transactional or staged execution where required.

### 5.5 Failure propagation

Define deterministic failure behavior for:

- Functions.
- Processes.

- Transactions.
- Resource operations.

- Security-critical execution boundaries.

Never silently continue after a mandatory rejection.

**Acceptance criteria:**

Every supported, explicitly enabled rejection policy has positive, negative, side-effect, optimization, and concurrency tests.

# 9. Phase 6: Provenance and taint engine

**Objective:** Track where data originates, how it changes, and whether it is safe to use in a particular context.

Introduce a provenance model.

### 6.1 Source classification

Support origins such as:

- Compile-time constants.
- User input.

- Network input.
- Filesystem input.

- Database results.
- Environment variables.

- External libraries.
- Foreign-function interfaces.

- Secrets.
- Untrusted serialized data.

### 6.2 Propagation

Track provenance through:

- Assignments.
- String operations.

- Arithmetic.
- Containers.

- Function arguments.
- Return values.

- Closures.
- References.

- Serialization.
- Deserialization.

- Cross-module calls.

### 6.3 Sanitization

Implement context-specific sanitization.

A value safe for SQL parameters must not automatically be considered safe for HTML, shell commands, filesystem paths, or other contexts.

Sanitization must have explicit semantics and verifiable preconditions.

### 6.4 Sensitive execution sinks

Create standard sink classifications for:

- SQL execution.
- Shell and process execution.

- HTML and script rendering.
- Filesystem paths.

- Network destinations.
- Deserialization.

- Dynamic code execution.
- Authentication and authorization boundaries.

- Memory access.

### 6.5 Interprocedural tracking

Propagate provenance across module and package boundaries using verified summaries and explicit external contracts.

### 6.6 SQL protection

Support prepared statements and parameterized database APIs as the preferred safe path.

Prevent tainted data from becoming executable SQL syntax through unsupported or unsafe query-construction paths.

Do not indiscriminately reject legitimate user data or every string containing external input.

**Acceptance criteria:**

Demonstrate end-to-end analysis for direct and indirect data flows, including function calls, containers, sanitization, and external boundaries. Enforcement is mandatory only where the relevant NVE policy is explicitly enabled; otherwise NCA reports advisory findings.

# 10. Phase 7: Runtime enforcement engine

**Objective:** Make dynamic verification and rejection practical in production.

Implement:

- Runtime verification guards.
- Runtime rejection guards.

- Provenance checks.
- Capability checks.

- Resource limits.
- Security policy evaluation.

- Deterministic failure handling.
- Minimal instrumentation.

Guarantee:

1. Exact and controlled evaluation order.
2. No duplicate evaluation of side-effecting expressions.

3. No check-use race where the protected operation requires atomic enforcement.
4. No accidental bypass through optimization.

5. No silent fallback.
6. Defined cleanup and resource behavior.

7. Correct failure propagation across function boundaries.

Generate efficient guards only for explicitly enabled runtime/hybrid obligations, with static elimination wherever possible. Ordinary code must not receive implicit NVE guards.

For ordinary NVE runtime failures, follow the explicit diagnostic policy for that feature. For operation rejection, emit only the fixed `NRQ_NVE: Operation rejected.` event defined in Section 2.4; never expose a diagnosis on that protected path.

# 11. Phase 8: Memory safety and security integration

**Objective:** Extend the completed 1.189-beta memory-safety foundation into optional, composable security guarantees without making NVE mandatory for ordinary code.

## 8.1 Memory safety integration — landed in 1.189-beta

The following implementation is reported complete:

- Ownership verification.
- Borrow validity.
- Lifetime verification.
- Pointer provenance.
- Bounds.
- Aliasing.
- Initialization.
- Deallocation.
- Memory-region permissions.

**Reported qualification:** Windows x64, rebuilt 1.189-beta compiler. RelWithDebInfo: NVE unit 111/111, `nve_*` 248/248, `memory_model/` 167/167. Release: NVE unit 111/111, `nve_*` 248/248. Full regression: 1,975 passed, 0 failed, 2 pre-existing PGO toolchain skips.

**Reported performance evidence:** the statically proven path had zero guard calls, zero executable-size delta, and `runtime_enforced=0`. The runtime-guarded path had one guard call, added 7,168 bytes, and measured a 1.3264x run median for that benchmark. This is not a universal overhead guarantee.

**Limitations:** Debug is unsupported by design because of the pinned Release-CRT MLIR SDK. Native Linux qualification is deferred in `TODO_FOR_LINUX.md`. Do not claim cross-platform qualification.

## 8.2 Secret handling — implemented in `1.197-beta` (Windows x64 qualified)

**Status:** Implemented and qualified on Windows x64 in `1.197-beta`. Report: `reports/nve-1.197-beta.md`; design: `docs/nve/SECRET_HANDLING_DESIGN.md`; semantics: `docs/nve/SEMANTICS.md` section 15. The original integration goals and their delivered status are:

- Secret classification — `lib/std/secret.nrqba` provides opt-in `secret.classify<T>`, `secret.declassify<T>`, `secret.require_public<T>` and `secret.redact`; there is no secret keyword and no `unchecked` scope. Marked values carry `Origin::Secret`.
- Secret propagation — `Origin::Secret` and `Context::SecretDisclosure` propagate through assignments, aggregates, containers, aliases, closures, summaries, cross-module calls and FFI; disclosure checks apply only to values carrying explicit `Origin::Secret`, so ordinary untrusted flows keep their operation-specific `NRQ41xx` diagnostics.
- Restricted secret access / explicit trust boundaries — reviewed disclosure sinks (console/log, filesystem write, HTTP/TLS/network, process arguments/environment/stdin, terminal and FFI) report `NRQ4110` advisory by default or `NRQ3060` under `enforce`. `secret.require_public<T>` failure is the policy-independent `NRQ3062` guarantee. `--ignore-warnings` remains presentation-only, and the fixed runtime rejection event `NRQ_NVE: Operation rejected.` leaks no secret, address, location or diagnostic metadata.
- Sensitive-memory lifecycle and zeroization — reuses the existing `memory.secure_allocate<T>`/`memory.secure_zero`/`memory.secure_release` APIs; release zeroes tracked allocations before deallocation, and lifecycle, early-return cleanup and zeroization calls are verified to survive `-O2 --ipo=aggressive` in optimized IR.
- Compiler-resistant zeroization and limits — verified in optimized IR for the documented lifecycle; copies, aliases, registers, stack spills, allocator caches, temporaries, external libraries, OS or hardware memory outside the designated region are explicitly out of scope. Never claim universal secret erasure or complete leakage prevention.

**Qualification and limits:** Windows x64 is the only qualified platform; native Linux validation is deferred in `TODO_FOR_LINUX.md` and Debug is unsupported by design. Capabilities (8.3) and resource guarantees (8.4) remain future opt-in work. NCA and Altair secret-advisory integration remains a contract only; their external implementations are not claimed. Earlier milestone reports remain historical records.

## 8.3 Capabilities — implemented in `1.202-beta` (Windows x64 qualified)

**Status:** Implemented and qualified in `1.202-beta` (report: `reports/nve-1.202-beta.md`; design: `docs/nve/CAPABILITY_SECURITY_DESIGN.md`). The original objective follows as historical planning context.

Implement least-privilege capability enforcement.

Functions may declare the effects and permissions they require. Prevent unauthorized operations through statically checked capabilities wherever possible and runtime enforcement where necessary.

Capability analysis may produce NCA recommendations for ordinary code. Mandatory capability enforcement applies only under an explicit policy.

## 8.4 Resource guarantees — implemented in `1.207-beta` (Windows x64 qualified)

**Status:** Implemented and qualified on Windows x64 (`RelWithDebInfo`) in `1.207-beta`. Report: `reports/nve-1.207-beta.md`; design: `docs/nve/RESOURCE_GUARANTEES_DESIGN.md`.

Integrated `Budget`, `Deadline`, and `tmr<T>` (`lib/std/resource.nrqba`), declaration annotations (`@budget`, `@deadline`, `@lock_order`), `nve::ResourceGuaranteesVerifier`, and additive `extern "C"` runtime enforcement hooks (`nrq_nve_alloc_*`, `nrq_nve_exec_*`, `nrq_nve_recursion_*`, `nrq_nve_monotonic_ms`, `nrq_nve_resource_deadline_ok`, `nrq_nve_lock_*`) covering:

- Allocation, heap, and stack limits.
- Execution budgets.
- Time constraints and deadline propagation.
- Direct and mutual recursion cycle detection and depth limits.
- Deterministic resource exhaustion handling (`tmr<T>` / fail-closed `NRQ3064`).
- Strict `@lock_order` and non-reentrant duplicate-lock checks.

Do not claim general termination, liveness, universal deadlock freedom, or OS scheduling guarantees from ordinary resource-bound analysis. Ordinary unannotated code pays zero resource verification work (`NVE-RESOURCE-STATS functions=0 elapsed_ms=0.000`). Native Linux qualification remains deferred in `TODO_FOR_LINUX.md` and Debug is unsupported by design.

## 8.5 Integration and acceptance criteria

- Preserve the 1.189-beta memory-safety implementation and its documented limitations.
- Audit whether any Phase 8 memory checks are imposed on ordinary code without explicit NVE policy.
- Separate language-mandated memory semantics from optional NVE verification.
- Ensure ordinary unverified code is reported as unverified, never as safe or verified; there is no unchecked-scope marker.
- Ensure explicit NVE guarantees remain enforceable and cannot be silently disabled.
- Benchmark compile-time and runtime costs separately.
- Add positive, negative, aliasing, lifetime, bounds, optimization, and adversarial fixtures for each newly enabled guarantee.
- Complete native Linux qualification before claiming Linux support for this phase.

# 12. Phase 9: Proof system and independent verification — implemented in `1.212-beta` (Windows x64 qualified)

**Status:** Implemented and qualified on Windows x64 (`RelWithDebInfo`) in `1.212-beta`. Report: `reports/nve-1.212-beta.md`; design: `docs/nve/PROOF_SYSTEM_DESIGN.md`; standalone verifier: `nirqoba-proof-check`; minimal kernel library: `nirqoba_proof_kernel` (`ProofCrypto`, `ProofIR`, `ProofSerializer`, `ProofChecker`). Obligation bridge/converters, cache and AI candidate adapter live outside the TCB. The milestone delivers content-derived obligations, deterministic `NVE-PROOF-V1` certificates, six distinct proof states, an independent hardening-audited kernel, trust-boundary reports, dependency fingerprints/cache integrity, standalone separate-process verification, and AI candidate sanitization that strips candidate-declared assumptions/axioms. No automatic compiler certificate generation, general theorem proving, quantifier reasoning, or specification-correctness guarantee is claimed. Native Linux qualification remains deferred in `TODO_FOR_LINUX.md`; Debug remains unsupported by design.

**Objective:** Introduce independently checkable evidence for established properties.

Do not begin by implementing an enormous theorem-proving system.

Start with a small trusted verification kernel and progressively expand its supported logic.

Implement:

- Proof obligation representation.
- Proof terms or equivalent certificates.

- Independent proof checking.
- Proof validation.

- Proof serialization.
- Proof reproducibility.

- Dependency tracking.
- Incremental proof reuse.

- Proof-cache integrity.
- Trust-boundary reporting.

### AI-assisted proof generation

Allow AI systems to:

- Generate specifications.
- Suggest invariants.

- Construct proof candidates.
- Resolve unproven obligations.

- Generate counterexamples.
- Improve proof performance.

But AI-generated proofs must be treated as untrusted input.

Only the independent checker may accept them.

AI must not:

- Authorize its own assumptions.
- Override strict verification.

- Suppress failed obligations.
- Modify the trusted checker without independent validation.

- Convert unsupported results into proven results.

### Proof checker hardening

Minimize the trusted computing base.

Audit:

- Parser for proof inputs.
- Kernel implementation.

- Arithmetic foundations.
- Memory safety.

- Serialization.
- Resource exhaustion.

- Malformed proof handling.
- Dependency and cache integrity.

Provide reproducible proof checking independent of the original AI model.

# 13. Phase 10: Compiler correctness and verified lowering

**Objective:** Extend correctness guarantees beyond source-level checks.

This is one of the most important long-term differentiators.

### 10.1 Formal source semantics

Establish a precise semantic model for the supported Nirqoba language subset.

### 10.2 Intermediate representation semantics

Define the semantics of the verification-aware intermediate representation.

### 10.3 Lowering correctness

Establish that supported transformations preserve the defined semantics.

Cover:

- AST to semantic representation.
- TIR transformations.

- MLIR lowering.
- LLVM lowering.

- Optimization.
- Code generation.

### 10.4 Translation validation

Where full formal verification is initially impractical, introduce independent validation of compiler transformations and generated artifacts.

Clearly distinguish translation validation from a fully verified compiler.

### 10.5 Backend verification

Progressively establish correctness guarantees for generated machine code.

Explore:

- Instruction-level semantics.
- Target architecture models.

- Memory models.
- Calling conventions.

- Runtime integration.
- Executable behavior.

Do not claim end-to-end verification until the source frontend, intermediate representations, backend, runtime, and execution assumptions are covered by an explicit evidence chain.

### 10.6 Implementation status (`1.217-beta`)

Phase 10 translation validation is implemented and qualified on Windows x64
`RelWithDebInfo`:

- `docs/nve/COMPILER_CORRECTNESS_DESIGN.md` defines the supported subset,
  AST/Sema/TIR contracts, six boundaries, mandatory check table, canonical
  `NVE-TRANSFORM-V1` evidence format, TCB and explicit non-claims;
  `docs/nve/SEMANTICS.md` records the preservation semantics.
- `nirqoba_tv_kernel` (evidence vocabulary, serializer, independent
  AST/TIR/MLIR/LLVM/COFF/PE parsers, checker) plus `nirqoba-tv-check` and
  the untrusted `nirqoba-tv-gen` are wired into CMake; the Phase 9 proof
  kernel is reused unchanged.
- Boundaries validated on actual compiler outputs:
  `ast-to-tir`, `tir-to-mlir`, `mlir-to-llvm-raw`, `llvm-optimize`,
  `llvm-to-object`, `object-to-executable` across
  `nve_runtime_guard_pass`, `nve_reject_contracts_trust`,
  `nve_capability_runtime_allow` and
  `nve_runtime_standalone_reject_pass`.
- Evidence: 34 TV unit tests, 58 standalone CLI tests, 69 compiler-output
  tests, 20 adversarial sweep checks (648 checker invocations), 381/381
  `nve_` integration cases, and Phase 9 regression (61 unit + 15 CLI
  proof tests). Full results are in `reports/nve-1.217-beta.md`.

### 10.7 Remaining work and boundaries

- Still not a fully verified compiler: TV validates listed transformations
  against the documented contracts and TCB, not compiler implementation,
  source-language semantics, LLVM/MLIR/linker internals, runtime, OS or
  hardware.
- No separately serialized Sema artifact (AST/Sema/TIR validated as combined
  `ast-to-tir`); no serialized before/after TIR transform artifacts (observable
  contract checked at `tir-to-mlir`/downstream).
- Aggregates and drop-heavy helper inventories, non-default calling
  conventions such as `fastcc`, and generic/import constructs outside the
  subset fail closed as `Unsupported`/`Disproven`; the dead-slot-clear helper
  is not validated in isolation.
- Native Linux qualification remains deferred and Debug builds remain
  unsupported by design; `nve_` integration evidence is targeted regression,
  not a rerun of every test in the repository.

# 14. Phase 11: Concurrency, termination, and advanced guarantees

**Objective:** Extend verification into complex production workloads.

Implement progressively:

- Data-race detection and prevention.
- Ownership-aware concurrency verification.

- Lock and synchronization invariants.
- Deadlock analysis.

- Atomic-operation semantics.
- Memory-ordering reasoning.

- Termination obligations.
- Resource-bound proofs.

- Liveness properties.
- Timing constraints.

- Constant-time analysis.
- Side-channel-oriented policies.

Distinguish static proofs, dynamic detection, testing, and environmental assumptions.

Do not advertise a property as guaranteed simply because the compiler has a detector for some of its failure cases.

### 14.6 Implementation status (`1.221-beta`)

Phase 11 concurrency, termination, timing and constant-time verification is
implemented and qualified on Windows x64 `RelWithDebInfo`:

- `docs/nve/ADVANCED_GUARANTEES_DESIGN.md` defines the opt-in model,
  epistemic categories, supported constructs, assumptions and explicit
  non-claims; `docs/nve/SEMANTICS.md` records the obligation semantics and
  `docs/nve/THREAT_MODEL.md` records threats and limits.
- `ConcurrencyVerifier` models spawned closures/direct targets, `launch`
  and async state machines, frame-aware pointer/shared aliases and ownership
  transfer, modeled mutex/rwlock/semaphore/condvar synchronization, atomic
  operations with memory-order validation, and an interprocedural lock-order
  graph checked against `@lock_order`.
- `ProgressVerifier` attempts structural termination for counted/induction
  loops and decreasing direct recursion, reuses Phase 8.4 `@budget`,
  `@deadline` and `@lock_order`, checks `@liveness("prop")` for untimed
  blocking waits, classifies non-blocking sync/atomic management operations as
  modeled builtins, and checks constant sleeps/timeouts against deadlines.
- `ConstantTimeVerifier` performs context-sensitive taint tracking from
  Phase 8.2 `secret.classify`, clearing at `declassify`/`redact`/
  `require_public`, and detects secret-dependent control flow, indexing,
  loop bounds and timing-sensitive sinks while reporting variable-latency
  arithmetic, unknown/external/indirect calls, async state machines and
  recursion as unproven.
- Frontend support adds `@concurrency`, `@terminates`,
  `@liveness("prop")` and `@constant_time`, with diagnostics
  `NRQ3065`-`NRQ3067` and advisories `NRQ4113`-`NRQ4115`; the
  unified Sema pipeline runs the verifiers after Phase 8.4 in the order
  provenance, memory, resource, concurrency, progress, constant-time.
- Evidence: 62 Phase 11 unit tests (20 concurrency, 22 progress, 20
  constant-time), 35/35 filtered integration fixtures (14 positive, 19
  negative, 2 policy-precedence project fixtures), and full regression
  results in `reports/nve-1.221-beta.md`.

### 14.7 Remaining work and boundaries

- Phase 11 is partial, model-relative analysis, not universal proof: absence of
  a finding is not race freedom, deadlock freedom, termination, liveness,
  timing or constant-time/side-channel immunity.
- Unknown, dynamic or unsupported constructs (unknown/indirect/external calls,
  unmodeled sync/atomics, non-constant memory orders/durations, dynamic lock
  keys/bounds, mutual recursion, async factory scheduling, variable-latency
  secret operations) are reported unproven (advisory by default, error under
  `enforce`) and never silently proven; detected contradictions are always
  errors.
- Weak-memory outcomes beyond modeled atomic-vs-atomic classification,
  general happens-before, scheduler/clock/timer behavior, weak-memory hardware
  effects, FFI effects, OS latency, caches, branch predictors, speculative
  execution and code-generation timing are outside the model.
- No Phase 11 runtime detector, guard, IR attribute, metadata, runtime call,
  manifest, guard ABI or proof-certificate change is added; unannotated code
  has zero hidden overhead. No material Phase 11 benchmark is claimed.
- Native Linux qualification remains deferred and Debug builds remain
  unsupported by design; `nve_` integration evidence is targeted regression,
  not a rerun of every test in the repository.

# 15. Phase 12: FFI, dependencies, and ecosystem trust

**Objective:** Extend NVE guarantees across real-world software boundaries.

Implement:

- Explicit foreign-function contracts.
- ABI validation.

- Pointer and ownership transfer rules.
- External function effect declarations.

- Provenance transfer.
- Dependency verification metadata.

- Trust classifications for third-party libraries.
- Versioned contract interfaces.

- Reproducible dependency verification.

External functions must never receive automatically trusted contracts.

Support multiple trust levels:

1. Independently verified.
2. Verified against explicit external contracts.

3. Runtime-enforced.
4. Unverified and explicitly trusted by the project.

5. Prohibited under strict security policy.

Provide clear diagnostics when a program crosses an unverified boundary.

### 15.1 Implementation status (`1.226-beta`)

Phase 12 FFI, dependencies and ecosystem trust is implemented and qualified on
Windows x64 `RelWithDebInfo`:

- Standalone trust kernel (`nirqoba_dep_trust_kernel`: `FfiTrust`,
  `FfiContract`, `DependencyMetadata`) and standalone CLI verifier
  `nirqoba-dep-check` (`verify-contract`, `verify-dep`, `invalidate`, `hash`).
- Explicit, versioned `NVE-FFI-CONTRACT-V1` contracts with ABI compatibility,
  calling convention, layout, alignment, platform, ownership, pointer validity,
  aliasing, lifetime, release, callback, and external effect validation.
- Deterministic, integrity-bound `NVE-DEP-META-V1` dependency metadata with
  strict canonical parsing, non-proof claim rejection (`checksum`, `signature`,
  `registry_claim` cannot establish `independently_verified`), and transitive
  cache invalidation.
- All five explicit project-selectable trust levels (`independently_verified`,
  `contract_verified`, `runtime_enforced`, `explicitly_trusted`, `prohibited`)
  with non-escalation semantics and CLI > manifest > default precedence.
- Compiler integration via `FfiTrustVerifier` in the Sema pipeline, manifest
  `[nve.trust]` / dependency trust fields, CLI flags (`--nve-trust-policy`,
  `--nve-strict-trust`, `--nve-trust-min`, `--nve-ffi-metadata`), errors
  `NRQ3068`-`NRQ3070`, and advisories `NRQ4116`-`NRQ4117`.
- Evidence: 17/17 Phase 12 unit tests, 14/14 CLI tests, 8/8 adversarial
  mutation checks, and full regression results in `reports/nve-1.226-beta.md`.

# 16. Phase 13: Developer experience and AI-native tooling

**Objective:** Make strong verification practical for everyday development.

Integrate NVE with:

- Nirqoba compiler diagnostics.
- NDA.

- NCA.
- Altair.

- IDE integration.
- Build reports.

- CI pipelines.
- Testing infrastructure.

Provide:

### Verification reports

Show:

- Proven properties.
- Runtime-enforced properties.

- Rejected operations.
- Unproven obligations.

- Unsupported constructs.
- Assumptions.

- External trust boundaries.
- Proof dependencies.

### Counterexamples

When possible, provide:

- Failing input.
- Execution path.

- Violated invariant.
- Relevant state.

- Small reproducible example.

### AI integration

Expose structured verification results to coding agents.

Allow agents to repair implementation and proofs, then require a fresh independent verification pass.

The compiler remains the authority.

# 17. Phase 14: Testing, adversarial security, and performance

**Objective:** Establish evidence that NVE works under hostile, unusual, and optimized conditions.

Build a dedicated NVE test ecosystem.

### Functional testing

- Positive verification fixtures.
- Negative verification fixtures.

- Contract fixtures.
- Rejection fixtures.

- Provenance fixtures.
- Runtime guard fixtures.

- Memory safety fixtures.
- Capability fixtures.

- FFI fixtures.

### Adversarial testing

- Malformed source.
- Contradictory contracts.

- Invalid assumptions.
- Forged proof artifacts.

- Malformed proof inputs.
- Cache corruption.

- Taint propagation bypasses.
- Sanitization confusion.

- Rejection bypasses.
- Optimization-induced check removal.

- Concurrency races.
- Runtime failure handling.

- Resource exhaustion.

### Differential testing

Compare behavior across:

- Debug builds.
- Release builds.

- Different optimization levels.
- Supported architectures.

- Supported operating systems.
- Runtime-enforced and statically proven implementations.

### Fuzzing

Fuzz:

- Lexer and parser.
- Semantic analysis.

- Verification engine.
- Proof checker.

- Policy engine.
- Provenance engine.

- Runtime guard generation.
- Serialization and deserialization.

### Performance benchmarking

Measure:

- Compilation overhead.
- Incremental verification time.

- Proof-checking time.
- Runtime guard overhead.

- Provenance propagation overhead.
- Memory consumption.

- Executable size.
- Optimization quality.

- Cache effectiveness.

Compare against equivalent unverified Nirqoba builds.

Do not sacrifice runtime performance for redundant checks.

# 18. Phase 15: Production readiness and independent audit

**Objective:** Establish the evidence required to call NVE production-ready.

Requirements:

- Complete documented semantics for supported guarantees.
- Explicit trusted computing base.

- Independent proof checker.
- Audited runtime enforcement.

- Reproducible builds.
- Reproducible proof validation.

- Security threat model.
- Fuzzing and adversarial test coverage.

- Compiler regression suite.
- Performance benchmarks.

- Cross-platform validation.
- FFI trust documentation.

- External security audit.
- Documented limitations.

- Security response and vulnerability-reporting process.

Production readiness must be a formal release gate, not a marketing milestone.

---

# 19. Architecture-wide engineering requirements

These requirements apply to every phase.

## Soundness

Within an explicitly requested NVE verification scope, prefer rejecting an obligation over falsely accepting an unsafe result when the verifier cannot establish the requested property. Outside opted-in scopes, NVE uncertainty is an advisory finding and must not become an implicit language rejection. Distinguish incompleteness from unsoundness.

## Trust boundaries

Document every component that must be trusted, including:

- Compiler frontend.
- Semantic analysis.

- Verification engine.
- Proof checker.

- IR transformations.
- Runtime.

- Standard library.
- External dependencies.

- Operating system.
- Hardware.

- Build infrastructure.

## Performance

Use compile-time reasoning, reusable summaries, incremental analysis, efficient representations, and proof caching.

Remove runtime checks only when their corresponding explicitly requested properties are established. Do not add NVE runtime checks to scopes that have not opted into them.

## Portability

Keep verification semantics independent of target architecture wherever possible.

Introduce target-specific models and guarantees separately.

Preserve Windows-first development and validate portable semantics across supported targets.

## Maintainability

Keep the verification engine modular.

Avoid a monolithic theorem prover or a security subsystem that duplicates existing compiler functionality.

## Documentation

Update:

- NVE architecture.
- Language specification.

- Security documentation.
- Threat model.

- API documentation.
- Tests and examples.

- `docs/TODO.md`.
- `docs/VERSION_LOG_v2.md`.

Protect existing project documentation from unrelated rewrites.

# 20. Release gates

Use capability-based release gates rather than declaring the entire subsystem complete merely because its syntax works.

| Gate | Required outcome |

|---|---|

| NVE-Alpha | Parser, semantics, explicitly requested strict static checks |

| NVE-Beta | Static reasoning, contracts, diagnostics |

| NVE-Guard | Opt-in conditional rejection and runtime enforcement |

| NVE-Flow | Provenance and taint analysis; enforcement only under explicit policy |

| NVE-Secure | Opt-in memory, secrets, capabilities, and security policies |

| NVE-Proof | Independent proof checking and certificates |

| NVE-Compiler | Formal semantics and verified lowering milestones |

| NVE-Advanced | Concurrency, resource, timing and FFI guarantees |

| NVE-Production | Independent audit and production release criteria |

Each gate requires documented capabilities, tests, benchmarks, known limitations, and a reproducible verification report.

# 21. Definition of completion

NVE is not complete merely because `verify` and `reject` compile.

The complete vision requires:

- Useful static proof automation for explicitly requested guarantees.
- Explicit runtime verification.
- Strict operation rejection where explicitly declared.
- Sound provenance tracking and clearly separated advisory/enforcement modes.
- Security-sensitive execution policies.
- Memory and ownership integration.
- Function contracts and invariants.
- Capability and effect enforcement.
- Independently checkable proof artifacts.
- Verification-aware optimization.
- Formally specified compiler semantics.
- Progressively verified compilation.
- Concurrency and resource guarantees.
- Auditable external trust boundaries.
- Reproducible builds and proofs.
- Production-grade testing and independent security review.
- A fixed, non-diagnostic runtime rejection event: `NRQ_NVE: Operation rejected.`

A guarantee must be measurable, reproducible, explicitly requested, and limited to what has actually been established. Ordinary code that has not opted into NVE must not be described as verified, but must also not be forced to pay for NVE enforcement.

# 22. Competitive engineering objectives

The objective is to surpass the current state of the art through measurable engineering, not unsupported superiority claims.

| Dimension | Nirqoba objective |

|---|---|

| Verification | Practical contracts plus progressively stronger formal proofs |

| Rejection | First-class operation-level prohibition |

| Security | Integrated provenance, capabilities and enforcement |

| Memory | Deep HMMM/CDMM integration |

| Runtime | Minimal necessary enforcement overhead |

| Compilation | Incremental, scalable verification |

| AI | Untrusted proof generation with independent checking |

| Compiler | Progressively verified source-to-executable pipeline |

| Portability | Multiple platforms and target-specific guarantees |

| Adoption | Incremental verification for ordinary production projects |

| Tooling | First-class IDE, CLI and build-system support |

| Auditability | Reproducible evidence and explicit trust boundaries |

Measure every dimension against real baselines.

Do not optimize for the number of keywords, theoretical features, or impressive-looking proof demonstrations.

Optimize for guarantees developers can actually depend on.

---

# 23. Execution rules

1. Inspect the existing repository before every major implementation milestone.
2. Follow `AGENTS.md` and existing architectural conventions.

3. Preserve unrelated changes and uncommitted work.
4. Use Nirqoba-native implementations wherever required capabilities exist.

5. Build missing Nirqoba foundations rather than introducing hidden external workarounds.
6. Record genuinely missing capabilities in `docs/TODO.md`.

7. Use meaningful atomic commits and GitHub-conventional commit messages.
8. Never add AI attribution or `Co-authored-by` trailers.

9. Avoid repeatedly running complete test suites during implementation. Run relevant suites after implementation, fix failures, and rerun only what is necessary.
10. Do not claim completion with known correctness, security, or quality gaps.

11. Keep performance benchmarks reproducible.
12. Never weaken an explicitly requested NVE guarantee merely to make a fixture pass. Do not impose NVE enforcement on ordinary code by default.

13. Update `docs/VERSION_LOG_v2.md` for V2 releases.
14. Do not push or release without explicit authorization.

---

# Final vision

Nirqoba Verified Execution is an optional correctness and security foundation for the Nirqoba ecosystem.

Nirqoba remains performance-first. NVE provides strong guarantees when developers or project policy request them. NCA makes risks visible and strongly recommends guardrails where appropriate. Altair makes the analysis available throughout development and testing while keeping advisory findings distinct from actual build failures.

The intended environment is one where:

- AI can generate implementations and proof candidates.
- NCA reviews code and recommends appropriate NVE coverage.
- The author/owner decides whether to accept the verification/performance trade-off.
- The compiler independently evaluates explicitly requested correctness obligations.
- The rejection engine prevents explicitly prohibited operations.
- The provenance engine tracks untrusted information when its analysis or enforcement is enabled.
- Security policies protect sensitive execution boundaries when explicitly adopted.
- Runtime enforcement handles properties that cannot be established statically and have been explicitly authorized.
- The proof system provides independently checkable evidence.
- The compilation pipeline preserves guarantees that the program explicitly requested.
- Ordinary code remains free of unnecessary NVE runtime instrumentation.

**The ultimate principle:**

> Performance by default. Correctness on demand. Security always visible. Explicit guarantees must be real, and advisory risks must never be disguised as proof.

Build NVE to make strong verification practical without making it an unavoidable tax on every Nirqoba program.

---

# 24. Implementation status (updated after 1.212-beta)

This section supersedes the historical `1.163-beta` status below. Earlier milestone reports remain historical records and must not be rewritten to imply that later features existed at those milestones. Latest qualified baseline: `1.212-beta` (NVE Phase 9: Proof System & Independent Verification) on Windows x64; see `reports/nve-1.212-beta.md`.

## Completed and reported

- **Phase 0:** Repository reconnaissance and architectural audit were completed for earlier milestones. The `1.193-beta` opt-in-policy audit classified mandatory language correctness, explicit NVE enforcement, optional analysis, advisory findings, runtime instrumentation and informational diagnostics; the resulting policy is documented in `docs/nve/OPT_IN_POLICY.md`.
- **Phases 1–4:** Formal semantics, verification IR, static verification, contracts, invariants, and state verification are implemented for their documented supported subsets. See `docs/nve/SEMANTICS.md`, `docs/nve/IMPLEMENTATION_STATUS.md`, and `docs/nve/VERIFICATION_MATRIX.md`.
- **Phase 5:** Rejection engine work is reported in subsequent milestone history; verify exact current implementation and ABI against the repository before further changes.
- **Phase 6:** Provenance and taint analysis are implemented, with later sink-integration work. Since `1.193-beta`, compiler-integrated provenance findings are advisory `NRQ4100`-`NRQ4109` security warnings by default and only fail closed under explicit `--nve-policy=enforce` or manifest `[nve] policy = "enforce"`; explicit `verify`/`reject` clauses remain unchanged.
- **Phase 7:** Runtime enforcement engine completed in 1.185-beta, with Windows x64 qualification recorded in `reports/nve-1.185-beta.md`.
- **Phase 8.1:** Memory safety integration completed in 1.189-beta. Report: `reports/nve-1.189-beta.md`. Commit range: `9f419ccd` to `daa69aab`; 44 conventional commits. Windows x64 qualification: RelWithDebInfo NVE unit 111/111, `nve_*` 248/248, `memory_model/` 167/167; Release NVE unit 111/111, `nve_*` 248/248; full regression 1,975 passed, 0 failed, 2 pre-existing PGO skips.
- **1.193-beta verification policy and advisories:** Opt-in NVE policy with default `advisory`, CLI/manifest precedence and visible build summary; dedicated security warning catalog `NRQ4100`-`NRQ4109` with structured directive and limits; fixed runtime rejection event `NRQ_NVE: Operation rejected.`; NCA and Altair advisory integration contracts. Report: `reports/nve-1.193-beta.md`. Commit range: `daa69aab` through the `1.193-beta` release commit. Windows x64 qualification and measured benchmark results are recorded in that report; unmeasured configurations are not claimed.
- **Phase 8.2 (1.197-beta):** Secret handling and sensitive memory implemented in `lib/std/secret.nrqba`, `Origin::Secret`/`Context::SecretDisclosure` provenance, reviewed disclosure boundaries with `NRQ4110`/`NRQ3060`, policy-independent `NRQ3062` guarantee, existing `memory.secure_allocate`/`secure_zero`/`secure_release` lifecycle and optimized zeroization survival; 32 `nve_secret_*` fixtures. Report: `reports/nve-1.197-beta.md`; commit range `ce1513f3` through the `1.197-beta` release commit. Windows x64 qualification and benchmark results are recorded in that report; Linux validation is deferred and unmeasured configurations are not claimed.
- **Phase 8.3 (1.202-beta):** Capability security implemented as an opt-in second dimension of the Phase 6 provenance engine: `@capability` module ceilings, `@requires` function/method requirements, a reviewed standard-library operation catalog (`fs.read`, `fs.write`, `net.connect`, `net.listen`, `process.exec`, `env.read`, `env.write`, `db.access`, `secret.declassify`, `dynamic.code`, `ffi.call`), compile-time `Capability` tokens in `lib/std/capability.nrqba` (`acquire`/`use`/`attenuate`/`revoke`), authorization and declaration checks across functions, returns, parameters, aggregates, containers, aliases, closures, generics, cross-module calls and FFI, conservative `call.unknown`/`ffi.call`, and `NRQ4111` advisory / `NRQ3063` enforce diagnostics. Compile-time only: no keyword, metadata, guard or runtime cost, explicit `verify runtime { assert capability(...); }` guards remain unchanged through the existing ABI/allow-list and survive optimization/LTO. Report: `reports/nve-1.202-beta.md`; starting commit `5c3c2294` (design committed at `9c826826`) through the `1.202-beta` release commit. Windows x64 qualification is recorded in that report; Linux validation is deferred and no sandbox/universal-security claim is made. 6 `NveCapability` unit tests and 37 `nve_capability_*` fixtures (11 positive, 26 negative).
- **Phase 8.4 (1.207-beta):** Resource guarantees implemented and qualified on Windows x64: `budget`/`deadline`/`tmr<T>`, `@budget`/`@deadline`/`@lock_order`, static resource verifier and additive runtime hooks. Report: `reports/nve-1.207-beta.md`; design: `docs/nve/RESOURCE_GUARANTEES_DESIGN.md`.
- **Phase 9 (1.212-beta):** Proof system and independent verification implemented and qualified on Windows x64: minimal `nirqoba_proof_kernel`, deterministic `NVE-PROOF-V1` serialization, hardened parser, six proof states, trust reports, dependency/cache integrity, AI candidate boundary, standalone `nirqoba-proof-check`, 61 proof unit tests, 15 separate-process CLI fixtures, and reproducible benchmarks. Report: `reports/nve-1.212-beta.md`; design: `docs/nve/PROOF_SYSTEM_DESIGN.md`. No compiler certificate generation or general theorem-prover claim is made.

## 1.189-beta limitations

- Debug is unsupported by design due to the pinned Release-CRT MLIR SDK.
- Native Linux qualification is deferred in `TODO_FOR_LINUX.md`; do not claim native Linux validation.
- Secrets, capabilities, and resource guarantees remain future work.
- The reported runtime-guard benchmark measured 1.3264x for one workload; it is not a universal overhead figure.
- The reported statically proven benchmark had zero guard calls, zero executable-size delta, and `runtime_enforced=0`; this does not by itself prove zero compiler-time or memory overhead.

## 1.193-beta limitations

- Debug is unsupported by design due to the pinned Release-CRT MLIR SDK.
- Native Linux qualification is deferred in `TODO_FOR_LINUX.md`; only Windows x64 is validated for `1.193-beta`.
- The advisory analysis is compile-time and catalog-based; unknown library/native code, arbitrary loops/allocations/concurrency, dynamic taint, non-name-based secrets, authentication sinks (`NRQ4108` has no shipped sink) and non-sleep resource exhaustion (`NRQ4109`) are not covered.
- NCA and Altair integration is documented as contracts only; their implementations live in separate repositories and are not claimed complete.
- The fixed runtime rejection event performs a safe return; it is not a transactional rollback of effects that already occurred before the clause.
- Benchmark results in `reports/nve-1.193-beta.md` cover only the measured configurations; unmeasured configurations and platforms are not claimed.

## 1.197-beta limitations

- Debug is unsupported by design due to the pinned Release-CRT MLIR SDK.
- Native Linux qualification is deferred in `TODO_FOR_LINUX.md`; only Windows x64 is validated for `1.197-beta`.
- Secret handling is compile-time provenance plus the existing sensitive-memory APIs; it is not encryption, hardware protection or a universal erasure/leakage-prevention guarantee. Copies, aliases, registers, stack spills, allocator caches, temporaries, external libraries, OS or hardware memory outside the designated region cannot be universally controlled or erased.
- Disclosure checking is scoped to explicit `Origin::Secret` values (secret.classify or secret-name env.get source); ordinary untrusted flows keep operation-specific advisories and are not relabeled as secret disclosures. Secret-name environment detection is still name-based.
- Capabilities and resource guarantees (Phases 8.3/8.4) remain future opt-in work; NCA and Altair implementations remain separate repositories and are not claimed complete.
- Benchmarks in `reports/nve-1.197-beta.md` cover only the measured Windows x64 single-host configurations; they are not universal overhead or zeroization-cost claims.

## 1.202-beta limitations

- Debug is unsupported by design due to the pinned Release-CRT MLIR SDK.
- Native Linux qualification is deferred in `TODO_FOR_LINUX.md`; only Windows x64 is validated for `1.202-beta`.
- Capability security is a compile-time declaration and data-flow model for modeled standard-library operations and explicit annotations; it is not an OS sandbox, runtime taint tracker, unforgeable-token system or security proof. Tokens have a trivial runtime representation and copying a token copies authority in the model.
- Standard-library functions outside the reviewed catalog are assumed pure by trust in the shipped standard library; custom FFI is covered only as `ffi.call`, and unresolved indirect calls require `call.unknown`. Ceilings and requirements are declaration-level with no per-call-site narrowing beyond token attenuation/revocation, no global permission registry, no deploy-time revocation registry and no cross-process delegation.
- Runtime enforcement remains limited to explicit `verify` clauses and the existing fail-closed environment allow-list; `verify hybrid` capability predicates keep the existing conservative dynamic treatment.
- Resource guarantees (Phase 8.4) remain future opt-in work; NCA and Altair implementations remain separate repositories and are not claimed complete.
- No capability-specific benchmark was added because the pass is compile-time-only and opt-in; zero `nrq_nve` IR and zero capability diagnostics for ordinary code are fixture-verified, and no single-host compile-time delta is claimed.

## Immediate next steps after 1.212-beta

1. Wire untrusted certificate generation for selected NVE obligations into compiler/library workflows while keeping `ProofChecker` and `nirqoba-proof-check` free of compiler and generator dependencies.
2. Extend the supported kernel logic deliberately (with new format-version policy where incompatible) only after soundness/adversarial tests exist; keep unsupported classes fail-closed.
3. Complete native Linux qualification before claiming Linux support.
4. Measure additional configurations and platforms where executed; do not generalize single-host benchmark numbers.

## Historical immediate next steps after 1.202-beta

1. Implement the NCA and Altair advisory/secret integration contracts in their respective repositories without claiming them from compiler tests.
2. Complete native Linux qualification before claiming Linux support.
3. Implement remaining Phase 8 work (resources/`budget`/`deadline`/`tmr<T>` and full resource lifetime accounting) as opt-in capabilities preserving the documented opt-in policy and advisory contracts.
4. Extend benchmarks to additional configurations and platforms where measured; do not generalize single-host numbers.

## Historical immediate next steps after 1.197-beta

1. Implement the NCA and Altair advisory/secret integration contracts in their respective repositories without claiming them from compiler tests.
2. Complete native Linux qualification before claiming Linux support.
3. Implement remaining Phase 8 work (capabilities and resource guarantees) as opt-in capabilities preserving the documented opt-in policy and advisory contracts.
4. Extend benchmarks to additional configurations and platforms where measured; do not generalize single-host numbers.

## Historical immediate next steps after 1.193-beta


1. Implement the NCA and Altair advisory integration contracts recorded in `docs/nca/INTEGRATION.md` and `docs/altair/INTEGRATION.md` in their respective repositories; do not claim them implemented from compiler success.
2. Extend project-policy precedence beyond the current compiler-only provenance reporting policy only with explicit, deterministic, auditable and visible rules; never silently disable an explicit guarantee.
3. Extend the reproducible `1.193-beta` benchmark baseline for ordinary, advisory, compile-time-analysis, statically proven, runtime-enforced and hybrid code across remaining configurations and platforms; measure compiler time, compiler memory, runtime, executable size, guard count and optimization quality separately.
4. Complete native Linux qualification before claiming Linux support.
5. Resume remaining Phase 8 work: secrets, capabilities, and resource guarantees as opt-in capabilities, preserving the documented opt-in policy and advisory contracts.

## Historical status note

The original implementation status from `1.163-beta` is retained in the repository's milestone reports and version history. Do not use that historical status as the current implementation baseline. The latest reported baseline in this roadmap is 1.212-beta; confirm the actual checked-out branch and repository state before making further claims.

