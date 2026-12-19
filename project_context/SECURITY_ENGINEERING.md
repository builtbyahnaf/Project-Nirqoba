# Project Nirqoba — V2.0 Security Engineering Initiative

**Codename:** Nirqoba Security Architecture  
**Target:** Nirqoba V2.0  
**Version Dependency:** Independent of release numbering  
**Priority:** Critical  
**Engineering Standard:** State-of-the-art, defense-in-depth, performance-first security  
**Primary Platform:** Windows  
**Architecture:** Platform-independent language semantics with platform-specific implementations  
**Memory Foundation:** HMMM / CDMM  
**Source Extension:** `.nrqba`

---

# 1. Vision and Engineering Objectives

The objective is to make Nirqoba a security-first programming language capable of building highly secure systems without requiring developers to assemble disconnected security frameworks manually.

Security must be integrated into the language's syntax, type system, compiler, intermediate representations, runtime, standard library, memory management, and platform integrations.

The goal is not simply to provide more security APIs. The goal is to make insecure operations difficult to express, unauthorized operations impossible under enforced guarantees, and security violations detectable as early as possible.

Nirqoba must pursue the following objectives:

1. **Memory Safety:** Prevent memory corruption, use-after-free, double-free, invalid memory access, and other memory-related vulnerabilities through enforceable language and runtime guarantees.
2. **Information-Flow Security:** Prevent unauthorized disclosure, untrusted data propagation, and unsafe data transformations.
3. **Confidentiality:** Protect secrets throughout their lifetimes, including storage, access, transmission, and destruction.
4. **Integrity:** Protect critical data against unauthorized modification and detect corruption.
5. **Authority Isolation:** Restrict modules and functions to explicitly granted capabilities.
6. **Cryptographic Security:** Provide reliable, modern cryptographic primitives and authenticated communication through trusted standard-library abstractions.
7. **Real-Time Safety:** Provide predictable execution, bounded operations, deterministic resource management, and enforceable execution contracts.
8. **Fault Tolerance:** Support detection, containment, and recovery from hardware and software faults.
9. **Supply-Chain Security:** Support reproducible builds, dependency integrity, artifact verification, and secure software distribution.
10. **Performance:** Minimize runtime overhead, memory consumption, allocations, branching, and unnecessary abstraction costs.
11. **Developer Experience:** Make secure programming natural without making ordinary programming unnecessarily complicated.
12. **Verifiability:** Ensure that security claims can be independently tested and reproduced.

## 1.1 Non-Negotiable Engineering Principles

- Security guarantees must be enforced, not merely documented.
- Prefer compile-time enforcement over runtime enforcement whenever technically possible.
- Runtime enforcement must be deterministic and predictable where required.
- Never silently downgrade a requested security guarantee.
- Never assume an external function, library, FFI boundary, or operating-system resource is trustworthy.
- Never invent cryptographic algorithms or proprietary replacements for established cryptographic standards without a compelling, independently reviewed reason.
- Never compromise security to obtain a benchmark improvement.
- Never introduce unnecessary runtime overhead when equivalent compile-time enforcement is possible.
- Preserve deterministic ownership and HMMM/CDMM compatibility.
- Every security feature must have negative tests demonstrating that prohibited operations are rejected.
- Every optimization must preserve the original security semantics.
- Security-related compiler transformations must be explicitly reviewed and tested.
- Hardware acceleration must be optional, with secure and correct software fallbacks.
- Unsupported guarantees must produce explicit diagnostics rather than false assurances.

---

# 2. Overall Security Architecture

Nirqoba Security must consist of interconnected subsystems rather than isolated features.

## Layer 1: Language-Level Security

Responsibilities:
- Security-aware type system.
- Confidentiality qualifiers.
- Information-flow tracking.
- Immutability enforcement.
- Runtime verification constructs.
- Explicit unsafe boundaries.
- Ownership-aware security semantics.

## Layer 2: Authority and Isolation

Responsibilities:
- Capability-based access control.
- Function and module permissions.
- Resource isolation.
- Capability propagation and attenuation.
- FFI authority boundaries.
- Runtime resource mediation.

## Layer 3: Memory and Secret Protection

Responsibilities:
- Secret ownership and lifecycle.
- Secure allocation.
- Non-elidable zeroization.
- Memory isolation where supported.
- Side-channel-aware operations.
- Integration with HMMM/CDMM.

## Layer 4: Execution and Fault Safety

Responsibilities:
- Bounded execution.
- Real-time execution contracts.
- Resource budgets.
- Watchdog integration.
- Fault detection.
- Redundant state protection.
- Recovery policies.

## Layer 5: Cryptography and Communication

Responsibilities:
- Cryptographic primitives.
- Authenticated encryption.
- Secure channels.
- Key management.
- Random-number generation.
- Anti-replay mechanisms.
- Cryptographic protocol validation.

