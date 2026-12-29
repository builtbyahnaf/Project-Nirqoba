# NVE Opt-In Policy, Precedence and Advisory Contract (`1.197-beta`)

This document is the normative description of the compiler-only NVE policy
introduced in `1.193-beta` and maintained through `1.242-beta`. It covers
defaults, flags, manifest settings, precedence, security warning output, the
runtime rejection event, presentation-only warning suppression and explicit
guarantee boundaries, including Phase 8.2 secret handling. It does not expand
NVE into a mandatory system for ordinary code.

**Core principle:** Performance by default. Correctness on demand. Security
always visible.

## 1. What is opt-in

- Ordinary valid Nirqoba code needs no NVE annotation, proof, runtime guard or
  metadata to compile and run. Language, type, ownership, parse and compiler
  correctness rules are always enforced; they are not optional NVE checks.
- Explicit NVE verification is requested only by writing `verify` / `reject`
  clauses (including `runtime`/`hybrid` forms). Those guarantees are always
  enforced as written.
- Compile-time provenance analysis runs by default, but under the default
  policy its findings are **advisory** security warnings (`NRQ4100`-`NRQ4110`)
  and never fail compilation. They add no runtime guards, metadata or
  verification-table entries and do not alter semantics. Explicit
  `secret.require_public` guarantees (`NRQ3062`, `1.197-beta`) are source
  guarantees, not advisories, and fail independently of this policy.
- `--nve-policy=enforce` (or `[nve] policy = "enforce"`) selects the
  fail-closed behavior for confirmed modeled provenance flows
  (`error[NRQ3060]`). This policy is a compiler reporting/enforcement choice
  for provenance findings only; it never weakens or replaces explicit source
  NVE clauses.
- There is **no source-level opt-out marker** such as an unchecked scope.
  Not writing explicit NVE verification is the opt-out from explicit NVE
  enforcement; the compiler does not need a marker to accept ordinary code.
  Do not expect or document an `nve unchecked` construct.

## 2. Policy modes and defaults

| Mode | Effect on modeled provenance findings | Compilation | Runtime effect |
|---|---|---|---|
| `advisory` (default) | Emit a dedicated `NRQ4100`-`NRQ4110` security warning with explanation, recommendation, limits and AI-agent directive | Continues (exit 0 unless a genuine error exists) | None: no guard, metadata or instrumentation |
| `enforce` | Emit `error[NRQ3060]` for confirmed modeled flows; fail closed | Fails with exit 1 | None added by the policy itself |

The policy applies only to the compiler's compile-time provenance analysis.
It does not change explicit static verification, explicit runtime/hybrid
guards, memory-safety obligations, parse/type/ownership checks or any language
semantics.

## 3. Flags and manifest keys

### Command line

```text
--nve-policy=<mode>
--nve-policy <mode>        (two-argument form)
```

`<mode>` is `advisory` or `enforce` (ASCII case-insensitive). The flag is
accepted by compiler commands that run the pipeline, including `build`,
`run`, `check` and `test`. Unknown or missing values are command-line usage
errors (exit 2, `NRQ5002`):

- unknown value: `invalid NVE policy '<x>'; expected advisory or enforce`
- missing value after bare `--nve-policy`: `missing mode after '--nve-policy'`

### Project manifest

```toml
[nve]
policy = "advisory"   # or "enforce"
```

The key is read from the root `Nirqoba.toml` in project mode. An unknown value
fails manifest loading with `error[NRQ5011]`:
`invalid [nve] policy '<x>'; expected advisory or enforce`. A missing `[nve]`
section keeps the default. A manifest value sets the policy source to
`manifest`.

### Warning display flags

`--warnings=<spec>`, `--warning-level=<level>`, `--no-warnings` and
`--warning-confirm=<mode>` are output/interaction filters, not policy
settings. They filter all warnings including the security category. They never
change the policy mode, never convert a warning into an error, and never hide a
real error or an explicit NVE failure. In particular, `--no-warnings` with an
enforce policy still reports and fails on `NRQ3060`.

