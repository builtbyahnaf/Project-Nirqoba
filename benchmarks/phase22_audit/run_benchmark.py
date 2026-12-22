#!/usr/bin/env python3
"""Run the 1.089-psi audit benchmarks.

Measures the compiler paths changed in this release (branch-heavy semantic
analysis, module resolution, source loading) and the runtime integer-formatting
workload. Runtime allocation/traversal programs from pre_mmm_baseline act as
controls. All generated files and executables live in a temporary directory; only
the JSON summary is written.

Usage:
  python benchmarks/phase22_audit/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe] [--out results.json]
"""

from __future__ import annotations

import argparse
import json
import platform
import re
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]


def generate_sema(path: Path, locals_count: int = 600, branch_count: int = 250) -> None:
    lines = ["int function main() {"]
    for index in range(locals_count):
        lines.append(f"    var int v{index} = {index % 97};")
    lines.append("    var int total = 0;")
    for index in range(branch_count):
        a = index % locals_count
        b = (index * 7 + 1) % locals_count
        c = (index * 13 + 3) % locals_count
        lines.append(
            f"    if (v{a} > {index % 50}) {{ total += v{b}; }} "
            f"else {{ total += v{c}; }}"
        )
    lines.extend(["    print(total);", "    return 0;", "}"])
    path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


STRING_FROM_INT_WORKLOAD = r"""
int function main() {
    var int n = 400000;
    var int64 seed = 88172645463325252 as int64;
    var int64 checksum = 0 as int64;
    var int i = 0;
    var uint64 start = time.cycles();
    while (i < n) {
        var int64 value = 0 as int64;
        if (i == 0) { value = 0 as int64; }
        else if (i == 1) { value = 1 as int64; }
        else if (i == 2) { value = 0 as int64 - 1 as int64; }
        else if (i == 3) { value = 9223372036854775807 as int64; }
        else if (i == 4) { value = (0 as int64 - 9223372036854775807 as int64) - 1 as int64; }
        else if (i == 5) { value = 10 as int64; }
        else if (i == 6) { value = 0 as int64 - 10 as int64; }
        else if (i == 7) { value = 1000000007 as int64; }
        else if (i == 8) { value = 0 as int64 - 1000000007 as int64; }
        else {
            seed = seed * 6364136223846793005 as int64 + 1442695040888963407 as int64;
            value = seed;
        }
        let string_owned text = string.from_int(value as int);
        var int j = 0;
        while (j < text.length) {
            checksum = checksum + ((text[j] as int64) * (j as int64 + 1 as int64));
            j += 1;
        }
        checksum = checksum + (text.length as int64) * 131 as int64;
        i += 1;
    }
    var uint64 stop = time.cycles();
    print(checksum);
    print((stop - start) as int64);
    return 0;
}
"""


def compiler_version(compiler: Path) -> str:
    cp = subprocess.run([str(compiler), "--version"], capture_output=True, text=True)
    return (cp.stdout or cp.stderr).strip().splitlines()[0]


