# Nirqoba 1.195-beta — Per-Invocation Advisory Warning Suppression

## 1. Summary

Release label `1.193-beta` -> `1.195-beta`. This milestone adds the exact
per-invocation command-line option `--ignore-warnings` to `nirqoba build`,
`nirqoba run`, `nirqoba check` and `nirqoba test`. On human diagnostic output it
hides Warning-severity presentation for that invocation only, including NVE
security advisories `NRQ4100`-`NRQ4109`. It is presentation suppression, not
security or analysis suppression:

- Warning generation, warning filtering config and `DiagnosticEngine` recording
  are unchanged. NVE provenance analysis still runs and `--verbose` or an
  explicit policy still reports `security_warnings=<n>`.
- `--message-format=json` output is unchanged and still contains every warning
  record, including `category`, `ai_agent_directive` and `limits`.
- Compiler errors and fatal diagnostics, explicit `verify`/`reject` failures,
  contradicted and unsupported verification, `NRQ3060` under CLI or manifest
  `enforce`, `NRQ3061` runtime guards, the fixed `NRQ_NVE: Operation rejected.`
  runtime event and build-system failures are never hidden.
- No source change, manifest key, alias, persistent setting or runtime change is
  added.

Starting commit: `b9b8523c` (`docs(report): add 1.193-beta milestone report`).
Branch: `main`. Version commit: `fa1f6b5d` (`chore: bump version label to
1.195-beta`). This report is the final documentation commit of the milestone.

## 2. Exact CLI syntax and behavior

The option is the exact standalone token `--ignore-warnings`. It takes no value
and consumes no following argument. It is accepted by all four compiler commands
that share warning options, independent of option order or source-file position:

```text
nirqoba build [files...] [options...] --ignore-warnings
nirqoba run   [files...] [options...] --ignore-warnings [-- args...]
nirqoba check [files...] [options...] --ignore-warnings
nirqoba test  [options...] --ignore-warnings [-- args...]
```

Examples:

```bash
nirqoba build --ignore-warnings
nirqoba build src/main.nrqba --ignore-warnings
nirqoba check tests/integration/positive/nve_advisory_default_filesystem/main.nrqba --ignore-warnings
nirqoba run main.nrqba --ignore-warnings
nirqoba test --ignore-warnings
```

- Repeating the flag in one invocation is deterministic and idempotent.
- Value forms such as `--ignore-warnings=1` and `--ignore-warnings=` are
  rejected by the existing unknown-option path: exit `2`, `NRQ5002`,
  `unknown option '--ignore-warnings=1'`.
- The flag does not consume a following source path or option. A following
  positional on `run`/`test` remains a source or trailing program argument as
  before.
- No short alias and no persistent configuration are added.

Without the flag, warning presentation, the High-warning confirmation prompt,
and the NVE policy summary are unchanged. Security advisories still show the
baseline message, recommendation, suggestion, limits disclosure and exact
AI-agent directive.

With `--ignore-warnings` in human diagnostic mode:

- All `Severity::Warning` diagnostics are omitted from stderr presentation
  (`NRQ4001`-`NRQ4003` and `NRQ4100`-`NRQ4109`).
- `WarningFilter` is untouched, so diagnostics remain recorded in
  `DiagnosticEngine`, `warning_count()`/`security_warning_count()` are unchanged
  and exit status stays `0` for advisory-only builds.
- High-warning confirmation is skipped because no warning text is shown.
  Security warnings are already excluded from that confirmation count.
- The default policy summary printed only because security warnings existed is
  omitted, so an otherwise clean default advisory build stays quiet. An explicit
  `--nve-policy`, a manifest `[nve] policy`, or `--verbose` still prints the
  policy summary (with `security_warnings=<n>`), proving analysis ran.
- The fixed runtime rejection message `NRQ_NVE: Operation rejected.` is runtime
  output, not a compiler warning, and is never suppressed.

## 3. Implementation

- `compiler/include/nirqoba/CLI/CommandLine.h`: adds per-invocation
  `ignore_warnings` state with presentation-only documentation.
- `compiler/include/nirqoba/Driver/CompilationPipeline.h`: adds
  `PipelineOptions::ignore_warnings`.
- `compiler/lib/CLI/Driver.cpp`: parses the exact `--ignore-warnings` token next
  to existing warning options, forwards it to pipeline options, and documents it
  in general, warning, build, run, check and test help.
- `compiler/include/nirqoba/Diagnostics/DiagnosticRenderer.h` and
  `compiler/lib/Diagnostics/DiagnosticRenderer.cpp`: adds
  `DiagnosticRenderOptions::suppress_warnings`; `render_diagnostics` skips
  Warning-severity diagnostics only when the option is set **and** the format is
  `Human`. JSON rendering never drops records, and `format_diagnostic` always
  formats an explicit diagnostic.