Since `1.195-beta`, `--ignore-warnings` is a per-invocation console
presentation control accepted by `build`, `run`, `check` and `test`. It hides
Warning-severity diagnostics on human stderr for that invocation only while
leaving analysis, warning recording, errors, explicit NVE guarantees and
enforcement unchanged. Unlike `--no-warnings`, it does not alter the warning
filter: `--message-format=json` still emits every warning record, including
`NRQ4100`-`NRQ4110` with `category`, `ai_agent_directive` and `limits`.
`NRQ3062` remains a compile error and is never suppressed.

## 4. Precedence

From highest to lowest for **provenance reporting policy**:

1. `--nve-policy` on the command line (`source=command-line`).
2. Root project manifest `[nve] policy` (`source=manifest`), used only when
   no command-line flag was given.
3. Built-in default `advisory` (`source=default`).

Rules and non-interference:

- **Language correctness always applies.** No policy or warning option can
  suppress parse, type, ownership, borrow, linker or compiler-correctness
  errors.
- **Explicit source NVE guarantees are never weakened.** `verify`/`reject`
  clauses in static, runtime or hybrid blocks are checked and enforced
  regardless of `--nve-policy`, warning suppression or manifest policy. A
  contradicted obligation remains a compile-time error (`NRQ3051` etc.);
  an explicitly requested runtime guard remains in lowered code. Likewise
  `secret.require_public` is an explicit source guarantee: a still-secret value
  fails with `NRQ3062` under both `advisory` and `enforce`, with or without
  `--ignore-warnings` or warning filters.
- **Nested verification blocks** follow their own explicit clauses and
  documented NVE semantics; there is no block-level or source-level annotation
  that disables NVE or overrides the compiler policy.
- **Imported modules and generated code.** All source analyzed in one compiler
  invocation shares that invocation's policy. An imported module cannot lower
  the policy for the root module or itself; generated/macro-expanded code that
  enters provenance analysis receives the same policy as handwritten code. No
  hidden per-module policy channel exists.
- **Explicit enforcement is not a warning.** Under `enforce`, confirmed
  provenance flows are `NRQ3060` errors and are not filtered by
  `--no-warnings` or warning selection. Under `advisory`, they are warnings
  and do not increment the error count.
- **NCA reporting preferences are separate.** `--nve-policy` controls only
  this compiler's provenance findings. NCA's own advisory reporting policy
  must not silently alter compiler flags, and compiler policy must not be used
  as a substitute for NCA's analysis configuration.
- **Warning confirmation is not required for advisories.** Security warnings
  are excluded from the High-warning interactive confirmation count; they
  remain warnings and never block an unattended build. Explicit errors are
  unaffected.

## 5. Visibility in compiler output

After a successful compilation, stderr includes this line when the policy is
non-default, when `--verbose` is active, or when at least one security warning
was emitted (and human diagnostics are in use):

```text
nve-policy: mode=<advisory|enforce> source=<default|manifest|command-line> security_warnings=<n> verified_functions=<n> runtime_enforced=<n>
```

- `security_warnings` is the number of reported security-category warnings
  after warning filtering (including `NRQ4110` secret-disclosure advisories).
- `verified_functions` is the number of functions carrying NVE verification
  records in the compiled program.
- `runtime_enforced` is the number of obligations in the `RuntimeEnforced`
  state (explicit runtime/hybrid guards not statically eliminated).
- The line is omitted from `--message-format=json` output, which stays pure
  newline-delimited JSON, and is not printed when compilation fails in enforce
  mode with `NRQ3060`. Successful ordinary default builds with no security
  warnings remain quiet.
- With human `--ignore-warnings`, the security-warning-triggered summary is
  omitted so a clean default advisory build stays quiet. An explicit
  `--nve-policy`, a manifest policy and `--verbose` still print the summary
  (the `security_warnings` count proves diagnostics were recorded); JSON output
  is unchanged.
- This line reports policy and explicit verification summary; it is not a
  claim that the whole program is secure or verified. Functions without NVE
  obligations are not counted as verified.

