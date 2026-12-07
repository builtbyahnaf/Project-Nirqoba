import re, subprocess, statistics, sys

exes = {"before": r"D:\Actual Project Files\Project Nirqoba\build\tmp-ab\phase7_before.exe", "after": r"D:\Actual Project Files\Project Nirqoba\build\tmp-ab\phase7_after.exe"}
keys = ["h0-chain-16B-median", "h0-planned-16B-median", "h8-record-512B-median",
        "h16-array-4x16B-median", "h16-soa-ptr-column-median", "h16-large-200K-median"]
data = {k: {e: [] for e in exes} for k in keys}
barrier = {e: [] for e in exes}

for i in range(int(sys.argv[1])):
    for e, exe in exes.items():
        out = subprocess.run([exe, "100000", "3"], capture_output=True, text=True).stdout
        for line in out.splitlines():
            parts = line.split()
            if not parts: continue
            if parts[0] in data and len(parts) > 7:
                data[parts[0]][e].append((float(parts[2]), float(parts[3]), float(parts[5])))
            m = re.search(r"barrier-old-to-young median\s+([\d.]+)", line)
            if m: barrier[e].append(float(m.group(1)))

def med(xs, i): return statistics.median(v[i] for v in xs)
print(f"{'shape':26s} {'alloc b/a':>18s} {'cycle b/a':>18s} {'sweep b/a':>18s}")
for k in keys:
    b, a = data[k]["before"], data[k]["after"]
    if not b or not a: continue
    print(f"{k:26s} {med(b,0):8.1f}/{med(a,0):8.1f} {med(b,1):8.1f}/{med(a,1):8.1f} {med(b,2):7.1f}/{med(a,2):7.1f}")
print("barrier ns/store", round(statistics.median(barrier['before']),2), "->", round(statistics.median(barrier['after']),2))