## Layer 6: Integrity and Observability

Responsibilities:
- Structured auditing.
- Tamper-evident logging.
- Integrity verification.
- Security event tracking.
- Checkpoint anchoring.
- Runtime security diagnostics.

## Layer 7: Build and Supply-Chain Security

Responsibilities:
- Dependency integrity.
- Reproducible builds.
- Artifact verification.
- Compiler and toolchain integrity.
- Secure distribution.
- Dependency vulnerability reporting.

All layers must share consistent security semantics.

---

# 3. Implementation Roadmap

# Phase S0 — Security Foundations and Architectural Reconnaissance

**Objective:** Establish the actual security capabilities of Nirqoba before implementing additional features.

The coding agent must first inspect the existing repository and identify the current implementation state. It must not assume that proposed features are entirely absent or that architectural examples represent existing functionality.

### 3.1 Repository Investigation

Inspect:

- Lexer and parser.
- AST representation.
- Semantic analysis and type checking.
- Symbol tables and name resolution.
- Ownership and borrowing implementation.
- HMMM/CDMM.
- Garbage collector.
- TIR.
- MLIR integration.
- LLVM lowering.
- Runtime architecture.
- Standard-library organization.
- FFI and ABI implementation.
- Module and import systems.
- Existing error and diagnostic infrastructure.
- Build and testing infrastructure.

### 3.2 Security Threat Model

Establish a documented threat model covering:

- Malicious input.
- Malicious dependencies.
- Untrusted FFI functions.
- Memory corruption.
- Unauthorized resource access.
- Secret leakage.
- Cryptographic misuse.
- Compiler optimization vulnerabilities.
- Runtime corruption.
- Hardware faults.
- Side-channel attacks.
- Supply-chain compromise.
- Privileged attacker limitations.

Explicitly distinguish:

- Threats prevented by the language.
- Threats detected by the compiler.
- Threats mitigated by the runtime.
- Threats delegated to the operating system.
- Threats requiring hardware support.
- Threats outside the security model.

### 3.3 Security Architecture Specification

Establish:

- Security effect model.
- Trust-boundary representation.
- Security-aware type semantics.
- Capability model.
- Secret lifecycle model.
- Security diagnostics.
- Security testing conventions.
- Compiler optimization constraints.

### Acceptance Criteria

- Existing architecture is documented accurately.
- Security dependencies are identified.
- No duplicate or conflicting language abstractions are introduced.
- The threat model is documented.
- A test strategy exists for every subsequent phase.
- Missing language foundations are explicitly scheduled.

---

# Phase S1 — Verification and Invariant Enforcement

**Primary construct:** `verify`

**Objective:** Make critical runtime assumptions explicit and enforceable.

### 1.1 Language Semantics

Implement typed runtime verification with:

- Boolean conditions.
- Range validation.
- Type and value invariants.
- Structured failure paths.
- Explicit control-flow termination or recovery.
- Proper interaction with return statements and error propagation.

The `verify` construct must have well-defined control-flow semantics. A failed verification must never silently continue normal execution.

### 1.2 Compiler Integration

Implement:

- AST representation.
- Type checking.
- Control-flow analysis.
- Verification condition analysis.
- Constant-condition detection.
- Safe elimination of provably redundant checks.
- Optimization preservation.

The compiler may eliminate a verification only when it can establish that the condition always holds under the relevant assumptions.

Ordinary optimization flags must not silently remove required security checks.

### 1.3 Runtime

Implement efficient verification support with:

- Minimal branching overhead.
- Predictable failure handling.
- Configurable diagnostic information.
- Bounded failure handling where required.
- Appropriate behavior in release builds.

### 1.4 Advanced Requirements

Support verification of:

- Array bounds.
- Numeric ranges.
- Input constraints.
- State transitions.
- Resource invariants.
- Application-specific safety conditions.

### Acceptance Criteria

- Invalid conditions trigger the defined failure path.
- Provably valid conditions can be optimized safely.
- Verification semantics survive TIR, MLIR, and LLVM lowering.
- Negative compilation and runtime tests cover invalid cases.
- Optimization-level testing confirms checks cannot be accidentally removed.

---

# Phase S2 — Immutability and Sealing

**Primary construct:** `seal`

**Objective:** Establish strong initialization-finalized data semantics without duplicating the existing `readonly` architecture.

### 2.1 Integration with Readonly

Preserve the established distinction:

- `readonly T&`: non-owning, read-only borrow.
- `T working = readonly source`: independently mutable working state with compatible shared storage and lazy copy-on-write.
- `seal`: permanently immutable state after successful initialization.

Do not turn `seal` into another spelling of `const` or `readonly`.

### 2.2 Compiler Enforcement