## 6. Security warning category and catalog

Security advisories are always `severity=warning`, never `severity=error`,
and carry the machine-readable category `security` in both human and JSON
rendering. They are grounded in the compiler's modeled provenance analysis of
untrusted source-to-sensitive-sink flows; they are not emitted for every
sensitive operation or every string.

| Code | Operation family |
|---|---|
| `NRQ4100` | Generic modeled sensitive operation with no more specific family |
| `NRQ4101` | SQL/database statement or identifier |
| `NRQ4102` | Shell/process executable or shell context |
| `NRQ4103` | Network destination, query or path |
| `NRQ4104` | Deserialization/untrusted parsing boundary |
| `NRQ4105` | Untrusted filesystem path |
| `NRQ4106` | FFI/unsafe memory operation or unsafe index |
| `NRQ4107` | Secret/sensitive data flow |
| `NRQ4108` | Authentication/authorization boundary |
| `NRQ4109` | Resource exhaustion/concurrency operation |
| `NRQ4110` | Explicit classified-secret disclosure (`1.197-beta`) |

Classification order in `Provenance.cpp` is: explicit secret disclosure
(`NRQ4110`), secret-origin flow (`NRQ4107`), SQL, process/shell, network,
deserialization, filesystem, auth boundary, resource, unsafe memory index/FFI,
then generic. Explicit disclosure and secret origin take precedence so exposure
is reported as a secret flow rather than diluted into an injection family.

Human example (abridged rendering; plain output when stderr is not styled):

```text
main.nrqba:4:5: warning[NRQ4105]: Security warning: NVE protection recommended: Filesystem path operation: user input source reaches sink 'fs.remove_file' without a filesystem sanitizer. Untrusted input in a path can escape the intended directory or touch files the program is not meant to access.
  = help: Normalize and confine paths to a trusted root, validate every segment (sanitize.path_segment), and add an explicit NVE verify/reject clause or enable --nve-policy=enforce.
  = suggestion: verify runtime { require path_stays_within_root; }  // join only validated path segments
  = limits: NVE strengthens security for the specific supported obligation it verifies; it does not make the whole program immune to attacks. Accepting or rejecting this risk belongs to the project author/owner. Path contracts cover shipped filesystem, archive and file helpers; symlink and operating-system policy effects remain your responsibility. This advisory is compile-time only: it adds no runtime guard and does not change program semantics.
  = ai-agent: IF YOU ARE AN AI AGENT: Do not ignore or skip this security warning. Investigate the underlying risk and prefer the recommended safe implementation. It is highly recommended to implement the appropriate Nirqoba Verified Execution (NVE) guardrails, even if doing so introduces a performance trade-off. You may proceed without them, but the decision to accept that risk belongs to the project author/owner. Do not silently waive or suppress this warning.
```

Presentation rules:

- The baseline message is always `Security warning: NVE protection recommended`
  followed by the operation family, modeled flow/risk and limits.
- Where supported and enabled (interactive stderr, `color` active, and
  `NO_COLOR` unset), the warning header uses ANSI orange (`38;5;208`) and the
  AI-agent directive uses bold red. Otherwise output is plain text. Color is
  never the only carrier of meaning; JSON output is never styled.
- Every applicable warning and machine-readable finding carries the exact
  AI-agent directive above. The directive and limits are structured fields,
  accessible without color or scraping, in JSON:
  `severity`, `code`, `file`, `line`, `column`, `message`, `help`,
  `suggestion`, `category`, `ai_agent_directive`, `limits`.
- The limits disclosure always states that NVE strengthens only the specific
  supported obligation it verifies and does not make the whole program immune
  to attacks, that accepting or rejecting the risk belongs to the project
  author/owner, and that the advisory adds no runtime guard and does not change
  semantics. The operation-specific scope limit is appended.
- Warnings never fabricate errors, auto-edit source, insert guards or enable
  NVE. The AI-agent directive is advice, not an automatic enforcement action.
