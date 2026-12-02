import argparse
import ctypes
import ctypes.wintypes
import json
import os
import statistics
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path


EXPECTED_CHECKSUM = 79999800000  # sum(0..399999)

VCVARS_CANDIDATES = [
    r"C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
    r"C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
    r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
]

JDK_DIR = Path(r"C:\Users\USER\.gradle\jdks\eclipse_adoptium-25-amd64-windows.2")
RUSTC = Path(r"C:\Users\USER\.cargo\bin\rustc.exe")
NODE_EXE = Path(r"C:\Users\USER\AppData\Local\Author Software\nvm\.nodejs\node.exe")


class PROCESS_MEMORY_COUNTERS(ctypes.Structure):
    _fields_ = [
        ("cb", ctypes.wintypes.DWORD),
        ("PageFaultCount", ctypes.wintypes.DWORD),
        ("PeakWorkingSetSize", ctypes.c_size_t),
        ("WorkingSetSize", ctypes.c_size_t),
        ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
        ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
        ("PagefileUsage", ctypes.c_size_t),
        ("PeakPagefileUsage", ctypes.c_size_t),
    ]


psapi = ctypes.WinDLL("psapi")


def find_vcvars() -> str | None:
    for c in VCVARS_CANDIDATES:
        if os.path.exists(c):
            return c
    return None