Implement:

- Initialization-state tracking.
- Alias-aware mutation prevention.
- Ownership-aware sealing.
- Borrowing compatibility.
- Container and aggregate handling.
- Function-boundary enforcement.
- Mutation diagnostics.

A sealed value must not become mutable through another alias, pointer, reference, container operation, or unsafe operation without an explicitly documented escape from the guarantee.

### 2.3 Memory Optimization

Investigate:

- Read-only storage placement.
- Static initialization.
- Copy-on-write compatibility.
- Shared immutable storage.
- Avoidance of unnecessary copies.
- Cache-friendly representations.

Do not introduce per-object metadata unless required by an actual runtime guarantee.

### Acceptance Criteria

- All prohibited mutations are rejected or prevented.
- Aliasing cannot bypass sealing.
- Existing readonly behavior remains intact.
- Sealed data can use optimized immutable representations.
- No unnecessary runtime overhead is introduced.

---

# Phase S3 — Information-Flow Security

**Primary constructs:** `taint`, `sanitize`

**Objective:** Prevent untrusted information from reaching sensitive operations without appropriate validation.

### 3.1 Taint Model

Introduce a formal taint model with clearly defined states.

At minimum, distinguish:

- Trusted data.
- Untrusted data.
- Validated data.
- Contextually validated data.

Do not treat sanitization as a universal operation that makes data safe for every possible use.

### 3.2 Taint Sources

Support trusted declarations of untrusted input sources, including:

- Network input.
- Filesystem input.
- User input.
- Sensor input.
- Environment variables.
- External process output.
- FFI-returned values.
- Deserialized data.
- External device communication.

Do not blindly taint every value returned by every function. Source classification must be explicit and composable.

### 3.3 Taint Propagation

Track taint through:

- Assignments.
- Function arguments and returns.
- Structs and aggregates.
- Arrays and containers.
- References and views.
- Generic types.
- Closures and callbacks.
- Module boundaries.
- FFI boundaries.

The implementation must correctly handle field-sensitive and aggregate-sensitive propagation where practical.

### 3.4 Sanitization

Implement validation-aware sanitization.

Examples include:

- Integer range validation.
- String encoding validation.
- Path validation.
- Numeric conversion.
- Protocol validation.
- Command argument validation.

A value validated for one context must not automatically become trusted for unrelated contexts.

### 3.5 Sensitive Sinks

Establish sink policies for:

- Memory-write operations.
- Resource identifiers.
- Array indices.
- Filesystem paths.
- Network destinations.
- Process execution.
- Security-sensitive control flow.
- Cryptographic operations.

### 3.6 Performance

Taint tracking should primarily be a compile-time operation.

Avoid runtime taint metadata for ordinary values unless a specific dynamic security requirement demands it.

Use efficient type qualifiers and semantic propagation instead of unnecessary object headers or hidden allocations.

### Acceptance Criteria

- Taint cannot disappear through ordinary assignments or function calls.
- Invalid sanitization is rejected.
- Aggregate propagation works correctly.
- FFI boundaries require explicit trust declarations.
- False negatives and false positives are tested.
- Optimized builds preserve information-flow guarantees.

---

# Phase S4 — Capability-Based Authority System

**Primary constructs:** `capability`, `requires`

**Objective:** Establish least-privilege resource access as a language-level property.

### 4.1 Capability Model

Define capabilities as explicit authority to perform operations.

Initial resource categories should include:

- Filesystem access.
- Network access.
- Process execution.
- Environment access.
- Device access.
- Sensor access.
- Actuator access.
- Cryptographic key access.
- Protected storage access.
- System configuration access.

The initial list must be extensible without requiring language grammar changes for every new capability.

### 4.2 Compiler Enforcement

Implement:

- Module-level capability declarations.
- Function-level capability requirements.
- Capability-aware call checking.
- Transitive requirement analysis.
- Capability propagation.
- Capability attenuation.
- Generic-function compatibility.
- FFI capability boundaries.

A module without filesystem authority must not gain filesystem access merely because the runtime exposes filesystem APIs.

### 4.3 Runtime Enforcement

Provide resource mediation where appropriate.

Compile-time checking alone is not a sandbox.

The runtime and platform layer must enforce restrictions where a module boundary or deployment security boundary requires actual isolation.

### 4.4 Security Optimization

- Resolve statically known capabilities at compile time.
- Avoid repeated runtime checks when authority is already established.
- Use efficient capability representations.
- Avoid global mutable permission registries.
- Preserve explicit revocation and lifetime semantics where supported.

### Acceptance Criteria

- Unauthorized capability use is rejected.
- Capability attenuation cannot increase authority.
- External calls cannot silently bypass capability checks.
- Runtime enforcement works at supported isolation boundaries.
- Capability checking adds minimal overhead.

