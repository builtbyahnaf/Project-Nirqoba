# Per-Invocation Advisory Warning Suppression (`1.195-beta`)

This document records the agreed behavior and syntax of `--ignore-warnings`
before implementation. It is the contract for the option; it does not change
NVE analysis, NVE policy or source-language semantics.

## Purpose

`--ignore-warnings` suppresses advisory warning presentation on the console for
one compiler invocation. It is an output-presentation control, not a security
control, not a source-level opt-out and not persistent configuration.

## Explicit syntax

```text
nirqoba build [files...] [options...] --ignore-warnings
nirqoba run   [files...] [options...] --ignore-warnings [-- args...]
nirqoba check [files...] [options...] --ignore-warnings
nirqoba test  [options...] --ignore-warnings [-- args...]
```

* The option is the exact token `--ignore-warnings`.
* It takes no value or argument and never consumes the next argument. The
  value form `--ignore-warnings=<x>` is not accepted and is rejected by the
  existing unknown-option path (exit `2`, `NRQ5002`).
* It is accepted by the four compiler commands that share warning options:
  `build`, `run`, `check` and `test`. It is independent of option order and
  source-file position.
* Repeating the flag in one invocation is idempotent and deterministic.
* No short alias, no `=true`/`=false` form and no manifest/project setting is
  added.

## Exact behavior

Without `--ignore-warnings`, warning presentation, High-warning confirmation
and NVE policy reporting are unchanged, including `NRQ4100`-`NRQ4110` security
advisories with the recommended protections and AI-agent directive.

With `--ignore-warnings` in human diagnostic mode:

* Every diagnostic with `Severity::Warning` is omitted from stderr
  presentation, including ordinary `NRQ4001`-`NRQ4003` warnings and NVE
  security advisories `NRQ4100`-`NRQ4110`.
* Compilation still runs normally: lexing, parsing, semantic analysis, NVE
  provenance analysis, verification, lowering and linking are unchanged. The
  warning filter is **not** modified, so warning diagnostics are still recorded
  in the `DiagnosticEngine` and `security_warning_count()` still reports them.
* Interactive High-warning confirmation is skipped for that invocation because
  the warnings that the prompt refers to are not presented. Security warnings
  are already excluded from that confirmation count.
* The default advisory policy summary line that is printed only because
  security warnings were recorded is omitted, so an otherwise clean advisory
  build stays quiet. An explicitly selected policy (`--nve-policy=...` or
  manifest `[nve] policy`) and `--verbose` still print the policy summary; this
  is policy/analysis reporting, not warning presentation.
* Exit status is unchanged for advisory-only builds (exit `0`).

Never suppressed by `--ignore-warnings`:

* Errors and fatal diagnostics of every category, including mandatory language
  and correctness diagnostics.
* `NRQ3060` provenance errors under `--nve-policy=enforce` or manifest
  `[nve] policy = "enforce"`.
* Explicit `verify`/`reject` failures, contradicted obligations and unsupported
  explicitly requested verification forms.
* Runtime NVE enforcement and the fixed runtime rejection message
  `NRQ_NVE: Operation rejected.`
* Genuine build-system, target, object-emission and linker failures.

## Structured diagnostics

`--ignore-warnings` is human console presentation suppression only.

* `--message-format=json` output is unchanged: every warning diagnostic,
  including `NRQ4100`-`NRQ4110` with `category`, `ai_agent_directive` and
  `limits`, is still emitted as a newline-delimited JSON record even when
  `--ignore-warnings` is also present.
* `DiagnosticRenderOptions::suppress_warnings` is honored only when the render
  format is `DiagnosticFormat::Human`; JSON rendering never drops warning
  records. `format_diagnostic` always formats an explicit diagnostic record.
* Existing warning filters (`--warnings`, `--warning-level`, `--no-warnings`)
  still act when diagnostics are generated, as before. `--ignore-warnings`
  does not filter diagnostics at generation time.
* No warning is reported as resolved, waived or successful; suppressed
  diagnostics remain in the engine and are available to JSON consumers such as
  NCA, Altair and CI.

## Invocation scoping

The flag sets a field on the per-invocation `CommandLineOptions` and
`PipelineOptions` only. It is never written to `Nirqoba.toml`, build artifacts,
device state or any process-external configuration. The next invocation
without `--ignore-warnings` shows warnings again.

## Related options

| Option | Relationship |
|---|---|
| `--no-warnings` | Existing generation-time warning filter; also hides JSON warning records. `--ignore-warnings` never changes the filter. Both together behave like `--no-warnings` for output and still preserve errors/enforcement. |
| `--warnings=<spec>` / `--warning-level=<l>` | Filter warnings when generated, independent of presentation suppression. |
| `--warning-confirm=<m>` | Confirmation gate for High-severity non-security warnings; skipped when human warnings are suppressed by `--ignore-warnings`. |
| `--nve-policy=<mode>` | Reporting/enforcement policy; unaffected. Enforce errors remain visible. |
| `--message-format=json` | Machine-readable output; `--ignore-warnings` has no effect on JSON records or JSON-mode prompts. |
| `--verbose` | Still reports `nve-policy:` and `nve:` counts, which proves analysis ran while warnings stay hidden. |

## NVE assurance reporting and invariant errors (`1.287-beta`)

- `--ignore-warnings` never suppresses `NRQ3078` NVE verification-record
  invariant errors, rejected verification diagnostics, runtime guard failures or
  `NRQ3053` integrity failures. These are errors, not Warning-severity output.
- `--verbose` also emits the `assurance:` classification inventory line after
  `nve:`; like `nve-policy:` and `nve:`, it proves analysis ran while warning
  text stays hidden.
- Warnings remain advisory and are never enforcement; suppression changes
  presentation only and does not change proof, rejection or runtime-enforced
  classification.
