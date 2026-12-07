"""Interleaved Stage 1 / Stage 2 stress-test comparison for tests 02 and 03.

Each process emits KEY/VALUE lines, with BUILD_MS, TRAVERSE_MS and COLLECT_MS
repeated once per measured round. The per-process statistic is the median of
that process's rounds; the summary is over the process medians.
"""
import json
import os
import statistics
import subprocess

ROOT = r"D:\Actual Project Files\Project Nirqoba"
OUT = os.path.join(ROOT, "build", "ao02", "raw_stress")
ROUNDS = 8
REVISIONS = ["s1", "s2"]
TESTS = ["02", "03"]
COLUMNS = ["BUILD_MS", "TRAVERSE_MS", "COLLECT_MS"]

os.makedirs(OUT, exist_ok=True)
samples = {}


def parse(output):
    lines = [line.strip() for line in output.splitlines() if line.strip()]
    values = {}
    for index in range(0, len(lines) - 1, 2):
        key, value = lines[index], lines[index + 1]
        if key in COLUMNS:
            values.setdefault(key, []).append(float(value))
    return values


for round_index in range(1, ROUNDS + 1):
    for test in TESTS:
        for revision in REVISIONS:
            exe = os.path.join(ROOT, "build", "ao02", "stress%s_%s.exe" % (test, revision))
            result = subprocess.run([exe], capture_output=True, text=True)
            with open(os.path.join(OUT, "%s_%s_run%d.txt" % (test, revision, round_index)),
                      "w", encoding="utf-8") as handle:
                handle.write(result.stdout)
            if result.returncode != 0:
                raise SystemExit("run failed: %s %s rc=%d" % (test, revision, result.returncode))
            parsed = parse(result.stdout)
            for column in COLUMNS:
                if column not in parsed:
                    continue
                samples.setdefault((test, revision, column), []).append(
                    statistics.median(parsed[column]))
    print("round", round_index, "done")

summary = {}
for (test, revision, column), values in samples.items():
    ordered = sorted(values)
    summary["%s %s %s" % (test, revision, column)] = {
        "samples": values,
        "min": ordered[0],
        "median": statistics.median(values),
        "max": ordered[-1],
    }

with open(os.path.join(ROOT, "build", "ao02", "stress_ab.json"), "w", encoding="utf-8") as handle:
    json.dump(summary, handle, indent=2)

for test in TESTS:
    print("test", test)
    for column in COLUMNS:
        row = []
        for revision in REVISIONS:
            entry = summary.get("%s %s %s" % (test, revision, column))
            if entry:
                row.append("%s min %.1f med %.1f max %.1f" %
                           (revision, entry["min"], entry["median"], entry["max"]))
        if row:
            print("  %-12s %s" % (column, " | ".join(row)))
