#!/usr/bin/env python3
"""Paired A/B benchmark of two nirqoba_runtime library builds.

The benchmark program is compiled once against each runtime library and the two
binaries are run alternately (A,B then B,A) over a number of timed sessions,
preceded by discarded warmup sessions. Each timed session contributes one
sample per metric to each side, so host drift is shared between the two sides
instead of accumulating on one of them. The report gives each side's median,
IQR/MAD/stdev/range, the paired delta and paired ratio, how many sessions each
side was faster in, and keeps every raw per-session sample.

Reliability notes:
  * Both binaries use identical compiler flags and the same benchmark source.
  * Sessions validate the exact metric set, finite positive values, and an
    identical work checksum across warmup and timed sessions; an optional
    --expect-checksum pins a known-good checksum.
  * On Linux each benchmark process is pinned to two CPUs on distinct physical
    cores when those are discoverable (override with --cpus, disable with
    --no-pin). Windows affinity is best-effort via SetProcessAffinityMask.
  * Host OS/kernel/CPU/RAM/load, compiler, flags, library hashes and build
    configuration labels are recorded. Results on a busy shared desktop are
    still noisy: read the dispersion, paired wins and caveats, and do not claim
    a gain or regression from one run or a median ratio alone.

Only the public C ABI is used, so the same benchmark source compiles against a
baseline library and a candidate library without any source changes.

Usage:
  python benchmarks/runtime_concurrency/run_benchmark.py \
      --baseline-lib PATH/TO/baseline/nirqoba_runtime.lib \
      --baseline-rev 9cdce858 \
      [--candidate-lib build/msvc-dev/lib/nirqoba_runtime.lib] \
      [--candidate-rev <rev>] [--sessions 8] [--warmup 1] \
      [--baseline-config RelWithDebInfo] [--candidate-config RelWithDebInfo] \
      [--cpus 0,2 | --no-pin] [--expect-checksum N] [--out results.json]

Windows uses the pinned MSVC environment from toolchain/toolchain.json. Linux
expects a c++ compiler (CXX, default c++) and headers under runtime/include.
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import math
import os
import pathlib
import platform
import shutil
import statistics
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent
PROJECT = ROOT.parents[1]
SOURCE = ROOT / "runtime_benchmark.cpp"
DEFAULT_CANDIDATE_LIB = PROJECT / "build" / "msvc-dev" / "lib" / "nirqoba_runtime.lib"
DEFAULT_OUT = ROOT / "results.json"
DEFAULT_WORK = ROOT / "build"
WINDOWS_LIBS = [
    "dxgi.lib",
    "ws2_32.lib",
    "crypt32.lib",
    "secur32.lib",
    "user32.lib",
    "gdi32.lib",
    "advapi32.lib",
    "shell32.lib",
    "ole32.lib",
]

# The 18 metrics present before the condvar notify additions.
BASE_METRICS = (
    "mutex.create_destroy",
    "mutex.lock_unlock",
    "mutex.contended_two_threads",
    "rwlock.read_lock_unlock",
    "rwlock.write_lock_unlock",
    "condvar.pingpong_round_trip",
    "semaphore.acquire_release",
    "semaphore.pingpong_round_trip",
    "barrier.two_threads_rendezvous",
    "once.enter_finish_destroy",
    "atomic.load_store_relaxed",
    "atomic.fetch_add_relaxed",
    "atomic.compare_exchange_seq_cst",
    "atomic.release_acquire_pair",
    "future.create_complete_destroy",
    "future.create_then_complete_destroy",
    "cancel.create_cancel_destroy",
    "thread.spawn_join",
)
COND_VAR_NOTIFY_METRICS = (
    "condvar.notify_one_no_waiters",
    "condvar.notify_all_no_waiters",
    "condvar.notify_one_pingpong_round_trip",
)
EXPECTED_METRICS = frozenset(BASE_METRICS + COND_VAR_NOTIFY_METRICS)

WINDOWS_FLAGS = [
    "/std:c++20", "/O2", "/MD", "/EHsc", "/DNDEBUG",
    "/DNRQ_RUNTIME_DEBUG_ENABLED=0",
]
LINUX_CXX_FLAGS = [
    "-std=c++20", "-O2", "-DNDEBUG", "-DNRQ_RUNTIME_DEBUG_ENABLED=0", "-pthread",
]


def sha256(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def load_toolchain() -> dict:
    path = PROJECT / "toolchain" / "toolchain.json"
    if not path.exists():
        return {}
    try:
        return json.loads(path.read_text(encoding="utf-8-sig"))
    except (OSError, json.JSONDecodeError):
        return {}


def run_capture(command: list[str], cwd: pathlib.Path | None = None) -> str:
    try:
        completed = subprocess.run(
            command, cwd=str(cwd) if cwd else None, capture_output=True,
            text=True, timeout=30,
        )
    except (OSError, subprocess.SubprocessError):
        return ""
    return (completed.stdout or completed.stderr or "").strip()


def compile_windows(source: pathlib.Path, lib: pathlib.Path, exe: pathlib.Path,
                    work: pathlib.Path) -> dict:
    toolchain = load_toolchain()
    vcvars = toolchain.get("vcvars64")
    if not vcvars or not pathlib.Path(vcvars).exists():
        raise SystemExit(
            "toolchain/toolchain.json is missing vcvars64; run scripts/bootstrap.ps1"
        )
    include = PROJECT / "runtime" / "include"
    obj = exe.with_suffix(".obj")
    bat = exe.with_suffix(".bat")
    command_line = (
        f'cl /nologo {" ".join(WINDOWS_FLAGS)} /I"{include}" "{source}" '
        f'/Fe:"{exe}" /Fo:"{obj}" /link "{lib}" ' + " ".join(WINDOWS_LIBS)
    )
    lines = [
        "@echo off",
        f'call "{vcvars}" >nul',
        "if errorlevel 1 exit /b 1",
        command_line,
        "exit /b %errorlevel%",
    ]
    bat.write_text("\r\n".join(lines) + "\r\n", encoding="utf-8")
    completed = subprocess.run(
        ["cmd", "/c", str(bat)], cwd=str(work), capture_output=True, text=True
    )
    if completed.returncode != 0 or not exe.exists():
        raise SystemExit(
            f"failed to compile benchmark against {lib}\n"
            f"{completed.stdout}\n{completed.stderr}"
        )
    return {"compiler": "cl (MSVC)", "flags": WINDOWS_FLAGS,
            "command": command_line}


def compile_linux(source: pathlib.Path, lib: pathlib.Path, exe: pathlib.Path,
                  work: pathlib.Path) -> dict:
    compiler = os.environ.get("CXX", "c++")
    include = PROJECT / "runtime" / "include"
    base = [
        compiler, *LINUX_CXX_FLAGS, f"-I{include}", str(source), str(lib),
        "-lm", "-ldl", "-o", str(exe),
    ]
    attempts = [
        (base, LINUX_CXX_FLAGS + ["-lm", "-ldl"]),
        (base + ["-lssl", "-lcrypto"],
         LINUX_CXX_FLAGS + ["-lm", "-ldl", "-lssl", "-lcrypto"]),
    ]
    failures = []
    for command, flags in attempts:
        completed = subprocess.run(
            command, cwd=str(work), capture_output=True, text=True
        )
        if completed.returncode == 0 and exe.exists():
            return {
                "compiler": compiler,
                "version": run_capture([compiler, "--version"]).splitlines()[0]
                if run_capture([compiler, "--version"]) else "",
                "flags": flags,
                "command": command,
            }
        failures.append(f"{' '.join(command)}\n{completed.stdout}\n{completed.stderr}")
        combined = (completed.stdout + completed.stderr).lower()
        if "ssl" not in combined and "crypto" not in combined:
            break
    raise SystemExit(
        f"failed to compile benchmark against {lib}\n" + "\n".join(failures)
    )


def compile_benchmark(lib: pathlib.Path, exe: pathlib.Path,
                      work: pathlib.Path) -> dict:
    work.mkdir(parents=True, exist_ok=True)
    if os.name == "nt":
        return compile_windows(SOURCE, lib, exe, work)
    return compile_linux(SOURCE, lib, exe, work)


def parse_output(text: str) -> dict:
    metrics: dict[str, float] = {}
    checksum = None
    done = False
    for raw in text.splitlines():
        line = raw.strip()
        if not line:
            continue
        if line == "benchmark_done":
            done = True
            continue
        parts = line.split()
        if len(parts) != 2:
            raise SystemExit(f"unexpected benchmark output line: {raw!r}")
        name, value = parts
        if name == "checksum":
            if checksum is not None:
                raise SystemExit("benchmark output contained duplicate checksum lines")
            try:
                checksum = int(value)
            except ValueError as error:
                raise SystemExit(f"invalid checksum value {value!r}") from error
            continue
        if name in metrics:
            raise SystemExit(f"benchmark output repeated metric {name!r}")
        try:
            number = float(value)
        except ValueError as error:
            raise SystemExit(f"invalid metric value {raw!r}") from error
        if not math.isfinite(number) or number <= 0.0:
            raise SystemExit(f"non-finite or non-positive metric value: {raw!r}")
        metrics[name] = number
    if not done or checksum is None:
        raise SystemExit(f"incomplete benchmark output:\n{text}")
    names = set(metrics)
    missing = sorted(EXPECTED_METRICS - names)
    extra = sorted(names - EXPECTED_METRICS)
    if missing or extra:
        raise SystemExit(
            "benchmark metric set mismatch: "
            f"missing={missing}, unexpected={extra}"
        )
    return {"metrics": metrics, "checksum": checksum}


def linux_available_cpus() -> list[int]:
    try:
        return sorted(os.sched_getaffinity(0))
    except (AttributeError, OSError):
        return list(range(os.cpu_count() or 1))


def cpu_core_key(cpu: int) -> tuple[str, str] | None:
    topology = pathlib.Path(
        f"/sys/devices/system/cpu/cpu{cpu}/topology"
    )
    try:
        package = (topology / "physical_package_id").read_text().strip()
        core = (topology / "core_id").read_text().strip()
    except OSError:
        return None
    return package, core


def choose_pin_cpus(requested: str | None) -> tuple[list[int] | None, str]:
    if requested in ("none", "off"):
        return None, "disabled by --cpus none"
    if os.name == "nt":
        available = list(range(os.cpu_count() or 1))
    else:
        available = linux_available_cpus()
    if requested and requested != "auto":
        parsed = []
        for token in requested.replace(" ", ",").split(","):
            if not token:
                continue
            try:
                parsed.append(int(token))
            except ValueError as error:
                raise SystemExit(f"invalid --cpus entry {token!r}") from error
        if not parsed:
            raise SystemExit("--cpus must name at least one CPU")
        unknown = [cpu for cpu in parsed if cpu not in available]
        if unknown:
            raise SystemExit(
                f"--cpus includes CPUs not available to this process: {unknown} "
                f"(available: {available})"
            )
        return sorted(set(parsed)), "explicit --cpus"
    if len(available) < 2:
        return None, "fewer than two CPUs available"
    if os.name == "nt":
        first, second = available[0], available[2] if len(available) > 2 else available[1]
        return sorted({first, second}), "auto (first logical CPUs)"
    first = available[0]
    first_key = cpu_core_key(first)
    second = available[1]
    if first_key is not None:
        for cpu in available[1:]:
            key = cpu_core_key(cpu)
            if key is not None and key != first_key:
                second = cpu
                break
        else:
            return sorted({first, second}), "auto (physical cores not distinguishable)"
        return sorted({first, second}), "auto (distinct physical cores)"
    return sorted({first, second}), "auto (first available CPUs)"


def _windows_affinity_mask(cpus: list[int]) -> int:
    mask = 0
    for cpu in cpus:
        if cpu < 64:
            mask |= 1 << cpu
    return mask


def apply_windows_affinity(handle: int, cpus: list[int]) -> None:
    import ctypes
    mask = _windows_affinity_mask(cpus)
    if mask == 0:
        return
    kernel32 = ctypes.windll.kernel32
    kernel32.SetProcessAffinityMask.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
    kernel32.SetProcessAffinityMask.restype = ctypes.c_int
    kernel32.SetProcessAffinityMask(ctypes.c_void_p(handle), mask)


def parse_checksum_argument(value: str) -> int:
    try:
        return int(value, 0)
    except ValueError as error:
        raise SystemExit(f"invalid --expect-checksum value {value!r}") from error


def run_binary(exe: pathlib.Path, cpus: list[int] | None, timeout: float) -> dict:
    command = [str(exe.resolve())]
    kwargs: dict = {
        "stdout": subprocess.PIPE,
        "stderr": subprocess.PIPE,
        "text": True,
    }
    if cpus and os.name != "nt":
        def pin() -> None:
            os.sched_setaffinity(0, set(cpus))
        kwargs["preexec_fn"] = pin
    started = time.perf_counter()
    try:
        process = subprocess.Popen(command, **kwargs)
    except OSError as error:
        raise SystemExit(f"failed to start {exe}: {error}") from error
    affinity_warning = None
    if cpus and os.name == "nt":
        try:
            apply_windows_affinity(int(process._handle), cpus)
        except Exception as error:  # best effort on Windows
            affinity_warning = f"could not set Windows affinity: {error}"
    try:
        stdout, stderr = process.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        process.kill()
        process.communicate()
        raise SystemExit(f"{exe} timed out after {timeout:.0f}s")
    wall_seconds = time.perf_counter() - started
    if process.returncode != 0:
        raise SystemExit(
            f"{exe} exited {process.returncode}\n{stderr}"
        )
    parsed = parse_output(stdout)
    parsed["wall_seconds"] = wall_seconds
    if affinity_warning:
        parsed["affinity_warning"] = affinity_warning
    return parsed


def _cpu_model() -> str:
    if os.name == "nt":
        return (
            os.environ.get("PROCESSOR_IDENTIFIER")
            or platform.processor()
            or ""
        )
    try:
        for line in pathlib.Path("/proc/cpuinfo").read_text(
            encoding="utf-8", errors="replace"
        ).splitlines():
            if line.lower().startswith("model name"):
                return line.split(":", 1)[1].strip()
    except OSError:
        pass
    return platform.processor()


def _os_release() -> str:
    try:
        for line in pathlib.Path("/etc/os-release").read_text(
            encoding="utf-8", errors="replace"
        ).splitlines():
            if line.startswith("PRETTY_NAME="):
                return line.split("=", 1)[1].strip().strip('"')
    except OSError:
        pass
    return ""


def _memory_bytes() -> int | None:
    if os.name == "nt":
        try:
            import ctypes

            class MEMORYSTATUSEX(ctypes.Structure):
                _fields_ = [
                    ("dwLength", ctypes.c_ulong),
                    ("dwMemoryLoad", ctypes.c_ulong),
                    ("ullTotalPhys", ctypes.c_ulonglong),
                    ("ullAvailPhys", ctypes.c_ulonglong),
                    ("ullTotalPageFile", ctypes.c_ulonglong),
                    ("ullAvailPageFile", ctypes.c_ulonglong),
                    ("ullTotalVirtual", ctypes.c_ulonglong),
                    ("ullAvailVirtual", ctypes.c_ulonglong),
                    ("ullAvailExtendedVirtual", ctypes.c_ulonglong),
                ]

            status = MEMORYSTATUSEX()
            status.dwLength = ctypes.sizeof(status)
            if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
                return int(status.ullTotalPhys)
        except Exception:
            return None
        return None
    try:
        return int(os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES"))
    except (AttributeError, OSError, ValueError):
        return None


def _load_average() -> list[float] | None:
    try:
        return [round(value, 4) for value in os.getloadavg()]
    except (AttributeError, OSError):
        return None


def _git_state() -> dict:
    result: dict = {}
    for key, command in (
        ("git_head", ["git", "rev-parse", "HEAD"]),
        ("git_branch", ["git", "rev-parse", "--abbrev-ref", "HEAD"]),
        ("git_describe", ["git", "describe", "--always", "--dirty"]),
    ):
        output = run_capture(command, cwd=PROJECT)
        if output:
            result[key] = output.splitlines()[0]
    status = run_capture(["git", "status", "--porcelain"], cwd=PROJECT)
    result["git_dirty"] = bool(status)
    return result


def describe_host() -> dict:
    result = {
        "platform": platform.platform(),
        "system": platform.system(),
        "release": platform.release(),
        "version": platform.version(),
        "machine": platform.machine(),
        "processor": os.environ.get("PROCESSOR_IDENTIFIER", platform.processor()),
        "cpu_model": _cpu_model(),
        "cpu_count": os.cpu_count(),
        "cpu_affinity_available": (
            list(range(os.cpu_count() or 1)) if os.name == "nt"
            else linux_available_cpus()
        ),
        "memory_bytes": _memory_bytes(),
        "os_release": _os_release(),
        "libc": list(platform.libc_ver()),
        "python": platform.python_version(),
        "load_average": _load_average(),
    }
    result.update(_git_state())
    return result


def describe_series(series: list[float]) -> dict:
    ordered = sorted(series)
    median = statistics.median(series)
    p25 = quantile(ordered, 0.25)
    p75 = quantile(ordered, 0.75)
    return {
        "median": median,
        "min": ordered[0],
        "max": ordered[-1],
        "mean": statistics.fmean(series),
        "stdev": statistics.stdev(series) if len(series) > 1 else 0.0,
        "p25": p25,
        "p75": p75,
        "iqr": p75 - p25,
        "mad": statistics.median([abs(value - median) for value in series]),
        "samples": list(series),
    }


def quantile(ordered: list[float], fraction: float) -> float:
    count = len(ordered)
    if count == 1:
        return ordered[0]
    position = (count - 1) * fraction
    lower = int(math.floor(position))
    upper = min(lower + 1, count - 1)
    weight = position - lower
    return ordered[lower] * (1.0 - weight) + ordered[upper] * weight


def library_info(path: pathlib.Path, label: str, rev: str | None,
                 config: str | None) -> dict:
    return {
        "label": rev or label,
        "library": str(path),
        "library_sha256": sha256(path),
        "library_bytes": path.stat().st_size,
        "build_config": config,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline-lib", required=True,
                        help="baseline nirqoba_runtime library")
    parser.add_argument("--candidate-lib", default=str(DEFAULT_CANDIDATE_LIB),
                        help="candidate nirqoba_runtime library")
    parser.add_argument("--baseline-rev", default=None)
    parser.add_argument("--candidate-rev", default=None)
    parser.add_argument("--baseline-config", default=None,
                        help="build configuration label for the baseline library")
    parser.add_argument("--candidate-config", default=None,
                        help="build configuration label for the candidate library")
    parser.add_argument("--sessions", type=int, default=8,
                        help="number of paired A/B timed sessions")
    parser.add_argument("--warmup", type=int, default=1,
                        help="discarded warmup sessions per side (default 1)")
    parser.add_argument("--cpus", default="auto",
                        help="CPU list for affinity (default auto: two distinct "
                             "physical cores on Linux), or 'none'")
    parser.add_argument("--no-pin", action="store_true",
                        help="disable CPU pinning")
    parser.add_argument("--expect-checksum", default=None,
                        help="require this exact work checksum (decimal or 0x hex)")
    parser.add_argument("--timeout", type=float, default=600.0,
                        help="per-binary timeout in seconds")
    parser.add_argument("--out", default=str(DEFAULT_OUT))
    parser.add_argument("--work-dir", default=str(DEFAULT_WORK))
    args = parser.parse_args()

    if args.sessions < 2:
        parser.error("--sessions must be at least 2 for a paired comparison")
    if args.warmup < 0:
        parser.error("--warmup cannot be negative")
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    if (args.baseline_config and args.candidate_config and
            args.baseline_config != args.candidate_config):
        parser.error(
            "baseline and candidate build configurations differ "
            f"({args.baseline_config!r} vs {args.candidate_config!r}); "
            "the benchmark requires equivalent build configurations"
        )
    expected_checksum = (
        parse_checksum_argument(args.expect_checksum)
        if args.expect_checksum is not None else None
    )

    baseline_lib = pathlib.Path(args.baseline_lib).resolve()
    candidate_lib = pathlib.Path(args.candidate_lib).resolve()
    if not baseline_lib.exists():
        parser.error(f"baseline library not found: {baseline_lib}")
    if not candidate_lib.exists():
        parser.error(f"candidate library not found: {candidate_lib}")

    work = pathlib.Path(args.work_dir).resolve()
    work.mkdir(parents=True, exist_ok=True)
    suffix = ".exe" if os.name == "nt" else ""
    baseline_exe = work / f"runtime_benchmark_baseline{suffix}"
    candidate_exe = work / f"runtime_benchmark_candidate{suffix}"
    baseline_compile = compile_benchmark(baseline_lib, baseline_exe, work)
    candidate_compile = compile_benchmark(candidate_lib, candidate_exe, work)
    if (baseline_compile.get("flags") != candidate_compile.get("flags") or
            baseline_compile.get("compiler") != candidate_compile.get("compiler")):
        raise SystemExit(
            "baseline and candidate benchmark binaries were not built with "
            "equivalent compiler/flags"
        )

    pin_cpus, pin_reason = choose_pin_cpus(
        None if args.no_pin else args.cpus
    )
    if pin_cpus and len(pin_cpus) < 2:
        print(
            f"warning: pinning to {pin_cpus} (<2 CPUs) can distort two-thread "
            "contention metrics",
            file=sys.stderr,
        )

    host = describe_host()
    load_start = _load_average()
    checksums = []

    def run_side(which: str, order: list[str]) -> dict:
        exe = baseline_exe if which == "A" else candidate_exe
        parsed = run_binary(exe, pin_cpus, args.timeout)
        checksums.append((which, parsed["checksum"]))
        if expected_checksum is not None and parsed["checksum"] != expected_checksum:
            raise SystemExit(
                f"checksum mismatch for side {which}: expected "
                f"{expected_checksum}, got {parsed['checksum']}"
            )
        return parsed

    for session in range(args.warmup):
        order = ["A", "B"] if session % 2 == 0 else ["B", "A"]
        for which in order:
            run_side(which, order)
        print(f"warmup {session + 1}/{args.warmup} complete", file=sys.stderr)

    a_sessions: list[dict] = []
    b_sessions: list[dict] = []
    raw_sessions: list[dict] = []
    for session in range(args.sessions):
        order = ["A", "B"] if session % 2 == 0 else ["B", "A"]
        session_result = {"session": session + 1, "order": order}
        for which in order:
            session_result[which.lower()] = run_side(which, order)
        a_sessions.append(session_result["a"])
        b_sessions.append(session_result["b"])
        raw_sessions.append(session_result)
        print(f"session {session + 1}/{args.sessions} complete", file=sys.stderr)

    load_end = _load_average()
    checksum_values = {value for _side, value in checksums}
    if len(checksum_values) != 1:
        raise SystemExit(
            f"checksum mismatch between benchmark sessions: {sorted(checksum_values)}"
        )
    checksum = checksum_values.pop()

    keys = sorted(a_sessions[0]["metrics"])
    for session in a_sessions + b_sessions:
        if sorted(session["metrics"]) != keys:
            raise SystemExit("metric set differs between sessions")

    rows = []
    for key in keys:
        a_series = [s["metrics"][key] for s in a_sessions]
        b_series = [s["metrics"][key] for s in b_sessions]
        deltas = [b - a for a, b in zip(a_series, b_series)]
        ratios = [b / a for a, b in zip(a_series, b_series) if a != 0]
        a_summary = describe_series(a_series)
        b_summary = describe_series(b_series)
        row = {
            "metric": key,
            "a": a_summary,
            "b": b_summary,
            "a_wins": sum(1 for delta in deltas if delta < 0),
            "b_wins": sum(1 for delta in deltas if delta > 0),
            "ties": sum(1 for delta in deltas if delta == 0),
            "paired_delta": {
                "median": statistics.median(deltas),
                "min": min(deltas),
                "max": max(deltas),
                "mean": statistics.fmean(deltas),
                "stdev": statistics.stdev(deltas) if len(deltas) > 1 else 0.0,
            },
        }
        if a_summary["median"] != 0:
            row["ratio"] = b_summary["median"] / a_summary["median"]
        if ratios:
            row["paired_ratio"] = statistics.median(ratios)
            row["paired_ratio_spread"] = {
                "min": min(ratios),
                "max": max(ratios),
            }
        rows.append(row)

    caveats = [
        "Results are only trustworthy on an otherwise idle/dedicated host; "
        "concurrent builds, tests, desktop activity or power management add "
        "large noise and can bias one side of a session.",
        "Do not claim a gain or regression from a single run or from a median "
        "ratio alone: inspect per-side dispersion (IQR/MAD/stdev), paired "
        "deltas, and A/B win counts across repeated alternating sessions.",
    ]
    if pin_cpus is None:
        caveats.append(f"CPU pinning was not applied ({pin_reason}).")
    if len(pin_cpus or []) < 2 and pin_cpus is not None:
        caveats.append(
            "Benchmark was pinned to fewer than two CPUs; two-thread metrics "
            "can be distorted by forced serialization."
        )
    if load_start is not None and load_start[0] > 1.0:
        caveats.append(
            f"Host load average at start was {load_start[0]:.2f}; the host does "
            "not appear idle."
        )
    if (args.baseline_config is None or args.candidate_config is None):
        caveats.append(
            "Build configuration labels were not both supplied; confirm both "
            "libraries were built with equivalent CMake configuration/flags."
        )
    baseline_info = library_info(
        baseline_lib, "baseline", args.baseline_rev, args.baseline_config
    )
    candidate_info = library_info(
        candidate_lib, "candidate", args.candidate_rev, args.candidate_config
    )
    identical_library = (
        baseline_info["library_sha256"] == candidate_info["library_sha256"]
    )
    if identical_library:
        caveats.append(
            "Baseline and candidate libraries have identical SHA-256 digests; "
            "this run measures only run-to-run noise."
        )
    if expected_checksum is None:
        caveats.append(
            "No --expect-checksum was supplied; checksum equality across "
            "sessions was checked but not pinned to a known-good value."
        )
    caveats.extend(
        f"{side} affinity warning: {s['affinity_warning']}"
        for side, sessions in (("A", a_sessions), ("B", b_sessions))
        for s in sessions if "affinity_warning" in s
    )

    print()
    header = (
        f"{'metric (ns/op)':40s} {'A med':>10s} {'A IQR':>10s} "
        f"{'B med':>10s} {'B IQR':>10s} {'B/A':>6s} {'A/B wins':>9s}"
    )
    print(header)
    for row in rows:
        a, b = row["a"], row["b"]
        ratio = f"{row['ratio']:.3f}" if "ratio" in row else "-"
        print(
            f"{row['metric']:40s} {a['median']:10.2f} {a['iqr']:10.2f} "
            f"{b['median']:10.2f} {b['iqr']:10.2f} "
            f"{ratio:>6s} {row['a_wins']:>4d}/{row['b_wins']:<4d}"
        )
    for caveat in caveats:
        print(f"note: {caveat}", file=sys.stderr)

    toolchain = load_toolchain()
    result = {
        "generated_at": dt.datetime.now(dt.timezone.utc).isoformat(),
        "benchmark": "benchmarks/runtime_concurrency/runtime_benchmark.cpp",
        "source_sha256": sha256(SOURCE),
        "method": (
            "paired A/B alternation per session (A,B then B,A), discarded "
            "warmup sessions, identical compiler flags and benchmark source; "
            "median/IQR/MAD/stdev/range over sessions; paired deltas and "
            "ratios; work checksum required identical across all sessions; "
            "raw per-session samples retained; internal metrics in ns/op"
        ),
        "sessions": args.sessions,
        "warmup_sessions": args.warmup,
        "checksum": checksum,
        "expected_checksum": expected_checksum,
        "host": {**host, "load_average_start": load_start,
                 "load_average_end": load_end},
        "affinity": {
            "requested": None if args.no_pin else args.cpus,
            "pinned_cpus": pin_cpus,
            "reason": pin_reason,
        },
        "toolchain": {
            key: toolchain.get(key)
            for key in ("llvmVersion", "msvcToolset", "sdkVersion")
            if toolchain.get(key)
        },
        "compiler": {
            "baseline": baseline_compile,
            "candidate": candidate_compile,
        },
        "caveats": caveats,
        "a": baseline_info,
        "b": candidate_info,
        "results": rows,
        "raw_sessions": raw_sessions,
    }
    out = pathlib.Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(f"\nwrote {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