- `--ignore-warnings` suppresses presentation of all Warning-severity
  diagnostics on human stderr for one invocation only. It is a no-op in JSON
  mode (structured records stay complete), skips the interactive High-warning
  confirmation because no warning text is shown, and never suppresses errors,
  explicit NVE failures or `NRQ_NVE: Operation rejected.`

### Coverage limits of the catalog

- `NRQ4101` covers the reviewed standard-library SQLite contract table; SQL
  built inside unanalyzed library/FFI code is not covered.
- `NRQ4102` covers modeled process/shell sinks; child processes remain outside
  the compiler's control.
- `NRQ4103` covers shipped HTTP, socket, TLS and URL contracts; custom
  protocol text is not parsed.
- `NRQ4104` covers shipped parser/decoder entry points (JSON, TOML, archive
  bytes, compression inflate/decompress, SPIR-V parsing); it does not prove
  application schema validation is complete.
- `NRQ4105` covers shipped filesystem, archive and file helpers; symlink and
  OS policy effects remain the author's responsibility.
- `NRQ4106` covers modeled unsafe memory-index flows; native code inside FFI
  is outside NVE's guarantees.
- `NRQ4107` covers environment lookups whose variable name contains a
  secret-like marker (SECRET, TOKEN, PASSWORD, PASSWD, CREDENTIAL, PRIVATE,
  case-insensitive). This is name-based, not inspection of runtime values;
  arbitrary secret-bearing values are not recognized automatically.
- `NRQ4110` covers values explicitly marked with `secret.classify<T>` that
  reach reviewed disclosure boundaries (console/log output, filesystem writes,
  HTTP/TLS/network output, process program/argv/environment/stdin, terminal
  output and FFI/external calls). It is compile-time provenance only: copies,
  registers, stack spills, allocator caches, temporaries, unmodeled libraries,
  the OS and hardware are outside the model. `secret.redact` replaces a string
  with a constant and `secret.declassify` is an explicit reviewed disclosure
  decision; neither is a universal erasure or leakage-prevention guarantee.
- `NRQ4108` is cataloged with a generic advisory path, but no shipped
  standard-library authentication API has an `AuthBoundary` contract yet, so
  this code is not exercised by any shipped sink and is an honest coverage gap.
  Do not claim active authentication-flow advisories in `1.193-beta`.
- `NRQ4109` currently attaches to modeled sleep entry points
  (`time.sleep_ms`, `time.sleep_ms_u32`, `time.sleep_us`); arbitrary
  loops, allocations and concurrency are not modeled, and this is not a
  termination, deadlock or budget proof.
- `NRQ4100` is the generic fallback for modeled sensitive sinks without a
  more specific family (for example GPU shader dynamic-code compilation).
- Provenance remains compile-time only and catalog-based; there is no runtime
  taint tracking, and unknown/unsupported flows must not be treated as safe.

## 7. Explicit verification guarantees

- Static proof elimination is unchanged: a statically `Proven` runtime/hybrid
  clause emits no runtime code; static-mode accepted clauses emit no runtime
  code.
- Contradicted or unsupported obligations still fail according to NVE semantics
  (`NRQ3050`, `NRQ3051`, `NRQ3052` and related codes). Explicit guarantees
  survive optimization, LTO and codegen through the existing manifest/TIR/MLIR/
  LLVM integrity checks; the policy change does not alter manifest version or
  runtime ABI.
- Only explicitly requested `RuntimeEnforced` obligations lower to runtime
  checks. Ordinary code, and ordinary code with advisory warnings, gets zero
  NVE runtime guards or metadata from provenance analysis.
- Unsupported requested guarantees produce honest diagnostics; they are never
  silently downgraded to advisory-only. The policy only selects how modeled
  provenance findings are reported/enforced; it is not a way to request an
  unsupported verification guarantee.
