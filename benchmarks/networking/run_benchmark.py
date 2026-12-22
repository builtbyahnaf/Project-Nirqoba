#!/usr/bin/env python3
"""Run the local-only networking benchmark and record measurements.

Usage:
  python benchmarks/networking/run_benchmark.py [--compiler PATH] [--out PATH]
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import platform
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]


def default_compiler() -> Path:
    """Return the conventional compiler path for the host platform."""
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
            raise RuntimeError(f"non-integer value for {name!r}: {value_text!r}") from exc
        metrics[name] = value
        index += 2
    return metrics


def wait_ready(process: subprocess.Popen, marker: Path, label: str) -> None:
    deadline = time.monotonic() + 20.0
    while time.monotonic() < deadline:
        if marker.exists():
            return
        code = process.poll()
        if code is not None:
            out, err = process.communicate()
            raise RuntimeError(f"{label} server exited with {code}\n{out}\n{err}")
        time.sleep(0.05)
    raise RuntimeError(f"{label} server did not become ready")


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


def stop_process(process: subprocess.Popen | None) -> None:
    if process is None:
        return
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            pass
    if process.poll() is None:
        kill_process_tree(process)
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            pass
    else:
        # The leader may have exited while a spawned descendant still holds
        # inherited pipes open; sweep the process group without waiting on it.
        kill_process_tree(process)


def mib_per_second(byte_count: int, microseconds: int) -> float | None:
    if microseconds <= 0:
        return None
    return round(byte_count / (1024.0 * 1024.0) / (microseconds / 1_000_000.0), 3)


def us_to_ms(value: int) -> float | None:
    if value < 0:
        return None
    return round(value / 1000.0, 3)


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run the local-only loopback networking benchmark."
    )
    parser.add_argument(
        "--compiler",
        default=str(default_compiler()),
        help="Compiler path (default: build/msvc-dev/bin/nirqoba.exe on "
             "Windows, build/linux-dev/bin/nirqoba on Linux)",
    )
    parser.add_argument("--out", default=str(ROOT / "results.json"))
    parser.add_argument("--timeout", type=float, default=300.0,
                        help="Build/run timeout in seconds (default: 300)")
    args = parser.parse_args()

    compiler = Path(args.compiler)
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1

    version = subprocess.run(
        [str(compiler), "--version"],
        cwd=str(REPO),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    compiler_version = version.stdout.strip() or version.stderr.strip()

    raw_server = None
    web_server = None
    with tempfile.TemporaryDirectory(prefix="nrq_netbench_") as temp_name:
        temp = Path(temp_name)
        raw_ready = temp / "raw_ready.txt"
        web_ready = temp / "web_ready.txt"
        cert_dir = REPO / "tests" / "integration" / "fixtures" / "networking" / "certs"
        try:
            server_kwargs = {}
            if sys.platform != "win32":
                server_kwargs["start_new_session"] = True
            raw_server = subprocess.Popen(
                [sys.executable, str(ROOT / "server.py"), "--ready-file", str(raw_ready)],
                cwd=str(ROOT),
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
                **server_kwargs,
            )
            web_server = subprocess.Popen(
                [
                    sys.executable,
                    str(REPO / "tests" / "tools" / "networking" / "test_servers.py"),
                    "--cert-dir",
                    str(cert_dir),
                    "--ready-file",
                    str(web_ready),
                ],
                cwd=str(REPO),
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
                **server_kwargs,
            )
            wait_ready(raw_server, raw_ready, "TCP/UDP echo")
            wait_ready(web_server, web_ready, "HTTP/HTTPS")

            out_dir = temp / "out"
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
            ]
            bench_kwargs = {}
            if sys.platform != "win32":
                bench_kwargs["start_new_session"] = True
            process = subprocess.Popen(
                command,
                cwd=str(REPO),
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
                **bench_kwargs,
            )
            try:
                out, err = process.communicate(timeout=args.timeout)
            except subprocess.TimeoutExpired:
                kill_process_tree(process)
                try:
                    process.communicate(timeout=5)
                except (subprocess.TimeoutExpired, ValueError, OSError):
                    pass
                print(f"benchmark timed out after {args.timeout:g}s",
                      file=sys.stderr)
                return 1
            completed = subprocess.CompletedProcess(
                command, process.returncode, out, err
            )
        finally:
            stop_process(raw_server)
            stop_process(web_server)
    if completed.returncode != 0:
        print(completed.stdout)
        print(completed.stderr, file=sys.stderr)
        print(f"benchmark failed with exit code {completed.returncode}", file=sys.stderr)
        return completed.returncode

    lines = completed.stdout.replace("\r\n", "\n").split("\n")
    metrics = parse_metrics(lines)
    if metrics.get("benchmark_done") != 1:
        print(completed.stdout)
        print("benchmark did not finish", file=sys.stderr)
        return 1
    for required in (
        "warm_ok",
        "download_file_size_ok",
        "upload_setup_ok",
        "cleanup_ok",
    ):
        if metrics.get(required) != 1:
            print(completed.stdout)
            print(f"benchmark validation failed: {required}", file=sys.stderr)
            return 1

    derived = {
        "tcp_small_avg_us": round(metrics["tcp_small_total_us"] / metrics["tcp_small_rounds"], 3),
        "tcp_large_mib_s": mib_per_second(metrics["tcp_large_bytes"], metrics["tcp_large_total_us"]),
        "tcp_streamed_mib_s": mib_per_second(metrics["tcp_streamed_bytes"], metrics["tcp_streamed_total_us"]),
        "udp_mib_s": mib_per_second(
            metrics["udp_datagrams"] * metrics["udp_payload_bytes"], metrics["udp_total_us"]
        ),
        "tls_handshake_avg_us": round(
            metrics["tls_handshake_total_us"] / metrics["tls_handshakes"], 3
        ),
        "http_avg_us": round(metrics["http_request_total_us"] / metrics["http_requests"], 3),
        "http_requests_per_s": round(
            metrics["http_requests"] / (metrics["http_request_total_us"] / 1_000_000.0), 3
        ),
        "https_avg_us": round(metrics["https_request_total_us"] / metrics["https_requests"], 3),
        "https_requests_per_s": round(
            metrics["https_requests"] / (metrics["https_request_total_us"] / 1_000_000.0), 3
        ),
        "download_mib_s": mib_per_second(metrics["download_bytes"], metrics["download_total_us"]),
        "upload_mib_s": mib_per_second(metrics["upload_bytes"], metrics["upload_total_us"]),
        "download_ws_delta_bytes": metrics["download_ws_after"] - metrics["download_ws_before"],
        "upload_ws_delta_bytes": metrics["upload_ws_after"] - metrics["upload_ws_before"],
        "stream_mem_ws_peak_delta_bytes": metrics["stream_mem_ws_peak"] - metrics["stream_mem_ws_before"],
        "stream_mem_ws_after_delta_bytes": metrics["stream_mem_ws_after"] - metrics["stream_mem_ws_before"],
        "all_timings_ms": {
            key: us_to_ms(metrics[key])
            for key in (
                "tcp_small_total_us",
                "tcp_large_total_us",
                "tcp_streamed_total_us",
                "udp_total_us",
                "tls_handshake_total_us",
                "http_request_total_us",
                "https_request_total_us",
                "download_total_us",
                "upload_total_us",
            )
        },
    }

    result = {
        "name": "networking",
        "generated_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "compiler": str(compiler.relative_to(REPO)).replace("\\", "/")
        if compiler.is_relative_to(REPO)
        else str(compiler),
        "compiler_version": compiler_version,
        "configuration": f"default compiler optimization for run ({compiler.parent.parent.name})",
        "platform": sys.platform,
        "system": platform.system(),
        "release": platform.release(),
        "machine": platform.machine(),
        "processor": platform.processor(),
        "cpu_count": os.cpu_count(),
        "python": platform.python_version(),
        "workloads": {
            "endpoints": "127.0.0.1 only: TCP echo 19200, UDP echo 19201, HTTP 19180, HTTPS 19443",
            "tcp_small": "500 request/response rounds of 64 bytes each on one TCP connection",
            "tcp_large": "1 MiB echoed in sixteen 64 KiB write-then-read chunks",
            "tcp_streamed": "4 MiB echoed in sixty-four 64 KiB write-then-read chunks",
            "udp": "2000 echoed datagrams of 1200 bytes each",
            "tls": "20 verified TLS handshakes and one HTTP GET write per connection",
            "http": "100 sequential HTTP GET /hello requests, one connection each",
            "https": "20 sequential verified HTTPS GET /hello requests, one connection each",
            "download": "4 MiB streamed to a temporary file with http.download_to_file",
            "stream_memory": "4 MiB read in 16 KiB chunks with sampled process working set",
            "upload": "4 MiB file streamed with set_body_file to /sink",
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
