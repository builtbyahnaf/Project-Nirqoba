"""Creates the micro-phase 10b commit series."""
import difflib
import io
import subprocess
import sys

PATCH = "build/tmp/10b/full.patch"
FOOTER = (
    "\n\nGenerated with Codebuff \U0001F916\n"
    "Co-Authored-By: Codebuff <noreply@codebuff.com>\n"
)


def run(*args):
    result = subprocess.run(args)
    if result.returncode != 0:
        sys.exit("failed: %s" % " ".join(args))


def read(path):
    return io.open(path, newline="").read()


def write(path, text):
    with io.open(path, "w", newline="") as handle:
        handle.write(text)


def committed(path):
    return subprocess.run(
        ["git", "show", "HEAD:" + path], stdout=subprocess.PIPE
    ).stdout.decode("utf-8")


def insertion(path):
    """Returns (lines before, inserted lines, lines after) for the one edit."""
    final_lines = read(path).splitlines(keepends=True)
    base_lines = committed(path).splitlines(keepends=True)
    matcher = difflib.SequenceMatcher(None, base_lines, final_lines, autojunk=False)
    changed = [op for op in matcher.get_opcodes() if op[0] != "equal"]
    if len(changed) != 1:
        sys.exit("expected one edit in %s, found %d" % (path, len(changed)))
    _, i1, i2, j1, j2 = changed[0]
    return base_lines[:i1], final_lines[j1:j2], base_lines[i1:]


def part(lines, start_marker, end_marker=None):
    begin = 0
    if start_marker is not None:
        begin = next(index for index, line in enumerate(lines)
                     if line.startswith(start_marker))
    stop = len(lines)
    if end_marker is not None:
        stop = next(index for index, line in enumerate(lines)
                    if line.startswith(end_marker))
    return lines[begin:stop]


def commit(message, *hunks):
    if hunks:
        run("python", "build/tmp/10a/stage.py", PATCH, *hunks)
    run("git", "commit", "-m", message + FOOTER)


RUNTIME = "runtime/src/allocator_windows.cpp"
CDMM_H = "runtime/include/nirqoba/runtime/cdmm.h"
UNIT = "tests/unit/cdmm_pool_test.cpp"
FIXTURE = "tests/integration/positive/pool_managed_payload"
CDMM_DOC = "docs/memory-model/cdmm.md"
VERSION = "docs/VERSION_LOG.md"

# --- runtime: the helper, its two callers, then the registry clear ---
commit("refactor(runtime): give a pool one place to advance a generation",
       "%s:3" % RUNTIME)
commit("refactor(runtime): advance the generation through that helper on allocate",
       "%s:4" % RUNTIME)
commit("feat(runtime): advance a live slot's generation when the pool resets",
       "%s:1" % RUNTIME)
commit("fix(runtime): clear the pool's teardown registry once per reset",
       "%s:2" % RUNTIME)

# --- unit tests: one commit per test ---
unit_text = read(UNIT)
head, rest = unit_text.split("\n// A generational reset ends the generation", 1)
marker_two = "// The registry belongs to the generation that made it"
marker_three = "// A second reset advances the generation again"
first = "\n// A generational reset ends the generation" + rest.split(marker_two, 1)[0]
second = marker_two + rest.split(marker_two, 1)[1].split(marker_three, 1)[0]
third = marker_three + rest.split(marker_three, 1)[1]

write(UNIT, head + first.rstrip("\n") + "\n")
run("git", "add", UNIT)
run("git", "commit", "-m",
    "test(tir): a reset runs the field teardowns of every live slot" + FOOTER)

write(UNIT, head + first + second.rstrip("\n") + "\n")
run("git", "add", UNIT)
run("git", "commit", "-m",
    "test(tir): a reset leaves no teardown for the next generation" + FOOTER)

write(UNIT, head + first + second + third.rstrip("\n") + "\n")
run("git", "add", UNIT)
run("git", "commit", "-m",
    "test(tir): each reset advances the generation exactly once" + FOOTER)
assert read(UNIT) == unit_text, "unit test file did not come out unchanged"

# --- integration fixture ---
run("git", "add", FIXTURE + "/main.nrqba")
run("git", "commit", "-m",
    "test(integration): build four identical payloads the classifier pools" + FOOTER)
run("git", "add", FIXTURE + "/expect.json")
run("git", "commit", "-m",
    "test(integration): assert four pooled slots and their teardown records" + FOOTER)

# --- runtime documentation ---
commit("docs(runtime): state what a pool reset destroys and advances",
       "%s:1" % CDMM_H)

# --- memory model documentation, a paragraph at a time ---
doc_text = read(CDMM_DOC)
before, block, after = insertion(CDMM_DOC)
intro = part(block, None, "1. The live bitmap")
steps = part(block, "1. The live bitmap", "The generation bump is what makes")
closing = part(block, "The generation bump is what makes")

for message, pieces in (
    ("docs(memory-model): open the reset section with what it ends", [intro]),
    ("docs(memory-model): list the order a reset walks a slot in", [intro, steps]),
    ("docs(memory-model): explain why the generation moves on reset",
     [intro, steps, closing]),
):
    write(CDMM_DOC, "".join(before + [line for piece in pieces for line in piece] + after))
    run("git", "add", CDMM_DOC)
    run("git", "commit", "-m", message + FOOTER)
assert read(CDMM_DOC) == doc_text, "cdmm.md did not come out unchanged"

# --- version log: the semantics, then the proof ---
log_text = read(VERSION)
before, block, after = insertion(VERSION)
semantics = part(block, None, "- `positive/pool_managed_payload` is the end-to-end")
proof = part(block, "- `positive/pool_managed_payload` is the end-to-end")

for message, pieces in (
    ("docs(version): record the pool reset semantics and their tests", [semantics]),
    ("docs(version): record the pool proof and the loop-scoped gap",
     [semantics, proof]),
):
    write(VERSION, "".join(before + [line for piece in pieces for line in piece] + after))
    run("git", "add", VERSION)
    run("git", "commit", "-m", message + FOOTER)
assert read(VERSION) == log_text, "VERSION_LOG.md did not come out unchanged"
