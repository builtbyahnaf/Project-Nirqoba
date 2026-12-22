#!/usr/bin/env python3
"""Repeat a built nirqoba_unit_tests binary to expose flaky Linux behaviour.

Usage:
  python3 tests/stress/run_linux_stress.py \
      [--binary build/linux-dev/tests/nirqoba_unit_tests] \
      [--filter SUBSTRING] [--repeat 5] [--timeout 300] [--fail-fast]

Each run is a fresh process with its own timeout. A timed-out run is killed
together with any children and reported as a failure, never skipped. The
script exits non-zero if any run fails, times out, exits non-zero, or executes
zero tests (for example because a filter matched nothing).
"""

from __future__ import annotations

import argparse
import os
import re
import signal
import subprocess
import sys
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]

PASSED_RE = re.compile(r"\[  PASSED  \] (\d+) tests\.")
FAILED_RE = re.compile(r"\[  FAILED  \] (\d+) tests\.")


def default_binary() -> Path:
    candidates = [
        ROOT / "build" / "linux-dev" / "tests" / "nirqoba_unit_tests",
        ROOT / "build" / "linux-release" / "tests" / "nirqoba_unit_tests",
        ROOT / "build" / "linux-merge" / "tests" / "nirqoba_unit_tests",
    ]
    for candidate in candidates:
        if candidate.exists():
            return candidate
    return candidates[0]


def kill_process_tree(process: subprocess.Popen) -> None:
    if process.poll() is not None:
        return
    if sys.platform == "win32":
        try:
            subprocess.run(
                ["taskkill", "/F", "/T", "/PID", str(process.pid)],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=5,
            )
        except Exception:
            pass
        try:
            process.kill()
        except OSError:
            pass
        return
    try:
        os.killpg(process.pid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError, OSError):
        try:
            process.kill()
        except OSError:
            pass


def run_once(binary: Path, name_filter: str | None, timeout: float) -> dict:
    command = [str(binary)]
    if name_filter:
        command.append(name_filter)
    popen_kwargs = {}
    if sys.platform != "win32":
        popen_kwargs["start_new_session"] = True
    started = time.monotonic()
    process = subprocess.Popen(
        command,
        cwd=str(ROOT),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
        errors="replace",
        **popen_kwargs,
    )
    timed_out = False
    try:
        out, err = process.communicate(timeout=timeout if timeout > 0 else None)
    except subprocess.TimeoutExpired as exc:
        timed_out = True
        kill_process_tree(process)
        try:
            out, err = process.communicate(timeout=5)
        except (subprocess.TimeoutExpired, ValueError, OSError):
            out = exc.stdout if isinstance(exc.stdout, str) else ""
            err = exc.stderr if isinstance(exc.stderr, str) else ""
    elapsed = time.monotonic() - started
    passed_match = PASSED_RE.search(out)
    failed_match = FAILED_RE.search(err + "\n" + out)
    passed = int(passed_match.group(1)) if passed_match else 0
    failed = int(failed_match.group(1)) if failed_match else 0
    failed_cases = []
    for source in (err, out):
        for line in source.splitlines():
            if line.startswith("[  FAILED  ]") and "tests." not in line:
                failed_cases.append(line.strip())
    return {
        "returncode": process.returncode,
        "timed_out": timed_out,
        "elapsed": elapsed,
        "passed": passed,
        "failed": failed,
        "failed_cases": failed_cases,
        "stdout_tail": out[-2000:],
        "stderr_tail": err[-2000:],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", default=str(default_binary()),
                        help="Path to the built nirqoba_unit_tests executable")
    parser.add_argument("--filter", default="",
                        help="Optional unit-test name substring passed to the "
                             "binary as its filter argument")
    parser.add_argument("--repeat", type=int, default=3,
                        help="Number of times to run the selected tests")
    parser.add_argument("--timeout", type=float, default=300.0,
                        help="Per-run timeout in seconds (0 disables)")
    parser.add_argument("--fail-fast", action="store_true",
                        help="Stop after the first failing run")
    args = parser.parse_args()

    if args.repeat < 1:
        parser.error("--repeat must be at least 1")
    if args.timeout < 0:
        parser.error("--timeout must be zero or positive")

    binary = Path(args.binary).resolve()
    if not binary.exists():
        print(f"error: unit test binary not found: {binary}", file=sys.stderr)
        return 2

    label = args.filter or "(all tests)"
    print(f"Stress running {binary}")
    print(f"Filter: {label} | Repeats: {args.repeat} | "
          f"Per-run timeout: {args.timeout:g}s")

    failed_runs = 0
    timed_out_runs = 0
    total_passed = 0
    total_failed = 0

    for index in range(1, args.repeat + 1):
        result = run_once(binary, args.filter or None, args.timeout)
        total_passed += result["passed"]
        total_failed += result["failed"]
        if result["timed_out"]:
            timed_out_runs += 1
        zero_tests = result["passed"] == 0 and result["failed"] == 0
        ok = (
            not result["timed_out"]
            and result["returncode"] == 0
            and not zero_tests
        )
        if ok:
            print(f"run {index}/{args.repeat}: PASS "
                  f"({result['passed']} passed, {result['elapsed']:.2f}s)")
            continue

        failed_runs += 1
        reasons = []
        if result["timed_out"]:
            reasons.append(f"timeout after {args.timeout:g}s")
        if result["returncode"] not in (0, None):
            reasons.append(f"exit {result['returncode']}")
        if zero_tests:
            reasons.append("zero tests executed")
        print(f"run {index}/{args.repeat}: FAIL "
              f"({result['passed']} passed, {result['failed']} failed, "
              f"{result['elapsed']:.2f}s) - {'; '.join(reasons)}")
        if result["failed_cases"]:
            for line in result["failed_cases"][:20]:
                print(f"  {line}")
        elif result["timed_out"]:
            print(f"  stderr tail: {result['stderr_tail'][-500:]}")
        if result["stderr_tail"].strip() and not result["failed_cases"]:
            print(f"  stderr tail: {result['stderr_tail'][-500:]}")
        if args.fail_fast:
            break

    runs_completed = index
    print("=" * 60)
    print(f"Runs completed: {runs_completed}/{args.repeat} | "
          f"Failed runs: {failed_runs} (timeouts: {timed_out_runs}) | "
          f"Test passes: {total_passed} | Test failures: {total_failed}")
    if failed_runs > 0:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
