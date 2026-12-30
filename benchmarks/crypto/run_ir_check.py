#!/usr/bin/env python3
"""Inspect optimized IR and machine-code relocations for S4 crypto cleanup.

The generated program creates a non-exportable key, performs key-bound HMAC,
destroys the key, tries a post-destroy operation, then copies bytes into an S3
secure buffer, zeroes it and releases it. The script checks that the key
lifecycle calls and secure allocation/zero/release calls remain in emitted
LLVM IR and in the machine object relocations after -O2 and
-O2 --ipo=aggressive compilation.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import platform
import re
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]

SOURCE = r"""
import crypto;
import list;
import result;
import secret;

int function main() {
    var int total = 0;
    let result.Result<crypto.Key, crypto.CryptoError> made =
        crypto.Key.generate(crypto.key_algorithm_hmac_sha256(), false, -1);
    switch (made) {
        case Result.Ok(crypto.Key key): {
            var list.List<uint8> data = list.list_new<uint8>(4);
            list.list_push<uint8>(&data, 1 as uint8);
            let result.Result<list.List<uint8>, crypto.CryptoError> mac =
                key.hmac_sha256(&data);
            switch (mac) {
                case Result.Ok(list.List<uint8> bytes): { total = total + bytes.len; }
                case Result.Err(crypto.CryptoError error): { total = total - 1; }
            }
            let result.Result<bool, crypto.CryptoError> destroyed = key.destroy();
            switch (destroyed) {
                case Result.Ok(bool value): { total = total + 1; }
                case Result.Err(crypto.CryptoError error): { total = total - 1; }
            }
            let result.Result<list.List<uint8>, crypto.CryptoError> after =
                key.hmac_sha256(&data);
            switch (after) {
                case Result.Ok(list.List<uint8> bytes): { total = total + 100; }
                case Result.Err(crypto.CryptoError error): { total = total + 1; }
            }
        }
        case Result.Err(crypto.CryptoError error): { total = total - 1; }
    }
    var storage = secret.acquire<uint8>(64 as u64);
    if (storage != nullptr) {
        var list.List<uint8> source = list.list_new<uint8>(4);
        list.list_push<uint8>(&source, 7 as uint8);
        if (secret.copy_bytes(storage, 64 as u64, &source)) {
            total = total + 1;
        }
        secret.zero(storage, 64 as u64);
        let uint8 wiped = storage[0];
        secret.release(storage);
        total = total + (wiped as int);
    }
    print(total);
    return 0;
}
"""

SYMBOLS = [
    "nrq_crypto_key_generate",
    "nrq_crypto_key_destroy",
    "nrq_crypto_key_hmac_sha256",
    "nrq_memory_secure_allocate",
    "nrq_memory_secure_zero",
    "nrq_memory_secure_release",
]


def default_compiler() -> Path:
    if sys.platform == "win32":
        return REPO / "build" / "msvc-dev" / "bin" / "nirqoba.exe"
    return REPO / "build" / "linux-dev" / "bin" / "nirqoba"


def objdump_path() -> Path | None:
    toolchain = REPO / "toolchain" / "toolchain.json"
    if toolchain.exists():
        try:
            info = json.loads(toolchain.read_text(encoding="utf-8-sig"))
            prefix = Path(info.get("llvmPrefix", ""))
            name = "llvm-objdump.exe" if sys.platform == "win32" else "llvm-objdump"
            candidate = prefix / "bin" / name
            if candidate.exists():
                return candidate
        except Exception:
            pass
    return None


def count_ir_calls(ir: str, symbol: str) -> int:
    return len(re.findall(r"\bcall\b[^\n]*@" + re.escape(symbol) + r"\(", ir))


def first_call_index(ir: str, symbol: str) -> int:
    match = re.search(r"\bcall\b[^\n]*@" + re.escape(symbol) + r"\(", ir)
    return match.start() if match else -1


def main() -> int:
    parser = argparse.ArgumentParser(description="Check S4 crypto IR and machine retention.")
    parser.add_argument("--compiler", default=str(default_compiler()))
    parser.add_argument("--out", default=str(ROOT / "results-ir-1.247-beta.json"))
    args = parser.parse_args()
    compiler = Path(args.compiler)
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1
    objdump = objdump_path()

    version = subprocess.run(
        [str(compiler), "--version"],
        cwd=str(REPO),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    compiler_version = version.stdout.strip() or version.stderr.strip()

    results: dict[str, object] = {
        "name": "crypto-ir-and-machine-retention",
        "milestone": "NVE S4 cryptography and secure communication (1.247-beta)",
        "generated_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "compiler_version": compiler_version,
        "platform": sys.platform,
        "machine": platform.machine(),
        "source": "generated program: key generate -> key HMAC -> key destroy -> post-destroy HMAC -> secure allocate/copy/zero/release",
        "symbols": SYMBOLS,
        "modes": {},
    }
    all_ok = True
    with tempfile.TemporaryDirectory(prefix="nrq_crypto_ir_") as temp_name:
        temp = Path(temp_name)
        source = temp / "main.nrqba"
        source.write_text(SOURCE, encoding="utf-8", newline="\n")
        module_args = [
            "--module-path",
            str(REPO / "lib" / "std"),
            "--module-path",
            str(REPO / "lib" / "std" / "collections"),
        ]
        for mode, optimization in (
            ("o2", ["-O2"]),
            ("o2_ipo_aggressive", ["-O2", "--ipo=aggressive"]),
        ):
            ir_out = temp / ("ir-" + mode)
            ir_out.mkdir()
            emitted = subprocess.run(
                [str(compiler), "build", str(source), "--out-dir", str(ir_out), "--emit=llvm"]
                + module_args
                + optimization,
                cwd=str(REPO),
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                timeout=180,
            )
            if emitted.returncode != 0:
                print(emitted.stderr, file=sys.stderr)
                return emitted.returncode
            ir = emitted.stdout
            if "define" not in ir:
                # Some builds write IR to stderr or a file; locate it if needed.
                candidates = list(ir_out.glob("*.ll")) + list(ir_out.glob("*.txt"))
                if candidates:
                    ir = candidates[0].read_text(encoding="utf-8", errors="replace")
            ir_counts = {symbol: count_ir_calls(ir, symbol) for symbol in SYMBOLS}
            allocate_index = first_call_index(ir, "nrq_memory_secure_allocate")
            zero_index = first_call_index(ir, "nrq_memory_secure_zero")
            release_index = first_call_index(ir, "nrq_memory_secure_release")
            generate_index = first_call_index(ir, "nrq_crypto_key_generate")
            destroy_index = first_call_index(ir, "nrq_crypto_key_destroy")

            exe_out = temp / ("exe-" + mode)
            exe_out.mkdir()
            built = subprocess.run(
                [str(compiler), "build", str(source), "--out-dir", str(exe_out)]
                + module_args
                + optimization,
                cwd=str(REPO),
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                timeout=180,
            )
            if built.returncode != 0:
                print(built.stderr, file=sys.stderr)
                return built.returncode
            objects = [p for p in exe_out.iterdir() if p.suffix == ".obj"]
            relocations: dict[str, int] = {}
            objdump_ok = False
            if objdump is not None and objects:
                dump = subprocess.run(
                    [str(objdump), "-dr", str(objects[0])],
                    cwd=str(REPO),
                    capture_output=True,
                    text=True,
                    encoding="utf-8",
                    errors="replace",
                    timeout=60,
                )
                if dump.returncode == 0:
                    objdump_ok = True
                    for symbol in SYMBOLS:
                        relocations[symbol] = len(
                            re.findall(r"\b" + re.escape(symbol) + r"\b", dump.stdout)
                        )
                else:
                    relocations = {symbol: 0 for symbol in SYMBOLS}
            else:
                relocations = {symbol: 0 for symbol in SYMBOLS}

            checks = {
                "ir_key_generate_present": ir_counts["nrq_crypto_key_generate"] >= 1,
                "ir_key_hmac_present": ir_counts["nrq_crypto_key_hmac_sha256"] >= 1,
                "ir_key_destroy_present": ir_counts["nrq_crypto_key_destroy"] >= 2,
                "ir_secure_allocate_present": ir_counts["nrq_memory_secure_allocate"] >= 1,
                "ir_secure_zero_present": ir_counts["nrq_memory_secure_zero"] >= 1,
                "ir_secure_release_present": ir_counts["nrq_memory_secure_release"] >= 1,
                "ir_secure_call_order_preserved": (
                    allocate_index >= 0
                    and zero_index > allocate_index
                    and release_index > zero_index
                ),
                "ir_key_destroy_after_generate": (
                    generate_index >= 0 and destroy_index > generate_index
                ),
                "machine_relocations_checked": objdump_ok,
                "machine_key_generate_present": relocations["nrq_crypto_key_generate"] >= 1,
                "machine_key_hmac_present": relocations["nrq_crypto_key_hmac_sha256"] >= 1,
                "machine_key_destroy_present": relocations["nrq_crypto_key_destroy"] >= 2,
                "machine_secure_allocate_present": relocations["nrq_memory_secure_allocate"] >= 1,
                "machine_secure_zero_present": relocations["nrq_memory_secure_zero"] >= 1,
                "machine_secure_release_present": relocations["nrq_memory_secure_release"] >= 1,
            }
            mode_ok = all(checks.values())
            all_ok = all_ok and mode_ok
            results["modes"][mode] = {
                "optimization": optimization,
                "ir_call_counts": ir_counts,
                "machine_relocations": relocations,
                "checks": checks,
                "passed": mode_ok,
            }
    results["passed"] = all_ok
    Path(args.out).write_text(
        json.dumps(results, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(json.dumps(results, indent=2))
    return 0 if all_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
