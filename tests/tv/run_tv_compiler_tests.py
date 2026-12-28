#!/usr/bin/env python3
"""NVE Phase 10 compiler-output translation-validation qualification tests.

Unlike run_tv_cli_tests.py, this suite runs the real Nirqoba compiler on
integration fixtures, captures the actual emitted AST, TIR, MLIR, raw LLVM,
optimized LLVM, COFF object and PE executable bytes, builds a six-boundary
NVE-TRANSFORM-V1 chain with nirqoba-tv-gen, and verifies every boundary with
nirqoba-tv-check. It then mutates those real compiler outputs (stale source,
removed guards, tampered manifests, mutated target ABI, corrupted COFF/PE,
malformed artifacts, unsupported calling conventions, tampered bundles and
missing artifacts/dependencies) and checks that verification fails closed with
the expected status.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

FIXTURES = [
    "nve_runtime_guard_pass",
    "nve_reject_contracts_trust",
    "nve_capability_runtime_allow",
    "nve_runtime_standalone_reject_pass",
]

BOUNDARIES = [
    ("ast-to-tir", "ast", "tir"),
    ("tir-to-mlir", "tir", "mlir"),
    ("mlir-to-llvm-raw", "mlir", "llvm-raw"),
    ("llvm-optimize", "llvm-raw", "llvm"),
    ("llvm-to-object", "llvm", "object"),
    ("object-to-executable", "object", "executable"),
]

EMIT_KINDS = ["ast", "tir", "mlir", "llvm-raw", "llvm"]
SPEC_ID = "phase10-subset-v1"
SPEC_PATH = "docs/nve/COMPILER_CORRECTNESS_DESIGN.md"


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def replace_once(data: bytes, old: bytes, new: bytes) -> bytes:
    if old not in data:
        raise AssertionError(f"mutation target not present: {old!r}")
    return data.replace(old, new, 1)


def inject_fastcc(text: str) -> str:
    return re.sub(
        r"^define (internal |private )?",
        lambda m: "define " + (m.group(1) or "") + "fastcc ",
        text,
        flags=re.MULTILINE,
    )


def remove_lines_containing(data: bytes, needle: bytes) -> bytes:
    lines = data.split(b"\n")
    kept = [line for line in lines if needle not in line]
    if len(kept) == len(lines):
        raise AssertionError(f"no line contained {needle!r}")
    return b"\n".join(kept)


def mutate_coff_machine(data: bytes) -> bytes:
    if data[:2] != b"\x64\x86":
        raise AssertionError(f"unexpected COFF machine bytes: {data[:2]!r}")
    return b"\x4c\x01" + data[2:]


def mutate_pe_machine(data: bytes) -> bytes:
    if data[:2] != b"MZ":
        raise AssertionError("executable does not start with MZ")
    lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[lfanew : lfanew + 4] != b"PE\x00\x00":
        raise AssertionError("executable lacks PE signature")
    machine = data[lfanew + 4 : lfanew + 6]
    if machine != b"\x64\x86":
        raise AssertionError(f"unexpected PE machine bytes: {machine!r}")
    return data[: lfanew + 4] + b"\x4c\x01" + data[lfanew + 6 :]


class Suite:
    def __init__(self, compiler: Path, generator: Path, checker: Path, repo: Path) -> None:
        self.compiler = compiler
        self.generator = generator
        self.checker = checker
        self.repo = repo
        self.tmp = tempfile.TemporaryDirectory(prefix="nirqoba-tv-compiler-")
        self.root = Path(self.tmp.name)
        self.passed = 0
        self.failed = 0
        self.spec_sha256 = sha256_hex(
            (repo / SPEC_PATH).read_bytes()
        )

    def close(self) -> None:
        self.tmp.cleanup()

    # --- process helpers -------------------------------------------------
    def compile_emit(self, src: Path, out_dir: Path, kind: str) -> bytes:
        out_dir.mkdir(parents=True, exist_ok=True)
        proc = subprocess.run(
            [
                str(self.compiler), "build", str(src),
                "--out-dir", str(out_dir), f"--emit={kind}",
            ],
            capture_output=True,
            timeout=120,
        )
        if proc.returncode != 0:
            raise RuntimeError(
                f"compiler --emit={kind} failed for {src}: "
                + proc.stderr.decode("utf-8", "replace")[:600]
            )
        if not proc.stdout:
            raise RuntimeError(f"compiler --emit={kind} emitted no stdout for {src}")
        return proc.stdout

    def compile_artifact(self, src: Path, out_dir: Path, kind: str) -> bytes:
        out_dir.mkdir(parents=True, exist_ok=True)
        cmd = [str(self.compiler), "build", str(src), "--out-dir", str(out_dir)]
        if kind == "object":
            cmd.append("--emit=obj")
            name = "main.obj"
        elif kind == "executable":
            name = "main.exe"
        else:
            raise ValueError(kind)
        proc = subprocess.run(cmd, capture_output=True, timeout=180)
        if proc.returncode != 0:
            raise RuntimeError(
                f"compiler build ({kind}) failed for {src}: "
                + proc.stderr.decode("utf-8", "replace")[:600]
            )
        path = out_dir / name
        if not path.is_file():
            raise RuntimeError(f"compiler did not produce {path}")
        return path.read_bytes()

    def gen_bundle(
        self,
        transformation: str,
        input_path: Path,
        output_path: Path,
        bundle_path: Path,
        dep: Path | None = None,
    ) -> None:
        bundle_path.parent.mkdir(parents=True, exist_ok=True)
        cmd = [
            str(self.generator),
            "--transformation", transformation,
            "--input", str(input_path),
            "--output", str(output_path),
            "--spec-id", SPEC_ID,
            "--spec-sha256", self.spec_sha256,
            "--producer", "nirqoba-compiler",
            "--out", str(bundle_path),
        ]
        if dep is not None:
            cmd += ["--dep", str(dep)]
        proc = subprocess.run(cmd, capture_output=True, timeout=60)
        if proc.returncode != 0:
            raise RuntimeError(
                f"generator failed for {transformation}: "
                + proc.stderr.decode("utf-8", "replace")[:400]
            )

    def run_checker(self, args: list[str]) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [str(self.checker), *args],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=120,
        )

    def case(
        self,
        name: str,
        args: list[str],
        *,
        expected_exit: int,
        contains: list[str] | None = None,
        json_status: str | None = None,
        json_checks: int | None = None,
        json_dependencies: int | None = None,
        json_unresolved_has: str | None = None,
    ) -> subprocess.CompletedProcess[str]:
        proc = self.run_checker(args)
        ok = proc.returncode == expected_exit
        for needle in contains or []:
            if needle not in proc.stdout:
                ok = False
                print(f"  missing {needle!r} in stdout")
        if json_status is not None:
            try:
                payload = json.loads(proc.stdout)
                if payload.get("status") != json_status:
                    ok = False
                if payload.get("generator_trusted") is not False:
                    ok = False
                if payload.get("checker_id") != "nirqoba-tv-checker-v1":
                    ok = False
                if "TVChecker" not in " ".join(payload.get("trusted_components", [])):
                    ok = False
                checks = payload.get("checks", [])
                if json_checks is not None and len(checks) != json_checks:
                    ok = False
                if expected_exit == 0 and any(not c.get("passed") for c in checks):
                    ok = False
                if json_dependencies is not None:
                    if len(payload.get("dependencies", [])) != json_dependencies:
                        ok = False
                if json_unresolved_has is not None:
                    if not any(
                        json_unresolved_has in u for u in payload.get("unresolved", [])
                    ):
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
            print(f"  stdout: {proc.stdout[:1100]!r}")
            print(f"  stderr: {proc.stderr[:400]!r}")
        return proc

    def artifact_args(self, art: dict[str, Path], keys: list[str]) -> list[str]:
        out: list[str] = []
        for key in keys:
            out += ["--artifact", str(art[key])]
        return out

    def dep_args(self, deps: list[Path]) -> list[str]:
        out: list[str] = []
        for dep in deps:
            out += ["--dep", str(dep)]
        return out

    # --- fixture pipeline -------------------------------------------------
    def compile_fixture(self, fixture: str) -> dict[str, Path]:
        src = self.repo / "tests" / "integration" / "positive" / fixture / "main.nrqba"
        work = self.root / "fixtures" / fixture
        art_dir = work / "art"
        art_dir.mkdir(parents=True, exist_ok=True)
        art: dict[str, Path] = {}
        for kind in EMIT_KINDS:
            data = self.compile_emit(src, work / "emit" / kind, kind)
            path = art_dir / f"{kind}.bin"
            path.write_bytes(data)
            art[kind] = path
        for kind in ("object", "executable"):
            data = self.compile_artifact(src, work / "build" / kind, kind)
            path = art_dir / f"{kind}.bin"
            path.write_bytes(data)
            art[kind] = path
        return art

    def build_chain(self, fixture: str, art: dict[str, Path]) -> list[Path]:
        work = self.root / "fixtures" / fixture / "chain"
        work.mkdir(parents=True, exist_ok=True)
        bundles: list[Path] = []
        for index, (transformation, in_kind, out_kind) in enumerate(BOUNDARIES):
            bundle = work / f"{index}-{transformation}.nvetv"
            dep = bundles[-1] if bundles else None
            self.gen_bundle(
                transformation, art[in_kind], art[out_kind], bundle, dep=dep
            )
            bundles.append(bundle)
        return bundles

    # --- main ---------------------------------------------------------------
    def run(self) -> int:
        # Spec-hash consistency: generator must agree with Python's hash of
        # the committed design document.
        proc = subprocess.run(
            [str(self.generator), "--spec-hash", str(self.repo / SPEC_PATH)],
            capture_output=True, text=True, encoding="utf-8", timeout=30,
        )
        if proc.returncode == 0 and proc.stdout.strip() == self.spec_sha256:
            self.passed += 1
            print("[PASS] generator_spec_hash_matches_design_document")
        else:
            self.failed += 1
            print(f"[FAIL] generator_spec_hash_matches_design_document: {proc.stdout!r} {proc.stderr!r}")

        artifacts: dict[str, dict[str, Path]] = {}
        chains: dict[str, list[Path]] = {}
        for fixture in FIXTURES:
            print(f"--- compiling fixture {fixture} ---")
            art = self.compile_fixture(fixture)
            artifacts[fixture] = art
            bundles = self.build_chain(fixture, art)
            chains[fixture] = bundles
            all_keys = EMIT_KINDS + ["object", "executable"]
            for index, (transformation, in_kind, out_kind) in enumerate(BOUNDARIES):
                self.case(
                    f"{fixture}_{transformation}_prefix_chain_proven",
                    [
                        "verify", str(bundles[index]),
                        *self.artifact_args(art, all_keys),
                        *self.dep_args(bundles[:index]),
                    ],
                    expected_exit=0,
                    contains=[
                        "status: Proven",
                        f"transformation: {transformation}",
                    ],
                )
            final_checks = 4  # object-to-executable mandatory checks
            self.case(
                f"{fixture}_six_boundary_chain_proven_json",
                [
                    "verify", str(bundles[-1]),
                    *self.artifact_args(art, all_keys),
                    *self.dep_args(bundles[:-1]),
                    "--json",
                ],
                expected_exit=0,
                json_status="Proven",
                json_checks=final_checks,
                json_dependencies=5,
            )
            self.case(
                f"{fixture}_object_boundary_proven",
                [
                    "verify", str(bundles[4]),
                    *self.artifact_args(art, all_keys),
                    *self.dep_args(bundles[:4]),
                ],
                expected_exit=0,
                contains=["status: Proven", "check: object-symbols passed"],
            )
            self.case(
                f"{fixture}_executable_boundary_proven",
                [
                    "verify", str(bundles[5]),
                    *self.artifact_args(art, all_keys),
                    *self.dep_args(bundles[:5]),
                ],
                expected_exit=0,
                contains=["status: Proven", "check: executable-structure passed"],
            )

        # ================= Adversarial tests on real outputs ==============
        guard_art = artifacts["nve_runtime_guard_pass"]
        guard_chain = chains["nve_runtime_guard_pass"]
        reject_art = artifacts["nve_runtime_standalone_reject_pass"]
        reject_chain = chains["nve_runtime_standalone_reject_pass"]
        allow_art = artifacts["nve_capability_runtime_allow"]
        allow_chain = chains["nve_capability_runtime_allow"]
        trust_art = artifacts["nve_reject_contracts_trust"]
        trust_chain = chains["nve_reject_contracts_trust"]
        all_keys = EMIT_KINDS + ["object", "executable"]
        mut_root = self.root / "mutations"
        mut_root.mkdir(parents=True, exist_ok=True)

        def mut_file(name: str, data: bytes) -> Path:
            path = mut_root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            return path

        # --- Stale source / artifact binding ------------------------------
        stale_bundle = mut_root / "stale-ast-to-tir.nvetv"
        self.gen_bundle(
            "ast-to-tir", guard_art["ast"], guard_art["tir"], stale_bundle
        )
        stale_ast_sha = sha256_hex(guard_art["ast"].read_bytes())
        stale_tir_sha = sha256_hex(guard_art["tir"].read_bytes())
        # Same transformation bundle checked against a different fixture's
        # AST: the original AST artifact is absent and the bundle is Unproven.
        proc = self.case(
            "stale_source_other_fixture_ast_unproven",
            [
                "verify", str(stale_bundle),
                *self.artifact_args(trust_art, ["ast", "tir"]),
                "--json",
            ],
            expected_exit=3,
            json_status="Unproven",
            json_unresolved_has=f"artifact:{stale_ast_sha}",
        )
        # Claiming the wrong bytes under the bundle's expected digest must be
        # rejected as an invalid certificate, not silently accepted.
        self.case(
            "stale_source_claimed_digest_invalid",
            [
                "verify", str(stale_bundle),
                "--artifact", f"{stale_ast_sha}={trust_art['ast']}",
                "--artifact", str(guard_art["tir"]),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate", "digest mismatch"],
        )
        # Regenerating a bundle over the same transformation but with the
        # trust fixture's TIR proves instantiation independence: the guard
        # fixture's AST cannot prove the trust fixture's TIR.
        cross_bundle = mut_root / "cross-fixture-ast-to-tir.nvetv"
        self.gen_bundle(
            "ast-to-tir", guard_art["ast"], trust_art["tir"], cross_bundle
        )
        self.case(
            "cross_fixture_ast_to_tir_disproven",
            [
                "verify", str(cross_bundle),
                *self.artifact_args(guard_art, ["ast"]),
                *self.artifact_args(trust_art, ["tir"]),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: verification-obligations failed"],
        )
        # Missing / wrong-kind / superseded artifacts in a full chain.
        self.case(
            "chain_missing_executable_artifact_unproven",
            [
                "verify", str(guard_chain[-1]),
                *self.artifact_args(guard_art, ["ast", "tir", "mlir", "llvm-raw", "llvm", "object"]),
                *self.dep_args(guard_chain[:-1]),
            ],
            expected_exit=3,
            contains=[
                "status: Unproven",
                f"unresolved: artifact:{sha256_hex(guard_art['executable'].read_bytes())}",
            ],
        )
        self.case(
            "chain_missing_object_artifact_unproven",
            [
                "verify", str(guard_chain[-1]),
                *self.artifact_args(guard_art, ["ast", "tir", "mlir", "llvm-raw", "llvm", "executable"]),
                *self.dep_args(guard_chain[:-1]),
            ],
            expected_exit=3,
            contains=[
                "status: Unproven",
                f"unresolved: artifact:{sha256_hex(guard_art['object'].read_bytes())}",
            ],
        )
        self.case(
            "chain_wrong_kind_artifact_unproven",
            [
                "verify", str(guard_chain[-1]),
                *self.artifact_args(guard_art, ["ast", "tir", "mlir", "llvm-raw", "llvm"]),
                "--artifact", str(guard_art["object"]),
                "--artifact", str(guard_art["tir"]),
                *self.dep_args(guard_chain[:-1]),
            ],
            expected_exit=3,
            contains=["status: Unproven"],
        )
        # Stale object from another fixture cannot satisfy the guard chain.
        self.case(
            "chain_other_fixture_object_unproven",
            [
                "verify", str(guard_chain[-1]),
                *self.artifact_args(guard_art, ["ast", "tir", "mlir", "llvm-raw", "llvm", "executable"]),
                "--artifact", str(trust_art["object"]),
                *self.dep_args(guard_chain[:-1]),
            ],
            expected_exit=3,
            contains=["status: Unproven"],
        )

        # --- Missing / tampered dependencies ---------------------------------
        dep2_sha = sha256_hex(guard_chain[2].read_bytes())
        self.case(
            "chain_missing_middle_dependency_unproven",
            [
                "verify", str(guard_chain[-1]),
                *self.artifact_args(guard_art, all_keys),
                *self.dep_args([guard_chain[0], guard_chain[1], guard_chain[3], guard_chain[4]]),
            ],
            expected_exit=3,
            contains=["status: Unproven", f"unresolved: dependency:{dep2_sha}"],
        )
        tampered_dep = mut_file(
            "tampered-dep/2-mlir-to-llvm-raw.nvetv",
            guard_chain[2].read_bytes() + b"tampered\n",
        )
        self.case(
            "chain_tampered_dependency_bytes_unproven",
            [
                "verify", str(guard_chain[-1]),
                *self.artifact_args(guard_art, all_keys),
                *self.dep_args([guard_chain[0], guard_chain[1], tampered_dep, guard_chain[3], guard_chain[4]]),
            ],
            expected_exit=3,
            contains=["status: Unproven", f"unresolved: dependency:{dep2_sha}"],
        )
        # Dependency from a different fixture chain (valid bundle, wrong output
        # linkage) must not satisfy the guard chain.
        self.case(
            "chain_foreign_dependency_invalid_certificate",
            [
                "verify", str(guard_chain[4]),
                *self.artifact_args(guard_art, all_keys),
                *self.dep_args([guard_chain[0], guard_chain[1], guard_chain[2], trust_chain[3]]),
            ],
            expected_exit=3,
            contains=["status: Unproven", f"unresolved: dependency:{sha256_hex(guard_chain[3].read_bytes())}"],
        )
        # Mismatched chain link: a valid guard TIR->MLIR bundle declaring the
        # reject fixture's AST->TIR bundle as dependency. The dependency is
        # itself valid, but its TIR output is not this bundle's TIR input.
        mismatch_bundle = mut_root / "chain/mismatched-link.nvetv"
        self.gen_bundle(
            "tir-to-mlir",
            guard_art["tir"],
            guard_art["mlir"],
            mismatch_bundle,
            dep=reject_chain[0],
        )
        self.case(
            "chain_mismatched_link_invalid_certificate",
            [
                "verify", str(mismatch_bundle),
                *self.artifact_args(guard_art, ["tir", "mlir"]),
                *self.artifact_args(reject_art, ["ast", "tir"]),
                "--dep", str(reject_chain[0]),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate", "does not match this bundle's input"],
        )

        # --- Evidence tampering on real generated bundles --------------------
        real_bundle = guard_chain[5].read_bytes()
        tampered_body = replace_once(
            real_bundle, b"spec_id=" + SPEC_ID.encode(), b"spec_id=phase10-subset-v2"
        )
        self.case(
            "real_bundle_footer_tampered_invalid_certificate",
            [
                "verify", str(mut_file("bundle/footer-tampered.nvetv", tampered_body)),
                *self.artifact_args(guard_art, all_keys),
                *self.dep_args(guard_chain[:-1]),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        trunc_bundle = mut_file("bundle/truncated.nvetv", real_bundle[: len(real_bundle) // 2])
        self.case(
            "real_bundle_truncated_invalid_certificate",
            [
                "verify", str(trunc_bundle),
                *self.artifact_args(guard_art, all_keys),
                *self.dep_args(guard_chain[:-1]),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        extra_bundle = mut_file("bundle/extra-line.nvetv", real_bundle.replace(b"\n", b"\ncomment=x\n", 1))
        self.case(
            "real_bundle_extra_field_invalid_certificate",
            [
                "verify", str(extra_bundle),
                *self.artifact_args(guard_art, all_keys),
                *self.dep_args(guard_chain[:-1]),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )

        # --- Guard removal (semantic compiler-output mutations) --------------
        # TIR -> MLIR: drop the lowered and unlowered guard calls from the
        # actual MLIR output.
        guard_mlir = guard_art["mlir"].read_bytes()
        guard_mlir_no_guard = remove_lines_containing(guard_mlir, b"@nrq_nve_guard(")
        mut_mlir = mut_file("guard/mlir-no-guard.bin", guard_mlir_no_guard)
        mut_tml_bundle = mut_root / "guard/tir-to-mlir-no-guard.nvetv"
        self.gen_bundle("tir-to-mlir", guard_art["tir"], mut_mlir, mut_tml_bundle)
        self.case(
            "actual_mlir_guard_removed_tir_to_mlir_disproven",
            [
                "verify", str(mut_tml_bundle),
                "--artifact", str(guard_art["tir"]),
                "--artifact", str(mut_mlir),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: runtime-guards failed"],
        )
        # Standalone reject: drop the nrq_nve_reject_guard call from actual
        # LLVM raw.
        reject_llvm_raw = reject_art["llvm-raw"].read_bytes()
        reject_raw_no_guard = remove_lines_containing(
            reject_llvm_raw, b"call i32 @nrq_nve_reject_guard("
        )
        mut_raw = mut_file("guard/llvm-raw-no-reject.bin", reject_raw_no_guard)
        mut_mll_bundle = mut_root / "guard/mlir-to-llvm-no-reject.nvetv"
        self.gen_bundle("mlir-to-llvm-raw", reject_art["mlir"], mut_raw, mut_mll_bundle)
        self.case(
            "actual_llvm_raw_reject_guard_removed_disproven",
            [
                "verify", str(mut_mll_bundle),
                "--artifact", str(reject_art["mlir"]),
                "--artifact", str(mut_raw),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: runtime-guards failed"],
        )
        # Optimized LLVM: drop the tail call to nrq_nve_guard.
        guard_llvm = guard_art["llvm"].read_bytes()
        guard_llvm_no_guard = remove_lines_containing(
            guard_llvm, b"@nrq_nve_guard("
        )
        mut_opt = mut_file("guard/llvm-opt-no-guard.bin", guard_llvm_no_guard)
        mut_opt_bundle = mut_root / "guard/llvm-optimize-no-guard.nvetv"
        self.gen_bundle("llvm-optimize", guard_art["llvm-raw"], mut_opt, mut_opt_bundle)
        self.case(
            "actual_llvm_opt_guard_removed_disproven",
            [
                "verify", str(mut_opt_bundle),
                "--artifact", str(guard_art["llvm-raw"]),
                "--artifact", str(mut_opt),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: runtime-guards failed"],
        )
        # Capability fixture: drop the guard call from actual LLVM raw as well.
        allow_raw = allow_art["llvm-raw"].read_bytes()
        allow_raw_no_guard = remove_lines_containing(allow_raw, b"@nrq_nve_guard(")
        mut_allow_raw = mut_file("guard/llvm-raw-allow-no-guard.bin", allow_raw_no_guard)
        mut_allow_bundle = mut_root / "guard/mlir-to-llvm-allow-no-guard.nvetv"
        self.gen_bundle("mlir-to-llvm-raw", allow_art["mlir"], mut_allow_raw, mut_allow_bundle)
        self.case(
            "actual_capability_llvm_raw_guard_removed_disproven",
            [
                "verify", str(mut_allow_bundle),
                "--artifact", str(allow_art["mlir"]),
                "--artifact", str(mut_allow_raw),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: runtime-guards failed"],
        )

        # --- Manifest tampering ----------------------------------------------
        guard_manifest = b"56b960aeb21c750f"
        if guard_manifest not in guard_llvm:
            raise AssertionError("guard fixture manifest not found in LLVM output")
        opt_bad_manifest = guard_llvm.replace(
            guard_manifest, b"56b960aeb21c750e", 1
        )
        mut_opt_bm = mut_file("manifest/llvm-opt-bad-manifest.bin", opt_bad_manifest)
        mut_opt_bm_bundle = mut_root / "manifest/llvm-opt-bad-manifest.nvetv"
        self.gen_bundle("llvm-optimize", guard_art["llvm-raw"], mut_opt_bm, mut_opt_bm_bundle)
        self.case(
            "actual_llvm_opt_manifest_tampered_disproven",
            [
                "verify", str(mut_opt_bm_bundle),
                "--artifact", str(guard_art["llvm-raw"]),
                "--artifact", str(mut_opt_bm),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: manifest-integrity failed"],
        )
        # For TIR->MLIR the manifest-integrity contract is over decoded
        # obligation records, so corrupt a record (state runtime_enforced ->
        # proven) consistently across both MLIR sections.
        if b"|assert|runtime_enforced|" not in guard_mlir:
            raise AssertionError("guard MLIR manifest record not found")
        mlir_bad_manifest = guard_mlir.replace(
            b"|assert|runtime_enforced|", b"|assert|proven|"
        )
        mut_mlir_bm = mut_file("manifest/mlir-bad-record.bin", mlir_bad_manifest)
        mut_mlir_bm_bundle = mut_root / "manifest/tir-to-mlir-bad-record.nvetv"
        self.gen_bundle("tir-to-mlir", guard_art["tir"], mut_mlir_bm, mut_mlir_bm_bundle)
        self.case(
            "actual_mlir_manifest_record_tampered_disproven",
            [
                "verify", str(mut_mlir_bm_bundle),
                "--artifact", str(guard_art["tir"]),
                "--artifact", str(mut_mlir_bm),
            ],
            expected_exit=2,
            contains=["status: Disproven"],
        )

        # --- ABI / target mutations ------------------------------------------
        linux = b"x86_64-unknown-linux-gnu"
        opt_linux = guard_llvm.replace(b"x86_64-pc-windows-msvc", linux)
        mut_opt_linux = mut_file("abi/llvm-opt-linux.bin", opt_linux)
        mut_opt_linux_bundle = mut_root / "abi/llvm-optimize-linux.nvetv"
        self.gen_bundle("llvm-optimize", guard_art["llvm-raw"], mut_opt_linux, mut_opt_linux_bundle)
        self.case(
            "actual_llvm_opt_target_triple_mutated_disproven",
            [
                "verify", str(mut_opt_linux_bundle),
                "--artifact", str(guard_art["llvm-raw"]),
                "--artifact", str(mut_opt_linux),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: target-abi failed"],
        )
        # Raw LLVM has no target triple line, so prepend one that disagrees
        # with the real optimized output's target.
        raw_linux = b'target triple = "x86_64-unknown-linux-gnu"\n' + guard_art[
            "llvm-raw"
        ].read_bytes()
        mut_raw_linux = mut_file("abi/llvm-raw-linux.bin", raw_linux)
        mut_raw_linux_bundle = mut_root / "abi/llvm-optimize-input-linux.nvetv"
        self.gen_bundle(
            "llvm-optimize", mut_raw_linux, guard_art["llvm"], mut_raw_linux_bundle
        )
        self.case(
            "actual_llvm_optimize_input_abi_mutated_disproven",
            [
                "verify", str(mut_raw_linux_bundle),
                "--artifact", str(mut_raw_linux),
                "--artifact", str(guard_art["llvm"]),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: target-abi failed"],
        )
        # COFF object machine field changed from AMD64 to I386.
        obj_mut = mutate_coff_machine(guard_art["object"].read_bytes())
        mut_obj = mut_file("abi/object-i386.bin", obj_mut)
        mut_obj_bundle = mut_root / "abi/llvm-to-object-i386.nvetv"
        self.gen_bundle("llvm-to-object", guard_art["llvm"], mut_obj, mut_obj_bundle)
        self.case(
            "actual_coff_object_machine_mutated_disproven",
            [
                "verify", str(mut_obj_bundle),
                "--artifact", str(guard_art["llvm"]),
                "--artifact", str(mut_obj),
            ],
            expected_exit=2,
            contains=["status: Disproven"],
        )
        # PE executable machine field changed from AMD64 to I386.
        exe_mut = mutate_pe_machine(guard_art["executable"].read_bytes())
        mut_exe = mut_file("abi/exe-i386.bin", exe_mut)
        mut_exe_bundle = mut_root / "abi/object-to-executable-i386.nvetv"
        self.gen_bundle("object-to-executable", guard_art["object"], mut_exe, mut_exe_bundle)
        self.case(
            "actual_pe_executable_machine_mutated_disproven",
            [
                "verify", str(mut_exe_bundle),
                "--artifact", str(guard_art["object"]),
                "--artifact", str(mut_exe),
            ],
            expected_exit=2,
            contains=["status: Disproven"],
        )
        # Truncated PE executable.
        exe_trunc = guard_art["executable"].read_bytes()[: 0x200]
        mut_exe_trunc = mut_file("abi/exe-truncated.bin", exe_trunc)
        mut_exe_trunc_bundle = mut_root / "abi/object-to-executable-truncated.nvetv"
        self.gen_bundle(
            "object-to-executable", guard_art["object"], mut_exe_trunc, mut_exe_trunc_bundle
        )
        self.case(
            "actual_pe_executable_truncated_disproven",
            [
                "verify", str(mut_exe_trunc_bundle),
                "--artifact", str(guard_art["object"]),
                "--artifact", str(mut_exe_trunc),
            ],
            expected_exit=2,
            contains=["status: Disproven"],
        )
        # Truncated COFF object.
        obj_trunc = guard_art["object"].read_bytes()[:32]
        mut_obj_trunc = mut_file("abi/object-truncated.bin", obj_trunc)
        mut_obj_trunc_bundle = mut_root / "abi/llvm-to-object-truncated.nvetv"
        self.gen_bundle(
            "llvm-to-object", guard_art["llvm"], mut_obj_trunc, mut_obj_trunc_bundle
        )
        self.case(
            "actual_coff_object_truncated_disproven",
            [
                "verify", str(mut_obj_trunc_bundle),
                "--artifact", str(guard_art["llvm"]),
                "--artifact", str(mut_obj_trunc),
            ],
            expected_exit=2,
            contains=["status: Disproven"],
        )

        # --- Unsupported constructs (fail closed) -----------------------------
        raw_fast = inject_fastcc(
            guard_art["llvm-raw"].read_bytes().decode("utf-8")
        ).encode("utf-8")
        opt_fast = inject_fastcc(
            guard_llvm.decode("utf-8")
        ).encode("utf-8")
        if b"fastcc" not in raw_fast or b"fastcc" not in opt_fast:
            raise AssertionError("fastcc injection did not apply")
        mut_raw_fast = mut_file("unsupported/llvm-raw-fastcc.bin", raw_fast)
        mut_opt_fast = mut_file("unsupported/llvm-opt-fastcc.bin", opt_fast)
        mut_fast_bundle = mut_root / "unsupported/llvm-optimize-fastcc.nvetv"
        self.gen_bundle("llvm-optimize", mut_raw_fast, mut_opt_fast, mut_fast_bundle)
        self.case(
            "actual_llvm_fastcc_unsupported",
            [
                "verify", str(mut_fast_bundle),
                "--artifact", str(mut_raw_fast),
                "--artifact", str(mut_opt_fast),
            ],
            expected_exit=4,
            contains=["status: Unsupported"],
        )
        # Unsupported vector-like type in actual TIR (mutating return type).
        tir_bad = guard_art["tir"].read_bytes().replace(b"-> i64", b"-> i64x", 1)
        if tir_bad == guard_art["tir"].read_bytes():
            raise AssertionError("TIR return type mutation did not apply")
        mut_tir_bad = mut_file("unsupported/tir-bad-type.bin", tir_bad)
        mut_bad_bundle = mut_root / "unsupported/ast-to-tir-bad-type.nvetv"
        self.gen_bundle("ast-to-tir", guard_art["ast"], mut_tir_bad, mut_bad_bundle)
        self.case(
            "actual_tir_unsupported_type_unsupported",
            [
                "verify", str(mut_bad_bundle),
                "--artifact", str(guard_art["ast"]),
                "--artifact", str(mut_tir_bad),
            ],
            expected_exit=4,
            contains=["status: Unsupported"],
        )

        # --- Malformed artifacts ----------------------------------------------
        mlir_half = guard_mlir[: len(guard_mlir) // 2]
        mut_mlir_half = mut_file("malformed/mlir-truncated.bin", mlir_half)
        mut_mlir_half_bundle = mut_root / "malformed/tir-to-mlir-truncated.nvetv"
        self.gen_bundle("tir-to-mlir", guard_art["tir"], mut_mlir_half, mut_mlir_half_bundle)
        self.case(
            "actual_mlir_truncated_disproven",
            [
                "verify", str(mut_mlir_half_bundle),
                "--artifact", str(guard_art["tir"]),
                "--artifact", str(mut_mlir_half),
            ],
            expected_exit=2,
            contains=["status: Disproven"],
        )
        tir_garbage = mut_file("malformed/tir-garbage.bin", b"garbage tir\n")
        mut_tir_garbage_bundle = mut_root / "malformed/ast-to-tir-garbage.nvetv"
        self.gen_bundle("ast-to-tir", guard_art["ast"], tir_garbage, mut_tir_garbage_bundle)
        self.case(
            "actual_ast_to_tir_garbage_disproven",
            [
                "verify", str(mut_tir_garbage_bundle),
                "--artifact", str(guard_art["ast"]),
                "--artifact", str(tir_garbage),
            ],
            expected_exit=2,
            contains=["status: Disproven"],
        )

        # --- Resource limits on real chain ------------------------------------
        self.case(
            "real_chain_resource_limit_max_artifact_bytes",
            [
                "verify", str(guard_chain[-1]),
                *self.artifact_args(guard_art, all_keys),
                *self.dep_args(guard_chain[:-1]),
                "--max-artifact-bytes", "8",
            ],
            expected_exit=6,
            contains=["status: ResourceLimit"],
        )
        self.case(
            "real_chain_resource_limit_max_dependencies",
            [
                "verify", str(guard_chain[-1]),
                *self.artifact_args(guard_art, all_keys),
                *self.dep_args(guard_chain[:-1]),
                "--max-dependencies", "2",
            ],
            expected_exit=6,
            contains=["status: ResourceLimit"],
        )

        return 0


def resolve(path_text: str) -> Path:
    path = Path(path_text)
    if path.is_file():
        return path
    fallback = path.with_suffix("")
    if fallback.is_file():
        return fallback
    return path


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", default=str(repo / "build/msvc-dev/bin/nirqoba.exe"))
    parser.add_argument("--generator", default=str(repo / "build/msvc-dev/bin/nirqoba-tv-gen.exe"))
    parser.add_argument("--checker", default=str(repo / "build/msvc-dev/bin/nirqoba-tv-check.exe"))
    args = parser.parse_args()
    compiler = resolve(args.compiler)
    generator = resolve(args.generator)
    checker = resolve(args.checker)
    for label, path in (("compiler", compiler), ("generator", generator), ("checker", checker)):
        if not path.is_file():
            print(f"missing {label} executable: {path}", file=sys.stderr)
            return 2
    suite = Suite(compiler, generator, checker, repo)
    try:
        rc = suite.run()
    finally:
        suite.close()
    print(f"\nTV compiler-output tests: {suite.passed} passed, {suite.failed} failed")
    return 1 if (suite.failed or rc) else 0


if __name__ == "__main__":
    raise SystemExit(main())
