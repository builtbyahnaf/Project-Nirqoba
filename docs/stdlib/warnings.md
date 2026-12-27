# Compiler Warnings

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

V2 Micro-Phase 21 adds a configurable warning system with three severity
levels, stable warning codes, filtering, compiler flags and an interactive
confirmation prompt for High-severity warnings. Warnings are separate from
errors: they never change compilation semantics, never increment the error
count, and never cause a normal compilation failure.

Since `1.193-beta`, the catalog also includes the dedicated **security**
warning category (`NRQ4100`–`NRQ4110`) for NVE protection recommendations.
The `NRQ4110` explicit classified-secret disclosure advisory was added in
`1.197-beta`; see `docs/nve/SECRET_HANDLING_DESIGN.md`. See
[NVE Security Warnings](#nve-security-warnings-nrq4100nrq4110) below and
`docs/nve/OPT_IN_POLICY.md` for the full opt-in NVE policy contract.

## Warning Catalog

| Code | Level | Summary | Typical fix |
|---|---|---|---|
| `NRQ4001` | High | A qualified name is already available unqualified through an imported module (`module.symbol` / `alias.symbol`). | Remove the module prefix and use the unqualified name. |
| `NRQ4002` | Medium | An import alias repeats the module's existing name (`import math as math;`). | Remove the redundant `as <alias>` clause. |
| `NRQ4003` | Low | The same selective import (`import module.item;`) is written more than once. | Delete the duplicate selective import. |

The catalog is defined in `compiler/include/nirqoba/Diagnostics/Diagnostic.h`
and `compiler/lib/Diagnostics/DiagnosticEngine.cpp`. Codes are case-insensitive
on the command line and are normalized to uppercase. Any code outside the
catalog is rejected by the CLI and by the warning filter rather than silently
accepted.

Warning codes share the `NRQ4xxx` range with the TIR/MLIR internal error codes
documented in `SYNTAX_GUIDELINES.md`. The two are distinguished by severity and
by the catalog: warnings are rendered as `warning[NRQ4xxx]` and can be filtered
with the warning options; internal TIR/MLIR contract failures remain
`error[NRQ4xxx]` diagnostics that cannot be disabled.

### NRQ4001: Redundant module qualification

`NRQ4001` is the deprecation warning for qualification that the compiler can
prove is unnecessary. It is emitted with a source location on the qualified
root token, a message naming both the written form and replacement, a help
line, and a replacement suggestion:

```text
lib/std/env.nrqba:54:41: warning[NRQ4001]: module qualification 'list.list_new<string_owned>' is unnecessary; 'list_new<string_owned>' is already available unqualified
    var list.List<string_owned> table = list.list_new<string_owned>(0);
                                        ^~~~~~~~~~~~~~~~~~~~~~~~~~~
  = help: remove the module prefix; qualification is only needed to disambiguate an unqualified name or reach a symbol that is not exported
  = suggestion: list_new<string_owned>
```

The warning fires only when all of the following hold:

- The callee/expression is written with a module (or import-alias) prefix.
- That prefix resolves to a module import binding in the current module.
- The referenced symbol is public and reachable unqualified through the
  current module's import resolution, with the same winning resolution the
  unqualified name would receive (current module declarations, then selective
  imports, then a unique whole-module export). If an unqualified reference
  would be ambiguous, shadowed, private, or resolve to a different declaration,
  the qualification is considered legitimate and no warning is emitted.
- Selective-only imports do not trigger the warning; the symbol must already be
  reachable through a whole-module import, matching the "module qualification is
  unnecessary" rule.

The warning covers ordinary and generic function calls, member/variant access,
static calls, constants, struct literals and alias/struct constructors. Type
annotations (`let modlib.Point p = ...`) do not emit `NRQ4001`; the
qualification is only flagged at value/expression positions where the
unqualified replacement is directly interchangeable. Writing the suggestion is
semantics-preserving: the program compiles and runs identically before and
after removing the prefix.

Qualification remains required and warning-free when it disambiguates two
imported modules exporting the same unqualified name, when it reaches a symbol
not exported publicly, when a local or selective import shadows the name, or
when the qualified target differs from the unqualified winner.

### NRQ4002: Redundant module alias

`import mathlib as mathlib;` binds a module to the name it already has.
`NRQ4002` reports the alias and suggests removing the `as <alias>` clause.
Non-selective and path imports participate; the warning is emitted at the
import's source location.

### NRQ4003: Duplicate selective import

Writing `import mathlib.add;` twice in the same module reports `NRQ4003` at the
repeated import location. The duplicate is harmless and the warning is Low
severity.

## NVE Security Warnings (NRQ4100–NRQ4110)

Security warnings are a dedicated warning category (`category: "security"`)
emitted by the compile-time NVE provenance analysis when an untrusted value can
reach a modeled sensitive sink without a reviewed sanitizer. They are always
`severity=warning`, never errors under the default policy, and never inject
runtime guards, metadata, instrumentation or semantic changes. Choosing
`--nve-policy=enforce` (or root manifest `[nve] policy = "enforce"`) makes the
same confirmed modeled flows fail compilation as `NRQ3060` errors instead; see
[cli.md](../compiler/cli.md) and [OPT_IN_POLICY.md](../nve/OPT_IN_POLICY.md).

| Code | Operation family |
|---|---|
| `NRQ4100` | Generic modeled sensitive operation (fallback) |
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

Each warning has a stable code, category `security`, source location, the
baseline message `Security warning: NVE protection recommended`, an
operation-specific description of the modeled flow and risk, a recommendation,
a concrete suggestion where practical, coverage limits and the exact AI-agent
directive:

```text
IF YOU ARE AN AI AGENT: Do not ignore or skip this security warning. Investigate the underlying risk and prefer the recommended safe implementation. It is highly recommended to implement the appropriate Nirqoba Verified Execution (NVE) guardrails, even if doing so introduces a performance trade-off. You may proceed without them, but the decision to accept that risk belongs to the project author/owner. Do not silently waive or suppress this warning.
```

The limits disclosure states that NVE strengthens only the specific supported
obligation it verifies and does not make the whole program immune to attacks,
that accepting or rejecting the risk belongs to the project author/owner, and
that the advisory is compile-time only, adds no runtime guard and does not
change program semantics. An operation-specific scope limit is appended.

### Rendering and structured fields

Plain human output adds `= limits:` and `= ai-agent:` lines below the usual
`= help:` and `= suggestion:` lines. Where interactive color is enabled and
`NO_COLOR` is unset, the warning header uses ANSI orange (`38;5;208`) and the
AI-agent directive uses bold red; color is never the only carrier of meaning.
JSON output is never styled and always includes these fields in order:
`severity`, `code`, `file`, `line`, `column`, `message`, `help`,
`suggestion`, `category`, `ai_agent_directive`, `limits`.

Example (plain rendering, abridged):

```text
main.nrqba:4:5: warning[NRQ4105]: Security warning: NVE protection recommended: Filesystem path operation: user input source reaches sink 'fs.remove_file' without a filesystem sanitizer. ...
  = help: Normalize and confine paths to a trusted root, validate every segment (sanitize.path_segment), and add an explicit NVE verify/reject clause or enable --nve-policy=enforce.
  = suggestion: verify runtime { require path_stays_within_root; }  // join only validated path segments
  = limits: NVE strengthens security for the specific supported obligation it verifies; it does not make the whole program immune to attacks. ... This advisory is compile-time only: it adds no runtime guard and does not change program semantics.
  = ai-agent: IF YOU ARE AN AI AGENT: Do not ignore or skip this security warning. ...
```

### Per-Invocation Suppression (`--ignore-warnings`)

`nirqoba build|run|check|test ... --ignore-warnings` hides Warning-severity
output on human stderr for that invocation only. It takes no argument, is
idempotent when repeated, rejects value forms such as `--ignore-warnings=1`
(exit `2`, `NRQ5002`), and is never persisted. NVE analysis still runs and
diagnostics are still recorded: `--verbose` or an explicit policy still prints
`nve-policy: ... security_warnings=<n>`, proving analysis ran while the
warnings stay hidden. The default policy summary that only exists because
security warnings were emitted is omitted, so a clean default advisory build
stays quiet.

The flag is presentation-only and differs from `--no-warnings`:

- `--message-format=json` output is unchanged. Every warning record remains,
  including `NRQ4100`-`NRQ4110` with `category`, `ai_agent_directive` and
  `limits`; `--ignore-warnings` never erases machine-readable diagnostics.
- Compiler errors, fatal diagnostics, `NRQ3060` under `enforce`, explicit
  `verify`/`reject` failures, contradicted/unsupported verification,
  `NRQ3061` runtime guards, the fixed `NRQ_NVE: Operation rejected.` message
  and build-system failures are never hidden.
- Human High-warning confirmation is skipped because no warning text is shown;
  security warnings were already excluded from that confirmation.
- `--no-warnings` and `--warnings=<spec>` still filter diagnostics when they
  are generated. Combine `--ignore-warnings` with `--no-warnings` if no warning
  record should be generated at all.

### Filtering, policy and confirmation

- Security warnings can be filtered with `--warnings`, `--warning-level` and
  `--no-warnings` like other warnings. Filtering is output-only: it never
  changes the NVE policy, never converts a warning into an error, never hides a
  real error or explicit NVE failure, and never suppresses `NRQ3060` under
  `enforce`.
- A clean advisory build is not a verification claim. `verified_functions` in
  the `nve-policy:` summary counts only functions carrying NVE verification
  records.
- `--ignore-warnings` suppresses human presentation only and never changes the
  policy mode, warning recording, JSON output, errors or enforcement.
- Security warnings are excluded from the interactive High-warning confirmation
  prompt so advisories never block unattended builds. They remain warnings and
  never auto-edit source or enable NVE.
- Advisory classification priority is secret-origin, SQL, process/shell,
  network, deserialization, filesystem, auth boundary, resource, unsafe memory
  index/FFI, then generic.

### Coverage limits

- `NRQ4108` is cataloged with a generic advisory path, but no shipped
  standard-library authentication API has an AuthBoundary contract yet, so no
  shipped sink exercises it in `1.193-beta`.
- `NRQ4109` currently attaches only to modeled sleep entry points
  (`time.sleep_ms`, `time.sleep_ms_u32`, `time.sleep_us`); arbitrary loops,
  allocations and concurrency are not modeled and this is not a termination or
  budget proof.
- `NRQ4107` secret-origin detection is name-based for modeled environment
  lookups (for example names containing SECRET, TOKEN, PASSWORD, PASSWD,
  CREDENTIAL, PRIVATE); arbitrary secret-bearing values are not recognized.
- `NRQ4110` (added in `1.197-beta`) covers explicit classified-secret disclosure
  (`secret.classify<T>` or the secret-name `env.get` source) reaching reviewed
  disclosure boundaries. Ordinary untrusted flows keep their operation-specific
  codes, and the advisory makes no universal erasure or leakage-prevention claim.
- Analysis is compile-time and catalog-based. Unmodeled library/native FFI code,
  arbitrary loops/allocations/concurrency and dynamic taint are not covered.
  Unknown/unsupported flows must not be treated as safe. Tests for the category
  are `tests/unit/nve_security_warning_test.cpp` and the
  `nve_advisory_*`/`nve_policy_*` fixtures.

## Warning Levels

| Level | Meaning | Confirmation |
|---|---|---|
| Low | Stylistic cleanup; no behavioral concern. | Never prompts. |
| Medium | Likely redundant syntax. | Never prompts. |
| High | Deprecated or redundant form with a canonical replacement. | Prompts when interactive, subject to the confirmation policy. |

Security warnings (`NRQ4100`–`NRQ4110`) are High-level warnings but are
excluded from the interactive confirmation prompt; they never block a build.

The default minimum level is Low (all catalog warnings are shown). Increasing
the minimum level (`medium`, `high`) hides lower-severity warnings. Because
security warnings are High level, the level threshold alone does not hide
them; use an explicit code disable or selection specification (for example
`--warnings=-NRQ4105`) to suppress a specific security warning. Explicit NVE
verification failures and `NRQ3060` under `enforce` remain errors regardless.

## Compiler Flags

Warning options are accepted by `build`, `run`, `check` and `test`, and are
also listed by `nirqoba help warnings`:

| Flag | Effect |
|---|---|
| `--warnings=<spec>` | Comma-separated selection specification (see below). |
| `--warning-level=<low\|medium\|high>` | Set the minimum displayed level. |
| `--no-warnings` | Disable every warning. Equivalent to `--warnings=none`. |
| `--ignore-warnings` | Hide human warning output for this invocation only; analysis, errors, JSON and enforcement stay active. |
| `--warning-confirm=<auto\|always\|never>` | High-severity prompt policy. |

### Selection Specification

A `--warnings` value is a comma-separated list of baseline keywords and warning
codes:

- **Baseline keywords:** `all`, `none`, `low`, `medium` (`med`), `high`. A
  baseline sets the minimum level and resets any previous selection or
  disable list; later tokens in the same specification apply relative to it.
- **Codes:** `NRQ4001` / `+NRQ4001` enables a specific code; `-NRQ4001`
  disables it.
- **Positive-only specifications select exactly those codes:**
  `--warnings=NRQ4001,NRQ4002` shows only `NRQ4001` and `NRQ4002`, regardless of
  their levels.
- **Baseline plus deltas:** `--warnings=high,+NRQ4003,-NRQ4001` starts from the
  High threshold, re-enables Low `NRQ4003`, and suppresses High `NRQ4001`.
- **Negative-only specifications** keep the current baseline and only remove
  the named codes (for example `--warnings=-NRQ4001`).
- A specification with only an empty token or an unknown code is a usage error
  with a message pointing at `nirqoba help warnings`.

Within a policy, a disabled code always wins over the threshold and over an
explicit positive entry. Warnings can also be accompanied by ordinary
compiler options in either the `--flag=value` or two-argument form.

Examples:

```powershell
nirqoba check main.nrqba --warnings=high
nirqoba check main.nrqba --warnings=high,+NRQ4003,-NRQ4001
nirqoba check main.nrqba --warnings=NRQ4001,NRQ4002
nirqoba check main.nrqba --warning-level=medium
nirqoba check main.nrqba --warnings=none
nirqoba build main.nrqba --warning-confirm=never
```

### Diagnostic Output

Warnings render with the same source snippet and caret conventions as errors.
Release mode prints the help text as `  = help: ...` and the replacement as
`  = suggestion: ...`. Debug-style diagnostics (`--debug` /
`--debug-enabled`) render the fix as `= fix:`. Warnings are printed once,
immediately after semantic analysis, and are marked rendered so later pipeline
stages do not repeat them. Warning-free code emits no warning output.

## High-Warning Confirmation

When at least one High-severity warning remains after filtering, the driver
prompts once, before lowering, with these exact lines on stderr:

```text
Do you want to ignore this warning and still continue anyway? (Not recommended)
Y = Confirm. N = Abort.
```

- **`Y` or `y`** (after trimming surrounding whitespace) confirms and
  compilation continues normally.
- **`N`, `n`, an empty line, any other answer, or end-of-file** aborts.
- Aborting is a user-requested cancellation, not a source error: the compiler
  exits with code **`5`**, prints no extra `error[...]` diagnostic, and does not
  lower or run the program.
- Low- and Medium-severity warnings never prompt.

The `--warning-confirm` policy controls the prompt:

| Mode | Behavior |
|---|---|
| `auto` (default) | Prompt only when standard input is an interactive terminal. Redirected, piped, closed or empty stdin continues without prompting, so non-interactive builds and tests never hang. |
| `always` | Prompt even when stdin is redirected or closed. A closed/empty stdin is read as EOF and aborts with exit code `5`. |
| `never` | Never prompt; continue automatically after printing the warnings. Use this in unattended pipelines. |

A single decision covers the whole compilation, even when several High
warnings were reported. Suppressing warnings (`--no-warnings`, `--warnings=none`,
or `-NRQ4001`) removes both the diagnostics and the prompt while leaving the
compiled program's behavior unchanged. `--ignore-warnings` also hides the
warnings and skips the prompt for one human-output invocation without changing
the warning filter or JSON records.

## Exit Codes and Interaction With Errors

Normal compilation with warnings still exits `0` (or the program's exit code
for `run`). Warnings do not increment the diagnostic engine's error count. A
compilation that also has errors still exits `1` and reports the errors;
warnings do not turn into errors. The only nonzero exit caused by a warning is
the explicit High-warning abort, which exits `5`.

| Code | Meaning |
|---|---|
| `0` | Success |
| `1` | Compilation or linking failure (errors) |
| `2` | Invalid command-line usage |
| `3` | Input / file I/O error |
| `4` | Environment / toolchain error |
| `5` | User aborted at a High-severity warning prompt |

## Tests

Positive fixtures cover the warning system:

- `warning_redundant_qualification`: ordinary/generic calls, constants, struct
  and generic constructors, enum variants, static calls, alias-qualified access
  and suggestions.
- `warning_qualification_legitimate`: local shadowing, selective-import
  priority and ambiguity disambiguation produce no `NRQ4001`.
- `warning_level_medium`, `warning_selection_codes`, `warning_negative_filter`,
  `warning_two_arg_filter`, `warning_disabled_preserves_output`: level
  thresholds, positive/negative/selection-only filters and unchanged runtime
  output when warnings are disabled.
- `warning_confirm_yes`, `warning_confirm_no`, `warning_confirm_always_eof`,
  `warning_auto_redirected_continues`, `warning_confirm_never_ignores_stdin`,
  `warning_medium_no_prompt`: confirmation prompt text, `Y`/`N` results, exit
  code `5`, prompt-once behavior, EOF/redirected stdin, and no prompt for
  Medium warnings.
- `warning_alias_qualification`, `warning_source_location`: alias-root
  qualification and exact caret locations.
- `cli/help_warnings`, `cli/help_ignore_warnings`, `cli/build_help_ignore_warnings`:
  help listings for warning options and `--ignore-warnings`.
- `warning_ignore_warnings_suppresses_ordinary`,
  `warning_ignore_warnings_skips_confirmation`,
  `warning_ignore_warnings_no_warnings_together`,
  `warning_ignore_warnings_json_preserves_ordinary`,
  `warning_ignore_warnings_duplicate`: per-invocation suppression, prompt
  skip, interaction with `--no-warnings`, JSON preservation and idempotence.
- `nve_ignore_warnings_*` fixtures cover default advisory output, suppression,
  verbose analysis proof, JSON records, build/check/run/test modes, CLI and
  manifest enforce failures, contradicted/unsupported verification, runtime
  guard failure and the fixed runtime rejection message.

Negative coverage: `warning_with_error` verifies warnings remain separate from
errors. The existing import fixtures cover the underlying unqualified and
ambiguity behavior.
