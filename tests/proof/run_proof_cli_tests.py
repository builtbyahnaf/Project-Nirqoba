#!/usr/bin/env python3
"""Standalone NVE Phase 9 proof-check CLI qualification tests.

This test builds canonical NVE-PROOF-BUNDLE-V1 fixtures directly (without
linking the compiler, proof generator, or AI tooling) and runs the independent
``nirqoba-proof-check`` executable in a separate process. It verifies all six
proof states, strict assumption/axiom modes, deterministic output, and that
malformed or tampered certificates fail closed with the documented exit codes.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
from pathlib import Path

UNRESERVED = set(
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-"
)


def percent_encode(text: str) -> str:
    data = text.encode("utf-8")
    out: list[str] = []
    for byte in data:
        ch = chr(byte)
        if ch in UNRESERVED:
            out.append(ch)
        else:
            out.append(f"%{byte:02X}")
    return "".join(out)


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def string_list(count_key: str, item_key: str, items: list[str]) -> list[str]:
    lines = [f"{count_key}={len(items)}"]
    lines.extend(f"{item_key}={percent_encode(item)}" for item in items)
    return lines


def step_line(
    step_id: int,
    rule: str,
    proposition: str,
    *,
    premises: list[int] | None = None,
    label: str = "",
    discharged: int = 0,
    ref_prop_sha256: str = "-",
) -> str:
    premises = premises or []
    premise_text = "".join(f" {p}" for p in premises)
    return (
        f"step={step_id} {rule} {discharged} {percent_encode(label)} "
        f"{ref_prop_sha256} {len(premises)}{premise_text} {proposition}"
    )


def serialize_certificate(
    obligation_id: str,
    conclusion_step_id: int,
    steps: list[str],
    *,
    generator_kind: str = "external-fixture",
    assumptions: list[str] | None = None,
    axioms: list[str] | None = None,
    dependencies: list[str] | None = None,
) -> str:
    body_lines = [
        "NVE-PROOF-V1",
        f"obligation_id={percent_encode(obligation_id)}",
        f"generator_kind={percent_encode(generator_kind)}",
        f"conclusion_step_id={conclusion_step_id}",
    ]
    body_lines += string_list(
        "declared_assumption_count", "declared_assumption", assumptions or []
    )
    body_lines += string_list("declared_axiom_count", "declared_axiom", axioms or [])
    body_lines += string_list("dependency_count", "dependency", dependencies or [])
    body_lines.append(f"step_count={len(steps)}")
    body_lines.extend(steps)
    body_lines.append("END-STEPS")
    body = ("\n".join(body_lines) + "\n").encode("utf-8")
    return body.decode("utf-8") + f"integrity_sha256={sha256_hex(body)}\n"


def serialize_obligation(
    obligation_id: str,
    proposition: str,
    *,
    source_file: str = "standalone_fixture.nveproof",
    origin_kind: str = "manual",
    dependencies: list[str] | None = None,
) -> str:
    spec_sha = sha256_hex(f"fixture-spec:{proposition}".encode("utf-8"))
    lines = [
        "NVE-OBLIGATION-V1",
        f"obligation_id={percent_encode(obligation_id)}",
        f"proposition={proposition}",
        f"source_file={percent_encode(source_file)}",
        "source_line=1",
        "source_column=1",
        f"origin_kind={percent_encode(origin_kind)}",
    ]
    lines += string_list("dependency_count", "dependency", dependencies or [])
    lines.append(f"spec_sha256={spec_sha}")
    lines.append("END-OBLIGATION")
    return "\n".join(lines) + "\n"


def serialize_bundle(
    obligation: str,
    certificate: str,
) -> bytes:
    text = (
        "NVE-PROOF-BUNDLE-V1\n"
        "---OBLIGATION---\n"
        f"{obligation}"
        "---CERTIFICATE---\n"
        f"{certificate}"
        "---END-BUNDLE---\n"
    )
    return text.encode("utf-8")


def make_bundle(
    obligation_id: str,
    proposition: str,
    steps: list[str],
    conclusion_step_id: int,
    *,
    assumptions: list[str] | None = None,
    axioms: list[str] | None = None,
    dependencies: list[str] | None = None,
    generator_kind: str = "external-fixture",
) -> bytes:
    obligation = serialize_obligation(
        obligation_id, proposition, dependencies=dependencies
    )
    certificate = serialize_certificate(
        obligation_id,
        conclusion_step_id,
        steps,
        generator_kind=generator_kind,
        assumptions=assumptions,
        axioms=axioms,
        dependencies=dependencies,
    )
    return serialize_bundle(obligation, certificate)


class Runner:
    def __init__(self, checker: Path) -> None:
        self.checker = checker
        self.passed = 0
        self.failed = 0
        self.tmpdir = tempfile.TemporaryDirectory(prefix="nirqoba-proof-cli-")
        self.root = Path(self.tmpdir.name)

    def close(self) -> None:
        self.tmpdir.cleanup()

    def write(self, name: str, data: bytes) -> Path:
        path = self.root / name
        path.write_bytes(data)
        return path

    def run(self, args: list[str]) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [str(self.checker), *args],
            capture_output=True,
            text=True,
            encoding="utf-8",
            timeout=30,
        )

    def case(
        self,
        name: str,
        path: Path,
        *,
        expected_exit: int,
        extra_args: list[str] | None = None,
        expect_in_stdout: list[str] | None = None,
        json_status: str | None = None,
    ) -> subprocess.CompletedProcess[str]:
        args = ["verify", str(path), *(extra_args or [])]
        proc = self.run(args)
        ok = proc.returncode == expected_exit
        for needle in expect_in_stdout or []:
            if needle not in proc.stdout:
                ok = False
        if json_status is not None:
            try:
                payload = json.loads(proc.stdout)
                if payload.get("status") != json_status:
                    ok = False
                if payload.get("generator_trusted") is not False:
                    ok = False
                if payload.get("checker_id") != "nirqoba-proof-kernel-v1":
                    ok = False
                if "ProofChecker" not in payload.get("tcb_components", []):
                    ok = False
            except (json.JSONDecodeError, TypeError):
                ok = False
        if ok:
            self.passed += 1
            print(f"[PASS] {name}")
        else:
            self.failed += 1
            print(f"[FAIL] {name}")
            print(f"  expected exit {expected_exit}, got {proc.returncode}")
            print(f"  stdout: {proc.stdout[:800]!r}")
            print(f"  stderr: {proc.stderr[:800]!r}")
        return proc


def main() -> int:
    repo_root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--checker",
        default=str(repo_root / "build/msvc-dev/bin/nirqoba-proof-check.exe"),
    )
    args = parser.parse_args()
    checker = Path(args.checker)
    if not checker.is_file():
        fallback = checker.with_suffix("")
        if fallback.is_file():
            checker = fallback
        else:
            print(f"proof checker executable not found: {checker}", file=sys.stderr)
            return 2

    r = Runner(checker)
    try:
        # 1. Proven + deterministic output + JSON trust-boundary report.
        valid_bundle = make_bundle(
            "obl-cli-valid",
            "(BoolConst true)",
            [step_line(1, "TrueIntro", "(BoolConst true)")],
            1,
        )
        valid_path = r.write("valid_true.nveproof", valid_bundle)
        first = r.case(
            "valid_true_proven_text",
            valid_path,
            expected_exit=0,
            expect_in_stdout=[
                "status: Proven",
                "checker_id: nirqoba-proof-kernel-v1",
                "generator_trusted: false",
                "tcb_components: ProofCrypto, ProofIR, ProofSerializer, ProofChecker",
                "proposition: (BoolConst true)",
                "spec_validity_note:",
            ],
        )
        second = r.run(["verify", str(valid_path)])
        if first.stdout == second.stdout and second.returncode == 0:
            r.passed += 1
            print("[PASS] deterministic_repeated_verification")
        else:
            r.failed += 1
            print("[FAIL] deterministic_repeated_verification")
        r.case(
            "valid_true_proven_json",
            valid_path,
            expected_exit=0,
            extra_args=["--json"],
            json_status="Proven",
        )

        # 2. Disproven: false ground comparison is an explicit refutation.
        false_cmp = "(Lt (IntConst 10) (IntConst 3))"
        r.case(
            "false_comparison_disproven",
            r.write(
                "false_cmp.nveproof",
                make_bundle(
                    "obl-cli-disproven",
                    false_cmp,
                    [step_line(1, "IntCompareEval", false_cmp)],
                    1,
                ),
            ),
            expected_exit=2,
            extra_args=["--json"],
            json_status="Disproven",
        )

        # 3. Unproven: missing dependency remains distinct from invalid input.
        r.case(
            "missing_dependency_unproven",
            r.write(
                "missing_dep.nveproof",
                make_bundle(
                    "obl-cli-unproven",
                    "(BoolConst true)",
                    [
                        step_line(
                            1,
                            "DependencyRef",
                            "(BoolConst true)",
                            label="missing-lemma",
                        )
                    ],
                    1,
                    dependencies=["missing-lemma"],
                ),
            ),
            expected_exit=3,
            extra_args=["--json"],
            json_status="Unproven",
            expect_in_stdout=[],
        )

        # 4. Unsupported: quantified obligation is well-formed but out of scope.
        r.case(
            "quantified_obligation_unsupported",
            r.write(
                "unsupported_quant.nveproof",
                make_bundle(
                    "obl-cli-unsupported",
                    "(ForAll n (BoolConst true))",
                    [step_line(1, "TrueIntro", "(BoolConst true)")],
                    1,
                ),
            ),
            expected_exit=4,
            extra_args=["--json"],
            json_status="Unsupported",
        )

        # 5. InvalidCertificate: tampered body (valid structure, bad digest) and
        # non-canonical percent-encoding (re-signed so parsing is reached).
        tampered = valid_bundle.replace(
            b"generator_kind=external-fixture",
            b"generator_kind=zexternal-fixture",
        )
        if tampered == valid_bundle:
            r.failed += 1
            print("[FAIL] tamper_fixture_setup")
        r.case(
            "tampered_certificate_invalid",
            r.write("tampered.nveproof", tampered),
            expected_exit=5,
            extra_args=["--json"],
            json_status="InvalidCertificate",
        )
        r.case(
            "noncanonical_percent_encoding_invalid",
            r.write(
                "noncanonical.nveproof",
                make_bundle(
                    "obl-cli-noncanonical",
                    "(Var a%2Db)",
                    [step_line(1, "TrueIntro", "(BoolConst true)")],
                    1,
                ),
            ),
            expected_exit=5,
            extra_args=["--json"],
            json_status="InvalidCertificate",
        )

        # 6. ResourceLimit: step budget exceeded and file byte budget exceeded.
        r.case(
            "step_limit_resource_limit",
            valid_path,
            expected_exit=6,
            extra_args=["--max-steps", "0", "--json"],
            json_status="ResourceLimit",
        )
        r.case(
            "byte_limit_resource_limit",
            valid_path,
            expected_exit=6,
            extra_args=["--max-bytes", "64", "--json"],
            json_status="ResourceLimit",
        )

        # 7. Explicit assumptions/axioms are reported, and strict modes reject
        # them unless a host allowlist is supplied (CLI strict has none).
        assumption_bundle = make_bundle(
            "obl-cli-assumption",
            "(Var P)",
            [step_line(1, "Assumption", "(Var P)", label="host_hypothesis")],
            1,
            assumptions=["host_hypothesis"],
        )
        assumption_path = r.write("assumption.nveproof", assumption_bundle)
        r.case(
            "assumption_reported_unconditionally_untrusted",
            assumption_path,
            expected_exit=0,
            extra_args=["--json"],
            json_status="Proven",
            expect_in_stdout=['"host_hypothesis"'],
        )
        r.case(
            "strict_assumptions_rejects",
            assumption_path,
            expected_exit=5,
            extra_args=["--strict-assumptions", "--json"],
            json_status="InvalidCertificate",
        )

        axiom_bundle = make_bundle(
            "obl-cli-axiom",
            "(Var Q)",
            [step_line(1, "Axiom", "(Var Q)", label="host_axiom")],
            1,
            axioms=["host_axiom"],
        )
        axiom_path = r.write("axiom.nveproof", axiom_bundle)
        r.case(
            "axiom_reported_and_strict_axioms_rejects",
            axiom_path,
            expected_exit=0,
            extra_args=["--json"],
            json_status="Proven",
        )
        r.case(
            "strict_axioms_rejects",
            axiom_path,
            expected_exit=5,
            extra_args=["--strict-axioms", "--json"],
            json_status="InvalidCertificate",
        )

        # 8. Operational CLI errors use exit 1, not proof states.
        bad_usage = r.run(["verify"])
        if bad_usage.returncode == 1:
            r.passed += 1
            print("[PASS] cli_usage_error_exit_1")
        else:
            r.failed += 1
            print(f"[FAIL] cli_usage_error_exit_1: got {bad_usage.returncode}")
    finally:
        r.close()

    print(f"[SUMMARY] passed={r.passed} failed={r.failed}")
    return 0 if r.failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