- `compiler/lib/Driver/CompilationPipeline.cpp`: sets `suppress_warnings` only
  for human output (`ignore_warnings && !json_diagnostics`), skips the
  high-warning prompt when human warnings are hidden, and omits the
  security-warning-triggered default policy line.
- `CMakeLists.txt`: `NIRQOBA_VERSION_LABEL` `1.193-beta` -> `1.195-beta` after
  implementation and targeted qualification succeeded. Numeric project version
  remains `0.431.0`.

## 4. Evidence

### 4.1 Default output and suppression

- `positive/nve_ignore_warnings_default_still_warns`: default check still emits
  `warning[NRQ4001]`, `warning[NRQ4105]`, baseline message, AI-agent directive,
  limits and `nve-policy: mode=advisory source=default security_warnings=1 ...`.
- `positive/nve_ignore_warnings_check`: `--ignore-warnings` check exits `0` with
  empty stdout and stderr.
- `positive/nve_ignore_warnings_build_mode`,
  `projects/nve_ignore_warnings_project_build`,
  `projects/nve_ignore_warnings_project_run`,
  `projects/nve_ignore_warnings_project_test`: build/project build, project run
  and project test modes succeed without warning presentation; manifest-selected
  policy still prints its summary with `security_warnings=1`.
- `positive/warning_ignore_warnings_suppresses_ordinary`,
  `warning_ignore_warnings_duplicate`,
  `warning_ignore_warnings_no_warnings_together`: ordinary High warning output
  is suppressed, repeated flags are idempotent, and composition with
  `--no-warnings` is quiet.
- `positive/warning_ignore_warnings_skips_confirmation`: with
  `--warning-confirm=always` and empty stdin, `--ignore-warnings` exits `0` and
  prints neither warning text nor the confirmation prompt.

### 4.2 NVE analysis still runs

- `positive/nve_ignore_warnings_verbose_analysis`: with `--ignore-warnings
  --verbose`, stderr contains
  `nve-policy: mode=advisory source=default security_warnings=1 verified_functions=0 runtime_enforced=0`
  and `nve: obligations=0 ...`, while containing no `warning[NRQ4001]`,
  `warning[NRQ4105]`, `Security warning: NVE protection recommended`,
  `= ai-agent:`, `= limits:` or prompt text.
- Manual check with the RelWithDebInfo compiler on
  `tests/integration/positive/nve_advisory_default_filesystem/main.nrqba
  --ignore-warnings --verbose` exited `0` and printed the same policy summary
  with `security_warnings=1`; `--ignore-warnings` alone exited `0` with empty
  stderr.
- The implementation does not alter `TypeChecker`, `Provenance`, `WarningFilter`,
  runtime guard lowering or `NVE/Policy.*`.

### 4.3 Errors and explicit enforcement cannot be suppressed

All of the following exit non-zero and retain their required diagnostics with
`--ignore-warnings` present:

- `negative/nve_ignore_warnings_error_still_visible`: compiler error
  `error[NRQ3011]: use of undeclared variable 'missing_name'` exits `1` while
  warning output is hidden.
- `negative/nve_ignore_warnings_enforce_still_errors`: `--nve-policy=enforce`
  exits `1` with `error[NRQ3060]` provenance violation.
- `projects/nve_ignore_warnings_manifest_enforce`: manifest
  `[nve] policy = "enforce"` exits `1` with `error[NRQ3060]`.
- `negative/nve_ignore_warnings_contradicted_verification`: contradicted
  explicit runtime assertion exits `1` with `error[NRQ3051]`.
- `negative/nve_ignore_warnings_unsupported_verification`: unsupported
  `verify runtime { ensure ...; }` exits `1` with `error[NRQ2022]`.
- `negative/nve_ignore_warnings_runtime_guard_still_fails`: explicit runtime
  `require` guard violation exits `70` with `NVE runtime violation:
  code=NRQ3061` and no post-violation output.
- `negative/nve_ignore_warnings_runtime_reject_message`: runtime `reject`
  fixture exits `0` with stdout `0\n7\n` and exact stderr
  `NRQ_NVE: Operation rejected.\n`.

### 4.4 Structured diagnostics remain available

- `positive/nve_ignore_warnings_json_preserves_records`: with
  `--ignore-warnings --message-format=json`, stderr contains JSON warning
  records for `NRQ4001` and `NRQ4105`, including `"category":"security"`, the
  exact `ai_agent_directive`, `limits` and message fields, and no human
  `warning[NRQ4105]` line.
- `positive/warning_ignore_warnings_json_preserves_ordinary`: ordinary
  `NRQ4001` JSON record and suggestion remain present with
  `--ignore-warnings --message-format=json`.
- `NveSecurityWarning.SuppressionPreservesExplicitDiagnosticFormatting`: unit
  test confirms warning counts are unchanged and both human `format_diagnostic`
  and JSON formatting retain the explicit diagnostic record when suppression is
  set; renderer suppression is limited to the human `render_diagnostics` path.