def run_process_with_rss(cmd: list[str], cwd: Path | None = None) -> tuple[int, float, float, str, str]:
    t0 = time.perf_counter()
    proc = subprocess.Popen(
        cmd,
        cwd=str(cwd) if cwd else None,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    stdout, stderr = proc.communicate()
    wall_ms = (time.perf_counter() - t0) * 1000.0
    pmc = PROCESS_MEMORY_COUNTERS()
    pmc.cb = ctypes.sizeof(pmc)
    peak_mib = 0.0
    if psapi.GetProcessMemoryInfo(int(proc._handle), ctypes.byref(pmc), pmc.cb):
        peak_mib = pmc.PeakWorkingSetSize / (1024.0 * 1024.0)
    return (
        proc.returncode,
        wall_ms,
        peak_mib,
        stdout.decode("utf-8", "replace"),
        stderr.decode("utf-8", "replace"),
    )


def parse_metrics(stdout: str) -> dict[str, float]:
    metrics: dict[str, float] = {}
    for line in stdout.splitlines():
        parts = line.strip().split()
        if len(parts) == 2:
            key, val = parts
            try:
                metrics[key] = float(val)
            except ValueError:
                pass
    return metrics


def compile_all(root: Path, repo_root: Path) -> dict[str, list[str]]:
    bin_dir = root / "bin"
    bin_dir.mkdir(parents=True, exist_ok=True)
    java_dir = bin_dir / "java_classes"
    java_dir.mkdir(parents=True, exist_ok=True)

    commands: dict[str, list[str]] = {}

    vcvars = find_vcvars()
    if vcvars:
        c_exe = bin_dir / "cycle_400k_c.exe"
        cpp_exe = bin_dir / "cycle_400k_cpp.exe"
        c_src = root / "c" / "cycle_400k.c"
        cpp_src = root / "cpp" / "cycle_400k.cpp"
        cmd_c = f'call "{vcvars}" >nul && cl /nologo /O2 /Fe:"{c_exe}" "{c_src}"'
        cmd_cpp = f'call "{vcvars}" >nul && cl /nologo /O2 /EHsc /std:c++20 /Fe:"{cpp_exe}" "{cpp_src}"'
        subprocess.run(cmd_c, shell=True, check=True)
        subprocess.run(cmd_cpp, shell=True, check=True)
        commands["c"] = [str(c_exe)]
        commands["cpp"] = [str(cpp_exe)]
    else:
        print("WARNING: vcvars64.bat not found, skipping C/C++", file=sys.stderr)

    if RUSTC.exists():
        rs_exe = bin_dir / "cycle_400k_rust.exe"
        subprocess.run(
            [str(RUSTC), "-C", "opt-level=3", "-o", str(rs_exe), str(root / "rust" / "cycle_400k.rs")],
            check=True,
        )
        commands["rust"] = [str(rs_exe)]
    else:
        print("WARNING: rustc not found, skipping Rust", file=sys.stderr)

    javac = JDK_DIR / "bin" / "javac.exe"
    java_bin = JDK_DIR / "bin" / "java.exe"
    if javac.exists() and java_bin.exists():
        subprocess.run(
            [str(javac), "-d", str(java_dir), str(root / "java" / "BenchmarkCycle400k.java")],
            check=True,
        )
        commands["java"] = [str(java_bin), "-XX:+UseSerialGC", "-cp", str(java_dir), "BenchmarkCycle400k"]
    else:
        print("WARNING: JDK 25 not found, skipping Java", file=sys.stderr)

    commands["python"] = [sys.executable, str(root / "python" / "cycle_400k.py")]

    node = str(NODE_EXE) if NODE_EXE.exists() else "node"
    commands["js"] = [node, "--expose-gc", str(root / "js" / "cycle_400k.js")]

    nirqoba = repo_root / "build" / "msvc-dev" / "bin" / "nirqoba.exe"
    nrq_exe = bin_dir / "cycle_400k_nirqoba.exe"
    subprocess.run(
        [str(nirqoba), "build", str(root / "nirqoba" / "cycle_400k.nrqba"), "-o", str(nrq_exe), "-O2"],
        check=True,
    )
    commands["nirqoba"] = [str(nrq_exe)]
    return commands


def summarize(values: list[float]) -> dict[str, float]:
    return {
        "median": round(statistics.median(values), 3),
        "mean": round(statistics.mean(values), 3),
        "stdev": round(statistics.stdev(values), 3) if len(values) > 1 else 0.0,
        "min": round(min(values), 3),
        "max": round(max(values), 3),
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--repeats", type=int, default=15)
    args = parser.parse_args()

    root = Path(__file__).resolve().parent
    repo_root = root.parent.parent
    raw_dir = root / "results" / "raw"
    raw_dir.mkdir(parents=True, exist_ok=True)

    commands = compile_all(root, repo_root)
    order = [k for k in ["c", "cpp", "rust", "java", "python", "js", "nirqoba"] if k in commands]

    samples: dict[str, list[dict[str, float]]] = {k: [] for k in order}
    for r in range(1, args.repeats + 1):
        for lang in order:
            rc, wall_ms, peak_mib, out, err = run_process_with_rss(commands[lang], cwd=root)
            (raw_dir / f"{lang}_r{r:02d}.txt").write_text(out + ("\n[STDERR]\n" + err if err else ""), encoding="utf-8")
            if rc != 0:
                print(f"FAIL {lang} repeat {r}: rc={rc}\n{err}", file=sys.stderr)
                return 1
            m = parse_metrics(out)
            if int(m.get("CHECKSUM", -1)) != EXPECTED_CHECKSUM:
                print(f"CHECKSUM MISMATCH {lang} repeat {r}: got {m.get('CHECKSUM')}", file=sys.stderr)
                return 1
            m["WALL_MS"] = wall_ms
            m["PEAK_RSS_MIB"] = peak_mib
            samples[lang].append(m)
        print(f"Completed repeat {r}/{args.repeats}", flush=True)

    summary = {}
    for lang in order:
        summary[lang] = {
            "alloc_ms": summarize([s["ALLOC_MS"] for s in samples[lang]]),
            "traverse_ms": summarize([s["TRAVERSE_MS"] for s in samples[lang]]),
            "collect_ms": summarize([s["COLLECT_MS"] for s in samples[lang]]),
            "total_ms": summarize([s["TOTAL_MS"] for s in samples[lang]]),
            "wall_ms": summarize([s["WALL_MS"] for s in samples[lang]]),
            "peak_rss_mib": summarize([s["PEAK_RSS_MIB"] for s in samples[lang]]),
        }

    artifact = {
        "suite": "stress_test_6",
        "workload": "400,000 16-byte CycleNode allocation + traversal + collection",
        "timestamp": datetime.now(timezone.utc).isoformat(),
        "repeats": args.repeats,
        "valid": True,
        "summary": summary,
    }
    (root / "benchmark_results.json").write_text(json.dumps(artifact, indent=2), encoding="utf-8")

    print("\n=== STRESS TEST 6 SUMMARY (medians, 15 runs) ===")
    print(f"{'Language':<10} {'Alloc(ms)':>10} {'Trav(ms)':>10} {'Coll(ms)':>10} {'Total(ms)':>10} {'Wall(ms)':>10} {'RSS(MiB)':>10}")
    for lang in order:
        s = summary[lang]
        print(
            f"{lang:<10} "
            f"{s['alloc_ms']['median']:>10.3f} "
            f"{s['traverse_ms']['median']:>10.3f} "
            f"{s['collect_ms']['median']:>10.3f} "
            f"{s['total_ms']['median']:>10.3f} "
            f"{s['wall_ms']['median']:>10.3f} "
            f"{s['peak_rss_mib']['median']:>10.2f}"
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
