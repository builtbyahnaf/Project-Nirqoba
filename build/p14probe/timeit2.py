"""Median wall clock and peak working set of executables, interleaved."""
import ctypes
import ctypes.wintypes as wt
import statistics
import subprocess
import sys
import time

repeats = int(sys.argv[1])
exes = sys.argv[2:]

PROCESS_MEMORY_COUNTERS = ctypes.Structure


class PMC(ctypes.Structure):
    _fields_ = [
        ("cb", wt.DWORD),
        ("PageFaultCount", wt.DWORD),
        ("PeakWorkingSetSize", ctypes.c_size_t),
        ("WorkingSetSize", ctypes.c_size_t),
        ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
        ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
        ("PagefileUsage", ctypes.c_size_t),
        ("PeakPagefileUsage", ctypes.c_size_t),
    ]


psapi = ctypes.WinDLL("psapi.dll")
kernel32 = ctypes.WinDLL("kernel32.dll")

PROCESS_QUERY_INFORMATION = 0x0400
PROCESS_VM_READ = 0x0010

wall = {e: [] for e in exes}
peak = {e: [] for e in exes}
for _ in range(repeats):
    for exe in exes:
        start = time.perf_counter()
        proc = subprocess.Popen([exe], stdout=subprocess.DEVNULL)
        handle = kernel32.OpenProcess(
            PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, proc.pid)
        counters = PMC()
        counters.cb = ctypes.sizeof(PMC)
        if handle and psapi.GetProcessMemoryInfo(
                handle, ctypes.byref(counters), counters.cb):
            peak[exe].append(counters.PeakWorkingSetSize / (1024.0 * 1024.0))
        if handle:
            kernel32.CloseHandle(handle)
        proc.wait()
        wall[exe].append((time.perf_counter() - start) * 1000.0)

for exe in exes:
    w = wall[exe]
    p = peak[exe]
    p_text = f"  rss {statistics.median(p):6.2f} MiB" if p else ""
    print(f"{exe.split('/')[-1]:24s} median {statistics.median(w):7.2f}  "
          f"min {min(w):7.2f}{p_text}")
