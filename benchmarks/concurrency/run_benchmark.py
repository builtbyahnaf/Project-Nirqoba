#!/usr/bin/env python3
"""Run the local-only Linux concurrency/TCP benchmark and record measurements.

The runner starts an in-process loopback TCP echo server on an ephemeral
127.0.0.1 port, builds and runs benchmarks/concurrency/main.nrqba with the
existing compiler, validates the program's metrics, and writes a JSON result.

Usage:
  python3 benchmarks/concurrency/run_benchmark.py \
      [--compiler PATH] [--out PATH]
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import platform
import signal
import socketserver
import subprocess
import sys
import tempfile
import threading
from pathlib import Path


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]


class EchoHandler(socketserver.BaseRequestHandler):
    def handle(self):
        try:
            while True:
                data = self.request.recv(65536)
                if not data:
                    return
                self.request.sendall(data)
        except OSError:
            return


class ThreadingEchoServer(socketserver.ThreadingMixIn, socketserver.TCPServer):
    daemon_threads = True
    allow_reuse_address = True
    request_queue_size = 128


def default_compiler() -> Path:
    if sys.platform == "win32":
        return REPO / "build" / "msvc-dev" / "bin" / "nirqoba.exe"
    for build in ("linux-dev", "linux-release", "linux-merge"):
        candidate = REPO / "build" / build / "bin" / "nirqoba"
        if candidate.exists():
            return candidate
    return REPO / "build" / "linux-dev" / "bin" / "nirqoba"


def parse_metrics(lines: list[str]) -> dict[str, int]:
    metrics: dict[str, int] = {}
    index = 0
    while index < len(lines):
        name = lines[index].strip()
        if not name:
            index += 1
            continue
        if index + 1 >= len(lines):
            raise RuntimeError(f"missing value for metric {name!r}")
        value_text = lines[index + 1].strip()
        try:
            value = int(value_text)
        except ValueError as exc:
            raise RuntimeError(
                f"non-integer value for {name!r}: {value_text!r}"
            ) from exc
        metrics[name] = value
        index += 2
    return metrics


def kill_process_tree(process: subprocess.Popen) -> None:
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


def mib_per_second(byte_count: int, microseconds: int) -> float | None:
    if microseconds <= 0:
        return None
    return round(
        byte_count / (1024.0 * 1024.0) / (microseconds / 1_000_000.0), 3
    )


def rate_per_second(count: int, microseconds: int) -> float | None:
    if microseconds <= 0:
        return None
    return round(count / (microseconds / 1_000_000.0), 3)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=str(default_compiler()))
    parser.add_argument("--out", default=str(ROOT / "results.json"))
    parser.add_argument("--timeout", type=float, default=180.0,
                        help="Build/run timeout in seconds (default: 180)")
    parser.add_argument("--tcp-small-rounds", type=int, default=500)
    parser.add_argument("--tcp-bulk-bytes", type=int, default=4 * 1024 * 1024)
    parser.add_argument("--tasks", type=int, default=1000)
    parser.add_argument("--task-iterations", type=int, default=1000)
    args = parser.parse_args()
    for option, value in (
        ("--timeout", args.timeout),
        ("--tcp-small-rounds", args.tcp_small_rounds),
        ("--tcp-bulk-bytes", args.tcp_bulk_bytes),
        ("--tasks", args.tasks),
        ("--task-iterations", args.task_iterations),
    ):
        if value <= 0:
            parser.error(f"{option} must be positive")

    compiler = Path(args.compiler).resolve()
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1

    small_chunk = 64
    bulk_chunk = 65536
    bulk_bytes = max(bulk_chunk, args.tcp_bulk_bytes)
    bulk_rounds = max(1, bulk_bytes // bulk_chunk)

    version = subprocess.run(
        [str(compiler), "--version"],
        cwd=str(REPO),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=30,
    )
    compiler_version = version.stdout.strip() or version.stderr.strip()

    server = ThreadingEchoServer(("127.0.0.1", 0), EchoHandler)
    port = server.server_address[1]
    server_thread = threading.Thread(target=server.serve_forever, daemon=True)
    server_thread.start()
    completed = None
    failure_reason = None
    try:
        with tempfile.TemporaryDirectory(prefix="nrq_concbench_") as temp_name:
            out_dir = Path(temp_name) / "out"
            out_dir.mkdir()
            command = [
                str(compiler),
                "run",
                str(ROOT / "main.nrqba"),
                "--module-path",
                str(REPO / "lib" / "std"),
                "--module-path",
                str(REPO / "lib" / "std" / "collections"),
                "--out-dir",
                str(out_dir),
                "--",
                str(port),
                str(small_chunk),
                str(args.tcp_small_rounds),
                str(bulk_chunk),
                str(bulk_rounds),
                str(args.tasks),
                str(args.task_iterations),
            ]
            popen_kwargs = {}
            if sys.platform != "win32":
                popen_kwargs["start_new_session"] = True
            process = subprocess.Popen(
                command,
                cwd=str(REPO),
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
                **popen_kwargs,
            )
            try:
                out, err = process.communicate(timeout=args.timeout)
            except subprocess.TimeoutExpired:
                kill_process_tree(process)
                try:
                    out, err = process.communicate(timeout=5)
                except (subprocess.TimeoutExpired, ValueError, OSError):
                    out, err = "", ""
                failure_reason = f"benchmark timed out after {args.timeout:g}s"
            else:
                completed = subprocess.CompletedProcess(
                    command, process.returncode, out, err
                )
    finally:
        server.shutdown()
        server.server_close()

    if failure_reason is not None:
        print(failure_reason, file=sys.stderr)
        return 1
    assert completed is not None
    if completed.returncode != 0:
        print(completed.stdout)
        print(completed.stderr, file=sys.stderr)
        print(
            f"benchmark failed with exit code {completed.returncode}",
            file=sys.stderr,
        )
        return completed.returncode

    lines = completed.stdout.replace("\r\n", "\n").split("\n")
    metrics = parse_metrics(lines)
    if metrics.get("benchmark_done") != 1:
        print(completed.stdout)
        print("benchmark did not finish", file=sys.stderr)
        return 1
    if metrics.get("warm_ok") != 1:
        print(completed.stdout)
        print("benchmark validation failed: warm_ok", file=sys.stderr)
        return 1
    for name in (
        "tcp_small_total_us",
        "tcp_bulk_total_us",
        "tcp_bulk_bytes",
        "tasks_total_us",
        "tasks_count",
        "tasks_iterations",
    ):
        if name not in metrics:
            print(f"benchmark metric missing: {name}", file=sys.stderr)
            return 1
    if (
        metrics["tcp_small_total_us"] <= 0
        or metrics["tcp_bulk_total_us"] <= 0
        or metrics["tcp_bulk_bytes"] <= 0
        or metrics["tasks_total_us"] <= 0
    ):
        print("benchmark reported non-positive timing", file=sys.stderr)
        return 1
    if metrics.get("tasks_active_after") != 0:
        print("benchmark left tasks active", file=sys.stderr)
        return 1

    derived = {
        "tcp_small_avg_us": round(
            metrics["tcp_small_total_us"] / args.tcp_small_rounds, 3
        ),
        "tcp_bulk_mib_s": mib_per_second(
            metrics["tcp_bulk_bytes"], metrics["tcp_bulk_total_us"]
        ),
        "tasks_per_s": rate_per_second(
            metrics["tasks_count"], metrics["tasks_total_us"]
        ),
        "task_iterations_per_s": rate_per_second(
            metrics["tasks_count"] * metrics["tasks_iterations"],
            metrics["tasks_total_us"],
        ),
    }
    result = {
        "name": "concurrency",
        "generated_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "compiler": str(compiler.relative_to(REPO)).replace("\\", "/")
        if compiler.is_relative_to(REPO)
        else str(compiler),
        "compiler_version": compiler_version,
        "platform": sys.platform,
        "system": platform.system(),
        "release": platform.release(),
        "machine": platform.machine(),
        "processor": platform.processor(),
        "cpu_count": os.cpu_count(),
        "python": platform.python_version(),
        "workloads": {
            "endpoints": "127.0.0.1 ephemeral loopback TCP echo server",
            "tcp_small": f"{args.tcp_small_rounds} request/response rounds of "
                         f"{small_chunk} bytes on one TCP connection",
            "tcp_bulk": f"{bulk_rounds} x {bulk_chunk} bytes echoed with "
                        "interleaved write-then-read",
            "tasks": f"{args.tasks} async tasks launched in a task_scope, each "
                     f"doing {args.task_iterations} arithmetic loop iterations; "
                     "all awaited before stopping the timer",
            "concurrency_limits": "task.configure(4, 2)",
        },
        "metrics": metrics,
        "derived": derived,
    }
    Path(args.out).write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(json.dumps(derived, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
