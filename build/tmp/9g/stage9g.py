import io
import subprocess
import sys

PATCH = "build/tmp/9g/full.patch"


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


commit([19], "feat(runtime): register a teardown on an object the arena already owns")
commit([18, 20, 17], "feat(runtime): release a managed field from a registry record")
commit([2], "feat(tir): allow owned text and containers in an arena payload")
commit([13, 14], "feat(tir): record a struct literal's managed fields by pack position")
commit([3, 4, 5, 10], "refactor(lowering): carry the payload teardown table into the translator")
commit([11, 12], "feat(lowering): collect the managed fields a payload owns")
commit([6, 7, 8, 9], "feat(lowering): register a teardown per managed field at an arena allocation")
commit([23, 24], "test(tir): cover hybrid payloads and keep views and arrays out")
commit([21, 22], "test(cli): refuse a payload that holds a shared token")
add(["tests/integration/positive/arena_hybrid_payload_ast/main.nrqba"],
    "test(integration): build a three-node AST in one arena")
add(["tests/integration/positive/arena_hybrid_payload_ast/expect.json"],
    "test(integration): assert one teardown is registered for the node's text")
add(["tests/integration/positive/arena_hybrid_payload_text/main.nrqba"],
    "test(integration): hold language text in an arena node")
add(["tests/integration/positive/arena_hybrid_payload_text/a.txt"],
    "test(integration): give the text fixture a file to read")
add(["tests/integration/positive/arena_hybrid_payload_text/expect.json"],
    "test(integration): assert three buffers die with the arena")
commit([16], "docs(memory-model): document arena field teardowns")
commit([15], "docs(version): record hybrid arena payloads")
commit([1], "chore(release): bump the version label to 0.647-beta")
print("commits:", counter)
