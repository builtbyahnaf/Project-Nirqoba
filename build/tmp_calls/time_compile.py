import glob, subprocess, time
exe = "D:/Actual Project Files/Project Nirqoba/build/msvc-dev/bin/nirqoba.exe"
files = sorted(glob.glob("tests/integration/positive/**/main.nrqba", recursive=True)) + \
        sorted(glob.glob("tests/integration/mlir/**/main.nrqba", recursive=True))
best = None
for _ in range(3):
    start = time.perf_counter()
    for f in files:
        subprocess.run([exe, "build", f, "--emit=obj", "-O2", "-o",
                        "build/tmp_calls/timing.obj"], capture_output=True, timeout=120)
    elapsed = time.perf_counter() - start
    best = elapsed if best is None else min(best, elapsed)
print("%d programs in %.2fs (best of 3), %.1f ms/program" % (len(files), best, best * 1000 / len(files)))
