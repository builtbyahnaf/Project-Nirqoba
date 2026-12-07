import os
import statistics
import subprocess
import sys
import time

import psutil

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILE = os.path.join(ROOT, "tests", "integration", "positive", "allocator_strategies", "main.nrqba")

def measure(binary, runs=20):
    times = []
    peaks = []
    env = dict(os.environ)
    for _ in range(3):
        subprocess.run([binary, "check", FILE], stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, cwd=ROOT, env=env, check=True)
    for _ in range(runs):
        started = time.perf_counter()
        proc = subprocess.Popen([binary, "check", FILE], stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL, cwd=ROOT, env=env)
        handle = psutil.Process(proc.pid)
        peak = 0
        while proc.poll() is None:
            try:
                peak = max(peak, handle.memory_info().rss)
            except psutil.NoSuchProcess:
                break
            time.sleep(0.001)
        proc.wait()
        if proc.returncode != 0:
            raise RuntimeError(f"{binary} failed with {proc.returncode}")
        times.append((time.perf_counter() - started) * 1000.0)
        peaks.append(peak / (1024 * 1024))
    return {
        "median_ms": statistics.median(times),
        "mean_ms": statistics.mean(times),
        "p95_ms": sorted(times)[int(len(times) * 0.95) - 1],
        "peak_mib": statistics.median(peaks),
    }

for label, path in [
    ("baseline_0.453", os.path.join(ROOT, ".baseline-0453", "build", "msvc-dev", "bin", "nirqoba.exe")),
    ("current_audit", os.path.join(ROOT, "build", "msvc-dev", "bin", "nirqoba.exe")),
]:
    result = measure(path)
    print(label, " ".join(f"{k}={v:.3f}" for k, v in result.items()))
