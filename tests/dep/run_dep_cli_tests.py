#!/usr/bin/env python3
"""Standalone CLI qualification tests for `nirqoba-dep-check` (NVE Phase 12)."""

import argparse
import hashlib
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def make_contract(
    symbol: str = "ext_hash",
    dep: str = "crypto_ext",
    cc: str = "C",
    ownership: str = "borrow",
    release: str = "none",
    align: int = 8,
    size: int = 8,
    declared_trust: str = "contract_verified",
    effects: str = "memory,secret",
) -> str:
    body = (
        f"format_version=NVE-FFI-CONTRACT-V1\n"
        f"contract_version=1.0.0\n"
        f"symbol={symbol}\n"
        f"dependency={dep}\n"
        f"abi=C\n"
        f"calling_convention={cc}\n"
        f"platform=\n"
        f"variadic=0\n"
        f"fixed_param_count=1\n"
        f"effects={effects}\n"
        f"capability_count=1\n"
        f"capability=mem.read\n"
        f"declared_trust={declared_trust}\n"
        f"evidence_sha256=\n"
        f"return=int:8:8:unknown:unknown:unknown:0:0:0:-1\n"
        f"param_count=1\n"
        f"param=0:buf:ptr%3Cbyte%3E:{size}:{align}:{ownership}:valid_read:shared:call_duration:{release}:1:0:0:0:1:0:-1\n"
        f"callback_count=0\n"
    )
    digest = sha256_hex(body.encode("utf-8"))
    return body + f"integrity_sha256={digest}\n"


def make_dep_meta(
    dep_id: str = "crypto_ext",
    version: str = "1.2.0",
    payload: bytes = b"abc",
    requested_trust: str = "contract_verified",
    evidence_lines=None,
    transitive_lines=None,
    abi_triple: str = "x86_64-pc-windows-msvc",
    pointer_size: int = 8,
) -> str:
    if evidence_lines is None:
        ev_hash = sha256_hex(f"contract-check-{dep_id}".encode("utf-8"))
        evidence_lines = [f"contract_check:{ev_hash}:1.226-beta:0"]
    if transitive_lines is None:
        transitive_lines = []
    content_sha = sha256_hex(payload)
    body = (
        f"format_version=NVE-DEP-META-V1\n"
        f"dependency_id={dep_id}\n"
        f"version={version}\n"
        f"content_sha256={content_sha}\n"
        f"content_size={len(payload)}\n"
        f"contract_version=1.0.0\n"
        f"abi_triple={abi_triple}\n"
        f"pointer_size={pointer_size}\n"
        f"calling_convention=C\n"
        f"requested_trust={requested_trust}\n"
        f"contract_count=0\n"
        f"evidence_count={len(evidence_lines)}\n"
    )
    for line in evidence_lines:
        body += f"evidence={line}\n"
    body += f"transitive_count={len(transitive_lines)}\n"
    for line in transitive_lines:
        body += f"transitive={line}\n"
    digest = sha256_hex(body.encode("utf-8"))
    return body + f"integrity_sha256={digest}\n"


