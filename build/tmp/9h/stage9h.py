import io
import subprocess
import sys

PATCH = "build/tmp/9h/full.patch"


def split():
    text = io.open(PATCH, encoding="utf-8", newline="").read().replace("\r\n", "\n")
    files, order = {}, []
    for block in text.split("\ndiff --git "):
        if not block.strip():
            continue
        if not block.startswith("diff --git "):
            block = "diff --git " + block
        lines = block.split("\n")
        name = lines[0].split(" b/")[-1]
        hunks = []
        for line in lines[1:]:
            if line.startswith("@@"):
                hunks.append({"old": [], "new": []})
            elif hunks:
                tag, body = line[:1], line[1:]
                if tag == "-":
                    hunks[-1]["old"].append(body)
                elif tag == "+":
                    hunks[-1]["new"].append(body)
                elif tag == " ":
                    hunks[-1]["old"].append(body)
                    hunks[-1]["new"].append(body)
        files[name] = hunks
        order.append(name)
    return files, order


FILES, ORDER = split()
NUMBERED, count = {}, 0
for name in ORDER:
    for index in range(len(FILES[name])):
        count += 1
        NUMBERED[count] = (name, index)

counter = 0


def commit(numbers, message):
    global counter
    cache, names = {}, []
    for number in numbers:
        name, index = NUMBERED[number]
        hunk = FILES[name][index]
        text = cache.get(name)
        if text is None:
            text = subprocess.run(["git", "show", "HEAD:" + name],
                                  capture_output=True, check=True).stdout.decode("utf-8")
            text = text.replace("\r\n", "\n")
        old, new = "\n".join(hunk["old"]), "\n".join(hunk["new"])
        if text.count(old) != 1:
            sys.exit("hunk %d in %s: anchor found %d times" % (number, name, text.count(old)))
        cache[name] = text.replace(old, new)
        if name not in names:
            names.append(name)
    for name in names:
        io.open(name, "w", encoding="utf-8", newline="").write(
            cache[name].replace("\n", "\r\n"))
    subprocess.run(["git", "add"] + names, check=True)
    subprocess.run(["git", "commit", "-q", "-m", message], check=True)
    counter += 1
    print("%2d %s" % (counter, subprocess.run(
        ["git", "log", "--oneline", "-1"], capture_output=True, text=True).stdout.strip()))


def add(files, message):
    global counter
    subprocess.run(["git", "add"] + files, check=True)
    subprocess.run(["git", "commit", "-q", "-m", message], check=True)
    counter += 1
    print("%2d %s" % (counter, subprocess.run(
        ["git", "log", "--oneline", "-1"], capture_output=True, text=True).stdout.strip()))


commit([5], "feat(sema): accept a dynamic array as an aggregate field")
commit([9], "feat(runtime): keep a per-object teardown list on a pool")
commit([10, 11], "feat(runtime): let a pool register a slot's field teardown")
commit([13, 14, 15], "feat(runtime): destroy a slot's fields before it leaves the pool")
commit([12], "feat(runtime): consume the pool records when the live slots are reset")
commit([16, 8], "feat(runtime): expose nrq_cdmm_pool_register_teardown")
commit([2, 3], "feat(lowering): give the field teardown a pool registry to register with")
commit([4], "feat(lowering): register a pooled slot's field teardown at its allocation")
commit([17, 18], "test(tir): prove a pool slot reclaims its fields on release and destroy")
add(["tests/integration/positive/arena_array_field_ast/main.nrqba"],
    "test(integration): build an AST whose nodes own dynamic arrays")
add(["tests/integration/positive/arena_array_field_ast/expect.json"],
    "test(integration): assert three node arrays die with the arena")
commit([7], "docs(memory-model): document the pool registry and array fields")
commit([6], "docs(version): record dynamic array fields and pool teardowns")
commit([1], "chore(release): close phase 9 at 0.651-beta")
print("commits:", counter)
