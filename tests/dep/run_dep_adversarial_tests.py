#!/usr/bin/env python3
"""Adversarial mutation sweeps for NVE Phase 12 FFI contracts and metadata."""

import argparse
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

from run_dep_cli_tests import make_contract, make_dep_meta, run_cli, sha256_hex


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--tool",
        default="build/msvc-dev/bin/nirqoba-dep-check.exe",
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

    with tempfile.TemporaryDirectory(prefix="nrq_dep_adv_") as td:
        tmp = Path(td)

        # 1. Single-byte mutations across contract bytes must ALL be rejected.
        c_bytes = make_contract().encode("utf-8")
        c_rejected = 0
        c_total = 0
        for i in range(0, len(c_bytes), max(1, len(c_bytes) // 40)):
            mut = bytearray(c_bytes)
            mut[i] = ord("Z") if mut[i] != ord("Z") else ord("Q")
            f = tmp / f"cmut_{i}.contract"
            f.write_bytes(bytes(mut))
            p = run_cli(tool, ["verify-contract", str(f)])
            c_total += 1
            if p.returncode != 0:
                c_rejected += 1
        check("contract_byte_flip_sweep", c_rejected == c_total, f"{c_rejected}/{c_total}")

        # 2. Prefix truncations across contract must ALL be rejected.
        t_rejected = 0
        t_total = 0
        for length in range(0, len(c_bytes), max(1, len(c_bytes) // 25)):
            f = tmp / f"ctrunc_{length}.contract"
            f.write_bytes(c_bytes[:length])
            p = run_cli(tool, ["verify-contract", str(f)])
            t_total += 1
            if p.returncode != 0:
                t_rejected += 1
        check("contract_truncation_sweep", t_rejected == t_total, f"{t_rejected}/{t_total}")

        # 3. Single-byte mutations across dep metadata must ALL be rejected.
        d_bytes = make_dep_meta().encode("utf-8")
        d_rejected = 0
        d_total = 0
        for i in range(0, len(d_bytes), max(1, len(d_bytes) // 40)):
            mut = bytearray(d_bytes)
            mut[i] = ord("Y") if mut[i] != ord("Y") else ord("W")
            f = tmp / f"dmut_{i}.dep"
            f.write_bytes(bytes(mut))
            p = run_cli(tool, ["verify-dep", str(f)])
            d_total += 1
            if p.returncode != 0:
                d_rejected += 1
        check("dep_byte_flip_sweep", d_rejected == d_total, f"{d_rejected}/{d_total}")

        # 4. Forged signature/registry_claim claiming verified_by_kernel=1 rejected.
        for kind in ("checksum", "signature", "registry_claim"):
            digest = sha256_hex(f"fake-{kind}".encode("utf-8"))
            text = make_dep_meta(
                requested_trust="independently_verified",
                evidence_lines=[f"{kind}:{digest}:1.0:1"],
            )
            f = tmp / f"forged_{kind}.dep"
            f.write_text(text, encoding="utf-8", newline="\n")
            p = run_cli(tool, ["verify-dep", str(f)])
            check(f"forged_kernel_claim_{kind}", p.returncode == 4, f"rc={p.returncode} {p.stderr}")

        # 5. CRLF injection rejected.
        crlf = make_dep_meta().replace("\n", "\r\n")
        f_crlf = tmp / "crlf.dep"
        f_crlf.write_bytes(crlf.encode("utf-8"))
        p = run_cli(tool, ["verify-dep", str(f_crlf)])
        check("dep_crlf_rejected", p.returncode == 4, f"rc={p.returncode} {p.stderr}")

        # 6. Duplicate/unsorted transitive pin rejected.
        h = sha256_hex(b"x")
        dup = make_dep_meta(transitive_lines=[f"zzz:1.0.0:{h}", f"aaa:1.0.0:{h}"])
        f_dup = tmp / "unsorted.dep"
        f_dup.write_text(dup, encoding="utf-8", newline="\n")
        p = run_cli(tool, ["verify-dep", str(f_dup)])
        check("dep_unsorted_transitive_rejected", p.returncode == 4, f"rc={p.returncode} {p.stderr}")

    print("=" * 60)
    print(f"Total: {passed + failed} | Passed: {passed} | Failed: {failed}")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
