"""Interleaved runtime A/B: identical 0.371-compiled benchmark objects, two runtime libs."""
import json
import os
import statistics
import subprocess

ROOT = r"D:\Actual Project Files\Project Nirqoba"
OUT = os.path.join(ROOT, "build", "regression", "raw")
ROUNDS = 8
TESTS = ["01", "02", "03"]
VARIANTS = ["rt371", "rt301"]
COLUMNS = {"01": ["ALLOC_MS", "TRAVERSE_MS", "COLLECT_MS"],
           "02": ["BUILD_MS", "TRAVERSE_MS", "COLLECT_MS"],
           "03": ["BUILD_MS", "COLLECT_MS"]}

os.makedirs(OUT, exist_ok=True)
samples = {}


def parse(output):
    lines = [line.strip() for line in output.splitlines() if line.strip()]
    values = {}
    for index in range(0, len(lines) - 1, 2):
        key, value = lines[index], lines[index + 1]
        if key in ("ALLOC_MS", "TRAVERSE_MS", "COLLECT_MS", "BUILD_MS"):
            try:
                values.setdefault(key, []).append(float(value))
            except ValueError:
                pass
    return values


for round_index in range(1, ROUNDS + 1):
    for test in TESTS:
        for variant in VARIANTS:
            exe = os.path.join(ROOT, "build", "regression", "%s_%s.exe" % (test, variant))
            result = subprocess.run([exe], capture_output=True, text=True)
            with open(os.path.join(OUT, "%s_%s_run%d.txt" % (test, variant, round_index)),
                      "w", encoding="utf-8") as handle:
                handle.write(result.stdout)
            if result.returncode != 0:
                raise SystemExit("run failed: %s rc=%d" % (exe, result.returncode))
            parsed = parse(result.stdout)
            for column in COLUMNS[test]:
                if column not in parsed:
                    continue
                samples.setdefault((test, variant, column), []).extend(parsed[column])
    print("round", round_index, "done", flush=True)

summary = {}
for (test, variant, column), values in samples.items():
    ordered = sorted(values)
    summary["%s %s %s" % (test, variant, column)] = {
        "samples": values,
        "n": len(values),
        "min": ordered[0],
        "median": statistics.median(values),
        "max": ordered[-1],
    }

with open(os.path.join(ROOT, "build", "regression", "ab_summary.json"), "w",
          encoding="utf-8") as handle:
    json.dump(summary, handle, indent=2)

for test in TESTS:
    print("test", test)
    for column in COLUMNS[test]:
        row = []
        for variant in VARIANTS:
            entry = summary.get("%s %s %s" % (test, variant, column))
            if entry:
                row.append("%s med %.1f [%.0f-%.0f] n=%d" %
                           (variant, entry["median"], entry["min"], entry["max"], entry["n"]))
        if row:
            print("  %-12s %s" % (column, " | ".join(row)))