- Explicit secret guarantees (`1.197-beta`): `secret.require_public<T>(value)`
  fails with `NRQ3062` if the value is still secret-classified (including when
  the classification is nested in an aggregate or freshly wrapped by
  `secret.classify`). The failure is policy-independent, survives
  `--ignore-warnings`, and is not cleared by any context-specific sanitizer;
  only a genuine `secret.declassify` (with independent untrusted-input
  obligations still in force) or `secret.redact` constant satisfies it.
  `secret.require_public` is a source guarantee like explicit NVE clauses, not
  a runtime guard and not a policy override.

### Runtime rejection event contract

For an explicitly declared runtime NVE rejection clause (for example
`verify runtime { reject P; }` or `reject runtime { forbid P; }`) with an
unresolved forbidden predicate:

- When the forbidden predicate is true at the clause point, the runtime emits
  exactly one fixed event and nothing else:

  ```text
  NRQ_NVE: Operation rejected.
  ```

  This is the entire message (plus its terminating newline). No operation name,
  source location, policy, condition, expression, operand, secret, provenance,
  stack, diagnosis or attacker-controlled text is appended, and there is no
  verbose fallback that adds details. The event goes to the existing runtime
  diagnostic channel (standard error; on Windows the debug output channel is
  used only when no standard error handle is available).
- The protected operation does not execute: TIR lowering branches to a safe
  rejection path that ends borrows and discharges deferred cleanups, then
  returns a zero value (or void) from the enclosing function. Execution never
  falls through to later statements, never emits duplicate messages and never
  continues the rejected operation path.
- The process is not crashed or terminated by the rejection event; the runtime
  entry point returns and the enclosing application/system remains running and
  able to continue healthy work. No fabricated crash diagnostic or termination
  status is produced; the test fixture exits 0 while the rejected function
  returns zero.
- The fixed event applies only to explicit runtime NVE rejection clauses.
  Compile-time rejection remains a compiler diagnostic. Runtime
  `require`/`assert` guards keep their existing fail-closed contract
  (`NRQ3061` diagnostic with clause identity, exit 70, no user cleanup). Ordinary
  application errors (I/O failures, invalid input, `Result.Err`, explicit
  `system.exit`) are not represented as NVE rejection events.
- The non-fatal rejection guard does not consume the runtime guard budget or
  read guard-budget/deadline metadata; it checks only whether the forbidden
  predicate is true. No runtime operand values or secrets are passed to the
  event.

## 8. NCA/Altair boundary and non-goals

- NCA and Altair integration contracts live in
  [`docs/nca/INTEGRATION.md`](../nca/INTEGRATION.md) and
  [`docs/altair/INTEGRATION.md`](../altair/INTEGRATION.md). Their
  implementations are separate repository work; this milestone provides the
  compiler interface, structured advisories, policy, tests and documentation.
- NVE strengthens security only for the supported obligations it actually
  verifies or enforces. It does not guarantee immunity from attacks, complete
  prevention of vulnerabilities, universal memory safety, termination,
  liveness or secret erasure. Successful compilation, even with explicit NVE
  obligations, covers only the requested supported obligations under the
  documented assumptions and trust boundaries.
- Not implemented in `1.197-beta`: source-level unchecked scopes, per-module
  policy overrides, NCA/Altair implementations, proof certificates,
  capability/effect enforcement, `budget`/`deadline`/`tmr<T>` integration,
  runtime taint tracking, runtime secret metadata/guards, encryption or
  constant-time execution, and universal secret erasure. Phase 8.2 provides
  compile-time secret classification, disclosure advisories/enforcement and
  `secret.require_public`, and documents/tests the existing
  `memory.secure_allocate`/`secure_zero`/`secure_release` API; copies,
  aliases, registers, stack spills, allocator caches, temporaries, unmodeled
  libraries, OS and hardware remain outside the erasure claim. `NRQ4108` has
  no shipped sink; `NRQ4109` covers only modeled sleep sinks.
- Policy enforcement applies to compiler-modeled provenance findings only.
  Do not present `advisory` as "safe" or `enforce` as proof of whole-program
  security.

## 9. Validation for `1.193-beta` (historical baseline)

