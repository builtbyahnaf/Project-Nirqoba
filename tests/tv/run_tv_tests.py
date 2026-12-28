#!/usr/bin/env python3
"""Run the NVE Phase 10 translation-validation test suites.

By default both suites run with binaries from build/msvc-dev/bin (or the
directory given with --bin-dir). Each suite runs in its own process so a
crash or nonzero exit in one suite is still reported for the other.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

SUITES = {
    "cli": "run_tv_cli_tests.py",
    "compiler": "run_tv_compiler_tests.py",
    "adversarial": "run_tv_adversarial_tests.py",
}


def main() -> int:
    repo = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--bin-dir",
        default=str(repo / "build/msvc-dev/bin"),
        help="directory containing nirqoba.exe, nirqoba-tv-gen.exe, nirqoba-tv-check.exe",
    )
    parser.add_argument(
        "--suite",
        action="append",
        choices=sorted(SUITES) + ["all"],
        default=None,
        help="suite(s) to run (default: all existing)",
    )
    args = parser.parse_args()
    bin_dir = Path(args.bin_dir)
    if not bin_dir.is_dir():
        print(f"binary directory not found: {bin_dir}", file=sys.stderr)
        return 2
    if not args.suite or "all" in args.suite:
        selected = list(SUITES)
    else:
        selected = [s for s in SUITES if s in args.suite]

    here = Path(__file__).resolve().parent
    shared = [
        "--compiler", str(bin_dir / "nirqoba.exe"),
        "--generator", str(bin_dir / "nirqoba-tv-gen.exe"),
        "--checker", str(bin_dir / "nirqoba-tv-check.exe"),
    ]
    failures = 0
    for name in selected:
        script = here / SUITES[name]
        if not script.is_file():
            print(f"[SKIP] {name}: {script.name} not present")
            continue
        print(f"=== running {name} suite ({script.name}) ===", flush=True)
        cmd = [sys.executable, str(script)]
        if name != "cli":
            cmd += shared
        # run_tv_cli_tests.py only accepts --checker/--generator.
        if name == "cli":
            cmd += [
                "--checker", str(bin_dir / "nirqoba-tv-check.exe"),
                "--generator", str(bin_dir / "nirqoba-tv-gen.exe"),
            ]
        proc = subprocess.run(cmd)
        if proc.returncode != 0:
            failures += 1
            print(f"=== {name} suite FAILED (exit {proc.returncode}) ===")
        else:
            print(f"=== {name} suite passed ===")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
