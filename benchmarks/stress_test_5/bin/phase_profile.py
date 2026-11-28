"""Scratch: attribute wall-clock time to each phase for nirqoba and c."""

import io
import statistics
import subprocess
import time
from pathlib import Path

BENCH = Path(__file__).resolve().parents[1]
ROOT = BENCH.parents[1]
NRQ = ROOT / "build" / "msvc-dev" / "bin" / "nirqoba.exe"
BIN = BENCH / "bin"

nrq_src = io.open(BENCH / "nirqoba_impl.nrqba", newline="", encoding="utf-8").read().replace("\r\n", "\n")
head = nrq_src[: nrq_src.index("int function main()")]

c_src = io.open(BENCH / "c_impl.c", newline="", encoding="utf-8").read().replace("\r\n", "\n")
c_main = c_src[c_src.index("int main(void)") :]
c_head = c_src[: c_src.index("int main(void)")]

phases = ["stack_phase", "pool_phase", "arena_phase", "gc_phase"]


def timed(cmd, runs=5):
    values = []
    for _ in range(runs):
        start = time.perf_counter()
        subprocess.run(cmd, capture_output=True, check=True)
        values.append((time.perf_counter() - start) * 1000.0)
    return statistics.median(values)


print("phase, nirqoba_ms, c_ms")
for phase in phases:
    nrq_file = BIN / f"only_{phase}.nrqba"
    io.open(nrq_file, "w", newline="", encoding="utf-8").write(
        head + "int function main() {\n    print(%s());\n    return 0;\n}\n" % phase
    )
    nrq_exe = BIN / f"only_{phase}.exe"
    subprocess.run([str(NRQ), "build", str(nrq_file), "-o", str(nrq_exe), "-O3"], check=True, capture_output=True)

    c_phase = phase.replace("_phase", "_phase()")
    c_file = BIN / f"only_{phase}.c"
    io.open(c_file, "w", newline="", encoding="utf-8").write(
        c_head + "int main(void) {\n    printf(\"%%lld\\n\", %s);\n    return 0;\n}\n" % c_phase
    )
    c_exe = BIN / f"only_{phase}_c.exe"
    subprocess.run(["gcc", "-O3", "-o", str(c_exe), str(c_file)], check=True, capture_output=True)

    print("%s, %.1f, %.1f" % (phase, timed([str(nrq_exe)]), timed([str(c_exe)])))
