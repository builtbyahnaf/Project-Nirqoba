\# Nirqoba Verified Execution (NVE)

\## Master Engineering Roadmap

\*\*Vision:\*\* Production-grade correctness, formal verification, policy-based rejection, data provenance, and security enforcement.



\*\*Project:\*\* Nirqoba V2  

\*\*Priority:\*\* Flagship language and compiler subsystem  

\*\*Architecture:\*\* Unified verification with strict failure semantics  

\*\*Platform strategy:\*\* Windows-first, portable language semantics  

\*\*Performance philosophy:\*\* Zero-cost wherever statically established; minimal overhead for unavoidable runtime enforcement.



\---



\# 1. Mission and design philosophy



Build a first-class language-level system that makes Nirqoba programs progressively harder to write incorrectly, unsafely, or insecurely.



NVE must go beyond traditional assertions, static analyzers, runtime checks, and conventional formal verification.



It must combine:



1\. Static verification and mathematical proof.

2\. Runtime verification and enforcement.

3\. Conditional operation rejection.

4\. Security-policy enforcement.

5\. Data provenance and taint tracking.

6\. Memory, ownership, and lifetime verification.

7\. Function contracts and state invariants.

8\. Effect and capability enforcement.

9\. Security-sensitive operation guarantees.

10\. Verification-aware compiler optimization.

11\. Independently checkable proof artifacts.

12\. AI-assisted implementation and proof generation without trusting AI.



\*\*Fundamental principle:\*\*



A program must not silently execute an operation whose required safety or security conditions have not been established.



AI-generated code receives exactly the same verification requirements as human-written code.



\## Non-negotiable principles



\- Strict verification is the default.

\- Static proof is preferred over runtime checking.

\- Runtime fallback requires explicit authorization.

\- Unsupported verification must never be reported as successful.

\- Assumptions must never masquerade as proofs.

\- Rejection must prevent the prohibited operation from executing.

\- Security policies must survive optimization and lowering.

\- Verification must not introduce undefined behavior.

\- No hidden unsafe fallback.

\- No silent downgrade of enforcement.

\- No performance sacrifice where equivalent zero-cost enforcement is possible.

\- No security guarantee beyond the documented and tested trust boundary.



\# 2. Language-level design



Establish the following proposed syntax. Audit existing grammar, reserved keywords, and compiler conventions before finalizing it.



\## 2.1 Verification blocks



\### Strict static verification



```rust

verify {

&#x20;   require n > 0;

&#x20;   assert n < 1000;

}

```



The compiler must establish every obligation statically.



Unproven conditions cause compilation failure.



\### Explicit runtime verification



```rust

verify runtime {

&#x20;   require pointer is not NULL;

&#x20;   require index < array.length;

}

```



Generate runtime checks for conditions that cannot be established statically.



\### Explicit hybrid verification



```rust

verify hybrid {

&#x20;   require balance >= 0;

&#x20;   require index < array.length;

}

```



Prove statically wherever possible and generate checks for unresolved obligations.



Hybrid must never silently become the default mode.



\## 2.2 Contracts



Implement:



\- `require`: Preconditions.

\- `ensure`: Postconditions.

\- `assert`: Local proof obligations.

\- `invariant`: Scoped persistent properties.

\- `old(expression)`: Pre-execution state.

\- `result`: Function return value.

\- `assume`: Explicit trusted assumptions.



Example:



```rust

fn divide(int a, int b) -> int {

&#x20;   verify {

&#x20;       require b != 0;

&#x20;       ensure result \* b == a;

&#x20;   }



&#x20;   return a / b;

}

```



Support multiple return paths, early exits, mutation, nested scopes, and function calls.



Do not claim a postcondition is proven when arithmetic overflow, unsupported operations, or incomplete specifications prevent that conclusion.



`assume` must create an auditable trust boundary. It must never be accepted as evidence that its own condition is true.



\## 2.3 Rejection language



Introduce `reject` as a first-class language construct.



