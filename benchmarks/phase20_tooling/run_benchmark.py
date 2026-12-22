#!/usr/bin/env python3
"""Run the V2 Micro-Phase 20 TOML file-loading and module-resolution benchmark.

Usage:
  python benchmarks/phase20_tooling/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe]
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]

MODULE_COUNT = 32
MODULE_CHECK_ROUNDS = 5
DEPENDENCY_COUNT = 100
TARGET_COUNT = 32


def parse_metrics(lines: list[str]) -> dict[str, int]:
    metrics: dict[str, int] = {}
    index = 0
    while index < len(lines):
        name = lines[index].strip()
        if not name or name == "benchmark_done":
            index += 1
            continue
        if index + 1 >= len(lines):
            raise RuntimeError(f"missing value for metric {name!r}")
        value_text = lines[index + 1].strip()
        try:
            metrics[name] = int(value_text)
        except ValueError as exc:
            raise RuntimeError(
                f"non-integer value for {name!r}: {value_text!r}"
            ) from exc
        index += 2
    return metrics


def build_manifest() -> str:
    lines = [
        "[package]",
        'name = "phase20-bench"',
        'version = "1.2.3"',
        'edition = "2026"',
        "",
        "[dependencies]",
    ]
    for index in range(DEPENDENCY_COUNT):
        lines.append(
            f'dep{index} = {{ version = "0.1.0", path = "../dep{index}", optional = false }}'
        )
    lines.append("")
    for index in range(TARGET_COUNT):
        lines.extend(
            [
                "[[target]]",
                f'name = "target-{index}"',
                'kind = "bin"',
                'entry = "src/main.nrqba"',
                "",
            ]
        )
    return "\n".join(lines)


def write_generated_module_graph(root: Path) -> tuple[int, int]:
    src = root / "src"
    src.mkdir(parents=True, exist_ok=True)
    (root / "Nirqoba.toml").write_text(
        "[package]\n"
        'name = "phase20_module_graph"\n'
        'version = "0.1.0"\n\n'
        "[bin]\n"
        'name = "phase20_module_graph"\n'
        'path = "src/main.nrqba"\n',
        encoding="utf-8",
        newline="\n",
    )
    (src / "shared.nrqba").write_text(
        "module shared;\n\n"
        "public int function base() {\n"
        "    return 1;\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )
    edges = 0
    for index in range(MODULE_COUNT):
        body = [f"module m{index};", "", 'import "shared";']
        if index >= 1:
            body.append(f'import "m{index - 1}";')
            edges += 1
        if index >= 2:
            body.append(f'import "m{index - 2}";')
            edges += 1
        edges += 1  # shared
        body.append("")
        if index == 0:
            expression = "shared.base()"
        elif index == 1:
            expression = "m0.v() + shared.base()"
        else:
            expression = f"m{index - 1}.v() + m{index - 2}.v() + shared.base()"
        body.append("public int function v() {")
        body.append(f"    return {expression};")
        body.append("}")
        (src / f"m{index}.nrqba").write_text(
            "\n".join(body) + "\n", encoding="utf-8", newline="\n"
        )
    last = MODULE_COUNT - 1
    middle = MODULE_COUNT // 2
    main_imports = [last, middle, 0]
    main_text = ['import "shared";']
    for module in main_imports:
        main_text.append(f'import "m{module}";')
        edges += 1
    edges += 1  # shared
    main_text.extend(
        [
            "",
            "int function main() {",
            f"    print(m{last}.v() + m{middle}.v() + m0.v() + shared.base());",
            "    return 0;",
            "}",
            "",
        ]
    )
    (src / "main.nrqba").write_text(
        "\n".join(main_text), encoding="utf-8", newline="\n"
    )
    return MODULE_COUNT + 2, edges


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--compiler",
        default=str(REPO / "build" / "msvc-dev" / "bin" / "nirqoba.exe"),
    )
    parser.add_argument("--out", default=str(ROOT / "results.json"))
    args = parser.parse_args()

    compiler = Path(args.compiler)
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1

    metrics: dict[str, int | float] = {}

    with tempfile.TemporaryDirectory(prefix="nrq_phase20_toml_") as toml_dir_text:
        toml_dir = Path(toml_dir_text)
        manifest_path = toml_dir / "manifest.toml"
        malformed_path = toml_dir / "malformed.toml"
        manifest_text = build_manifest()
        manifest_path.write_text(manifest_text, encoding="utf-8", newline="\n")
        malformed_path.write_text(
            "[package]\nname = [unterminated\n", encoding="utf-8", newline="\n"
        )
        metrics["toml_manifest_bytes"] = manifest_text.encode("utf-8").__len__()
        metrics["toml_dependency_count"] = DEPENDENCY_COUNT
        metrics["toml_target_count"] = TARGET_COUNT

        with tempfile.TemporaryDirectory(prefix="nrq_phase20_out_") as out_dir:
            command = [
                str(compiler),
                "run",
                str(ROOT / "main.nrqba"),
                "--module-path",
                str(REPO / "lib" / "std"),
                "--module-path",
                str(REPO / "lib" / "std" / "collections"),
                "--out-dir",
                out_dir,
                "--",
                str(manifest_path),
                str(malformed_path),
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
            print(
                f"TOML file benchmark failed with exit code {completed.returncode}",
                file=sys.stderr,
            )
            return completed.returncode
        toml_metrics = parse_metrics(
            completed.stdout.replace("\r\n", "\n").split("\n")
        )
        for key in ("valid_ok", "missing_ok", "malformed_ok"):
            if toml_metrics.get(key) != 1:
                print(f"TOML file benchmark phase failed: {key}", file=sys.stderr)
                return 1
        for key, value in toml_metrics.items():
            metrics[f"toml_{key}"] = value

    with tempfile.TemporaryDirectory(prefix="nrq_phase20_graph_") as graph_dir_text:
        graph_dir = Path(graph_dir_text)
        module_files, import_edges = write_generated_module_graph(graph_dir)
        metrics["module_files"] = module_files
        metrics["module_import_edges"] = import_edges
        metrics["module_check_rounds"] = MODULE_CHECK_ROUNDS

        # One untimed warm-up keeps cold filesystem and process startup out of
        # the measured median.
        warmup = subprocess.run(
            [str(compiler), "check", "src/main.nrqba"],
            cwd=str(graph_dir),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        if warmup.returncode != 0:
            print(warmup.stdout)
            print(warmup.stderr, file=sys.stderr)
            print(
                f"module graph warm-up check failed with exit code {warmup.returncode}",
                file=sys.stderr,
            )
            return 1

        elapsed: list[float] = []
        for _ in range(MODULE_CHECK_ROUNDS):
            started = time.perf_counter()
            completed = subprocess.run(
                [str(compiler), "check", "src/main.nrqba"],
                cwd=str(graph_dir),
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            elapsed_ms = (time.perf_counter() - started) * 1000.0
            if completed.returncode != 0:
                print(completed.stdout)
                print(completed.stderr, file=sys.stderr)
                print(
                    f"module graph check failed with exit code {completed.returncode}",
                    file=sys.stderr,
                )
                return 1
            elapsed.append(elapsed_ms)

        run_dir = graph_dir / "out"
        run_completed = subprocess.run(
            [
                str(compiler),
                "run",
                "src/main.nrqba",
                "--out-dir",
                str(run_dir),
            ],
            cwd=str(graph_dir),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        if run_completed.returncode != 0:
            print(run_completed.stdout)
            print(run_completed.stderr, file=sys.stderr)
            print(
                f"module graph run failed with exit code {run_completed.returncode}",
                file=sys.stderr,
            )
            return 1
        metrics["module_check_ok"] = 1
        metrics["module_run_ok"] = 1
        metrics["module_run_stdout_length"] = len(
            run_completed.stdout.strip()
        )
        metrics["module_check_total_ms"] = round(sum(elapsed), 2)
        metrics["module_check_median_ms"] = round(statistics.median(elapsed), 2)
        metrics["module_check_min_ms"] = round(min(elapsed), 2)
        metrics["module_check_max_ms"] = round(max(elapsed), 2)

    try:
        compiler_label = str(compiler.resolve().relative_to(REPO)).replace("\\", "/")
    except ValueError:
        compiler_label = str(compiler)

    result = {
        "name": "phase20_tooling",
        "generated_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "compiler": compiler_label,
        "platform": sys.platform,
        "metrics": metrics,
    }
    Path(args.out).write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(json.dumps(metrics, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
