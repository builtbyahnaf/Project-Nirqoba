# NVE Phase 12 Dependency & FFI Trust Test Suites

Standalone Python test harnesses exercising `nirqoba-dep-check` and the
`nirqoba_dep_trust_kernel` library:

- `run_dep_cli_tests.py` — hash parity, valid/invalid contracts, ABI mismatches,
  ownership/double-release rules, dependency metadata integrity, stale versions,
  checksum escalation refusal, prohibited/strict min-level rejection, transitive
  invalidation, and reproducibility.
- `run_dep_adversarial_tests.py` — single-byte mutation sweeps, prefix
  truncations, forged `verified_by_kernel=1` claims on non-proof evidence kinds,
  CRLF injection, and unsorted/duplicate transitive pins.
- `run_dep_tests.py` — unified runner for both suites.