def run_check(compiler: Path, cwd: Path, source: str) -> subprocess.CompletedProcess[str]:
    cp = subprocess.run(
        [str(compiler), "check", source],
        cwd=str(cwd),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if cp.returncode != 0:
        raise RuntimeError(f"check {cwd}/{source} failed: {cp.stderr[:1000]}")
    return cp


def time_checks(
    results: dict,
    label: str,
    compiler: Path,
    cwd: Path,
    source: str,
    warmups: int,
    rounds: int,
) -> None:
    for _ in range(warmups):
        run_check(compiler, cwd, source)
    values = []
    signature = None
    for _ in range(rounds):
        started = time.perf_counter()
        cp = run_check(compiler, cwd, source)
        values.append((time.perf_counter() - started) * 1000.0)
        current = (cp.returncode, cp.stdout, cp.stderr)
        if signature is None:
            signature = current
        elif signature != current:
            raise RuntimeError(f"nondeterministic check output for {label}")
    record = {
        "rounds": rounds,
        "median_ms": statistics.median(values),
        "min_ms": min(values),
        "max_ms": max(values),
        "samples_ms": values,
        "stdout_len": len(signature[1]),
        "stderr_len": len(signature[2]),
    }
    results[label] = record
    print(
        f"{label}: median={record['median_ms']:.2f} ms "
        f"min={record['min_ms']:.2f} max={record['max_ms']:.2f}"
    )


def run_exe(name: str, exe: Path, warmups: int, reps: int) -> dict:
    values = []
    checksum = None
    for index in range(warmups + reps):
        started = time.perf_counter()
        cp = subprocess.run([str(exe)], capture_output=True, text=True)
        wall_ms = (time.perf_counter() - started) * 1000.0
        if cp.returncode != 0:
            raise RuntimeError(f"{name} failed: {cp.stderr}")
        numbers = [int(x) for x in re.findall(r"-?\d+", cp.stdout)]
        if len(numbers) != 2:
            raise RuntimeError(f"{name} output {cp.stdout!r}")
        if index < warmups:
            continue
        if checksum is None:
            checksum = numbers[0]
        elif checksum != numbers[0]:
            raise RuntimeError(f"checksum drift for {name}: {checksum} vs {numbers[0]}")
        values.append((numbers[1], wall_ms))
    cycles = [value[0] for value in values]
    walls = [value[1] for value in values]
    record = {
        "reps": reps,
        "checksum": checksum,
        "median_cycles": statistics.median(cycles),
        "min_cycles": min(cycles),
        "max_cycles": max(cycles),
        "samples_cycles": cycles,
        "median_wall_ms": statistics.median(walls),
    }
    print(
        f"{name}: checksum={checksum} median_cycles={record['median_cycles']:.0f} "
        f"min={record['min_cycles']} max={record['max_cycles']}"
    )
    return record


def main() -> int:
    parser = argparse.ArgumentParser()
    default_compiler = (
        REPO / "build" / ("msvc-dev" if platform.system() == "Windows" else "linux-dev")
        / "bin" / ("nirqoba.exe" if platform.system() == "Windows" else "nirqoba")
    )
    parser.add_argument("--compiler", default=str(default_compiler))
    parser.add_argument("--out", default=str(HERE / "results.json"))
    parser.add_argument("--compiler-rounds", type=int, default=10)
    parser.add_argument("--runtime-reps", type=int, default=10)
    args = parser.parse_args()

    compiler = Path(args.compiler).resolve()
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1

    results: dict = {
        "platform": platform.platform(),
        "machine": platform.machine(),
        "compiler_version": compiler_version(compiler),
    }

    sys.path.insert(0, str(REPO / "benchmarks" / "phase20_tooling"))
    import run_benchmark as phase20

    with tempfile.TemporaryDirectory(prefix="nrq_phase22_audit_") as tmp_text:
        tmp = Path(tmp_text)
        work = tmp / "work"
        work.mkdir()

        sema_source = work / "sema_branches.nrqba"
        generate_sema(sema_source)
        large_source = work / "large_source.nrqba"
        line = b"// " + b"x" * 75 + b"\n"
        block = 16 * 1024 * 1024 // len(line)
        large_source.write_bytes(
            line * block + b"int function main() {\n    return 0;\n}\n"
        )
        string_source = work / "string_from_int.nrqba"
        string_source.write_text(
            STRING_FROM_INT_WORKLOAD, encoding="utf-8", newline="\n"
        )

        graph34 = tmp / "graph34"
        files34, edges34 = phase20.write_generated_module_graph(graph34)
        phase20.MODULE_COUNT = 128
        phase20.DEPENDENCY_COUNT = 400
        phase20.TARGET_COUNT = 128
        graph130 = tmp / "graph130"
        files130, edges130 = phase20.write_generated_module_graph(graph130)
        results["module_graph_34"] = {"files": files34, "edges": edges34}
        results["module_graph_130"] = {"files": files130, "edges": edges130}

        time_checks(results, "sema_if_600_locals_250_ifs", compiler, work,
                    sema_source.name, 2, args.compiler_rounds)
        time_checks(results, "module_graph_34_check", compiler, graph34,
                    "src/main.nrqba", 2, args.compiler_rounds)
        time_checks(results, "module_graph_130_check", compiler, graph130,
                    "src/main.nrqba", 2, args.compiler_rounds)
        time_checks(results, "large_source_16mib_check", compiler, work,
                    large_source.name, 2, args.compiler_rounds)

        runtime_sources = {
            "string_from_int_400k": string_source,
            "alloc_loop_20k_arrays": REPO / "benchmarks" / "pre_mmm_baseline" / "03_alloc_loop.nrqba",
            "array_traversal_1m_x5": REPO / "benchmarks" / "pre_mmm_baseline" / "04_array_traversal.nrqba",
        }
        suffix = ".exe" if platform.system() == "Windows" else ""
        for name, source in runtime_sources.items():
            exe = tmp / f"{name}{suffix}"
            cp = subprocess.run(
                [str(compiler), "build", str(source), "-o", str(exe)],
                capture_output=True,
                text=True,
            )
            if cp.returncode != 0:
                raise RuntimeError(f"build {source} failed: {cp.stderr[:1000]}")
            results[name] = run_exe(name, exe, 2, args.runtime_reps)

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    print("wrote", out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
