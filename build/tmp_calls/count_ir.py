import glob, subprocess, sys, os
files = sorted(glob.glob("tests/integration/**/main.nrqba", recursive=True))
allocas = instrs = funcs = 0
failed = []
for f in files:
    try:
        out = subprocess.run(["D:/Actual Project Files/Project Nirqoba/build/msvc-dev/bin/nirqoba.exe", "build", f, "--emit=llvm", "-O0"],
                             capture_output=True, text=True, timeout=120)
    except Exception as e:
        failed.append((f, str(e))); continue
    text = out.stdout
    if out.returncode != 0 or not text.strip():
        failed.append((f, "rc=%d" % out.returncode)); continue
    body = False
    for line in text.splitlines():
        if line.startswith("define "):
            body = True; funcs += 1; continue
        if line.startswith("}"):
            body = False; continue
        if body and line.startswith("  "):
            instrs += 1
            if "alloca" in line: allocas += 1
print("%d programs, %d functions, %d instructions, %d allocas (%d failed)" % (len(files), funcs, instrs, allocas, len(failed)))
for f, why in failed[:5]: print("  skipped", f, why)
