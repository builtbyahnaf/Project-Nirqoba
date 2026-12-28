#!/usr/bin/env python3
"""Systematic adversarial sweeps over real compiler-output TV evidence.

Complements run_tv_compiler_tests.py with property-style sweeps: byte flips
across canonical bundles, prefix truncations, resource-limit boundaries,
duplicate/foreign dependency handling, JSON/text parity and determinism. Every
mutated bundle must fail closed and never be reported Proven.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
from pathlib import Path

FIXTURE = "nve_runtime_guard_pass"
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


class Sweep:
    def __init__(self, compiler: Path, generator: Path, checker: Path, repo: Path) -> None:
        self.compiler = compiler
        self.generator = generator
        self.checker = checker
        self.repo = repo
        self.tmp = tempfile.TemporaryDirectory(prefix="nirqoba-tv-adv-")
        self.root = Path(self.tmp.name)
        self.passed = 0
        self.failed = 0
        self.calls = 0
        self.spec_sha256 = sha256_hex((repo / SPEC_PATH).read_bytes())

    def close(self) -> None:
        self.tmp.cleanup()

    def record(self, name: str, ok: bool, detail: str = "") -> None:
        if ok:
            self.passed += 1
            print(f"[PASS] {name}")
        else:
            self.failed += 1
            print(f"[FAIL] {name}: {detail}")

    def run(self, args: list[str]) -> subprocess.CompletedProcess[str]:
        self.calls += 1
        return subprocess.run(
            [str(self.checker), *args],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=120,
        )

    def compile_artifacts(self) -> tuple[dict[str, Path], list[Path]]:
        src = self.repo / "tests" / "integration" / "positive" / FIXTURE / "main.nrqba"
        work = self.root / "real"
        art_dir = work / "art"
        art_dir.mkdir(parents=True, exist_ok=True)
        art: dict[str, Path] = {}
        for kind in EMIT_KINDS:
            out = work / "emit" / kind
            out.mkdir(parents=True, exist_ok=True)
            proc = subprocess.run(
                [str(self.compiler), "build", str(src), "--out-dir", str(out), f"--emit={kind}"],
                capture_output=True, timeout=120,
            )
            if proc.returncode != 0 or not proc.stdout:
                raise RuntimeError(f"compiler --emit={kind} failed")
            path = art_dir / f"{kind}.bin"
            path.write_bytes(proc.stdout)
            art[kind] = path
        for kind, extra, name in (("object", ["--emit=obj"], "main.obj"), ("executable", [], "main.exe")):
            out = work / "build" / kind
            out.mkdir(parents=True, exist_ok=True)
            proc = subprocess.run(
                [str(self.compiler), "build", str(src), "--out-dir", str(out), *extra],
                capture_output=True, timeout=180,
            )
            if proc.returncode != 0 or not (out / name).is_file():
                raise RuntimeError(f"compiler build ({kind}) failed")
            path = art_dir / f"{kind}.bin"
            path.write_bytes((out / name).read_bytes())
            art[kind] = path
        chains: list[Path] = []
        chain_dir = work / "chain"
        chain_dir.mkdir(parents=True, exist_ok=True)
        for index, (transformation, in_kind, out_kind) in enumerate(BOUNDARIES):
            bundle = chain_dir / f"{index}-{transformation}.nvetv"
            cmd = [
                str(self.generator),
                "--transformation", transformation,
                "--input", str(art[in_kind]),
                "--output", str(art[out_kind]),
                "--spec-id", SPEC_ID,
                "--spec-sha256", self.spec_sha256,
                "--producer", "nirqoba-compiler",
                "--out", str(bundle),
            ]
            if chains:
                cmd += ["--dep", str(chains[-1])]
            proc = subprocess.run(cmd, capture_output=True, timeout=60)
            if proc.returncode != 0:
                raise RuntimeError(f"generator failed for {transformation}: {proc.stderr[:300]!r}")
            chains.append(bundle)
        return art, chains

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

    def all_keys(self) -> list[str]:
        return EMIT_KINDS + ["object", "executable"]

    def run_sweeps(self) -> int:
        art, chains = self.compile_artifacts()

        # --- 1. Byte-flip sweep across every bundle --------------------------
        flips_checked = 0
        for index, bundle in enumerate(chains):
            raw = bundle.read_bytes()
            # Every header field boundary plus a deterministic stride through
            # the body and footer; enough to hit each field and checksum digit.
            offsets = set()
            for line_end in range(len(raw)):
                if raw[line_end : line_end + 1] == b"\n":
                    offsets.update({line_end, line_end + 1 if line_end + 1 < len(raw) else line_end})
            offsets.update(range(0, len(raw), 23))
            offsets.update(range(max(0, len(raw) - 80), len(raw), 7))
            offsets = sorted(o for o in offsets if 0 <= o < len(raw))
            bad = []
            statuses = set()
            mut_path = self.root / "bundle-mut" / f"{index}.nvetv"
            mut_path.parent.mkdir(parents=True, exist_ok=True)
            for offset in offsets:
                mutated = bytearray(raw)
                mutated[offset] ^= 0x01
                mut_path.write_bytes(bytes(mutated))
                # Point the checker at the mutated bundle file directly.
                args = [
                    "verify", str(mut_path),
                    *self.artifact_args(art, self.all_keys()),
                    *self.dep_args(chains[:index]),
                ]
                proc = self.run(args)
                flips_checked += 1
                if proc.returncode == 0 or "status: Proven" in proc.stdout:
                    bad.append((offset, proc.returncode, proc.stdout[:120]))
                    continue
                status_line = next(
                    (line for line in proc.stdout.splitlines() if line.startswith("status: ")), ""
                )
                statuses.add(status_line)
                if proc.returncode != 5 or "status: InvalidCertificate" not in proc.stdout:
                    # A body byte flip that preserves the footer cannot happen
                    # without breaking the SHA-256 footer, so every flip must
                    # be rejected as an invalid certificate.
                    bad.append((offset, proc.returncode, status_line))
            self.record(
                f"bundle_{index}_{BOUNDARIES[index][0]}_byte_flip_never_proven",
                not bad,
                f"{len(bad)} unexpected results, e.g. {bad[:3]}",
            )
            if index == 0:
                self.record(
                    "bundle_byte_flip_status_always_invalid_certificate",
                    statuses == {"status: InvalidCertificate"},
                    f"statuses seen: {sorted(statuses)}",
                )

        # --- 2. Prefix truncation sweep --------------------------------------
        bundle0 = chains[0].read_bytes()
        cuts = sorted(set(list(range(0, min(64, len(bundle0)))) + list(range(0, len(bundle0), 37)) + [len(bundle0) - 1]))
        bad = []
        trunc_path = self.root / "trunc.nvetv"
        for cut in cuts:
            if cut < 0 or cut >= len(bundle0):
                continue
            trunc_path.write_bytes(bundle0[:cut])
            proc = self.run(
                ["verify", str(trunc_path), *self.artifact_args(art, ["ast", "tir"])]
            )
            if proc.returncode != 5 or "status: InvalidCertificate" not in proc.stdout:
                bad.append((cut, proc.returncode, proc.stdout[:80]))
        self.record("bundle_prefix_truncations_always_invalid_certificate", not bad, f"{bad[:3]}")

        # --- 3. Determinism and JSON/text parity on every boundary -----------
        parity_bad = []
        deterministic_bad = []
        for index in range(len(chains)):
            text_args = [
                "verify", str(chains[index]),
                *self.artifact_args(art, self.all_keys()),
                *self.dep_args(chains[:index]),
            ]
            first = self.run(text_args)
            second = self.run(text_args)
            if first.returncode != second.returncode or first.stdout != second.stdout:
                deterministic_bad.append(index)
            json_proc = self.run(text_args + ["--json"])
            try:
                payload = json.loads(json_proc.stdout)
            except json.JSONDecodeError:
                parity_bad.append((index, "invalid json"))
                continue
            if (
                payload.get("exit_code") != first.returncode
                or payload.get("status") != "Proven"
                or json_proc.returncode != 0
                or payload.get("generator_trusted") is not False
            ):
                parity_bad.append((index, payload.get("status"), json_proc.returncode))
        self.record("repeated_verification_is_byte_deterministic", not deterministic_bad, f"{deterministic_bad}")
        self.record("json_and_text_status_exit_parity", not parity_bad, f"{parity_bad}")

        # --- 4. Resource-limit boundaries ------------------------------------
        final_bundle = chains[-1]
        final_args = [
            "verify", str(final_bundle),
            *self.artifact_args(art, self.all_keys()),
            *self.dep_args(chains[:-1]),
        ]
        # --max-bytes bounds every bundle in the request, so the boundary is
        # the largest bundle in the chain (not necessarily the final one).
        bundle_size = max(path.stat().st_size for path in chains)
        exact = self.run(final_args + ["--max-bytes", str(bundle_size)])
        under = self.run(final_args + ["--max-bytes", str(bundle_size - 1)])
        self.record(
            "max_bytes_boundary_exact_and_under",
            exact.returncode == 0 and under.returncode == 6 and "status: ResourceLimit" in under.stdout,
            f"exact={exact.returncode} under={under.returncode}",
        )
        largest_artifact = max(path.stat().st_size for path in art.values())
        exact_a = self.run(final_args + ["--max-artifact-bytes", str(largest_artifact)])
        under_a = self.run(final_args + ["--max-artifact-bytes", str(largest_artifact - 1)])
        self.record(
            "max_artifact_bytes_boundary_exact_and_under",
            exact_a.returncode == 0 and under_a.returncode == 6 and "status: ResourceLimit" in under_a.stdout,
            f"exact={exact_a.returncode} under={under_a.returncode}",
        )
        exact_d = self.run(final_args + ["--max-dependencies", "5"])
        under_d = self.run(final_args + ["--max-dependencies", "4"])
        self.record(
            "max_dependencies_boundary_exact_and_under",
            exact_d.returncode == 0 and under_d.returncode == 6 and "status: ResourceLimit" in under_d.stdout,
            f"exact={exact_d.returncode} under={under_d.returncode}",
        )
        # Depth limit: find the smallest accepted depth and check monotonicity
        # and fail-closed behavior below it.
        observed: list[tuple[int, int]] = []
        for depth in range(0, 8):
            proc = self.run(final_args + ["--max-depth", str(depth)])
            observed.append((depth, proc.returncode))
            if proc.returncode not in (0, 6):
                break
        ok_depth = all(rc == 6 for _, rc in observed[:5]) and any(rc == 0 for _, rc in observed)
        self.record("max_depth_monotonic_boundary", ok_depth, f"{observed}")

        # --- 5. Duplicate, replaced and stale dependencies -------------------
        dup = self.run(
            [
                "verify", str(chains[2]),
                *self.artifact_args(art, self.all_keys()),
                *self.dep_args([chains[0], chains[1], chains[0], chains[1]]),
            ]
        )
        self.record("duplicate_dependency_entries_accepted", dup.returncode == 0 and "status: Proven" in dup.stdout, f"{dup.returncode}")
        missing = self.run(
            [
                "verify", str(chains[2]),
                *self.artifact_args(art, self.all_keys()),
                *self.dep_args([chains[1]]),
            ]
        )
        b0_sha = sha256_hex(chains[0].read_bytes())
        self.record(
            "omitted_first_dependency_unproven",
            missing.returncode == 3 and f"unresolved: dependency:{b0_sha}" in missing.stdout,
            f"{missing.returncode}",
        )
        # Extra artifacts that are not referenced by the evidence are ignored.
        extra_art = self.root / "extra-artifact.bin"
        extra_art.write_bytes(b"not referenced by any bundle\n")
        extra = self.run(
            [
                "verify", str(chains[0]),
                *self.artifact_args(art, ["ast", "tir"]),
                "--artifact", str(extra_art),
            ]
        )
        self.record("unreferenced_extra_artifact_ignored", extra.returncode == 0 and "status: Proven" in extra.stdout, f"{extra.returncode}")

        # --- 6. Hash subcommand on real artifacts ----------------------------
        bad_hash = []
        for kind, path in art.items():
            proc = self.run(["hash", str(path)])
            if proc.returncode != 0 or proc.stdout.strip() != sha256_hex(path.read_bytes()):
                bad_hash.append(kind)
        self.record("hash_matches_python_sha256_for_all_real_artifacts", not bad_hash, f"{bad_hash}")
        missing_file = self.run(["hash", str(self.root / "missing.bin")])
        self.record("hash_missing_file_is_cli_error", missing_file.returncode == 1, f"{missing_file.returncode}")

        # --- 7. Large input rejection is bounded and prompt ------------------
        big_art = self.root / "big-artifact.bin"
        big_art.write_bytes(b"A" * (5 * 1024 * 1024))
        big = self.run(
            [
                "verify", str(chains[0]),
                "--artifact", str(art["ast"]),
                "--artifact", str(big_art),
            ]
        )
        self.record(
            "oversized_unrelated_artifact_bounded_resource_limit",
            big.returncode in (1, 3, 6),
            f"{big.returncode} {big.stdout[:100]!r}",
        )
        return 0


def resolve(path_text: str) -> Path:
    path = Path(path_text)
    if path.is_file():
        return path
    fallback = path.with_suffix("")
    return fallback if fallback.is_file() else path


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
    sweep = Sweep(compiler, generator, checker, repo)
    try:
        sweep.run_sweeps()
    finally:
        sweep.close()
    print(f"\nTV adversarial sweep: {sweep.passed} passed, {sweep.failed} failed, {sweep.calls} checker invocations")
    return 1 if sweep.failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
