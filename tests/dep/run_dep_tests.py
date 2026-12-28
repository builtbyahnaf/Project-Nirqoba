#!/usr/bin/env python3
"""Unified runner for NVE Phase 12 dependency and FFI trust test suites."""

import argparse
import subprocess
import sys
from pathlib import Path


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--tool",
        default="build/msvc-dev/bin/nirqoba-dep-check.exe",
    )
    args = parser.parse_args()
    here = Path(__file__).resolve().parent
    suites = [
        here / "run_dep_cli_tests.py",
        here / "run_dep_adversarial_tests.py",
    ]
    failed = 0
    for suite in suites:
        print(f"==> running {suite.name}")
        p = subprocess.run([sys.executable, str(suite), "--tool", args.tool])
        if p.returncode != 0:
            failed += 1
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
