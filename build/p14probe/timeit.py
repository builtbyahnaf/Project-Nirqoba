"""Median wall clock of one or more executables, N runs each, interleaved."""
import statistics
import subprocess
import sys
import time

repeats = int(sys.argv[1])
exes = sys.argv[2:]
samples = {e: [] for e in exes}
for _ in range(repeats):
    for exe in exes:
        start = time.perf_counter()
        subprocess.run([exe], check=True, stdout=subprocess.DEVNULL)
        samples[exe].append((time.perf_counter() - start) * 1000.0)
for exe in exes:
    values = samples[exe]
    print(f"{exe:45s} median {statistics.median(values):7.2f}  "
          f"min {min(values):7.2f}  max {max(values):7.2f}")
