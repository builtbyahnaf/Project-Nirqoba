#!/usr/bin/env python3
"""Paired A/B benchmark runner for the JSON and hashing hot paths.

Materializes the baseline and candidate `lib/std` trees from git revisions
(`worktree` selects the current working tree), then runs alternating
baseline/candidate sessions so machine drift affects both sides evenly. Every
session is validated against the benchmark checksums before timings are
summarised.

Usage:
  python benchmarks/stdlib_perf/run_paired.py \
      --baseline-rev 5d0b6a38 --sessions 6
"""

from __future__ import annotations

import argparse
import datetime as dt
import io
import json
import statistics
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]
PROGRAM = ROOT / "main.nrqba"


def parse_metrics(lines: list[str]) -> dict[str, int]:
    metrics: dict[str, int] = {}
    index = 0
    while index < len(lines):
        name = lines[index].strip()
        index += 1
        if not name:
            continue
        if index >= len(lines):
            raise RuntimeError(f"missing value for metric {name!r}")
        value_text = lines[index].strip()
        index += 1
        try:
            value = int(value_text)
        except ValueError as exc:
            raise RuntimeError(
                f"non-integer value for {name!r}: {value_text!r}"
            ) from exc
        metrics[name] = value
    if "stdlib_perf_done" not in metrics:
        raise RuntimeError("benchmark output did not contain the completion sentinel")
    return metrics


def git_output(*args: str) -> str | None:
    completed = subprocess.run(
        ["git", *args],
        cwd=str(REPO),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if completed.returncode != 0:
        return None
    return completed.stdout.strip()


def materialize_rev(rev: str, dest: Path) -> Path:
    completed = subprocess.run(
        ["git", "archive", "--format=tar", rev, "lib/std"],
        cwd=str(REPO),
        capture_output=True,
    )
    if completed.returncode != 0:
        message = completed.stderr.decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"git archive failed for {rev!r}: {message}")
    dest.mkdir(parents=True, exist_ok=True)
    with tarfile.open(fileobj=io.BytesIO(completed.stdout), mode="r:") as archive:
        archive.extractall(dest, filter="data")
    std_root = dest / "lib" / "std"
    if not (std_root / "json.nrqba").exists():
        raise RuntimeError(f"revision {rev!r} does not contain lib/std/json.nrqba")
    return dest


def resolve_tree(rev: str, temp_root: Path, label: str) -> Path:
    if rev == "worktree":
        return REPO
    return materialize_rev(rev, temp_root / label)


