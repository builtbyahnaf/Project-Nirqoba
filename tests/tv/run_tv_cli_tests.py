#!/usr/bin/env python3
"""Standalone NVE Phase 10 translation-validation CLI qualification tests.

Builds canonical NVE-TRANSFORM-V1 bundles directly in Python (without linking
the TV kernel, the generator, or the compiler) and runs the independent
nirqoba-tv-check executable in separate processes, exercising positive and
negative evidence, chain linking, tampering, resource limits, and ABI checks.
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

REQUIRED_CHECKS = {
    "ast-to-tir": [
        "function-inventory",
        "signature-preservation",
        "verification-obligations",
        "module-qualification",
        "entry-point",
    ],
    "tir-to-mlir": [
        "function-inventory",
        "signature-preservation",
        "verification-obligations",
        "runtime-guards",
        "manifest-integrity",
        "call-graph-preservation",
        "drop-lowering",
        "entry-point",
    ],
    "mlir-to-llvm-raw": [
        "function-inventory",
        "signature-preservation",
        "verification-obligations",
        "runtime-guards",
        "manifest-integrity",
        "call-graph-preservation",
        "entry-point",
    ],
    "llvm-optimize": [
        "manifest-integrity",
        "exported-symbols",
        "signature-preservation",
        "runtime-guards",
        "target-abi",
        "entry-point",
    ],
    "llvm-to-object": [
        "object-symbols",
        "target-abi",
        "runtime-guards",
        "exported-symbols",
    ],
    "object-to-executable": [
        "executable-structure",
        "target-abi",
        "runtime-guards",
        "entry-point",
    ],
}

KINDS = {
    "ast-to-tir": ("ast", "tir"),
    "tir-to-mlir": ("tir", "mlir"),
    "mlir-to-llvm-raw": ("mlir", "llvm-raw"),
    "llvm-optimize": ("llvm-raw", "llvm-optimized"),
    "llvm-to-object": ("llvm-optimized", "object"),
    "object-to-executable": ("object", "executable"),
}


def percent_encode(text: str) -> str:
    out: list[str] = []
    for byte in text.encode("utf-8"):
        ch = chr(byte)
        if ch in UNRESERVED:
            out.append(ch)
        else:
            out.append(f"%{byte:02X}")
    return "".join(out)


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def bundle_body(
    transformation: str,
    input_kind: str,
    input_bytes: bytes,
    output_kind: str,
    output_bytes: bytes,
    *,
    spec_id: str = "phase10-cli-spec",
    spec_sha256: str | None = None,
    producer: str = "python-cli-fixture",
    checks: list[str] | None = None,
    deps: list[str] | None = None,
    transform_version: int = 1,
) -> str:
    if spec_sha256 is None:
        spec_sha256 = sha256_hex(b"phase10-cli-spec-record")
    if checks is None:
        checks = REQUIRED_CHECKS[transformation]
    deps = sorted(set(deps or []))
    lines = [
        "NVE-TRANSFORM-V1",
        f"transformation={transformation}",
        f"transform_version={transform_version}",
        f"spec_id={percent_encode(spec_id)}",
        f"spec_sha256={spec_sha256}",
        f"producer_kind={percent_encode(producer)}",
        f"input_kind={input_kind}",
        f"input_sha256={sha256_hex(input_bytes)}",
        f"input_size={len(input_bytes)}",
        f"output_kind={output_kind}",
        f"output_sha256={sha256_hex(output_bytes)}",
        f"output_size={len(output_bytes)}",
        f"required_check_count={len(checks)}",
    ]
    lines += [f"required_check={c}" for c in checks]
    lines.append(f"dependency_count={len(deps)}")
    lines += [f"dependency={d}" for d in deps]
    return "\n".join(lines) + "\n"


def with_footer(body: str) -> bytes:
    return (body + f"integrity_sha256={sha256_hex(body.encode('utf-8'))}\n").encode("utf-8")


def make_bundle(
    transformation: str,
    input_bytes: bytes,
    output_bytes: bytes,
    **kwargs,
) -> bytes:
    in_kind, out_kind = KINDS[transformation]
    return with_footer(
        bundle_body(
            transformation, in_kind, input_bytes, out_kind, output_bytes, **kwargs
        )
    )


AST_MAIN = (
    b"// module main (unit)\n"
    b"program\n"
    b"public function @main : int (1:1)\n"
    b"  params: none\n"
    b"  block\n"
    b"    return 0\n"
)

TIR_MAIN = (
    b"tir.module\n"
    b"  func @main() -> i64 {\n"
    b"    %0 = tir.const_int 0 : i64\n"
    b"    tir.return %0\n"
    b"  }\n"
)

MLIR_MAIN = (
    b"// === Unlowered MLIR (nrq dialect) ===\n"
    b'module attributes {nirqoba.nve_manifest = "NVE-MANIFEST-V5|0123456789abcdef|0"} {\n'
    b"  func.func @main() -> i64 {\n"
    b"    %c0 = arith.constant 0 : i64\n"
    b"    return %c0 : i64\n"
    b"  }\n"
    b"}\n"
    b"// === Lowered MLIR (LLVM dialect) ===\n"
    b'module attributes {nirqoba.nve_manifest = "NVE-MANIFEST-V5|0123456789abcdef|0"} {\n'
    b"  llvm.func @main() -> i64 {\n"
    b"    %c0 = llvm.mlir.constant(0 : i64) : i64\n"
    b"    llvm.return %c0 : i64\n"
    b"  }\n"
    b"}\n"
)

LLVM_RAW_MAIN = (
    b'target triple = "x86_64-pc-windows-msvc"\n'
    b'!0 = !{!"NVE-MANIFEST-V5|0123456789abcdef|0"}\n'
    b"define i64 @main() {\n"
    b"entry:\n"
    b"  ret i64 0\n"
    b"}\n"
)

LLVM_OPT_MAIN = (
    b'target triple = "x86_64-pc-windows-msvc"\n'
    b'!1 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}\n'
    b'!0 = !{!"NVE-MANIFEST-V5|0123456789abcdef|0"}\n'
    b"define i64 @main() {\n"
    b"entry:\n"
    b"  ret i64 0\n"
    b"}\n"
)

LLVM_RAW_GUARD = (
    b'target triple = "x86_64-pc-windows-msvc"\n'
    b'!0 = !{!"NVE-MANIFEST-V5|0123456789abcdef|0"}\n'
    b'@__nrq_strlit_0 = private constant [44 x i8] c"kind=runtime condition=\\22guard failed\\22\\00"\n'
    b"define i64 @main() {\n"
    b"entry:\n"
    b"  call void @nrq_nve_guard(i32 1, ptr nonnull @__nrq_strlit_0, "
    b"ptr nonnull @__nrq_strlit_0, ptr nonnull @__nrq_strlit_0)\n"
    b"  ret i64 0\n"
    b"}\n"
    b"declare void @nrq_nve_guard(i32, ptr, ptr, ptr)\n"
)

LLVM_OPT_GUARD = (
    b'target triple = "x86_64-pc-windows-msvc"\n'
    b'!1 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}\n'
    b'!0 = !{!"NVE-MANIFEST-V5|0123456789abcdef|0"}\n'
    b'@__nrq_strlit_0 = private constant [44 x i8] c"kind=runtime condition=\\22guard failed\\22\\00"\n'
    b"define i64 @main() {\n"
    b"entry:\n"
    b"  call void @nrq_nve_guard(i32 1, ptr nonnull @__nrq_strlit_0, "
    b"ptr nonnull @__nrq_strlit_0, ptr nonnull @__nrq_strlit_0)\n"
    b"  ret i64 0\n"
    b"}\n"
    b"declare void @nrq_nve_guard(i32, ptr, ptr, ptr)\n"
)

# AST runtime clause + matching TIR obligation/guard call.
AST_RUNTIME = (
    b"// module main (unit)\n"
    b"program\n"
    b"public function @main : int (1:1)\n"
    b"  params: none\n"
    b"  block\n"
    b"    verify runtime\n"
    b"      assert (value > 0)\n"
    b"    return 0\n"
)

TIR_RUNTIME = (
    b"tir.module\n"
    b"  func @main() -> i64 {\n"
    b'    %1 = tir.verify_obligation #1 kind=assert state=runtime_enforced '
    b'contract=nve-0123456789abcdef scope=function trust=verified "value > 0"\n'
    b"    %2 = tir.call @nve.runtime_guard(%0, %0, %0, %0)\n"
    b"    %0 = tir.const_int 0 : i64\n"
    b"    tir.return %0\n"
    b"  }\n"
)

MLIR_RUNTIME_GUARD = (
    b"// === Unlowered MLIR (nrq dialect) ===\n"
    b'module attributes {nirqoba.nve_manifest = "NVE-MANIFEST-V5|0123456789abcdef|1;O|main|main|1|assert|runtime_enforced|runtime_guard|runtime_guard||D%3Aunit|1|1|0|4|value%20%3E%200||||nve-0123456789abcdef|function|verified"} {\n'
    b"  func.func @main() -> i64 {\n"
    b"    %0 = call @nrq_nve_guard(%c1, %p, %q) : (i32, !llvm.ptr, !llvm.ptr) -> i32\n"
    b"    return %c0 : i64\n"
    b"  }\n"
    b"}\n"
    b"// === Lowered MLIR (LLVM dialect) ===\n"
    b'module attributes {nirqoba.nve_manifest = "NVE-MANIFEST-V5|0123456789abcdef|1;O|main|main|1|assert|runtime_enforced|runtime_guard|runtime_guard||D%3Aunit|1|1|0|4|value%20%3E%200||||nve-0123456789abcdef|function|verified"} {\n'
    b"  llvm.func @main() -> i64 {\n"
    b"    %0 = llvm.call tail @nrq_nve_guard(%c1, %p, %q) : (i32, !llvm.ptr, !llvm.ptr) -> i32\n"
    b"    llvm.return %c0 : i64\n"
    b"  }\n"
    b"}\n"
)

LLVM_RAW_RUNTIME = (
    b'target triple = "x86_64-pc-windows-msvc"\n'
    b'!0 = !{!"NVE-MANIFEST-V5|0123456789abcdef|1;O|main|main|1|assert|runtime_enforced|runtime_guard|runtime_guard||D%3Aunit|1|1|0|4|value%20%3E%200||||nve-0123456789abcdef|function|verified"}\n'
    b'@__nrq_strlit_0 = private constant [44 x i8] c"kind=runtime condition=\\22guard failed\\22\\00"\n'
    b"define i64 @main() {\n"
    b"entry:\n"
    b"  call void @nrq_nve_guard(i32 1, ptr nonnull @__nrq_strlit_0, "
    b"ptr nonnull @__nrq_strlit_0, ptr nonnull @__nrq_strlit_0)\n"
    b"  ret i64 0\n"
    b"}\n"
    b"declare void @nrq_nve_guard(i32, ptr, ptr, ptr)\n"
)


class Runner:
    def __init__(self, checker: Path, generator: Path | None) -> None:
        self.checker = checker
        self.generator = generator
        self.passed = 0
        self.failed = 0
        self.tmpdir = tempfile.TemporaryDirectory(prefix="nirqoba-tv-cli-")
        self.root = Path(self.tmpdir.name)

    def close(self) -> None:
        self.tmpdir.cleanup()

    def write(self, name: str, data: bytes) -> Path:
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def run(self, args: list[str]) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [str(self.checker), *args],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=60,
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
        json_unresolved_has: str | None = None,
        json_dependencies: int | None = None,
    ) -> subprocess.CompletedProcess[str]:
        proc = self.run(args)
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
                if not checks or any(not c.get("passed") for c in checks):
                    if expected_exit == 0:
                        ok = False
                if json_unresolved_has is not None:
                    if not any(json_unresolved_has in u for u in payload.get("unresolved", [])):
                        ok = False
                if json_dependencies is not None and len(payload.get("dependencies", [])) != json_dependencies:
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
            print(f"  stdout: {proc.stdout[:900]!r}")
            print(f"  stderr: {proc.stderr[:500]!r}")
        return proc


def main() -> int:
    repo_root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--checker",
        default=str(repo_root / "build/msvc-dev/bin/nirqoba-tv-check.exe"),
    )
    parser.add_argument(
        "--generator",
        default=str(repo_root / "build/msvc-dev/bin/nirqoba-tv-gen.exe"),
    )
    args = parser.parse_args()

    def resolve(path_text: str) -> Path:
        path = Path(path_text)
        if path.is_file():
            return path
        fallback = path.with_suffix("")
        if fallback.is_file():
            return fallback
        return path

    checker = resolve(args.checker)
    generator = resolve(args.generator)
    if not checker.is_file():
        print(f"TV checker executable not found: {checker}", file=sys.stderr)
        return 2

    r = Runner(checker, generator if generator.is_file() else None)
    try:
        ast = r.write("arts/ast.bin", AST_MAIN)
        tir = r.write("arts/tir.bin", TIR_MAIN)
        mlir = r.write("arts/mlir.bin", MLIR_MAIN)
        llvm_raw = r.write("arts/llvm_raw.bin", LLVM_RAW_MAIN)
        llvm_opt = r.write("arts/llvm_opt.bin", LLVM_OPT_MAIN)

        def single(transformation: str, in_path: Path, out_path: Path, **kwargs) -> bytes:
            return make_bundle(
                transformation, in_path.read_bytes(), out_path.read_bytes(), **kwargs
            )

        # --- Positive single-boundary bundles --------------------------------
        b_ast = r.write("bundles/ast_to_tir.nvetv", single("ast-to-tir", ast, tir))
        b_tml = r.write("bundles/tir_to_mlir.nvetv", single("tir-to-mlir", tir, mlir))
        b_mll = r.write(
            "bundles/mlir_to_llvm.nvetv", single("mlir-to-llvm-raw", mlir, llvm_raw)
        )
        b_opt = r.write(
            "bundles/llvm_opt.nvetv", single("llvm-optimize", llvm_raw, llvm_opt)
        )
        b_opt_guard = r.write(
            "bundles/llvm_opt_guard.nvetv",
            make_bundle(
                "llvm-optimize",
                LLVM_RAW_GUARD,
                LLVM_OPT_GUARD,
                producer="python-cli-guard",
            ),
        )
        guard_raw = r.write("arts/llvm_raw_guard.bin", LLVM_RAW_GUARD)
        guard_opt = r.write("arts/llvm_opt_guard.bin", LLVM_OPT_GUARD)

        r.case(
            "valid_ast_to_tir_text",
            ["verify", str(b_ast), "--artifact", str(ast), "--artifact", str(tir)],
            expected_exit=0,
            contains=[
                "status: Proven",
                "checker_id: nirqoba-tv-checker-v1",
                "transformation: ast-to-tir",
                "generator_trusted: false",
                "check: function-inventory passed",
                "check: entry-point passed",
                "trusted_components:",
            ],
        )
        r.case(
            "valid_ast_to_tir_json",
            [
                "verify", str(b_ast), "--artifact", str(ast), "--artifact", str(tir),
                "--json",
            ],
            expected_exit=0,
            json_status="Proven",
            json_checks=5,
            json_dependencies=0,
        )
        # Bounded JSON: dependency/artifact binding via --input/--output.
        r.case(
            "valid_input_output_binding",
            [
                "verify", str(b_ast), "--input", str(ast), "--output", str(tir),
            ],
            expected_exit=0,
            contains=["status: Proven"],
        )
        # Determinism.
        first = r.run(["verify", str(b_ast), "--artifact", str(ast), "--artifact", str(tir)])
        second = r.run(["verify", str(b_ast), "--artifact", str(ast), "--artifact", str(tir)])
        if first.returncode == 0 and first.stdout == second.stdout and first.stderr == second.stderr:
            r.passed += 1
            print("[PASS] deterministic_repeated_verification")
        else:
            r.failed += 1
            print("[FAIL] deterministic_repeated_verification")

        r.case(
            "valid_tir_to_mlir",
            ["verify", str(b_tml), "--artifact", str(tir), "--artifact", str(mlir)],
            expected_exit=0,
            contains=["status: Proven", "check: drop-lowering passed"],
        )
        r.case(
            "valid_mlir_to_llvm_raw",
            [
                "verify", str(b_mll), "--artifact", str(mlir),
                "--artifact", str(llvm_raw),
            ],
            expected_exit=0,
            contains=["status: Proven", "check: call-graph-preservation passed"],
        )
        r.case(
            "valid_llvm_optimize",
            [
                "verify", str(b_opt), "--artifact", str(llvm_raw),
                "--artifact", str(llvm_opt),
            ],
            expected_exit=0,
            contains=["status: Proven", "check: target-abi passed"],
        )
        r.case(
            "valid_llvm_optimize_with_runtime_guard",
            [
                "verify", str(b_opt_guard), "--artifact", str(guard_raw),
                "--artifact", str(guard_opt),
            ],
            expected_exit=0,
            contains=["status: Proven", "check: runtime-guards passed"],
        )

        # --- Full linked chain ------------------------------------------------
        b1 = single("ast-to-tir", ast, tir)
        b2 = single("tir-to-mlir", tir, mlir, deps=[sha256_hex(b1)])
        b3 = single(
            "mlir-to-llvm-raw", mlir, llvm_raw, deps=[sha256_hex(b2)]
        )
        b4 = single(
            "llvm-optimize", llvm_raw, llvm_opt, deps=[sha256_hex(b3)]
        )
        c1 = r.write("chain/1-ast-to-tir.nvetv", b1)
        c2 = r.write("chain/2-tir-to-mlir.nvetv", b2)
        c3 = r.write("chain/3-mlir-to-llvm.nvetv", b3)
        c4 = r.write("chain/4-llvm-optimize.nvetv", b4)
        chain_artifacts: list[str] = []
        for p in (ast, tir, mlir, llvm_raw, llvm_opt):
            chain_artifacts += ["--artifact", str(p)]
        chain_deps: list[str] = []
        for p in (c1, c2, c3):
            chain_deps += ["--dep", str(p)]
        r.case(
            "valid_four_stage_chain_json",
            ["verify", str(c4), *chain_artifacts, *chain_deps, "--json"],
            expected_exit=0,
            json_status="Proven",
            json_checks=6,
            json_dependencies=3,
        )
        # Missing middle dependency bundle.
        r.case(
            "missing_dependency_unproven",
            [
                "verify", str(c4), *chain_artifacts,
                "--dep", str(c1), "--dep", str(c3),
            ],
            expected_exit=3,
            contains=[
                "status: Unproven",
                f"unresolved: dependency:{sha256_hex(b2)}",
            ],
        )
        # Out-of-order dependency handling: checker receives bundles in any
        # order and resolves by digest.
        r.case(
            "dependencies_provided_out_of_order",
            [
                "verify", str(c4), *chain_artifacts,
                "--dep", str(c3), "--dep", str(c1), "--dep", str(c2),
            ],
            expected_exit=0,
            contains=["status: Proven"],
        )
        # Chain mismatch: c2b is locally valid but depends on c1 while its
        # input differs from c1's output.
        b2_mismatch = make_bundle(
            "tir-to-mlir", TIR_MAIN + b"\n", mlir.read_bytes(), deps=[sha256_hex(b1)]
        )
        c2b = r.write("chain/2b-mismatch.nvetv", b2_mismatch)
        tir2 = r.write("arts/tir2.bin", TIR_MAIN + b"\n")
        r.case(
            "chain_link_output_mismatch",
            [
                "verify", str(c2b), "--artifact", str(ast),
                "--artifact", str(tir), "--artifact", str(tir2),
                "--artifact", str(mlir), "--dep", str(c1),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate", "does not match this bundle's input"],
        )
        # Tampered dependency bytes (digest no longer matches declared link).
        tampered_dep = r.write("chain/1-tampered.nvetv", b1 + b"tamper")
        r.case(
            "tampered_dependency_not_found",
            [
                "verify", str(c2), "--artifact", str(tir),
                "--artifact", str(mlir), "--dep", str(tampered_dep),
            ],
            expected_exit=3,
            contains=[f"unresolved: dependency:{sha256_hex(b1)}"],
        )

        # --- Evidence integrity / tampering ----------------------------------
        body = bundle_body(
            "ast-to-tir", "ast", AST_MAIN, "tir", TIR_MAIN
        )
        r.case(
            "tampered_body_footer_mismatch",
            [
                "verify", str(r.write("bad/tampered_footer.nvetv", with_footer(body).replace(b"phase10-cli-spec", b"phase10-cli-spec".replace(b"spec", b"SPEC", 1)))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        r.case(
            "missing_trailing_lf",
            [
                "verify", str(r.write("bad/no_lf.nvetv", with_footer(body)[:-1])),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        r.case(
            "crlf_bundle_rejected",
            [
                "verify", str(r.write("bad/crlf.nvetv", with_footer(body).replace(b"\n", b"\r\n"))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        noncanonical = body.replace(
            "spec_id=phase10-cli-spec", "spec_id=phase10%2Dcli%2Dspec"
        )
        r.case(
            "noncanonical_percent_encoding",
            [
                "verify", str(r.write("bad/noncanonical.nvetv", with_footer(noncanonical))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        lowercase_percent = body.replace(
            "spec_id=phase10-cli-spec", "spec_id=phase10-cli%2dspec"
        )
        r.case(
            "lowercase_percent_encoding",
            [
                "verify", str(r.write("bad/lowercase.nvetv", with_footer(lowercase_percent))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        # Invalid transform version with a valid footer.
        bad_version = body.replace("transform_version=1", "transform_version=2")
        r.case(
            "unsupported_transform_version",
            [
                "verify", str(r.write("bad/version2.nvetv", with_footer(bad_version))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        # Unknown transformation with a valid footer.
        bad_transform = body.replace(
            "transformation=ast-to-tir", "transformation=ast-to-llvm"
        )
        r.case(
            "unknown_transformation",
            [
                "verify", str(r.write("bad/unknown_transform.nvetv", with_footer(bad_transform))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        # Wrong input/output artifact kinds for the declared transformation.
        swapped = bundle_body(
            "ast-to-tir", "tir", TIR_MAIN, "ast", AST_MAIN
        )
        r.case(
            "wrong_artifact_kinds_for_transformation",
            [
                "verify", str(r.write("bad/wrong_kinds.nvetv", with_footer(swapped))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        # Weak check list: omit one mandatory check with a valid footer.
        weak_checks = REQUIRED_CHECKS["ast-to-tir"][:-1]
        weak_body = bundle_body(
            "ast-to-tir", "ast", AST_MAIN, "tir", TIR_MAIN, checks=weak_checks
        )
        r.case(
            "weak_required_check_list",
            [
                "verify", str(r.write("bad/weak_checks.nvetv", with_footer(weak_body))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        # Duplicate check entry keeps the count but not the canonical list.
        dup_checks = REQUIRED_CHECKS["ast-to-tir"][:4] + ["entry-point", "entry-point"]
        dup_body = bundle_body(
            "ast-to-tir", "ast", AST_MAIN, "tir", TIR_MAIN, checks=dup_checks
        )
        r.case(
            "duplicate_required_check_list",
            [
                "verify", str(r.write("bad/dup_checks.nvetv", with_footer(dup_body))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )
        # Unsorted dependency digests.
        unsorted_deps = sorted([sha256_hex(b"d1"), sha256_hex(b"d2")], reverse=True)
        unsorted_body = bundle_body(
            "ast-to-tir", "ast", AST_MAIN, "tir", TIR_MAIN
        )
        # Build manually to preserve the unsorted order.
        parts = unsorted_body.split("dependency_count=0\n")
        unsorted_body = (
            parts[0]
            + "dependency_count=2\n"
            + f"dependency={unsorted_deps[0]}\n"
            + f"dependency={unsorted_deps[1]}\n"
        )
        r.case(
            "unsorted_dependencies",
            [
                "verify", str(r.write("bad/unsorted_deps.nvetv", with_footer(unsorted_body))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate"],
        )

        # --- Artifact binding / staleness ------------------------------------
        r.case(
            "claimed_input_digest_mismatch",
            ["verify", str(b_ast), "--input", str(tir)],
            expected_exit=5,
            contains=["status: InvalidCertificate", "digest mismatch"],
        )
        # Use --artifact <claimed>=<path> with a valid-looking but wrong claim.
        r.case(
            "artifact_claimed_digest_mismatch",
            [
                "verify", str(b_ast),
                "--artifact", f"{sha256_hex(b'wrong')}={ast}",
                "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate", "digest mismatch"],
        )
        r.case(
            "missing_input_artifact_unproven",
            ["verify", str(b_ast), "--artifact", str(tir)],
            expected_exit=3,
            contains=["status: Unproven", f"unresolved: artifact:{sha256_hex(AST_MAIN)}"],
        )
        r.case(
            "stale_artifact_unproven_json",
            ["verify", str(b_ast), "--artifact", str(tir2), "--json"],
            expected_exit=3,
            json_status="Unproven",
            json_unresolved_has=f"artifact:{sha256_hex(AST_MAIN)}",
        )
        r.case(
            "declared_size_mismatch",
            [
                "verify", str(r.write("bad/wrong_size.nvetv", with_footer(body.replace(f"output_size={len(TIR_MAIN)}", f"output_size={len(TIR_MAIN) + 1}")))),
                "--artifact", str(ast), "--artifact", str(tir),
            ],
            expected_exit=5,
            contains=["status: InvalidCertificate", "size mismatch"],
        )
        r.case(
            "missing_artifact_file_is_cli_error",
            ["verify", str(b_ast), "--artifact", str(r.root / "no_such_file.bin")],
            expected_exit=1,
        )
        r.case("unknown_option_is_usage_error", ["verify", str(b_ast), "--bogus"], expected_exit=1)
        r.case("wrong_command_is_usage_error", ["frobnicate", str(b_ast)], expected_exit=1)

        # --- Behavior mutations per boundary ---------------------------------
        # AST -> TIR: runtime obligation downgraded to a static state.
        tir_static = TIR_RUNTIME.replace(b"state=runtime_enforced", b"state=proven")
        r.case(
            "behavior_ast_to_tir_runtime_demoted",
            [
                "verify",
                str(r.write("mut/ast_tir_demoted.nvetv", make_bundle("ast-to-tir", AST_RUNTIME, tir_static))),
                "--artifact", str(r.write("arts/ast_runtime.bin", AST_RUNTIME)),
                "--artifact", str(r.write("arts/tir_static.bin", tir_static)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: verification-obligations failed"],
        )
        # AST -> TIR: entry point missing in TIR (renamed helper).
        tir_helper = (
            b"tir.module\n"
            b"  func @helper() -> i64 {\n"
            b"    %0 = tir.const_int 0 : i64\n"
            b"    tir.return %0\n"
            b"  }\n"
        )
        r.case(
            "behavior_ast_to_tir_function_removed",
            [
                "verify",
                str(r.write("mut/ast_tir_missing_main.nvetv", make_bundle("ast-to-tir", AST_MAIN, tir_helper))),
                "--artifact", str(ast),
                "--artifact", str(r.write("arts/tir_helper.bin", tir_helper)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: function-inventory failed"],
        )
        # TIR -> MLIR: guard call removed from lowered MLIR.
        ast_rt = r.write("arts/ast_runtime.bin", AST_RUNTIME)
        tir_rt = r.write("arts/tir_runtime.bin", TIR_RUNTIME)
        mlir_rt = r.write("arts/mlir_runtime_guard.bin", MLIR_RUNTIME_GUARD)
        mlir_no_guard = MLIR_RUNTIME_GUARD.replace(
            b"    %0 = llvm.call tail @nrq_nve_guard(%c1, %p, %q) : (i32, !llvm.ptr, !llvm.ptr) -> i32\n",
            b"",
        )
        mlir_ng = r.write("arts/mlir_runtime_noguard.bin", mlir_no_guard)
        r.case(
            "behavior_tir_to_mlir_guard_removed",
            [
                "verify",
                str(r.write("mut/tir_mlir_noguard.nvetv", make_bundle("tir-to-mlir", TIR_RUNTIME, mlir_no_guard))),
                "--artifact", str(tir_rt), "--artifact", str(mlir_ng),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: runtime-guards failed"],
        )
        # TIR -> MLIR: manifest changed between unlowered and lowered MLIR.
        mlir_manifest_change = MLIR_RUNTIME_GUARD.replace(
            b"llvm.func @main() -> i64 {\n",
            b"llvm.func @main() -> i64 {\n  // placeholder\n",
        ).replace(
            b"module attributes {nirqoba.nve_manifest = \"NVE-MANIFEST-V5|0123456789abcdef|1;O|main|main|1|assert|runtime_enforced|runtime_guard|runtime_guard||D%3Aunit|1|1|0|4|value%20%3E%200||||nve-0123456789abcdef|function|verified\"} {\n  llvm.func",
            b"module attributes {nirqoba.nve_manifest = \"NVE-MANIFEST-V5|0123456789abcdef|0\"} {\n  llvm.func",
        )
        r.case(
            "behavior_tir_to_mlir_manifest_changed",
            [
                "verify",
                str(r.write("mut/tir_mlir_manifest.nvetv", make_bundle("tir-to-mlir", TIR_RUNTIME, mlir_manifest_change))),
                "--artifact", str(tir_rt),
                "--artifact", str(r.write("arts/mlir_manifest_changed.bin", mlir_manifest_change)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: manifest-integrity failed"],
        )
        # TIR -> MLIR: runtime TIR with obligation but output simply drops it.
        r.case(
            "behavior_tir_to_mlir_obligation_dropped",
            [
                "verify",
                str(r.write("mut/tir_mlir_dropped.nvetv", make_bundle("tir-to-mlir", TIR_RUNTIME, MLIR_MAIN))),
                "--artifact", str(tir_rt), "--artifact", str(mlir),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: verification-obligations failed"],
        )
        # MLIR -> LLVM raw: guard call dropped in LLVM.
        llvm_raw_ago = LLVM_RAW_RUNTIME.replace(
            b"  call void @nrq_nve_guard(i32 1, ptr nonnull @__nrq_strlit_0, ptr nonnull @__nrq_strlit_0, ptr nonnull @__nrq_strlit_0)\n",
            b"",
        )
        r.case(
            "behavior_mlir_to_llvm_guard_removed",
            [
                "verify",
                str(r.write("mut/mlir_llvm_noguard.nvetv", make_bundle("mlir-to-llvm-raw", MLIR_RUNTIME_GUARD, llvm_raw_ago))),
                "--artifact", str(mlir_rt),
                "--artifact", str(r.write("arts/llvm_raw_aguard.bin", llvm_raw_ago)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: runtime-guards failed"],
        )
        # MLIR -> LLVM raw: manifest mismatch.
        llvm_bad_manifest = LLVM_RAW_RUNTIME.replace(
            b"NVE-MANIFEST-V5|0123456789abcdef|1;O|main|main|1|assert|runtime_enforced|runtime_guard|runtime_guard||D%3Aunit|1|1|0|4|value%20%3E%200||||nve-0123456789abcdef|function|verified",
            b"NVE-MANIFEST-V5|0123456789abcdef|0",
        )
        r.case(
            "behavior_mlir_to_llvm_manifest_mismatch",
            [
                "verify",
                str(r.write("mut/mlir_llvm_manifest.nvetv", make_bundle("mlir-to-llvm-raw", MLIR_RUNTIME_GUARD, llvm_bad_manifest))),
                "--artifact", str(mlir_rt),
                "--artifact", str(r.write("arts/llvm_raw_badmanifest.bin", llvm_bad_manifest)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: manifest-integrity failed"],
        )
        # MLIR -> LLVM raw: target-neutral entry point removed.
        llvm_no_main = (
            b'target triple = "x86_64-pc-windows-msvc"\n'
            b'!0 = !{!"NVE-MANIFEST-V5|0123456789abcdef|0"}\n'
            b"define i64 @other() {\n"
            b"entry:\n"
            b"  ret i64 0\n"
            b"}\n"
        )
        r.case(
            "behavior_mlir_to_llvm_entry_removed",
            [
                "verify",
                str(r.write("mut/mlir_llvm_nomain.nvetv", make_bundle("mlir-to-llvm-raw", MLIR_MAIN, llvm_no_main))),
                "--artifact", str(mlir),
                "--artifact", str(r.write("arts/llvm_raw_nomain.bin", llvm_no_main)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: function-inventory failed"],
        )
        # LLVM optimize: guard string metadata mutated in optimized output.
        opt_changed_marker = LLVM_OPT_GUARD.replace(
            b'c"kind=runtime condition=\\22guard failed\\22\\00"',
            b'c"kind=assert condition=\\22value > 0\\22\\00"',
        )
        r.case(
            "behavior_llvm_optimize_guard_metadata_mutated",
            [
                "verify",
                str(r.write("mut/llvm_opt_marker.nvetv", make_bundle("llvm-optimize", LLVM_RAW_GUARD, opt_changed_marker))),
                "--artifact", str(guard_raw),
                "--artifact", str(r.write("arts/llvm_opt_marker.bin", opt_changed_marker)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: runtime-guards failed"],
        )
        # LLVM optimize: guard call dropped from optimized output.
        opt_no_guard = LLVM_OPT_GUARD.replace(
            b"  call void @nrq_nve_guard(i32 1, ptr nonnull @__nrq_strlit_0, ptr nonnull @__nrq_strlit_0, ptr nonnull @__nrq_strlit_0)\n",
            b"",
        )
        r.case(
            "behavior_llvm_optimize_guard_call_dropped",
            [
                "verify",
                str(r.write("mut/llvm_opt_noguard.nvetv", make_bundle("llvm-optimize", LLVM_RAW_GUARD, opt_no_guard))),
                "--artifact", str(guard_raw),
                "--artifact", str(r.write("arts/llvm_opt_noguard.bin", opt_no_guard)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: runtime-guards failed"],
        )
        # LLVM optimize: exported main disappears.
        opt_no_main = (
            b'target triple = "x86_64-pc-windows-msvc"\n'
            b'!1 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}\n'
            b'!0 = !{!"NVE-MANIFEST-V5|0123456789abcdef|0"}\n'
            b"define internal i64 @main() {\n"
            b"entry:\n"
            b"  ret i64 0\n"
            b"}\n"
        )
        r.case(
            "behavior_llvm_optimize_export_hidden",
            [
                "verify",
                str(r.write("mut/llvm_opt_hidden.nvetv", make_bundle("llvm-optimize", LLVM_RAW_MAIN, opt_no_main))),
                "--artifact", str(llvm_raw),
                "--artifact", str(r.write("arts/llvm_opt_hidden.bin", opt_no_main)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: exported-symbols failed"],
        )
        # LLVM optimize: wrong target triple in optimized output.
        opt_wrong_triple = LLVM_OPT_MAIN.replace(
            b'target triple = "x86_64-pc-windows-msvc"',
            b'target triple = "x86_64-unknown-linux-gnu"',
        )
        r.case(
            "abi_llvm_optimize_wrong_target_triple",
            [
                "verify",
                str(r.write("mut/llvm_opt_triple.nvetv", make_bundle("llvm-optimize", LLVM_RAW_MAIN, opt_wrong_triple))),
                "--artifact", str(llvm_raw),
                "--artifact", str(r.write("arts/llvm_opt_wrongtriple.bin", opt_wrong_triple)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: target-abi failed"],
        )
        # LLVM optimize: wrong target metadata triple in optimized output.
        opt_wrong_meta = LLVM_OPT_MAIN.replace(
            b'!"nrqoba.target.triple", !"x86_64-pc-windows-msvc"',
            b'!"nrqoba.target.triple", !"aarch64-pc-windows-msvc"',
        )
        r.case(
            "abi_llvm_optimize_wrong_metadata_triple",
            [
                "verify",
                str(r.write("mut/llvm_opt_meta.nvetv", make_bundle("llvm-optimize", LLVM_RAW_MAIN, opt_wrong_meta))),
                "--artifact", str(llvm_raw),
                "--artifact", str(r.write("arts/llvm_opt_wrongmeta.bin", opt_wrong_meta)),
            ],
            expected_exit=2,
            contains=["status: Disproven", "check: target-abi failed"],
        )
        # LLVM optimize: non-default calling convention is outside the subset.
        # Both sides use fastcc so signature comparison reaches the
        # unsupported-calling-convention path rather than a mismatch.
        raw_fastcc = LLVM_RAW_MAIN.replace(
            b"define i64 @main()", b"define fastcc i64 @main()"
        )
        opt_fastcc = LLVM_OPT_MAIN.replace(
            b"define i64 @main()", b"define fastcc i64 @main()"
        )
        r.case(
            "abi_llvm_optimize_fastcc_unsupported",
            [
                "verify",
                str(r.write("mut/llvm_opt_fastcc.nvetv", make_bundle("llvm-optimize", raw_fastcc, opt_fastcc))),
                "--artifact", str(r.write("arts/llvm_raw_fastcc.bin", raw_fastcc)),
                "--artifact", str(r.write("arts/llvm_opt_fastcc.bin", opt_fastcc)),
            ],
            expected_exit=4,
            contains=["status: Unsupported", "fastcc"],
        )
        # Malformed artifacts fail closed as Disproven (not proof).
        r.case(
            "malformed_tir_disproven",
            [
                "verify",
                str(r.write("mut/ast_tir_garbage.nvetv", make_bundle("ast-to-tir", AST_MAIN, b"garbage tir\n"))),
                "--artifact", str(ast),
                "--artifact", str(r.write("arts/garbage_tir.bin", b"garbage tir\n")),
            ],
            expected_exit=2,
            contains=["status: Disproven", "malformed"],
        )
        # Out-of-subset type fails closed as Unsupported.
        tir_bad_type = TIR_MAIN.replace(b"-> i64", b"-> i64x")
        r.case(
            "unsupported_type_unsupported",
            [
                "verify",
                str(r.write("mut/ast_tir_badtype.nvetv", make_bundle("ast-to-tir", AST_MAIN, tir_bad_type))),
                "--artifact", str(ast),
                "--artifact", str(r.write("arts/tir_badtype.bin", tir_bad_type)),
            ],
            expected_exit=4,
            contains=["status: Unsupported", "unsupported"],
        )

        # --- Resource limits -------------------------------------------------
        r.case(
            "limit_max_bundle_bytes",
            [
                "verify", str(b_ast), "--artifact", str(ast), "--artifact", str(tir),
                "--max-bytes", "16",
            ],
            expected_exit=6,
            contains=["status: ResourceLimit"],
        )
        r.case(
            "limit_max_artifact_bytes",
            [
                "verify", str(b_ast), "--artifact", str(ast), "--artifact", str(tir),
                "--max-artifact-bytes", "4",
            ],
            expected_exit=6,
            contains=["status: ResourceLimit"],
        )
        r.case(
            "limit_max_dependencies",
            [
                "verify", str(c4), *chain_artifacts, *chain_deps,
                "--max-dependencies", "1",
            ],
            expected_exit=6,
            contains=["status: ResourceLimit"],
        )
        r.case(
            "limit_max_depth",
            [
                "verify", str(c4), *chain_artifacts, *chain_deps,
                "--max-depth", "0",
            ],
            expected_exit=6,
            contains=["status: ResourceLimit"],
        )

        # --- hash subcommand and generator CLI -------------------------------
        proc = r.run(["hash", str(ast)])
        if proc.returncode == 0 and proc.stdout.strip() == sha256_hex(AST_MAIN):
            r.passed += 1
            print("[PASS] hash_subcommand")
        else:
            r.failed += 1
            print(f"[FAIL] hash_subcommand: rc={proc.returncode} out={proc.stdout!r}")

        if r.generator is not None:
            gen_out = r.root / "gen" / "generated.nvetv"
            proc = subprocess.run(
                [str(r.generator), "--spec-hash", str(ast)],
                capture_output=True, text=True, encoding="utf-8", timeout=30,
            )
            if proc.returncode == 0 and proc.stdout.strip() == sha256_hex(AST_MAIN):
                r.passed += 1
                print("[PASS] generator_spec_hash")
            else:
                r.failed += 1
                print(f"[FAIL] generator_spec_hash: rc={proc.returncode} {proc.stderr!r}")
            if gen_out.exists():
                gen_out.unlink()
            gen_out.parent.mkdir(parents=True, exist_ok=True)
            proc = subprocess.run(
                [
                    str(r.generator), "--transformation", "ast-to-tir",
                    "--input", str(ast), "--output", str(tir),
                    "--spec-id", "phase10-cli-spec",
                    "--spec-sha256", sha256_hex(b"phase10-cli-spec-record"),
                    "--producer", "python-cli-fixture", "--out", str(gen_out),
                ],
                capture_output=True, text=True, encoding="utf-8", timeout=30,
            )
            generated_ok = proc.returncode == 0 and gen_out.read_bytes() == with_footer(body) if gen_out.exists() else False
            if generated_ok:
                r.passed += 1
                print("[PASS] generator_matches_python_serializer")
            else:
                r.failed += 1
                print(f"[FAIL] generator_matches_python_serializer: rc={proc.returncode} {proc.stderr!r}")
            r.case(
                "generator_output_verifies",
                [
                    "verify", str(gen_out), "--artifact", str(ast),
                    "--artifact", str(tir),
                ],
                expected_exit=0,
                contains=["status: Proven"],
            )
            proc = subprocess.run(
                [
                    str(r.generator), "--transformation", "ast-to-tir",
                    "--input", str(ast), "--output", str(tir),
                    "--spec-id", "phase10-cli-spec",
                    "--spec-sha256", "NOTHEX", "--out", str(gen_out),
                ],
                capture_output=True, text=True, encoding="utf-8", timeout=30,
            )
            if proc.returncode == 5:
                r.passed += 1
                print("[PASS] generator_rejects_bad_spec_hash")
            else:
                r.failed += 1
                print(f"[FAIL] generator_rejects_bad_spec_hash: rc={proc.returncode}")
            proc = subprocess.run(
                [
                    str(r.generator), "--transformation", "bogus",
                    "--input", str(ast), "--output", str(tir),
                    "--spec-id", "x", "--spec-sha256", sha256_hex(b"x"),
                ],
                capture_output=True, text=True, encoding="utf-8", timeout=30,
            )
            if proc.returncode == 1:
                r.passed += 1
                print("[PASS] generator_unknown_transformation_usage_error")
            else:
                r.failed += 1
                print(f"[FAIL] generator_unknown_transformation_usage_error: rc={proc.returncode}")
    finally:
        r.close()

    print(f"\nTV CLI tests: {r.passed} passed, {r.failed} failed")
    return 1 if r.failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