Static rejection:



```rust

reject {

&#x20;   forbid int.MAX + 1;

}

```



Conditional rejection:



```rust

verify runtime {

&#x20;   reject x += 1 if x == uint.MAX;

}

```



Policy rejection:



```rust

reject runtime {

&#x20;   forbid database.execute(query)

&#x20;       when query is tainted\_sql;

}

```



Support rejection inside verification blocks and standalone rejection-policy declarations.



Define precise semantics for:



\- Operation identification.

\- Conditions and evaluation order.

\- Side effects.

\- Mutation prevention.

\- Failure propagation.

\- Resource cleanup.

\- Transaction rollback where supported.

\- Nested rejection policies.

\- Concurrent operations.



A rejection must guard the entire prohibited operation, not merely its final write.



\## 2.4 Security-sensitive operations



Integrate the existing security initiative's proposed capabilities:



\- `seal`

\- `taint`

\- `sanitize`

\- `secret`

\- `zeroize`

\- `capability`

\- `requires`

\- `budget`

\- `deadline`

\- `tmr<T>`

\- Secure-channel functionality.



Do not duplicate existing mechanisms or introduce competing ownership and memory-management models.



All constructs must have explicit semantics, compiler representation, diagnostics, and runtime behavior where applicable.



\# 3. Phase 0: Repository reconnaissance and architectural audit



\*\*Objective:\*\* Establish the actual implementation baseline before modifying the compiler.



Inspect:



\- Lexer and parser.

\- AST and source-location representation.

\- Name resolution and type checking.

\- Semantic analysis.

\- Control-flow representation.

\- TIR.

\- MLIR lowering.

\- LLVM integration.

\- Runtime and diagnostics.

\- HMMM and CDMM.

\- Existing ownership, borrowing, and lifetime mechanisms.

\- Existing overflow and bounds checking.

\- Security engineering implementation and roadmap.

\- Testing infrastructure and benchmark harness.

\- Altair integration and build reproducibility.



Produce:



1\. `docs/nve/ARCHITECTURE.md`

2\. `docs/nve/THREAT\_MODEL.md`

3\. `docs/nve/SEMANTICS.md`

4\. `docs/nve/IMPLEMENTATION\_STATUS.md`

5\. `docs/nve/VERIFICATION\_MATRIX.md`



Identify existing functionality, missing capabilities, architectural conflicts, and exact integration points.



Do not invent compiler capabilities or replace functioning infrastructure unnecessarily.



\# 4. Phase 1: Formal language semantics



\*\*Objective:\*\* Give verification constructs unambiguous language-level meaning.



Define:



\- Evaluation order.

\- Integer semantics.

\- Pointer semantics.

\- Object lifetimes.

\- Ownership transitions.

\- Mutation semantics.

\- Function-call semantics.

\- Contract evaluation.

\- Rejection semantics.

\- Runtime failure semantics.

\- Exception and panic interactions.

\- Concurrency and memory-ordering interactions.



Establish a formal semantic representation for verified operations.



The language frontend must eventually have a precisely specified relationship between source programs and typed intermediate representation.



\*\*Acceptance criteria:\*\*



\- Every supported construct has documented semantics.

\- Ambiguous or unsupported constructs are rejected or explicitly marked.

\- No construct acquires different safety semantics after optimization.

\- Positive and negative semantic fixtures exist.



\# 5. Phase 2: Verification intermediate representation



\*\*Objective:\*\* Make verification survive the complete compilation pipeline.



Introduce a dedicated NVE representation or equivalent compiler-native structures.



Represent:



\- Verification obligations.

\- Preconditions and postconditions.

\- Invariants.

\- Assumptions.

\- Rejection rules.

\- Effects.

\- Provenance metadata.

\- Runtime guards.

\- Proof references.

\- Trust-boundary records.

\- Enforcement policies.



Preserve source locations and originating function or operation identities.



Ensure that obligations cannot disappear during:



\- AST transformations.

