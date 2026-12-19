#!/usr/bin/env python3
"""Independent verification of stdio redirection and large simultaneous output."""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile


def main() -> int:
    if len(sys.argv) < 2:
        print("missing nested executable path", file=sys.stderr)
        return 2
    exe = sys.argv[1]
    checks: list[tuple[str, bool, str]] = []

    with tempfile.TemporaryDirectory(prefix="nrq_io_redirect_") as temp_dir:
        out_path = os.path.join(temp_dir, "stdout.bin")
        err_path = os.path.join(temp_dir, "stderr.bin")
        with open(out_path, "wb") as out_file, open(err_path, "wb") as err_file:
            result = subprocess.run([exe, "emit"], stdout=out_file, stderr=err_file)
        out_bytes = open(out_path, "rb").read()
        err_bytes = open(err_path, "rb").read()
        checks.append(("redirect_exit", result.returncode == 0, str(result.returncode)))
        checks.append(("redirect_stdout", out_bytes == b"file-out\nline2", repr(out_bytes)))
        checks.append(("redirect_stderr", err_bytes == b"file-err\nline2", repr(err_bytes)))

        large = subprocess.run([exe, "large"], capture_output=True)
        expected_out = b"0123456789abcdef" * 64 * 256
        expected_err = b"ERR-CHUNK-" * 128 * 256
        checks.append(("large_exit", large.returncode == 0, str(large.returncode)))
        checks.append(("large_stdout_len", len(large.stdout) == len(expected_out), str(len(large.stdout))))
        checks.append(("large_stderr_len", len(large.stderr) == len(expected_err), str(len(large.stderr))))
        checks.append(("large_stdout_exact", large.stdout == expected_out, "stdout mismatch"))
        checks.append(("large_stderr_exact", large.stderr == expected_err, "stderr mismatch"))
        checks.append(("large_separate", b"ERR-CHUNK-" not in large.stdout and b"0123456789abcdef" not in large.stderr, "stream leak"))

        closed = subprocess.run([exe, "closed"], capture_output=True)
        checks.append(("closed_exit", closed.returncode == 0, str(closed.returncode)))
        checks.append(("closed_stdout_empty", closed.stdout == b"", repr(closed.stdout)))
        checks.append(("closed_stderr_marker", closed.stderr == b"closed-ok\n", repr(closed.stderr)))

        concurrent = subprocess.run([exe, "concurrent"], capture_output=True)
        checks.append(("concurrent_exit", concurrent.returncode == 0, str(concurrent.returncode)))
        payload = concurrent.stdout
        checks.append(("concurrent_len", len(payload) == 3 * 65536, str(len(payload))))
        if len(payload) == 3 * 65536:
            uniform = True
            seen = []
            for offset in range(0, len(payload), 65536):
                chunk = payload[offset:offset + 65536]
                first = chunk[0]
                if any(byte != first for byte in chunk):
                    uniform = False
                    break
                seen.append(bytes([first]))
            checks.append(("concurrent_contiguous_blocks", uniform, "mixed bytes within one call"))
            checks.append(("concurrent_all_blocks", sorted(seen) == [b"A", b"B", b"C"], repr(seen)))
        checks.append(("concurrent_stderr_empty", concurrent.stderr == b"", repr(concurrent.stderr)))

    failed = [name for name, ok, _ in checks if not ok]
    if failed:
        for name, ok, detail in checks:
            if not ok:
                print(f"FAIL {name}: {detail}", file=sys.stderr)
        return 1
    print("redirect_ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
