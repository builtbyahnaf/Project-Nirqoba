import glob, re, subprocess
exe = "D:/Actual Project Files/Project Nirqoba/build/msvc-dev/bin/nirqoba.exe"
files = sorted(glob.glob("tests/integration/**/main.nrqba", recursive=True))
seen = {}
for f in files:
    r = subprocess.run([exe, "build", f, "--emit=layout"], capture_output=True, text=True, timeout=120)
    if r.returncode: continue
    name = None
    for line in r.stdout.splitlines():
        m = re.match(r"struct (\S+) \{", line)
        if m: name = m.group(1); continue
        m = re.match(r"  size (\d+) align (\d+) padding (\d+) elements_per_cache_line (\d+) declared (\d+)", line)
        if m and name:
            seen[name] = tuple(int(x) for x in m.groups())
            name = None
size = sum(v[0] for v in seen.values())
declared = sum(v[4] for v in seen.values())
pad = sum(v[2] for v in seen.values())
print("%d distinct struct types, size %d bytes (declaration order %d, saved %d = %.1f%%), tail padding %d"
      % (len(seen), size, declared, declared - size, 100.0*(declared-size)/max(declared,1), pad))