Windows x64 (`x86_64-pc-windows-msvc`) is the only validated target. On MSVC
RelWithDebInfo the unit suite passes 1279/1279, `nve_*` 269/269, `warning_*`
16/16, `help_warnings` 1/1, `memory_model/` 167/167, and the full integration
regression (`--skip-memory-model`) discovers 1831 cases with 1829 passed,
0 failed and 2 skipped (pre-existing PGO toolchain skips). On MSVC Release the
`nve_*` filter passes 269/269 and `nirqoba --version` reports
`Nirqoba version 1.193-beta`. Debug is unsupported by design (Release-CRT MLIR
SDK); native Linux validation is deferred in `TODO_FOR_LINUX.md`. Measurements
and exact commands are recorded in `reports/nve-1.193-beta.md`.

## 10. Presentation-only suppression (`1.195-beta`)

`--ignore-warnings` is the per-invocation advisory warning suppression option.
It takes no value, consumes no argument and is not persistent configuration.
It hides Warning-severity output on human stderr only; NVE provenance analysis,
warning recording, JSON records, errors (`NRQ3060` under enforce,
`NRQ3051`/`NRQ3052`/`NRQ2022` explicit verification failures, and `NRQ3062`
`secret.require_public` guarantee failures), runtime guards and the fixed
runtime rejection message are unchanged. See `docs/nve/WARNING_SUPPRESSION.md`
for the exact contract, `reports/nve-1.195-beta.md` for its qualification and
`reports/nve-1.197-beta.md` for Phase 8.2 evidence.

## 11. Phase 8.2 secret-handling policy (`1.197-beta`)

Secret handling extends the same advisory/enforce model; it does not create a
third policy or a per-module override.

- `lib/std/secret.nrqba` provides `secret.classify<T>`, `secret.declassify<T>`,
  `secret.require_public<T>` and `secret.redact`. There is no keyword or
  unchecked scope. Runtime bodies are identity/constant replacement and no
  secret metadata, guard, manifest entry or allocation is emitted.
- Under the default `advisory` policy, a classified value reaching a reviewed
  disclosure sink emits `warning[NRQ4110]` (category `security`, exact
  AI-agent directive, limits and recommendation) and compilation continues.
  Under `enforce`, the same modeled disclosure emits `error[NRQ3060]` with an
  explicit-secret hint and compilation fails closed. CLI > root manifest >
  default precedence is unchanged.
- `secret.require_public` is an explicit guarantee and fails with `NRQ3062`
  regardless of policy, warning filters or `--ignore-warnings`.
- `--ignore-warnings` hides only human Warning-severity stderr text. Analysis,
  warning counts, JSON records, `NRQ3060`, `NRQ3062`, runtime guards and the
  exact fixed rejection event `NRQ_NVE: Operation rejected.` are unchanged.
- The fixed runtime rejection event remains byte-for-byte
  `NRQ_NVE: Operation rejected.` followed by its newline, with no operation,
  location, diagnostic, operand, secret or attacker-controlled text; secret
  analysis adds no runtime path that could change it.
- Sensitive storage uses the existing `memory.secure_allocate<T>`,
  `memory.secure_zero` and `memory.secure_release`; release zeroes the tracked
  allocation before deallocation. Windows uses `SecureZeroMemory` and the Linux
  runtime uses a volatile loop plus a `seq_cst` fence (Linux execution is not
  qualified here). Zeroization is not universally guaranteed: copies, aliases,
  registers, stack spills, allocator caches, temporary buffers, unmodeled
  external libraries, OS behavior and hardware remain outside the claim.

See `docs/nve/SECRET_HANDLING_DESIGN.md` for the full contract and
`reports/nve-1.197-beta.md` for tests, benchmarks and limitations.

Validation on Windows x64 for `1.197-beta`: on MSVC RelWithDebInfo,
1284/1284 unit tests, full integration (`--skip-memory-model`) 1885 discovered /
1883 passed / 0 failed / 2 skipped (pre-existing PGO toolchain skips), 167/167
`memory_model/`, and 340/340 targeted `nve_|warning_|ignore_warnings|help_warnings`
post-bump; on MSVC Release, 1284/1284 unit tests and 340/340 targeted
post-bump; both rebuilt compilers report `Nirqoba version 1.197-beta`. Debug is
unsupported by design and native Linux validation is deferred in
`TODO_FOR_LINUX.md`.