\- Semantic lowering.

\- TIR optimization.

\- MLIR transformations.

\- LLVM lowering.

\- Link-time optimization.



Use explicit compiler operations rather than relying on comments, annotations that disappear, or fragile metadata alone.



\*\*Acceptance criteria:\*\*



Every supported NVE construct has a traceable representation through all applicable compilation stages.



\# 6. Phase 3: Static verification engine



\*\*Objective:\*\* Establish useful correctness guarantees without requiring a general-purpose theorem prover immediately.



Implement incremental reasoning capabilities.



\### 3.1 Constant evaluation



\- Compile-time expression evaluation.

\- Constant propagation.

\- Boolean simplification.

\- Arithmetic reasoning.

\- Contradiction detection.



\### 3.2 Integer and range analysis



\- Signed and unsigned ranges.

\- Overflow and underflow.

\- Integer conversions.

\- Division by zero.

\- Arithmetic relationships.

\- Boundary conditions.

\- Narrowing and widening conversions.



\### 3.3 Memory and pointer analysis



\- Nullability.

\- Bounds.

\- Pointer validity.

\- Lifetime constraints.

\- Ownership.

\- Borrowing.

\- Mutable aliasing.

\- Use-after-free.

\- Double-free.

\- Invalid object access.



Integrate with HMMM and CDMM.



\### 3.4 Control-flow analysis



\- Branch-sensitive reasoning.

\- Early returns.

\- Loop conditions.

\- Mutation-aware facts.

\- Function-call summaries.

\- Scope transitions.

\- Definite initialization.

\- State merging.



\### 3.5 Function and module summaries



Generate reusable summaries of established properties.



Support interprocedural reasoning without repeatedly analyzing every function body.



\### 3.6 Conservative failure



Distinguish:



\- Proven.

\- Runtime-enforced.

\- Unproven.

\- Contradicted.

\- Unsupported.

\- Assumed.



Never treat insufficient analysis as proof.



\*\*Acceptance criteria:\*\*



Demonstrate reliable verification of ordinary arithmetic, bounds, nullability, ownership, and control-flow cases with adversarial negative fixtures.



\# 7. Phase 4: Contracts, invariants, and state verification



\*\*Objective:\*\* Support practical correctness specifications.



Implement:



\- Preconditions.

\- Postconditions.

\- Function return guarantees.

\- Loop invariants.

\- Scoped invariants.

\- Object-state invariants.

\- Mutation-aware contracts.

\- Previous-state expressions.

\- Function-call contract propagation.



Support `old()` without unnecessary copying of large objects.



Integrate with readonly semantics and existing ownership abstractions.



Ensure contracts account for:



\- Every return path.

\- Early exits.

\- Failure paths.

\- Mutable references.

\- Aliasing.

\- External calls.

\- Side effects.



Add compositional verification so verified functions can be used without re-proving their complete implementations at every call site.



\# 8. Phase 5: Rejection engine



\*\*Objective:\*\* Make prohibited operations impossible to execute under their specified rejection conditions.



Build an operation-aware rejection system.



\### 5.1 Static rejection



Reject provably prohibited operations during compilation.



Examples:



\- Known integer overflow.

\- Proven invalid pointer access.

\- Ownership violations.

\- Forbidden effects.

\- Known invalid resource operations.



\### 5.2 Conditional rejection



Evaluate policy conditions at the appropriate execution boundary.



```rust

verify runtime {

&#x20;   reject memory.write(ptr, value)

&#x20;       if ptr is invalid;

}

```



\### 5.3 Operation-effect analysis



Classify operations by their effects:



\- Memory reads.

\- Memory writes.

\- Allocation.

\- Deallocation.

\- I/O.

\- Network access.

\- Database execution.

\- Process execution.

\- Privileged operations.

\- Secret access.

\- Unsafe operations.



Do not rely exclusively on source-code pattern matching.



\### 5.4 Atomic enforcement



Guarantee:



\- Rejected mutations do not occur.

\- Protected state is not partially modified.

\- Side effects cannot happen before the guard.

\- Checks cannot be removed by optimization.

\- Evaluation order is deterministic.

\- Cleanup obligations remain valid.

\- Concurrent execution cannot bypass enforcement through check-use races.



Use transactional or staged execution where required.



\### 5.5 Failure propagation



Define deterministic failure behavior for:



\- Functions.

\- Processes.

\- Transactions.

\- Resource operations.

\- Security-critical execution boundaries.



Never silently continue after a mandatory rejection.



\*\*Acceptance criteria:\*\*



Every supported rejection policy has positive, negative, side-effect, optimization, and concurrency tests.



\# 9. Phase 6: Provenance and taint engine



\*\*Objective:\*\* Track where data originates, how it changes, and whether it is safe to use in a particular context.



Introduce a provenance model.



\### 6.1 Source classification



Support origins such as:



\- Compile-time constants.

\- User input.

\- Network input.

\- Filesystem input.

\- Database results.

\- Environment variables.

\- External libraries.

\- Foreign-function interfaces.

\- Secrets.

\- Untrusted serialized data.



\### 6.2 Propagation



Track provenance through:



\- Assignments.

\- String operations.

\- Arithmetic.

\- Containers.

\- Function arguments.

\- Return values.

\- Closures.

\- References.

\- Serialization.

\- Deserialization.

\- Cross-module calls.



\### 6.3 Sanitization



Implement context-specific sanitization.



A value safe for SQL parameters must not automatically be considered safe for HTML, shell commands, filesystem paths, or other contexts.



Sanitization must have explicit semantics and verifiable preconditions.



\### 6.4 Sensitive execution sinks



Create standard sink classifications for:



\- SQL execution.

\- Shell and process execution.

\- HTML and script rendering.

\- Filesystem paths.

\- Network destinations.

\- Deserialization.

\- Dynamic code execution.

\- Authentication and authorization boundaries.

\- Memory access.



\### 6.5 Interprocedural tracking



Propagate provenance across module and package boundaries using verified summaries and explicit external contracts.



\### 6.6 SQL protection



Support prepared statements and parameterized database APIs as the preferred safe path.



Prevent tainted data from becoming executable SQL syntax through unsupported or unsafe query-construction paths.



Do not indiscriminately reject legitimate user data or every string containing external input.



\*\*Acceptance criteria:\*\*



Demonstrate end-to-end detection and enforcement for direct and indirect data flows, including function calls, containers, sanitization, and external boundaries.



\# 10. Phase 7: Runtime enforcement engine



\*\*Objective:\*\* Make dynamic verification and rejection practical in production.



Implement:



\- Runtime verification guards.

\- Runtime rejection guards.

\- Provenance checks.

\- Capability checks.

\- Resource limits.

\- Security policy evaluation.

\- Deterministic failure handling.

\- Minimal instrumentation.



Guarantee:



1\. Exact and controlled evaluation order.

2\. No duplicate evaluation of side-effecting expressions.

3\. No check-use race where the protected operation requires atomic enforcement.

4\. No accidental bypass through optimization.

5\. No silent fallback.

6\. Defined cleanup and resource behavior.

7\. Correct failure propagation across function boundaries.



Generate efficient guards with static elimination wherever possible.



Provide structured runtime diagnostics containing the violated condition, source location, policy identity, and failure category.



\# 11. Phase 8: Memory safety and security integration



\*\*Objective:\*\* Make NVE work with Nirqoba's existing memory model and security initiative.



\### Memory



\- Ownership verification.

\- Borrow validity.

\- Lifetime verification.

\- Pointer provenance.

\- Bounds.

\- Aliasing.

\- Initialization.

\- Deallocation.

\- Memory-region permissions.



\### Secret handling



Integrate:



\- Secret classification.

\- Secret propagation.

\- Restricted secret access.

\- Zeroization.

\- Sensitive-memory lifecycle.

