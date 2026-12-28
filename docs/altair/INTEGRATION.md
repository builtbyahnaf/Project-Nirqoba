# Altair Integration Contract: NVE Advisories and Enforcement

**Status:** Integration contract for Nirqoba `1.197-beta` (introduced in
`1.193-beta`, extended with `NRQ4110` in `1.197-beta`). Altair itself is a
separate repository and is not modified by this milestone; a copy of this
document belongs in Altair's `docs/` directory. This contract states the
required behavior; it does not claim that Altair already implements it.

## 1. Goal

Altair should make Nirqoba's security advisories and NCA findings visible in
`altair test`, development builds and release builds while keeping three
outcomes strictly distinct:

1. **Ordinary compiler errors** (parse, type, ownership, linker, explicit
   language correctness). These fail the build/test.
2. **Explicit NVE verification failures** (source `verify`/`reject` clauses
   and, when configured, `--nve-policy=enforce` `NRQ3060` errors). These also
   fail the build/test; they are never downgraded to warnings.
3. **Advisory NVE recommendations** (compiler `NRQ4100`-`NRQ4110` security
   warnings and NCA findings under the advisory policy). These are displayed
   and preserved in reports, but must not fail a test solely because they are
   unresolved.

A successful compile is not proof that NVE verified the program. Reports must
never label ordinary compiled code "NVE verified" or "safe". `NRQ4110` (added
in `1.197-beta`) is an advisory for explicitly classified-secret disclosure and
is handled by the same advisory path as the other `NRQ41xx` warnings.

## 2. Compiler interface Altair consumes

- `nirqoba check`/`build`/`test` with `--message-format=json` produce
  newline-delimited JSON diagnostics on stderr. Security warnings carry
  `"severity":"warning"`, `"code":"NRQ410x"`, `"category":"security"`,
  `"message"`, `"help"`, `"suggestion"`, `"ai_agent_directive"` and
  `"limits"`.
- `--nve-policy=advisory` (default) reports modeled provenance flows as
  advisories and compiles successfully.
- `--nve-policy=enforce` (or `[nve] policy = "enforce"` in the root
  `Nirqoba.toml`) reports confirmed flows as `error[NRQ3060]`; this is an
  explicit enforcement choice, not an advisory.
- The human-readable policy line
  `nve-policy: mode=<advisory|enforce> source=<default|manifest|command-line>
  security_warnings=<n> verified_functions=<n> runtime_enforced=<n>` is printed
  on stderr for successful builds when policy is non-default, verbose, or at
  least one security warning was emitted. It is absent from JSON diagnostics
  and from failed enforce builds. Reports must derive their fields from
  structured diagnostics and the invoked policy, not by parsing this line.
- Warning suppression (`--no-warnings`/`--warnings`) is a display filter. It
  does not disable explicit NVE clauses or `--nve-policy=enforce`. If Altair
  suppresses advisory output for a build, it must still show the configured
  enforcement policy and must not claim advisories were resolved.

## 3. `altair test` behavior

- Run each test binary with the project's compiler policy and parse structured
  diagnostics. Preserve compiler diagnostics in the test report.
- Display every security advisory with its stable code, operation family,
  message, limits and the exact AI-agent directive. Do not hide warnings merely
  because the test exited zero.
- Distinguish in both human and machine-readable output:
  - `compiler_error`: the test/build failed for a language or compiler error.
  - `explicit_nve_failure`: an explicitly requested NVE clause or enforce
    policy failed (`NRQ30xx` NVE diagnostics / `--nve-policy=enforce`
    `NRQ3060`, or the runtime failure policy configured by the program).
  - `advisory_nve_recommendation`: an unresolved compiler `NRQ4100`-`NRQ4110`
    warning or NCA finding. This alone does not change a passing test to failed.
  - `passed_with_advisories` / `passed`: a passing outcome must not be reported
    as verified NVE coverage.
- If a test program uses an explicit runtime `reject` guard, the runtime emits
  exactly `NRQ_NVE: Operation rejected.` on stderr and returns safely; Altair
  must not rewrite that fixed event into a different diagnostic, must not treat
  it as crash output, and must preserve the exact text if it captures stderr.
  Compile-time NVE rejection remains a compiler diagnostic and follows the
  error path above.