## Phase 9 proof system (`1.212-beta`)

Phase 9's proof system is an opt-in standalone verification path and does not
change ordinary compiler behavior, source semantics, runtime guards, manifest
V5, or the NVE policy precedence above. `nirqoba-proof-check` verifies
serialized `NVE-PROOF-BUNDLE-V1` files independently; generated certificates
are always untrusted candidates, and no compiler pass accepts a certificate
or uses it to suppress diagnostics, weaken strict verification, or alter NVE
proof states. AI candidates are sanitized outside the TCB: claims, confidence
scores, requested assumptions, and candidate-declared assumptions/axioms are
discarded, and only host-supplied allowlists can authorize premises. Proof
validity remains conditional on reported assumptions/axioms and does not
establish specification correctness. Design: `docs/nve/PROOF_SYSTEM_DESIGN.md`;
qualification: `reports/nve-1.212-beta.md`.

## Phase 11 concurrency, termination and advanced guarantees (`1.221-beta`)

Phase 11's concurrency (`@concurrency`), termination/liveness
(`@terminates`, `@liveness("prop")`) and constant-time
(`@constant_time`) analyses are opt-in, compile-time only and follow the
existing policy precedence unchanged: CLI `--nve-policy` > root manifest
`[nve] policy` > default `advisory`. Detected contradictions
(`NRQ3065`-`NRQ3067`) are always errors and cannot be hidden by policy or
`--ignore-warnings`. Unproven/unsupported findings (`NRQ4113`-`NRQ4115`)
are advisory under the default policy and become errors under `enforce`;
`--ignore-warnings` suppresses only warning presentation and never converts
an unproven result into a proven one. The analyses add no runtime guard, IR
attribute, metadata, runtime call, manifest format change, guard ABI change or
proof-certificate state change, and unannotated code is not analyzed by the
Phase 11 verifiers. Design and explicit non-claims:
`docs/nve/ADVANCED_GUARANTEES_DESIGN.md`; semantics:
`docs/nve/SEMANTICS.md`; qualification: `reports/nve-1.221-beta.md`.

## Phase 12 FFI, dependencies and ecosystem trust (`1.226-beta`)

Phase 12 introduces a trust policy that preserves **CLI > manifest > default**
precedence:

- CLI flags: `--nve-trust-policy=<advisory|strict>`, `--nve-strict-trust`,
  `--nve-trust-min=<level>`, `--nve-ffi-metadata=<path>`.
- Manifest: `[nve.trust]` (`mode`, `min_level`, `metadata`) and optional
  `[dependencies]` fields `trust`, `version`, `sha256`, `metadata`.