---

# Phase S5 — Confidentiality and Secret Management

**Primary construct:** `secret`

**Objective:** Make secret handling an enforceable part of the language's type, ownership, and information-flow systems.

### 5.1 Secret Classification

Introduce `secret` as a confidentiality qualifier.

Example (pseudocode; follow what is actually supported):

```nirqba
secret let api_key = load_key();
secret var session_token: [16]u8 = generate_token();
```
The example does not authorize implementing unsupported syntax structure right into the compiler. Do not implement it like literally. This is just an idea.
A secret value must retain its classification through:

- Assignments.
- Function calls.
- Returns.
- References.
- Aggregates.
- Containers.
- Generic types.
- Closures.
- FFI interactions.

The compiler must prevent unauthorized disclosure.

### 5.2 Disclosure Restrictions

By default, secret values must not be:

- Printed.
- Logged.
- Serialized into ordinary output.
- Included in ordinary debugging output.
- Exposed through error messages.
- Passed into functions that do not accept secret data.
- Returned through unprotected interfaces.

Explicit disclosure must require a deliberate, type-checked boundary with clearly defined semantics.

### 5.3 Secret Ownership

Integrate secrets with HMMM/CDMM.

Establish:

- Ownership-aware secret lifetimes.
- Controlled borrowing.
- Secret movement.
- Restricted copying.
- Temporary-value handling.
- Destruction semantics.
- Compatibility with deterministic allocation.

Avoid hidden copies of secret data.

Where copying is unavoidable, document and enforce the resulting lifecycle.

### 5.4 Memory Protection

Provide a secure-storage abstraction with clearly defined guarantees.

Investigate:

- Memory locking where supported.
- Protected allocation.
- Page isolation.
- Dump exclusion where supported.
- Hardware-backed memory protection.
- Register and temporary-storage handling.

Do not claim that ordinary encryption automatically protects decrypted process memory.

### 5.5 Performance

- Compile-time confidentiality tracking.
- No unnecessary per-object metadata.
- Zero-copy secret borrowing where safe.
- Efficient secure storage.
- Avoid unnecessary serialization and copying.
- Hardware acceleration when available.

### Acceptance Criteria

- Secret classification survives supported data transformations.
- Unauthorized disclosure is rejected.
- Debugging and logging cannot accidentally expose secrets.
- Ownership and destruction are deterministic.
- Platform-specific protections are accurately reported.

---

# Phase S6 — Secure Memory Lifecycle and Zeroization

**Primary construct:** `zeroize`

**Objective:** Provide reliable, ownership-aware destruction of sensitive memory.

### 6.1 Zeroization Semantics

Example:

```nirqba
secret let key = load_key();

use_key(key);

zeroize key;
```

The actual syntax and movement rules must be finalized against Nirqoba's ownership system.

After zeroization, the consumed value must not be used again.

### 6.2 Compiler Implementation

Implement:

- Zeroization AST and TIR representation.
- Ownership-state transition.
- Use-after-zeroize diagnostics.
- Destruction-path analysis.
- Exception and early-return handling.
- Optimization barriers.
- Secure destruction integration.

### 6.3 Runtime Implementation

Provide platform-appropriate non-elidable erasure mechanisms.

Investigate:

- Compiler-resistant zeroization.
- Register temporary handling.
- Stack storage.
- Heap allocations.
- Secure allocator integration.
- Sensitive buffer destruction.
- Partial initialization.
- Failure-path cleanup.

A normal `memset` must not be assumed sufficient.

### 6.4 HMMM/CDMM Integration

Secure memory must follow the existing ownership model.

Requirements:

- Deterministic release.
- No accidental GC dependence.
- Explicit allocator contracts.
- Secret-aware allocation and destruction.
- Defined handling of arena and pool allocations.
- No silent reuse of sensitive memory without appropriate clearing.

### 6.5 Security Verification

Test generated machine code where necessary to establish that erasure operations survive optimization.

Document limitations involving caches, registers, physical remanence, and hardware behavior.

### Acceptance Criteria

- Zeroization cannot be optimized away.
- Consumed values cannot be reused.
- Destruction paths are covered.
- Secure allocations are correctly released.
- HMMM/CDMM behavior is tested.
- Generated-code tests verify the required erasure behavior.

---

# Phase S7 — Real-Time Execution Contracts

**Primary constructs:** `budget`, `deadline`

**Objective:** Make bounded execution and resource consumption expressible and verifiable.

### 7.1 Execution Contracts

Use separate concepts:

- `budget`: maximum permitted execution or resource cost.
- `deadline`: required completion time.

Illustrative syntax:

```nirqba
budget(5ms)
deadline(10ms)
function control_loop() {
    // ...
}
```

The final grammar must be validated against existing Nirqoba syntax.