\- Compiler-resistant zeroization.

\- Explicit trust boundaries.



Ensure zeroization semantics account for optimization, aliases, registers, temporary copies, and ownership.



Never claim universal secret erasure when copies may exist outside the designated memory region.



\### Capabilities



Implement least-privilege capability enforcement.



Functions should declare the effects and permissions they require.



Prevent unauthorized operations through statically checked capabilities wherever possible and runtime enforcement where necessary.



\### Resource guarantees



Integrate `budget`, `deadline`, and `tmr<T>` with:



\- Allocation limits.

\- Stack and heap usage.

\- Execution budgets.

\- Time constraints.

\- Recursion.

\- Resource exhaustion.

\- Deadlock-related obligations.



Do not claim termination or liveness from ordinary bounds analysis alone.



\# 12. Phase 9: Proof system and independent verification



\*\*Objective:\*\* Introduce independently checkable evidence for established properties.



Do not begin by implementing an enormous theorem-proving system.



Start with a small trusted verification kernel and progressively expand its supported logic.



Implement:



\- Proof obligation representation.

\- Proof terms or equivalent certificates.

\- Independent proof checking.

\- Proof validation.

\- Proof serialization.

\- Proof reproducibility.

\- Dependency tracking.

\- Incremental proof reuse.

\- Proof-cache integrity.

\- Trust-boundary reporting.



\### AI-assisted proof generation



Allow AI systems to:



\- Generate specifications.

\- Suggest invariants.

\- Construct proof candidates.

\- Resolve unproven obligations.

\- Generate counterexamples.

\- Improve proof performance.



But AI-generated proofs must be treated as untrusted input.



Only the independent checker may accept them.



AI must not:



\- Authorize its own assumptions.

\- Override strict verification.

\- Suppress failed obligations.

\- Modify the trusted checker without independent validation.

\- Convert unsupported results into proven results.



\### Proof checker hardening



Minimize the trusted computing base.



Audit:



\- Parser for proof inputs.

\- Kernel implementation.

\- Arithmetic foundations.

\- Memory safety.

\- Serialization.

\- Resource exhaustion.

\- Malformed proof handling.

\- Dependency and cache integrity.



Provide reproducible proof checking independent of the original AI model.



\# 13. Phase 10: Compiler correctness and verified lowering



\*\*Objective:\*\* Extend correctness guarantees beyond source-level checks.



This is one of the most important long-term differentiators.



\### 10.1 Formal source semantics



Establish a precise semantic model for the supported Nirqoba language subset.



\### 10.2 Intermediate representation semantics



Define the semantics of the verification-aware intermediate representation.



\### 10.3 Lowering correctness



Establish that supported transformations preserve the defined semantics.



Cover:



\- AST to semantic representation.

\- TIR transformations.

\- MLIR lowering.

\- LLVM lowering.

\- Optimization.

\- Code generation.



\### 10.4 Translation validation



Where full formal verification is initially impractical, introduce independent validation of compiler transformations and generated artifacts.



Clearly distinguish translation validation from a fully verified compiler.



\### 10.5 Backend verification



Progressively establish correctness guarantees for generated machine code.



Explore:



\- Instruction-level semantics.

\- Target architecture models.

\- Memory models.

\- Calling conventions.

\- Runtime integration.

\- Executable behavior.



Do not claim end-to-end verification until the source frontend, intermediate representations, backend, runtime, and execution assumptions are covered by an explicit evidence chain.



\# 14. Phase 11: Concurrency, termination, and advanced guarantees



\*\*Objective:\*\* Extend verification into complex production workloads.



Implement progressively:



\- Data-race detection and prevention.

\- Ownership-aware concurrency verification.

\- Lock and synchronization invariants.

\- Deadlock analysis.

\- Atomic-operation semantics.

\- Memory-ordering reasoning.

\- Termination obligations.

\- Resource-bound proofs.

\- Liveness properties.

\- Timing constraints.