def run_cli(tool: Path, args: list[str]) -> subprocess.CompletedProcess:
    return subprocess.run(
        [str(tool), *args],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--tool",
        default="build/msvc-dev/bin/nirqoba-dep-check.exe",
        help="Path to nirqoba-dep-check binary",
    )
    args = parser.parse_args()
    tool = Path(args.tool)
    if not tool.exists():
        print(f"FAIL: tool not found: {tool}", file=sys.stderr)
        return 1

    passed = 0
    failed = 0

    def check(name: str, cond: bool, detail: str = ""):
        nonlocal passed, failed
        if cond:
            print(f"PASS: {name}")
            passed += 1
        else:
            print(f"FAIL: {name} {detail}", file=sys.stderr)
            failed += 1

    with tempfile.TemporaryDirectory(prefix="nrq_dep_cli_") as td:
        tmp = Path(td)

        # 1. hash matches Python SHA-256
        sample = tmp / "sample.bin"
        sample.write_bytes(b"nirqoba-phase12")
        p = run_cli(tool, ["hash", str(sample)])
        check("hash_matches_sha256", p.returncode == 0 and p.stdout.strip() == sha256_hex(b"nirqoba-phase12"), p.stdout + p.stderr)

        # 2. valid contract (text & json)
        c_ok = tmp / "ok.contract"
        c_ok.write_text(make_contract(), encoding="utf-8", newline="\n")
        p = run_cli(tool, ["verify-contract", str(c_ok), "--json"])
        j = json.loads(p.stdout) if p.returncode == 0 else {}
        check("contract_valid_json", p.returncode == 0 and j.get("ok") is True and j.get("complete") is True, p.stdout + p.stderr)

        # 3. contract ABI param count mismatch
        p = run_cli(tool, ["verify-contract", str(c_ok), "--params", "2"])
        check("contract_param_mismatch", p.returncode == 2, f"rc={p.returncode} {p.stderr}")

        # 4. contract double-release violation
        c_dr = tmp / "dr.contract"
        c_dr.write_text(make_contract(ownership="release", release="caller_releases"), encoding="utf-8", newline="\n")
        p = run_cli(tool, ["verify-contract", str(c_dr), "--json"])
        check("contract_double_release", p.returncode == 2 and "double_release_risk" in p.stdout, f"rc={p.returncode} {p.stdout}")

        # 5. contract bad alignment
        c_al = tmp / "al.contract"
        c_al.write_text(make_contract(align=3), encoding="utf-8", newline="\n")
        p = run_cli(tool, ["verify-contract", str(c_al)])
        check("contract_bad_alignment", p.returncode == 2, f"rc={p.returncode} {p.stderr}")

        # 6. tampered contract rejected
        c_bad = tmp / "bad.contract"
        c_bad.write_text(make_contract().replace("ext_hash", "ext_evil"), encoding="utf-8", newline="\n")
        p = run_cli(tool, ["verify-contract", str(c_bad)])
        check("contract_tampered_rejected", p.returncode == 4, f"rc={p.returncode} {p.stderr}")

        # 7. valid dependency metadata
        d_ok = tmp / "ok.dep"
        d_ok.write_text(make_dep_meta(), encoding="utf-8", newline="\n")
        p = run_cli(tool, ["verify-dep", str(d_ok), "--json", "--id", "crypto_ext", "--version", "1.2.0", "--sha256", sha256_hex(b"abc"), "--size", "3"])
        j = json.loads(p.stdout) if p.returncode == 0 else {}
        check("dep_valid_json", p.returncode == 0 and j.get("valid") is True and j.get("effective_trust") == "contract_verified", p.stdout + p.stderr)

        # 8. stale version rejected
        p = run_cli(tool, ["verify-dep", str(d_ok), "--version", "9.9.9"])
        check("dep_stale_version", p.returncode == 3, f"rc={p.returncode} {p.stderr}")

        # 9. SHA-256 mismatch rejected
        p = run_cli(tool, ["verify-dep", str(d_ok), "--sha256", sha256_hex(b"wrong")])
        check("dep_sha256_mismatch", p.returncode == 4, f"rc={p.returncode} {p.stderr}")

        # 10. checksum cannot satisfy independently_verified
        d_esc = tmp / "esc.dep"
        cs = sha256_hex(b"cs")
        d_esc.write_text(make_dep_meta(requested_trust="independently_verified", evidence_lines=[f"checksum:{cs}:1.0:0"]), encoding="utf-8", newline="\n")
        p = run_cli(tool, ["verify-dep", str(d_esc), "--json"])
        check("dep_checksum_escalation_blocked", p.returncode == 5 and "escalation_attempt" in p.stdout, f"rc={p.returncode} {p.stdout}")

        # 11. prohibited rejected
        d_pro = tmp / "pro.dep"
        d_pro.write_text(make_dep_meta(requested_trust="prohibited"), encoding="utf-8", newline="\n")
        p = run_cli(tool, ["verify-dep", str(d_pro)])
        check("dep_prohibited_rejected", p.returncode == 5, f"rc={p.returncode} {p.stderr}")

        # 12. strict min-level rejects explicitly_trusted
        d_exp = tmp / "exp.dep"
        d_exp.write_text(make_dep_meta(requested_trust="explicitly_trusted", evidence_lines=[]), encoding="utf-8", newline="\n")
        p = run_cli(tool, ["verify-dep", str(d_exp), "--strict", "--min-level", "contract_verified"])
        check("dep_strict_min_level_rejects_explicit", p.returncode == 3, f"rc={p.returncode} {p.stderr}")

        # 13. transitive invalidation
        base1 = tmp / "base1.dep"
        base1.write_text(make_dep_meta("base", "1.0.0", b"v1"), encoding="utf-8", newline="\n")
        mid1 = tmp / "mid1.dep"
        mid1.write_text(make_dep_meta("mid", "1.0.0", b"m1", transitive_lines=[f"base:1.0.0:{sha256_hex(b'v1')}"]), encoding="utf-8", newline="\n")
        sib = tmp / "sib.dep"
        sib.write_text(make_dep_meta("sib", "1.0.0", b"s1"), encoding="utf-8", newline="\n")

        base2 = tmp / "base2.dep"
        base2.write_text(make_dep_meta("base", "1.0.1", b"v2"), encoding="utf-8", newline="\n")

        p = run_cli(tool, ["invalidate", "--prev", str(base1), str(mid1), str(sib), "--curr", str(base2), str(mid1), str(sib), "--json"])
        j = json.loads(p.stdout) if p.returncode == 0 else {}
        inv = set(j.get("invalidated", []))
        check("transitive_invalidation", p.returncode == 0 and inv == {"base", "mid"}, p.stdout + p.stderr)

        # 14. reproducibility across repeated runs
        p1 = run_cli(tool, ["verify-dep", str(d_ok), "--json"])
        p2 = run_cli(tool, ["verify-dep", str(d_ok), "--json"])
        check("reproducible_output", p1.returncode == 0 and p1.stdout == p2.stdout, "outputs differ")

    print("=" * 60)
    print(f"Total: {passed + failed} | Passed: {passed} | Failed: {failed}")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