### 7.2 Compiler Analysis

Implement:

- Bounded-loop analysis.
- Recursion analysis.
- Call-graph analysis.
- Effect propagation.
- Allocation analysis.
- Blocking-operation detection.
- Unbounded-operation rejection.
- Target-specific cost estimation.

### 7.3 Function Effects

Establish an effect model for operations that may:

- Allocate memory.
- Trigger GC.
- Block.
- Perform I/O.
- Acquire locks.
- Wait for external resources.
- Execute unbounded work.
- Invoke unknown external code.

Effect information must propagate through function calls and generic abstractions.

### 7.4 Memory and Runtime Integration

Integrate execution contracts with HMMM/CDMM.

Critical sections must be able to reject operations that introduce unpredictable allocation, collection, or synchronization behavior.

### 7.5 WCET Support

Provide target-specific analysis where supported.

Clearly distinguish:

- Statically bounded operations.
- Statically verified execution bounds.
- Estimated execution costs.
- Measured execution times.
- Hardware-dependent guarantees.

Never claim universal WCET proof from a source-level annotation.

### Acceptance Criteria

- Unbounded operations are rejected where prohibited.
- Execution contracts propagate across calls.
- GC and blocking behavior are controlled.
- Target-specific limitations are documented.
- Runtime overhead remains predictable.

---

# Phase S8 — Fault Tolerance and Redundant State

**Primary abstraction:** `tmr<T>`

**Objective:** Provide optional fault-tolerant state representations for critical systems.

### 8.1 Type Design

Illustrative syntax as pseucode (follow what is actually supported):

```nirqba
let command: tmr<i32> = compute_command();
```

TMR must be a type-level facility rather than a simplistic variable modifier.

### 8.2 Redundant Representation

Implement:

- Independent replicas.
- Replicated writes.
- Majority voting.
- Disagreement detection.
- Fault reporting.
- Recovery policies.
- Defined behavior when voting cannot produce a valid result.

### 8.3 Compiler Requirements

Prevent optimizations from collapsing independent redundant computations or storage.

However, do not blindly execute side-effecting functions multiple times.

Separate initialization from redundant state representation.

### 8.4 Fault Model

Document:

- Supported fault assumptions.
- Single-event upset behavior.
- Common-mode failure limitations.
- Voting logic reliability.
- Memory corruption assumptions.
- Hardware dependencies.

Investigate stronger redundancy strategies where TMR alone is insufficient.

### 8.5 Performance

TMR is inherently more expensive.

Keep it opt-in, and optimize:

- Replica layout.
- Voting operations.
- Cache behavior.
- Memory alignment.
- Write amplification.
- Recovery paths.

### Acceptance Criteria

- Replica disagreement is detected.
- Voting behavior is deterministic.
- Compiler optimizations preserve redundancy.
- Side effects are not duplicated accidentally.
- Fault-model limitations are documented.

---

# Phase S9 — Cryptography and Secure Communication

**Module:** `crypto`

**Objective:** Establish a trusted cryptographic standard-library module that provides safe, modern, composable security abstractions.

**Important language-design rule:** Nirqoba does not use scope-resolution syntax such as `crypto::secure_channel`.

Modules follow Nirqoba's ordinary import and name-resolution system.

### 9.1 Module Interface

Illustrative syntax:

```nirqba
import crypto

let channel = secure_channel<int16>(config);
```

Imported symbols must be resolved through the existing module and import system.

Do not introduce a second namespace or scope-resolution mechanism specifically for cryptography.

The example is a proposed interface, not a claim that these APIs already exist.

### 9.2 Cryptographic Foundations

The module should provide carefully designed abstractions for:

- Cryptographically secure random-number generation.
- Hashing.
- Message authentication.
- Authenticated encryption.
- Digital signatures.
- Key derivation.
- Key management.
- Secure communication.
- Certificate validation where applicable.
- Cryptographic encoding and decoding.

Prioritize established, standardized algorithms and protocols.

Do not create proprietary cryptographic algorithms as substitutes for reviewed standards.

### 9.3 Secure Channels

The `secure_channel<T>` abstraction must support:

- Authenticated encryption.
- Confidentiality.
- Message integrity.
- Replay protection.
- Nonce discipline.
- Session lifecycle.
- Key rotation where applicable.
- Secure failure handling.
- Resource and capability restrictions.

The generic type must have clearly defined serialization and wire-format behavior.

Never assume that a generic type parameter automatically guarantees a safe network protocol.

### 9.4 Key Management

Provide abstractions for:

- In-memory keys.
- Hardware-backed keys where supported.
- Operating-system keystores.
- Key generation.
- Key derivation.
- Key rotation.
- Key destruction.
- Key access authorization.

Integrate key access with the capability system and `secret` semantics.

### 9.5 Cryptographic Implementation