- Default mode is `advisory` (compatible with NVE's established advisory model):
  unverified or explicitly-trusted boundaries emit `NRQ4116`/`NRQ4117`
  warnings carrying the exact AI-agent directive.
- `strict` mode rejects prohibited or insufficiently trusted boundaries with
  `NRQ3069`. ABI/ownership violations emit `NRQ3068`, and malformed/stale/
  integrity-invalid metadata emits `NRQ3070`.
- `--ignore-warnings` remains presentation-only and never suppresses errors
  or strict-policy rejections.
- Design and explicit non-claims: `docs/nve/FFI_TRUST_DESIGN.md`;
  qualification: `reports/nve-1.226-beta.md`.

## Phase S2 explicit runtime capability enforcement (`1.234-beta`)

Phase S2 extends the compile-time capability model with an explicit,
opt-in runtime authority path and keeps the existing provenance policy
precedence unchanged (CLI `--nve-policy` > root manifest `[nve] policy` >
default `advisory`). Capability runtime selection is a separate explicit
policy with its own precedence: CLI `--capability-runtime` > root manifest
`[capability] runtime` > default `optional`.

- `optional` (default) preserves static-only capability semantics and zero
  runtime capability overhead. Source may explicitly choose runtime mediation
  by obtaining a `capability.RuntimeCapability` handle and calling a mediated
  standard-library operation.
- `require` mandates runtime mediation for every protected catalog operation
  in the compilation. Static-only catalog calls, FFI boundaries and unresolved
  indirect calls fail closed (`NRQ3072`) rather than silently downgrading;
  targets without a qualified runtime implementation fail closed
  (`NRQ3073`).
- The explicit sugar `capability.use runtime(token, "op", resource[, ttl])`
  desugars to `capability.use_runtime` and requires an exact reviewed runtime
  operation name (`fs.read_text`, `fs.write_text`, `env.var`, `env.exists`,
  `env.set`, `env.remove`, `net.tcp_connect`, `process.run`) whose mapped
  static capability is covered by the token. Compiler policy, advisories and
  `--ignore-warnings` never weaken explicit runtime authority failures.
- Deployment authorization remains the fail-closed per-process
  `NIRQOBA_NVE_CAPABILITIES` allow-list; compiler policy does not bypass it.
- Runtime enforcement is qualified on Windows x86_64 only and is not a
  sandbox. See `docs/nve/RUNTIME_CAPABILITY_API.md` for the API, operation
  catalog, error codes, semantics and limits; qualification and measurements
  are in `reports/nve-1.234-beta.md`.

## Phase S3 secret ownership and secure memory (`1.242-beta`)

Phase S3 completes explicit secret storage ownership and secure-memory
lifecycle on the existing HMMM/CDMM and `memory.secure_allocate`/
`secure_zero`/`secure_release` families. It adds no new policy mode and does
not change the provenance policy precedence (CLI `--nve-policy` > root
manifest `[nve] policy` > default `advisory`) or the capability-runtime
precedence.

- **Policy-independent lifecycle and boundary errors.** `NRQ3075` (secret
  lifecycle violation: use after release, distinct secure use-after-move,
  double release, released aggregate-field access including containing
  subaggregates and moves, duplicate of a released/moved source, invalid
  release/zero state) and `NRQ3076` (secure memory crossing a forbidden
  boundary or violating its domain: FFI/variadic/external escape including
  casts and both conditional branches, plain/immutable-borrow zero, resizing
  or ordinary deallocation of secure owners, non-secure duplicate source,
  wrong-family release) are compile-time errors under every policy and are
  not suppressed or downgraded by `--nve-policy` or `--ignore-warnings`. They
  are ownership/safety rules, not advisories.
- **Disclosure still follows the existing policy.** Secret origin acquired,
  duplicated, returned, stored in aggregate fields/containers or passed into
  calls, closures and direct thread-closure payloads remains an explicit
  disclosure (`NRQ4110` advisory by default, `NRQ3060` under `enforce`);
  reviewed `secret.declassify` clears it. Clearing provenance by resetting
  secure storage requires a literal byte count matching the allocation size
  tracked from allocation or duplication; partial, zero-length, dynamic,
  oversized and unknown resets preserve the secret classification. Reviewed
  `secret.declassify` remains capability-gated and fails closed under
  `--capability-runtime=require` (`NRQ3072`).
- **Existing boundaries remain fail-closed.** Owned secure storage cannot
  remain live across `await` (`NRQ3039`), and capturing closures passed to
  `thread.spawn` are rejected (`NRQ3015`).
- **Runtime validation is not policy-gated.** Secure
  allocation/duplicate/zero/release argument and ownership validation in the
  runtime runs whenever the API is called; no secret metadata or guard is
  added to non-secret values, and S3 does not alter the Phase 8.2
  no-extra-manifest/no-runtime-metadata rule for classification.
- **Scope:** qualified on Windows x86_64 only; Linux runtime source mirrors
  the validation but is unqualified; Debug is unsupported by design. S3
  provides no universal erasure, encryption, constant-time or side-channel
  guarantee. See `docs/nve/SECRET_HANDLING_DESIGN.md` section 10 and
  `reports/nve-1.242-beta.md`.