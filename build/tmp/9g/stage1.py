"""Commit step 1 of phase 9g as a small commit series."""

import io
import subprocess
import sys

PATCH = "build/tmp/9g/step1.patch"


def split():
    text = io.open(PATCH, encoding="utf-8", newline="").read().replace("\r\n", "\n")
    files = {}
    order = []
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
NUMBERED = {}
count = 0
for name in ORDER:
    for index in range(len(FILES[name])):
        count += 1
        NUMBERED[count] = (name, index)

counter = 0


def commit(numbers, message):
    global counter
    cache = {}
    names = []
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
    head = subprocess.run(["git", "log", "--oneline", "-1"], capture_output=True,
                          text=True).stdout.strip()
    print("%d committed: %s" % (counter, head))


def add(files, message):
    global counter
    subprocess.run(["git", "add"] + files, check=True)
    subprocess.run(["git", "commit", "-q", "-m", message], check=True)
    counter += 1
    head = subprocess.run(["git", "log", "--oneline", "-1"], capture_output=True,
                          text=True).stdout.strip()
    print("%d committed: %s" % (counter, head))


commit([2], "feat(tir): record the managed fields an aggregate owns")
commit([1], "feat(tir): carry field releases on a deferred cleanup")
commit([3], "feat(tir): release an aggregate one managed field at a time")
commit([4], "feat(tir): destroy an aggregate binding field by field")
commit([5], "feat(tir): pack a struct literal's managed fields with their releases")
add(["tests/integration/positive/struct_owned_field_release/main.nrqba"],
    "test(integration): hold an extern string in a struct field")
add(["tests/integration/positive/struct_owned_field_release/expect.json"],
    "test(integration): assert the field's storage goes back to C exactly once")
print("step 1 commits:", counter)