Use independently reviewed implementations and established cryptographic libraries where appropriate.

Nirqoba should own the language-facing module, interfaces, safety guarantees, integration, and portability layer.

Do not silently replace an unavailable secure implementation with an insecure fallback.

### 9.6 Side-Channel Resistance

Investigate:

- Constant-time operations.
- Timing leakage.
- Cache behavior.
- Secret-dependent branching.
- Secret-dependent memory access.
- Compiler transformation risks.

Cryptographic operations must have explicit constant-time guarantees where applicable.

### 9.7 Performance

Prioritize:

- Hardware acceleration.
- Efficient buffer management.
- Zero-copy interfaces where safe.
- SIMD acceleration where appropriate.
- Reduced allocations.
- Efficient key and session lifetimes.
- Portable optimized fallbacks.

### Acceptance Criteria

- Cryptographic interfaces follow established standards.
- Test vectors pass.
- Invalid authentication is rejected.
- Replay protection works.
- Secret handling integrates with the language.
- Hardware acceleration preserves identical security semantics.
- No insecure automatic downgrade exists.

---

# Phase S10 — Structured Auditing and Tamper Evidence

**Abstractions:** Audit event declarations and audit recording APIs.

**Objective:** Provide reliable security event recording with integrity verification and predictable resource consumption.

### 10.1 Event Schema

Illustrative syntax:

```nirqba
audit event SensorCalibration {
    sensor_id: u32;
    old_value: i32;
    new_value: i32;
}
```

### 10.2 Recording Interface

Illustrative usage as pseudocode (follow what is acttually supported):

```nirqba
audit::record(SensorCalibration {
    sensor_id: id,
    old_value: previous,
    new_value: current
});
```

The exact call syntax must follow the existing module system. The example does not authorize introducing `::` scope resolution. Imported auditing functions should use ordinary Nirqoba name resolution.

### 10.3 Integrity Architecture

Implement:

- Cryptographic hash chaining.
- Monotonic sequence numbers.
- Record integrity verification.
- Checkpoint anchoring.
- Tampering detection.
- Persistence integration.
- Defined recovery behavior.

Hash chaining alone must not be described as protection against an attacker who can rewrite the entire storage history.

### 10.4 Real-Time Support

Implement:

- Preallocated buffers.
- Bounded recording operations.
- Explicit overflow policies.
- Nonblocking modes where required.
- Defined failure behavior.
- Secure storage integration.

### Acceptance Criteria

- Records can be independently verified.
- Sequence manipulation is detectable.
- Tampering is detected under the documented threat model.
- Buffer exhaustion has explicit behavior.
- Real-time recording has bounded resource requirements.

---

# Phase S11 — Build, Supply-Chain and Artifact Security

**Objective:** Extend Nirqoba security beyond source-code execution to the entire software development and distribution lifecycle.

This phase must establish foundations for secure Nirqoba applications and the future Altair ecosystem.

### 11.1 Dependency Integrity

Support:

- Dependency identity verification.
- Version integrity.
- Cryptographic checksums.
- Dependency provenance.
- Trusted-source configuration.
- Tampering detection.
- Vulnerability reporting.

### 11.2 Build Integrity

Investigate:

- Reproducible builds.
- Deterministic compilation.
- Compiler artifact verification.
- Toolchain integrity.
- Build input recording.
- Dependency integrity during compilation.

### 11.3 Artifact Security

Provide infrastructure for:

- Signed build artifacts.
- Signature verification.
- Secure distribution.
- Artifact provenance.
- Integrity manifests.
- Trusted release verification.

### 11.4 Compiler Security

Treat the Nirqoba compiler itself as security-critical infrastructure.

Investigate:

- Malformed source handling.
- Parser robustness.
- Compiler crash resistance.
- Untrusted module handling.
- Intermediate representation validation.
- Optimization correctness.
- Build-time code execution risks.

### Acceptance Criteria

- Dependencies can be integrity-verified.
- Build artifacts can be authenticated.
- Build inputs are traceable.
- Reproducibility is tested.
- Malformed inputs do not compromise compiler stability.

---

# Phase S12 — Security Integration, Adversarial Testing and Hardening

**Objective:** Validate the complete architecture as one integrated security system.

Completing individual phases does not automatically establish that the combined system is secure.

### 12.1 Cross-Feature Testing

Test interactions between:

- `secret` and `taint`.
- `secret` and `zeroize`.
- `seal` and `readonly`.
- `capability` and FFI.
- `deadline` and HMMM/CDMM.
- `budget` and dynamic operations.
- `tmr<T>` and compiler optimizations.
- `crypto` and secret ownership.
- Auditing and real-time constraints.
- Secure channels and capability enforcement.

### 12.2 Adversarial Testing

