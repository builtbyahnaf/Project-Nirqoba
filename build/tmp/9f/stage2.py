"""Commit the rest of the phase 9f diff by applying hunks to each file's text."""

import io
import subprocess
import sys

PATCH = "build/tmp/9f/full.patch"


def split():
    text = io.open(PATCH, encoding="utf-8", newline="").read()
    text = text.replace("\r\n", "\n")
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
                tag = line[:1]
                body = line[1:]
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


def head_text(name):
    return subprocess.run(["git", "show", "HEAD:" + name], capture_output=True,
                          check=True).stdout.decode("utf-8")


def apply(number, cache):
    name, index = NUMBERED[number]
    hunk = FILES[name][index]
    text = cache.get(name)
    if text is None:
        text = head_text(name).replace("\r\n", "\n")
    old = "\n".join(hunk["old"])
    new = "\n".join(hunk["new"])
    if text.count(old) != 1:
        sys.exit("hunk %d in %s: anchor found %d times" % (number, name, text.count(old)))
    cache[name] = text.replace(old, new)
    return name


def commit(numbers, message):
    global counter
    cache = {}
    names = []
    for number in numbers:
        name = apply(number, cache)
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
    print("%2d committed: %s" % (counter, head))


def add(files, message):
    global counter
    subprocess.run(["git", "add"] + files, check=True)
    subprocess.run(["git", "commit", "-q", "-m", message], check=True)
    counter += 1
    head = subprocess.run(["git", "log", "--oneline", "-1"], capture_output=True,
                          text=True).stdout.strip()
    print("%2d committed: %s" % (counter, head))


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
commit([35], "docs(version): record arena-eligible recursive payloads")
commit([36], "docs(memory-model): state what may live in an arena")

add(["tests/integration/positive/arena_linked_list/main.nrqba"],
    "test(integration): build a five-node list in one arena")
add(["tests/integration/positive/arena_linked_list/expect.json"],
    "test(integration): assert one arena serves the whole recursive chain")
add(["tests/integration/cli/inspect_cdmm_linked_list/main.nrqba"],
    "test(cli): inspect a linked list built in one arena")
add(["tests/integration/cli/inspect_cdmm_linked_list/expect.json"],
    "test(cli): assert the report calls a node arena storage")
add(["tests/integration/cli/inspect_cdmm_owned_string_payload/main.nrqba"],
    "test(cli): inspect a payload holding owned text")
add(["tests/integration/cli/inspect_cdmm_owned_string_payload/expect.json"],
    "test(cli): assert owned text keeps a payload with the collector")
commit([1], "chore(release): bump the version label to 0.640-beta")

print("total new commits:", counter)