\- Constant-time analysis.

\- Side-channel-oriented policies.



Distinguish static proofs, dynamic detection, testing, and environmental assumptions.



Do not advertise a property as guaranteed simply because the compiler has a detector for some of its failure cases.



\# 15. Phase 12: FFI, dependencies, and ecosystem trust



\*\*Objective:\*\* Extend NVE guarantees across real-world software boundaries.



Implement:



\- Explicit foreign-function contracts.

\- ABI validation.

\- Pointer and ownership transfer rules.

\- External function effect declarations.

\- Provenance transfer.

\- Dependency verification metadata.

\- Trust classifications for third-party libraries.

\- Versioned contract interfaces.

\- Reproducible dependency verification.



External functions must never receive automatically trusted contracts.



Support multiple trust levels:



1\. Independently verified.

2\. Verified against explicit external contracts.

3\. Runtime-enforced.

4\. Unverified and explicitly trusted by the project.

5\. Prohibited under strict security policy.



Provide clear diagnostics when a program crosses an unverified boundary.



\# 16. Phase 13: Developer experience and AI-native tooling



\*\*Objective:\*\* Make strong verification practical for everyday development.



Integrate NVE with:



\- Nirqoba compiler diagnostics.

\- NDA.

\- NCA.

\- Altair.

\- IDE integration.

\- Build reports.

\- CI pipelines.

\- Testing infrastructure.



Provide:



\### Verification reports



Show:



\- Proven properties.

\- Runtime-enforced properties.

\- Rejected operations.

\- Unproven obligations.

\- Unsupported constructs.

\- Assumptions.

\- External trust boundaries.

\- Proof dependencies.



\### Counterexamples



When possible, provide:



\- Failing input.

\- Execution path.

\- Violated invariant.

\- Relevant state.

\- Small reproducible example.



\### AI integration



Expose structured verification results to coding agents.



Allow agents to repair implementation and proofs, then require a fresh independent verification pass.



The compiler remains the authority.



\# 17. Phase 14: Testing, adversarial security, and performance



\*\*Objective:\*\* Establish evidence that NVE works under hostile, unusual, and optimized conditions.



Build a dedicated NVE test ecosystem.



\### Functional testing



\- Positive verification fixtures.

\- Negative verification fixtures.

\- Contract fixtures.

\- Rejection fixtures.

\- Provenance fixtures.

\- Runtime guard fixtures.

\- Memory safety fixtures.

\- Capability fixtures.

\- FFI fixtures.



\### Adversarial testing



\- Malformed source.

\- Contradictory contracts.

\- Invalid assumptions.

\- Forged proof artifacts.

\- Malformed proof inputs.

\- Cache corruption.

\- Taint propagation bypasses.

\- Sanitization confusion.

\- Rejection bypasses.

\- Optimization-induced check removal.

\- Concurrency races.

\- Runtime failure handling.

\- Resource exhaustion.



\### Differential testing



Compare behavior across:



\- Debug builds.

\- Release builds.

\- Different optimization levels.

\- Supported architectures.

\- Supported operating systems.

\- Runtime-enforced and statically proven implementations.



\### Fuzzing



Fuzz:



\- Lexer and parser.

\- Semantic analysis.

\- Verification engine.

\- Proof checker.

\- Policy engine.

\- Provenance engine.

\- Runtime guard generation.

\- Serialization and deserialization.



\### Performance benchmarking



Measure:



\- Compilation overhead.

\- Incremental verification time.

\- Proof-checking time.

\- Runtime guard overhead.

\- Provenance propagation overhead.

\- Memory consumption.

\- Executable size.

\- Optimization quality.

\- Cache effectiveness.



Compare against equivalent unverified Nirqoba builds.



Do not sacrifice runtime performance for redundant checks.



\# 18. Phase 15: Production readiness and independent audit



\*\*Objective:\*\* Establish the evidence required to call NVE production-ready.



Requirements:



\- Complete documented semantics for supported guarantees.

