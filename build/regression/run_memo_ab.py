import os, statistics, subprocess
ROOT = r"D:\Actual Project Files\Project Nirqoba"
variants = ["rt371", "rtmemo", "rt301"]
tests = {"01": ["ALLOC_MS"], "02": ["BUILD_MS"], "03": ["BUILD_MS"]}
samples = {}
for r in range(6):
    for test, cols in tests.items():
        for v in variants:
            exe = os.path.join(ROOT, "build", "regression", f"{test}_{v}.exe")
            out = subprocess.run([exe], capture_output=True, text=True).stdout.split("\n")
            for i in range(0, len(out) - 1):
                k, val = out[i].strip(), out[i + 1].strip()
                if k in ("ALLOC_MS", "BUILD_MS"):
                    try:
                        samples.setdefault((test, v), []).append(float(val))
                    except ValueError:
                        pass
for test in tests:
    print("test", test)
    for v in variants:
        vals = sorted(samples[(test, v)])
        print(f"  {v:8s} median {statistics.median(vals):7.1f}  min {vals[0]:5.0f} max {vals[-1]:5.0f} n={len(vals)}")