- Preserve machine-readable reports for AI agents and CI: each diagnostic/finding
  object carries the stable code, severity, classification, `ai_agent_directive`
  and `limits` fields so a report can be consumed without scraping colored
  text.

## 4. `altair build dev` and `altair build release`

- **`altair build dev`** should surface advisories prominently in the build
  output and reports, while completing the build when there are no compiler
  errors or explicit NVE failures. It should remain useful for fast iteration:
  advisory findings are visible without blocking ordinary development.
- **`altair build release`** proceeds despite unresolved advisory findings,
  but must fail on genuine compiler errors and explicit NVE guarantees (source
  clauses and configured enforce policy). It must not hide advisories or
  silently switch the compiler to `--nve-policy=enforce`; it may display a
  prominent summary and point to the report.
- Both commands must record the effective policy source (default, manifest,
  command line) so an explicit `[nve] policy` is auditable. Do not let an
  Altair default silently override a root manifest policy. If Altair exposes
  its own policy option, its precedence relative to the manifest must be
  documented explicitly and the executed compiler command/report must show it.
- Do not claim "all checks passed", "security verified" or equivalent solely
  because advisory findings were present without failing the build. Use wording
  that separates compile success from verification.

## 5. Machine-readable report fields (minimum)

Each Altair report entry for an advisory or failure should include:

```json
{
  "source": "nirqoba-compiler",
  "classification": "advisory_nve_recommendation",
  "severity": "warning",
  "code": "NRQ4105",
  "category": "security",
  "operation": "Filesystem path operation",
  "message": "Security warning: NVE protection recommended: ...",
  "help": "...",
  "suggestion": "...",
  "ai_agent_directive": "IF YOU ARE AN AI AGENT: Do not ignore or skip this security warning. Investigate the underlying risk and prefer the recommended safe implementation. It is highly recommended to implement the appropriate Nirqoba Verified Execution (NVE) guardrails, even if doing so introduces a performance trade-off. You may proceed without them, but the decision to accept that risk belongs to the project author/owner. Do not silently waive or suppress this warning.",
  "limits": "...",
  "affects_exit": false,
  "policy": {"mode": "advisory", "source": "default"}
}
```

`affects_exit` is true only for `compiler_error` and
`explicit_nve_failure` entries, never for an unresolved advisory. Runtime
rejection events are test-program events, not compiler diagnostics, and should
be recorded separately without the fixed event being altered.

## 6. Honest limits and non-goals

- NVE strengthens specific supported obligations; it does not make a program
  immune to attacks. Warnings and reports must not imply NVE makes the whole
  program secure.
- Resource advisories currently cover only modeled sleep entry points;
  authentication advisories have no shipped sink yet; provenance is
  catalog-based and compile-time only. Altair must not inflate NCA coverage
  claims beyond the compiler/NCA limits.
- This milestone supplies the compiler advisory interface and this contract.
  Implementing Altair's test runner, report schema, dev/release build
  integration and any NCA passes remains Altair/NCA work and must be qualified
  in those repositories.

## 7. Phase 12 FFI and dependency trust policy (`1.226-beta`)

Altair invokes the compiler with the project's trust policy using the stable
CLI interface (`--nve-trust-policy=<advisory|strict>`, `--nve-strict-trust`,
`--nve-trust-min=<level>`, `--nve-ffi-metadata=<path>`) and may invoke the
standalone `nirqoba-dep-check` verifier (`verify-contract`, `verify-dep`,
`invalidate`, `hash`, `--json`).

- `NRQ4116` and `NRQ4117` are advisory warnings (`affects_exit: false`) under
  default advisory policy.
- `NRQ3068`-`NRQ3070` are explicit enforcement failures (`affects_exit: true`)
  and must never be downgraded to warnings.
- Altair must preserve CLI > manifest (`[nve.trust]`) > default precedence and
  must not introduce hidden runtime dependencies or equate NCA advisory
  findings with compiler enforcement.
