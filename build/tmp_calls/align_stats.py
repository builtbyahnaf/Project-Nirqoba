import glob, re, subprocess
exe = "D:/Actual Project Files/Project Nirqoba/build/msvc-dev/bin/nirqoba.exe"
files = sorted(glob.glob("tests/integration/**/main.nrqba", recursive=True))
counts = {}
total = 0
for f in files:
    r = subprocess.run([exe, "build", f, "--emit=llvm", "-O0"], capture_output=True, text=True, timeout=120)
    if r.returncode: continue
    for line in r.stdout.splitlines():
        s = line.strip()
        if not (s.startswith("store ") or re.match(r"^%?[\w.]* ?= ?load ", s) or s.startswith("load ")):
            continue
        m = re.search(r"align (\d+)$", s)
        key = int(m.group(1)) if m else 0
        counts[key] = counts.get(key, 0) + 1
        total += 1
print("accesses:", total, "by alignment:", dict(sorted(counts.items())))