Introduce hostile test programs designed to bypass security guarantees.

Test:

- Invalid pointer access.
- Ownership violations.
- Use-after-free.
- Secret disclosure.
- Taint bypasses.
- Capability escalation.
- Unsafe FFI behavior.
- Invalid cryptographic parameters.
- Replay attacks.
- Malformed serialized data.
- Zeroization failures.
- Compiler optimization regressions.
- Audit tampering.
- Resource exhaustion.

### 12.3 Fuzzing

Establish fuzzing infrastructure for:

- Lexer and parser.
- Type checker.
- Module resolver.
- TIR validation.
- Runtime APIs.
- Serialization.
- Cryptographic interfaces.
- Secure-channel parsing.
- Audit record verification.

Use sanitizers and memory diagnostics in compiler and runtime testing.

### 12.4 Formal Methods

Apply formal verification selectively where the security benefit justifies the engineering cost.

Prioritize:

- Ownership and lifetime invariants.
- Capability attenuation.
- Taint propagation.
- Zeroization state transitions.
- Cryptographic protocol state machines.
- TMR voting logic.
- Security-sensitive compiler transformations.

Use property-based testing and model checking where full formal proofs are impractical.

### 12.5 Performance Hardening

Security and performance must be tested together.

Measure:

- Compilation overhead.
- Runtime overhead.
- Memory overhead.
- Allocation counts.
- Branching overhead.
- Cryptographic throughput.
- Secure-channel latency.
- Zeroization cost.
- Taint-analysis compile-time cost.
- Capability-check overhead.
- Real-time execution variance.

Compare against equivalent carefully implemented C, C++, Rust, and established cryptographic libraries where meaningful.

Do not compare unrelated workloads or use misleading aggregate security scores.

### Acceptance Criteria

- All security phases pass integration testing.
- No known critical security regression remains unresolved.
- Security checks survive optimization.
- Performance overhead is measured and documented.
- Adversarial tests are reproducible.
- Security guarantees and limitations are published.
- The implementation is ready for independent security review.

---

# 4. Global Compiler Architecture Requirements

Every security feature must integrate correctly with the existing Nirqoba compiler pipeline.

| Component | Security responsibility |
|---|---|
| Lexer | Recognize approved security syntax |
| Parser | Construct correct security-aware AST nodes |
| Sema | Enforce types, ownership, taint, authority, and execution contracts |
| TIR | Preserve explicit security semantics |
| MLIR | Lower security operations without weakening guarantees |
| LLVM | Preserve required operations and emit correct target-specific instructions |
| Runtime | Implement security-sensitive operations |
| Standard Library | Expose safe, composable abstractions |

## 4.1 Security-Aware Intermediate Representation

Do not represent security-critical operations as ordinary calls when doing so would allow important semantics to disappear.

Establish explicit representations for operations requiring special compiler treatment.

Examples:

- Secret disclosure boundaries.
- Zeroization.
- Taint transitions.
- Capability checks.
- Verification.
- Redundant storage.
- Constant-time operations.

Each representation must have defined lowering behavior.

## 4.2 Optimization Preservation

Security-aware optimizations must preserve observable security semantics.

Investigate:

- Dead-store elimination.
- Common subexpression elimination.
- Function inlining.
- Loop transformations.
- Memory promotion.
- Scalar replacement.
- Alias analysis.
- Link-time optimization.
- Cross-module optimization.

Pay particular attention to zeroization, constant-time operations, redundant state, and verification.

Never disable broad compiler optimization globally merely to preserve one security property. Use narrowly scoped, documented compiler mechanisms.

## 4.3 Security Diagnostics

Provide useful diagnostics explaining:

- What guarantee was violated.
- Which operation caused the violation.
- Which data or capability was involved.
- Where the relevant value originated.
- What safe alternatives exist.
- Whether the violation is statically proven or conservatively inferred.

Diagnostics must remain actionable without exposing secret values.

---

# 5. Global Performance Engineering Requirements

Performance is not a final cleanup activity. It is part of the design and implementation of every phase.

## 5.1 Zero-Cost Where Possible

Prefer:

- Compile-time checks.
- Static capability resolution.
- Compile-time taint propagation.
- Ownership-based lifetime management.
- Immutable shared storage.
- Static verification.
- Efficient typed abstractions.

Avoid:

- Unnecessary runtime metadata.
- Hidden allocations.
- Repeated authority checks.
- Unnecessary copying.
- Global locks.
- Unbounded runtime registries.
- Excessive indirection.

## 5.2 Memory Efficiency

All implementations must consider:

- Object size.
- Alignment.
- Cache locality.
- Allocation frequency.
- Temporary allocations.
- Buffer reuse.
- Memory fragmentation.
- Secure destruction costs.

Preserve HMMM's low-overhead design principles.