\- Explicit trusted computing base.

\- Independent proof checker.

\- Audited runtime enforcement.

\- Reproducible builds.

\- Reproducible proof validation.

\- Security threat model.

\- Fuzzing and adversarial test coverage.

\- Compiler regression suite.

\- Performance benchmarks.

\- Cross-platform validation.

\- FFI trust documentation.

\- External security audit.

\- Documented limitations.

\- Security response and vulnerability-reporting process.



Production readiness must be a formal release gate, not a marketing milestone.



\---



\# 19. Architecture-wide engineering requirements



These requirements apply to every phase.



\## Soundness



Prefer rejecting a valid program over falsely accepting an unsafe one when the verifier cannot establish its safety.



Distinguish incompleteness from unsoundness.



\## Trust boundaries



Document every component that must be trusted, including:



\- Compiler frontend.

\- Semantic analysis.

\- Verification engine.

\- Proof checker.

\- IR transformations.

\- Runtime.

\- Standard library.

\- External dependencies.

\- Operating system.

\- Hardware.

\- Build infrastructure.



\## Performance



Use compile-time reasoning, reusable summaries, incremental analysis, efficient representations, and proof caching.



Remove runtime checks only when their corresponding properties are established.



\## Portability



Keep verification semantics independent of target architecture wherever possible.



Introduce target-specific models and guarantees separately.



Preserve Windows-first development and validate portable semantics across supported targets.



\## Maintainability



Keep the verification engine modular.



Avoid a monolithic theorem prover or a security subsystem that duplicates existing compiler functionality.



\## Documentation



Update:



\- NVE architecture.

\- Language specification.

\- Security documentation.

\- Threat model.

\- API documentation.

\- Tests and examples.

\- `docs/TODO.md`.

\- `docs/VERSION\_LOG\_v2.md`.



Protect existing project documentation from unrelated rewrites.



\# 20. Release gates



Use capability-based release gates rather than declaring the entire subsystem complete merely because its syntax works.



| Gate | Required outcome |

|---|---|

| NVE-Alpha | Parser, semantics, strict static checks |

| NVE-Beta | Static reasoning, contracts, diagnostics |

| NVE-Guard | Conditional rejection and runtime enforcement |

| NVE-Flow | Provenance and taint tracking |

| NVE-Secure | Memory, secrets, capabilities, security policies |

| NVE-Proof | Independent proof checking and certificates |

| NVE-Compiler | Formal semantics and verified lowering milestones |

| NVE-Advanced | Concurrency, resource, timing and FFI guarantees |

| NVE-Production | Independent audit and production release criteria |



Each gate requires documented capabilities, tests, benchmarks, known limitations, and a reproducible verification report.



\# 21. Definition of completion



NVE is not complete merely because `verify` and `reject` compile.



The complete vision requires:



\- Useful static proof automation.

\- Explicit runtime verification.

\- Strict operation rejection.

\- Sound provenance tracking.

\- Security-sensitive execution policies.

\- Memory and ownership integration.

\- Function contracts and invariants.

\- Capability and effect enforcement.

\- Independently checkable proof artifacts.

\- Verification-aware optimization.

\- Formally specified compiler semantics.

\- Progressively verified compilation.

\- Concurrency and resource guarantees.

\- Auditable external trust boundaries.

\- Reproducible builds and proofs.

\- Production-grade testing and independent security review.



A guarantee must be measurable, reproducible, and limited to what has actually been established.



\---



\# 22. Competitive engineering objectives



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



\---



\# 23. Execution rules



1\. Inspect the existing repository before every major implementation milestone.

2\. Follow `AGENTS.md` and existing architectural conventions.

3\. Preserve unrelated changes and uncommitted work.

4\. Use Nirqoba-native implementations wherever required capabilities exist.

5\. Build missing Nirqoba foundations rather than introducing hidden external workarounds.

6\. Record genuinely missing capabilities in `docs/TODO.md`.

