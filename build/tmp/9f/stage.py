"""Split the phase 9f diff into per-hunk patches and commit them in order."""

import io
import subprocess
import sys

PATCH = "build/tmp/9f/full.patch"


def read(path):
    return io.open(path, encoding="utf-8", newline="").read()


def split():
    text = read(PATCH).replace("\r\n", "\n")
    files = {}
    order = []
    current = None
    for block in text.split("\ndiff --git "):
        if not block.strip():
            continue
        if not block.startswith("diff --git "):
            block = "diff --git " + block
        lines = block.split("\n")
        name = lines[0].split(" b/")[-1]
        header = []
        hunks = []
        for line in lines[1:]:
            if line.startswith("@@"):
                hunks.append([line])
            elif hunks:
                hunks[-1].append(line)
            else:
                header.append(line)
        files[name] = (header, hunks)
        order.append(name)
    return files, order


FILES, ORDER = split()
NUMBERED = {}
count = 0
for name in ORDER:
    header, hunks = FILES[name]
    for index, hunk in enumerate(hunks):
        count += 1
        NUMBERED[count] = (name, index)
print("hunks:", count)


def commit(numbers, message):
    per_file = {}
    for number in numbers:
        name, index = NUMBERED[number]
        per_file.setdefault(name, []).append(index)
    chunks = []
    for name in ORDER:
        if name not in per_file:
            continue
        header, hunks = FILES[name]
        chunks.append("\n".join(["diff --git " + name] + header))
        for index in sorted(per_file[name]):
            chunks.append("\n".join(hunks[index]))
    patch = "\n".join(chunks)
    if not patch.endswith("\n"):
        patch += "\n"
    path = "build/tmp/9f/patch/step.patch"
    io.open(path, "w", encoding="utf-8", newline="").write(patch)
    done = subprocess.run(["git", "apply", "--cached", "--recount", path],
                          capture_output=True, text=True)
    if done.returncode != 0:
        print(patch)
        sys.exit("apply failed: " + done.stderr)
    subprocess.run(["git", "commit", "-q", "-m", message], check=True)
    head = subprocess.run(["git", "log", "--oneline", "-1"], capture_output=True,
                          text=True).stdout.strip()
    print("committed:", head)


commit([2, 4, 5],
       "feat(common): let an arena payload point at another arena payload")
commit([27], "refactor(tir): ask the shared rule whether a payload fits an arena")
commit([6, 7], "feat(parser): accept a pointer to a struct as a return type")
commit([22], "feat(sema): resolve a plain pointer's pointee for member access")
commit([23, 24, 25], "feat(sema): let a null pointer literal fill an owned field")
commit([3], "feat(sema): test an aggregate for shared and borrowed fields")
commit([21], "feat(sema): refuse a bulk payload holding a qualified field")
commit([26], "feat(sema): accept an explicit allocation of a bulk-eligible payload")
commit([28, 29, 30, 31, 32, 33, 34],
       "feat(tir): keep a child attached inside returned storage in the chunk")
commit([15, 16, 17, 18],
       "feat(lowering): record the sites an activation fills from its caller")
commit([8, 9, 14, 19, 20],
       "refactor(lowering): thread the caller-owned arena through the translator")
commit([10], "feat(lowering): skip the null arm when every caller passes a handle")
commit([11], "feat(lowering): drop the release no null handle can reach")
commit([12], "feat(lowering): fill an activation site from the caller's arena")
commit([13], "feat(lowering): pass the activation's handle to promoted callees")
commit([42], "test(tir): cover recursive and destructor-bearing arena payloads")
commit([43], "test(mlir): keep the drop fixture on the general allocator")
commit([37], "test(integration): expect no null arm in the loop-scoped fixture")
commit([38], "test(integration): expect no null arm in the promotion fixture")
commit([39], "test(integration): explain why the promotion fixture has no null arm")
commit([40], "test(memory_model): keep the arena payload rejection on a destructor")
commit([41], "test(memory_model): keep the manual payload rejection on a destructor")
print("phase 9f commits done")