## 5.3 CPU Efficiency

Investigate:

- Branch prediction.
- SIMD.
- Hardware acceleration.
- Instruction selection.
- Inlining.
- Vectorization.
- Cache-friendly data layouts.
- Efficient atomic operations.

## 5.4 Performance Regression Policy

Every meaningful security subsystem should have benchmarks.

For each optimization:

1. Establish a baseline.
2. Measure the proposed change.
3. Test security equivalence.
4. Measure memory and execution costs.
5. Reject optimizations that weaken guarantees.
6. Document unavoidable overhead.

Do not accept performance claims without reproducible measurements.

---

# 6. Global Development and Agent Instructions

These rules apply throughout the entire security initiative.

## 6.1 Repository Discipline

- Inspect the actual repository before implementing anything.
- Follow existing project architecture and agent instructions.
- Do not overwrite protected documentation.
- Do not duplicate existing functionality.
- Do not assume proposed syntax is already implemented.
- Preserve `.nrqba` as the source extension.
- Update `VERSION_LOG_v2.md` when an actual version-log update is required.
- Security initiative completion does not automatically trigger a language version bump.

## 6.2 Git Discipline

- Use atomic, meaningful commits.
- Follow GitHub commit conventions.
- Do not use AI co-author trailers.
- Keep unrelated changes separate.
- Do not commit broken intermediate states.
- Ensure the relevant test suite is green before concluding a phase.
- Never hide failed tests or weaken existing tests to obtain a green result.

## 6.3 Implementation Discipline

For every micro-phase:

1. Inspect existing implementation.
2. Identify missing foundations.
3. Document the technical approach.
4. Implement the smallest coherent unit.
5. Add positive and negative tests.
6. Run regression tests.
7. Inspect generated code where security semantics require it.
8. Benchmark performance-sensitive paths.
9. Review security implications.
10. Commit the completed work.

If a prerequisite is missing, implement it as an explicit prerequisite task rather than introducing a temporary external workaround.

## 6.4 Documentation

Every completed feature must document:

- Syntax.
- Semantics.
- Type-system behavior.
- Ownership behavior.
- Runtime behavior.
- Compiler enforcement.
- Platform support.
- Performance implications.
- Security guarantees.
- Known limitations.
- Examples.
- Negative examples.

Do not document unimplemented behavior as completed functionality.

---

# 7. Final Security Completion Standard

Nirqoba V2 Security must not be declared complete merely because all planned syntax has been implemented.

The initiative is complete only when the following conditions are satisfied:

### Language
- Security constructs have stable semantics.
- Type-system enforcement is operational.
- Information-flow restrictions work.
- Unsafe boundaries are explicit.
- Ownership and confidentiality interact correctly.

### Compiler
- Security semantics survive every supported compilation stage.
- Optimizations preserve guarantees.
- Diagnostics correctly identify violations.
- Adversarial compiler tests pass.

### Runtime and Standard Library
- Secret lifecycle operations work.
- Secure communication interfaces are implemented.
- Capability enforcement works at supported boundaries.
- Audit and fault-tolerance facilities behave according to specification.

### Memory
- HMMM/CDMM integration is verified.
- Sensitive allocations have defined lifetimes.
- Zeroization is non-elidable.
- Unnecessary memory overhead is avoided.

### Real-Time
- Execution contracts are meaningful.
- Unbounded operations are identified.
- Supported guarantees are target-specific and documented.
- Runtime behavior is measured.

### Supply Chain
- Dependency and artifact integrity are supported.
- Build provenance is traceable.
- Reproducibility is tested.

### Independent Validation
- Adversarial tests are reproducible.
- Critical security properties have independent verification.
- No known critical vulnerability remains unresolved.
- Security limitations are explicitly published.

---

# 8. Long-Term Security Ambition

The long-term objective is to make Nirqoba a serious contender for security-sensitive systems programming.

The ambition is not to claim an arbitrary numerical superiority over every existing language.

It is to demonstrate superiority through measurable engineering outcomes:

- Stronger enforceable language-level guarantees.
- Smaller classes of expressible vulnerabilities.
- More predictable runtime behavior.
- Better integration of memory safety and confidentiality.
- More reliable cryptographic abstractions.
- Lower unnecessary security overhead.
- Better compiler-enforced authority isolation.
- Reproducible security validation.
- Independently reviewable implementation quality.

Nirqoba should be designed so that developers can build secure applications without constantly fighting the language, while developers who need low-level control can still access it through explicit, auditable boundaries.

**The final standard: Security must be built into the language, preserved by the compiler, enforced by the runtime, supported by the standard library, and validated through evidence.**

This initiative is part of Nirqoba V2.0. Its phases are independent of release numbering, and completion must be determined by implementation quality and verifiable acceptance criteria rather than the passage of time or version increments.