7\. Use meaningful atomic commits and GitHub-conventional commit messages.

8\. Never add AI attribution or `Co-authored-by` trailers.

9\. Avoid repeatedly running complete test suites during implementation. Run relevant suites after implementation, fix failures, and rerun only what is necessary.

10\. Do not claim completion with known correctness, security, or quality gaps.

11\. Keep performance benchmarks reproducible.

12\. Never weaken strict enforcement merely to make a fixture pass.

13\. Update `docs/VERSION\_LOG\_v2.md` for V2 releases.

14\. Do not push or release without explicit authorization.



\---



\# Final vision



Nirqoba Verified Execution should become a unified correctness and security foundation for the entire language.



The objective is not simply to make AI write fewer bugs.



It is to create an engineering environment where:



\- AI can generate implementations and proof candidates.

\- The compiler independently evaluates correctness obligations.

\- The rejection engine prevents prohibited operations.

\- The provenance engine tracks untrusted information.

\- Security policies protect sensitive execution boundaries.

\- The runtime enforces properties that cannot be established statically.

\- The proof system provides independently checkable evidence.

\- The compilation pipeline progressively establishes that the executable preserves the guarantees of the source program.



\*\*The ultimate principle:\*\*



> Code is not trusted because a developer wrote it, an AI generated it, tests passed, or a compiler accepted it. Trust is earned through explicit specifications, enforced policies, independently checked evidence, and clearly documented assumptions.



Build NVE to make that principle practical for real production software.



\*\*Nirqoba should make safe code the path of least resistance, and unsafe execution an explicitly prohibited exception.\*\*

---

# Implementation status (`1.159-beta`)

- **Phase 0 (recon/audit):** complete. Audit findings and the integration map
  are recorded in [ARCHITECTURE.md](../docs/nve/ARCHITECTURE.md) and
  [reports/nve-1.159-beta.md](../reports/nve-1.159-beta.md).
- **Phase 1 (formal semantics and strict syntax):** complete for the strict
  static subset. `verify { require ...; assert ...; }` is parsed and checked;
  malformed blocks are `NRQ2021`, unsupported modes/clauses are `NRQ2022`, and
  invalid contexts/condition types are `NRQ3049`. Semantics are specified in
  [SEMANTICS.md](../docs/nve/SEMANTICS.md).
- **Phase 2 (verification IR):** complete. Obligations are recorded from Sema,
  preserved through TIR tables/markers, MLIR function/module attributes and LLVM
  named metadata `nirqoba.nve`, and verified with a canonical
  `NVE-MANIFEST-V1` manifest at every stage (`NRQ3053` on mismatch).
- **Phase 3 (static verifier):** complete for the conservative supported subset
  with four proof states (`Proven`, `Contradicted`, `Unproven`, `Unsupported`)
  and strict compile-time failure for anything not proven. Details, coverage
  and limitations are in [IMPLEMENTATION_STATUS.md](../docs/nve/IMPLEMENTATION_STATUS.md),
  [VERIFICATION_MATRIX.md](../docs/nve/VERIFICATION_MATRIX.md) and
  [THREAT_MODEL.md](../docs/nve/THREAT_MODEL.md).
- **Deliberately not implemented:** `verify runtime`, `verify hybrid`,
  contracts, `assume`, `ensure`, `invariant`, `reject`, runtime rejection,
  provenance/taint tracking, security policies and proof certificates. These
  remain later NVE phases and are rejected rather than approximated.
- **Limitations:** conservative handling of parameters/globals, dynamic loops,
  loop invariants, narrowing casts, nullability refinement, dynamic array/string
  `.length`, pointers/indexing/aggregates and external/impure calls. Native
  Linux validation for this milestone is deferred; macOS remains out of scope.
- **Version label:** `1.159-beta`; see [VERSION_LOG_v2.md](../docs/VERSION_LOG_v2.md)
  and [TODO_FOR_LINUX.md](../TODO_FOR_LINUX.md).