### 4.5 Invocation scope

- `CliTest.IgnoreWarningsDoesNotPersistBetweenInvocations`: a fresh
  `CommandLineOptions` parse without the flag has `ignore_warnings == false` and
  default warning filter enabled.
- `CliTest.ParsesIgnoreWarningsFlag` and
  `CliTest.IgnoreWarningsComposesWithExistingFlags` cover `build`, `run`,
  `check`, `test`, trailing program arguments, duplicate flags, `--no-warnings`,
  `--warnings=NRQ4105`, `--message-format=json` and `--nve-policy=enforce`.
- `CliTest.RejectsMalformedIgnoreWarningsValue` covers `--ignore-warnings=1` and
  `--ignore-warnings=`.
- No setting is written to manifests, artifacts or process-external state; the
  next invocation without the flag shows warnings normally.

### 4.6 Help and documentation

- `cli/help_warnings`, `cli/help_ignore_warnings`,
  `cli/build_help_ignore_warnings` assert the documented warning and build help
  text, including the presentation-only wording.
- Documentation updated: `docs/nve/WARNING_SUPPRESSION.md` (contract),
  `docs/compiler/cli.md`, `docs/nve/OPT_IN_POLICY.md`,
  `docs/nve/IMPLEMENTATION_STATUS.md`,
  `docs/nve/VERIFICATION_MATRIX.md`, `docs/stdlib/warnings.md` and
  `docs/releases/VERSION_LOG_v2.md`.

## 5. Qualification commands and results

All commands ran on Windows x64 (`x86_64-pc-windows-msvc`).

Unit suite (built from implementation commits before the string-only version
label commit):

```text
build/msvc-dev/tests/nirqoba_unit_tests.exe
[==========] 1284 tests ran.
[  PASSED  ] 1284 tests.
```

Before the version bump, targeted `nve_`, `warning_` and help filter on the
RelWithDebInfo compiler:

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --filter 'nve_|warning_|cli/help_' --skip-memory-model
Total: 307 | Passed: 307 | Failed: 0 | Skipped: 0
```

Before the version bump, the new suppression/help filter on the RelWithDebInfo
compiler:

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --filter 'ignore_warnings' --skip-memory-model
Total: 22 | Passed: 22 | Failed: 0 | Skipped: 0
```

After rebuilding both compilers with `NIRQOBA_VERSION_LABEL = 1.195-beta`:

```text
build/msvc-dev/bin/nirqoba.exe --version
Nirqoba version 1.195-beta

build/msvc-release/bin/nirqoba.exe --version
Nirqoba version 1.195-beta

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --filter 'ignore_warnings|help_warnings' --skip-memory-model
Total: 23 | Passed: 23 | Failed: 0 | Skipped: 0

python tests/run_tests.py --compiler build/msvc-release/bin/nirqoba.exe --configuration Release --filter 'ignore_warnings|help_warnings|nve_|warning_' --skip-memory-model
Total: 308 | Passed: 308 | Failed: 0 | Skipped: 0
```

Focused regression fixtures cover all 12 required areas: default advisory
display, suppression, successful advisory build, visible compiler errors,
active explicit enforcement, rejected contradicted obligations, rejected
unsupported verification, fixed runtime rejection message, structured JSON
records, invocation scope, build/check/run/test/project modes, and existing
CLI flag/argument interactions.

## 6. Performance

No benchmark was added. `--ignore-warnings` only checks one per-invocation field
and skips formatting Warning-severity diagnostics in the human renderer; it does
not alter parsing, semantic analysis, NVE provenance analysis, optimization,
lowering or code generation, and it does not remove the diagnostics from
`DiagnosticEngine`. There is no claimed speedup and no invented performance
measurement. The existing `1.193-beta` benchmark artifacts remain the relevant
performance record for NVE analysis and enforcement.

## 7. Limitations and status

- The flag suppresses human Warning-severity presentation only. In JSON mode it
  is intentionally a no-op so machine-readable consumers keep complete warning
  records.
- It is not a replacement for `--no-warnings` when no warning records should be
  generated at all. Existing `--warnings`/`--warning-level`/`--no-warnings`
  filters still operate when diagnostics are generated.
- High-warning confirmation is skipped only when human warnings are suppressed;
  security warnings were already excluded from confirmation.
- No persistent setting, manifest key, source annotation or short alias exists.
  Explicit source guarantees, runtime rejection and build failures remain
  unaffected.
- The full integration regression and memory-model suite were not rerun for this
  small, focused change; targeted unit and integration filters were run as
  recorded above. Debug configuration remains unsupported by design and native
  Linux validation remains deferred in `TODO_FOR_LINUX.md`; only Windows x64
  was qualified.
- Pre-existing dirty documentation/report edits, untracked files and
  `stash@{0}` were preserved. No push, tag, publish or release action was
  performed.