def build_binary(compiler: Path, tree: Path, out_dir: Path, label: str) -> Path:
    out_dir.mkdir(parents=True, exist_ok=True)
    suffix = ".exe" if sys.platform == "win32" else ""
    binary = out_dir / f"stdlib_perf_{label}{suffix}"
    command = [
        str(compiler),
        "build",
        str(PROGRAM),
        "--module-path",
        str(tree / "lib" / "std"),
        "--module-path",
        str(tree / "lib" / "std" / "collections"),
        "--out-dir",
        str(out_dir),
        "-o",
        str(binary),
        "-O2",
        "--warnings=none",
    ]
    completed = subprocess.run(
        command,
        cwd=str(REPO),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if completed.returncode != 0:
        print(completed.stdout)
        print(completed.stderr, file=sys.stderr)
        raise RuntimeError(
            f"benchmark build failed with exit code {completed.returncode} for {tree}"
        )
    if not binary.exists():
        raise RuntimeError(f"compiler did not produce benchmark binary {binary}")
    return binary


def run_once(binary: Path) -> dict[str, int]:
    completed = subprocess.run(
        [str(binary)],
        cwd=str(REPO),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if completed.returncode != 0:
        print(completed.stdout)
        print(completed.stderr, file=sys.stderr)
        raise RuntimeError(
            f"benchmark failed with exit code {completed.returncode} for {binary}"
        )
    return parse_metrics(completed.stdout.replace("\r\n", "\n").split("\n"))


def timing_keys(metrics: dict[str, int]) -> list[str]:
    return sorted(key for key in metrics if key.endswith("_us"))


def checksum_keys(metrics: dict[str, int]) -> list[str]:
    return sorted(
        key
        for key in metrics
        if not key.endswith("_us") and key != "stdlib_perf_done"
    )


def validate_metrics(
    metrics: dict[str, int],
    expected_checksums: dict[str, int] | None,
    side: str,
) -> dict[str, int]:
    done = metrics.pop("stdlib_perf_done", None)
    if done != 1:
        raise RuntimeError(f"{side} benchmark did not report completion")
    checksums = {key: metrics[key] for key in checksum_keys(metrics)}
    if expected_checksums is None:
        return checksums
    for key, expected in expected_checksums.items():
        if key not in checksums:
            raise RuntimeError(f"{side} is missing checksum metric {key!r}")
        if checksums[key] != expected:
            raise RuntimeError(
                f"checksum mismatch for {key!r} on {side}: "
                f"expected {expected}, got {checksums[key]}"
            )
    extra = sorted(set(checksums) - set(expected_checksums))
    if extra:
        raise RuntimeError(f"{side} emitted unexpected checksum metrics: {extra}")
    return checksums


def summarise(values: list[float]) -> dict[str, float]:
    return {
        "median": statistics.median(values),
        "min": min(values),
        "max": max(values),
        "mean": statistics.fmean(values),
        "stdev": statistics.stdev(values) if len(values) > 1 else 0.0,
    }


def format_number(value: float) -> str:
    if abs(value) >= 100:
        return f"{value:.1f}"
    return f"{value:.2f}"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--compiler",
        default=str(REPO / "build" / "msvc-dev" / "bin" / "nirqoba.exe"),
    )
    parser.add_argument(
        "--baseline-rev",
        default="5d0b6a38b88f34ab8382ec41bcfbde27ea0c9b57",
        help=(
            "Git revision whose lib/std is the baseline "
            "(default: the 1.1-stable source commit 5d0b6a38)."
        ),
    )
    parser.add_argument(
        "--candidate-rev",
        default="worktree",
        help="Git revision whose lib/std is the candidate, or 'worktree' (default).",
    )
    parser.add_argument(
        "--sessions",
        type=int,
        default=6,
        help="Number of recorded paired sessions (default: 6).",
    )
    parser.add_argument(
        "--warmup",
        type=int,
        default=1,
        help="Number of discarded warmup sessions per side (default: 1).",
    )
    parser.add_argument(
        "--out",
        default=str(ROOT / "results-paired.json"),
    )
    args = parser.parse_args()

    if args.sessions < 1:
        print("--sessions must be at least 1", file=sys.stderr)
        return 1
    if args.warmup < 0:
        print("--warmup must not be negative", file=sys.stderr)
        return 1

    compiler = Path(args.compiler).resolve()
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1

    baseline_resolved = (
        None
        if args.baseline_rev == "worktree"
        else git_output("rev-parse", "--verify", f"{args.baseline_rev}^{{commit}}")
    )
    candidate_resolved = (
        None
        if args.candidate_rev == "worktree"
        else git_output("rev-parse", "--verify", f"{args.candidate_rev}^{{commit}}")
    )

    with tempfile.TemporaryDirectory(prefix="nrq_paired_") as temp_name:
        temp_root = Path(temp_name)
        try:
            baseline_tree = resolve_tree(args.baseline_rev, temp_root, "baseline")
            candidate_tree = resolve_tree(args.candidate_rev, temp_root, "candidate")
        except RuntimeError as exc:
            print(str(exc), file=sys.stderr)
            return 1

        trees = {
            "baseline": baseline_tree,
            "candidate": candidate_tree,
        }
        try:
            binaries = {
                side: build_binary(
                    compiler, trees[side], temp_root / f"out_{side}", side
                )
                for side in ("baseline", "candidate")
            }
        except RuntimeError as exc:
            print(str(exc), file=sys.stderr)
            return 1

        expected_checksums: dict[str, int] | None = None

        def run_side(side: str) -> dict[str, int]:
            nonlocal expected_checksums
            metrics = run_once(binaries[side])
            checksums = validate_metrics(metrics, expected_checksums, side)
            if expected_checksums is None:
                expected_checksums = checksums
            return metrics

        try:
            for warm_index in range(args.warmup):
                order = ["baseline", "candidate"]
                if warm_index % 2 == 1:
                    order.reverse()
                for side in order:
                    run_side(side)

            sessions: list[dict[str, object]] = []
            for session_index in range(args.sessions):
                order = ["baseline", "candidate"]
                if session_index % 2 == 1:
                    order.reverse()
                recorded: dict[str, dict[str, int]] = {}
                for side in order:
                    recorded[side] = run_side(side)
                sessions.append(
                    {
                        "session": session_index,
                        "order": order,
                        "baseline": recorded["baseline"],
                        "candidate": recorded["candidate"],
                    }
                )
        except RuntimeError as exc:
            print(str(exc), file=sys.stderr)
            return 1

    metrics_list = [
        key for key in timing_keys(sessions[0]["baseline"])  # type: ignore[arg-type]
    ]
    baseline_keys = set(metrics_list)
    for session in sessions:
        candidate_metrics = session["candidate"]  # type: ignore[assignment]
        if set(timing_keys(candidate_metrics)) != baseline_keys:  # type: ignore[arg-type]
            print("baseline and candidate emitted different timing metrics", file=sys.stderr)
            return 1

    summary: dict[str, dict[str, object]] = {}
    for key in metrics_list:
        baseline_values = [
            float(session["baseline"][key])  # type: ignore[index]
            for session in sessions
        ]
        candidate_values = [
            float(session["candidate"][key])  # type: ignore[index]
            for session in sessions
        ]
        deltas = [
            candidate - baseline
            for baseline, candidate in zip(baseline_values, candidate_values)
        ]
        baseline_stats = summarise(baseline_values)
        candidate_stats = summarise(candidate_values)
        delta_stats = summarise(deltas)
        base_median = baseline_stats["median"]
        cand_median = candidate_stats["median"]
        improvement = (
            (base_median - cand_median) / base_median * 100.0
            if base_median != 0.0
            else 0.0
        )
        summary[key] = {
            "baseline": baseline_stats,
            "candidate": candidate_stats,
            "paired_delta_us": {
                **delta_stats,
                "values": deltas,
                "wins": sum(1 for delta in deltas if delta < 0.0),
                "ties": sum(1 for delta in deltas if delta == 0.0),
                "losses": sum(1 for delta in deltas if delta > 0.0),
            },
            "speedup": (
                base_median / cand_median if cand_median != 0.0 else 0.0
            ),
            "improvement_pct_of_baseline_median": improvement,
        }

    result = {
        "name": "stdlib_perf_paired",
        "generated_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "compiler": str(compiler),
        "platform": sys.platform,
        "baseline_rev": args.baseline_rev,
        "baseline_commit": baseline_resolved,
        "candidate_rev": args.candidate_rev,
        "candidate_commit": candidate_resolved,
        "sessions_recorded": args.sessions,
        "warmup_sessions": args.warmup,
        "order": "alternating baseline/candidate per session",
        "checksums": expected_checksums,
        "raw_sessions": sessions,
        "summary": summary,
    }

    out_path = Path(args.out)
    if out_path.parent:
        out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
        newline="\n",
    )

    header = (
        f"{'metric':<36} {'base med':>10} {'cand med':>10} "
        f"{'delta':>9} {'impr%':>8} {'wins':>5}"
    )
    print(header)
    print("-" * len(header))
    for key in metrics_list:
        item = summary[key]
        base_median = item["baseline"]["median"]  # type: ignore[index]
        cand_median = item["candidate"]["median"]  # type: ignore[index]
        delta_median = item["paired_delta_us"]["median"]  # type: ignore[index]
        wins = item["paired_delta_us"]["wins"]  # type: ignore[index]
        improvement = item["improvement_pct_of_baseline_median"]
        print(
            f"{key:<36} {format_number(base_median):>10} "
            f"{format_number(cand_median):>10} {format_number(delta_median):>9} "
            f"{improvement:>7.1f}% {wins:>2}/{args.sessions}"
        )
    print(f"wrote {out_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
