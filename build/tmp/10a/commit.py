"""Creates the micro-phase 10a commit series from the captured diff."""
import subprocess
import sys

PATCH = "build/tmp/10a/full.patch"
FOOTER = (
    "\n\nGenerated with Codebuff \U0001F916\n"
    "Co-Authored-By: Codebuff <noreply@codebuff.com>\n"
)


def run(*args):
    result = subprocess.run(args)
    if result.returncode != 0:
        sys.exit("failed: %s" % " ".join(args))


def stage(*hunks):
    run("python", "build/tmp/10a/stage.py", PATCH, *hunks)


def commit(message, *hunks):
    if hunks:
        stage(*hunks)
    run("git", "commit", "-m", message + FOOTER)


def add(*paths):
    run("git", "add", *paths)


IR = "compiler/include/nirqoba/TIR/IR.h"
IR_CPP = "compiler/lib/TIR/IR.cpp"
PRINT = "compiler/lib/TIR/Printing.cpp"
LIFETIME = "compiler/lib/TIR/LifetimeAnalysis.cpp"
BUILDER = "compiler/lib/TIR/Builder.cpp"
LOWER = "compiler/lib/Lowering/TirToMlir.cpp"
TYPE = "compiler/lib/Common/Type.cpp"
SEMA = "compiler/lib/Sema/TypeChecker.cpp"
RUNTIME = "runtime/src/allocator_windows.cpp"
CDMM_H = "runtime/include/nirqoba/runtime/cdmm.h"
UNIT = "tests/unit/lifetime_analysis_test.cpp"
MM_MAIN = "tests/memory_model/arena_cleanup_payload/main.nrqba"
MM_EXPECT = "tests/memory_model/arena_cleanup_payload/expect.json"
CDMM_DOC = "docs/memory-model/cdmm.md"
VERSION = "docs/VERSION_LOG.md"
LEAK = "tests/integration/positive/stack_aggregate_assignment_leak"
REGISTRY = "tests/integration/positive/arena_complete_registry"

commit("feat(tir): give an aggregate's field walk its own operation kind",
       "%s:1" % IR)
commit("feat(tir): name the aggregate field walk operation", "%s:1" % IR_CPP)
commit("feat(tir): print an aggregate's field walk", "%s:1" % PRINT)
commit("refactor(tir): keep a field walk out of the lifetime uses",
       "%s:1" % LIFETIME)
commit("feat(tir): name a resource field's domain destructor",
       "%s:1" % BUILDER)
commit("fix(tir): read the declared field type when collecting releases",
       "%s:4" % BUILDER)
commit("refactor(tir): record an aggregate's field walk as one operation",
       "%s:2" % BUILDER)
commit("fix(tir): transfer an assigned aggregate's fields to its destination",
       "%s:3" % BUILDER)
commit("refactor(lowering): treat an expanded field walk as finished",
       "%s:3" % LOWER)
commit("feat(lowering): expand a field walk into one release per field",
       "%s:4" % LOWER)
commit("fix(lowering): keep registry-owned storage out of the field walk",
       "%s:5" % LOWER)
commit("feat(lowering): tag owned-array and file-resource teardowns",
       "%s:1" % LOWER)
commit("docs(lowering): the teardown kind takes three bits", "%s:2" % LOWER)
commit("feat(runtime): release owned arrays and file handles by kind",
       "%s:2" % RUNTIME)
commit("docs(runtime): document the wider teardown kind encoding",
       "%s:1" % RUNTIME)
commit("docs(runtime): list the two new release kinds", "%s:1" % CDMM_H)
commit("feat(common): admit owned arrays and file resources in arena payloads",
       "%s:1" % TYPE)
commit("fix(sema): keep manual allocations from carrying managed fields",
       "%s:1" % SEMA)
commit("test(unit): arena payloads may hold an owned array and a file",
       "%s:1" % UNIT)
commit("test(memory-model): accept an arena payload holding an owned array",
       "%s:1" % MM_MAIN)
commit("test(memory-model): drop the rejection the owned array no longer earns",
       "%s:1" % MM_EXPECT)

add(LEAK + "/main.nrqba")
run("git", "commit", "-m",
    "test(integration): free an assigned aggregate's array once" + FOOTER)
add(LEAK + "/expect.json")
run("git", "commit", "-m",
    "test(integration): expect one live array inside the frame" + FOOTER)
add(REGISTRY + "/main.nrqba")
run("git", "commit", "-m",
    "test(integration): place an owned array and a file in an arena payload" + FOOTER)
add(REGISTRY + "/expect.json")
run("git", "commit", "-m",
    "test(integration): assert a teardown per managed field kind" + FOOTER)

commit("docs(memory-model): document the wider teardown kinds",
       "%s:1" % CDMM_DOC)
commit("docs(memory-model): record what a manual allocation refuses",
       "%s:2" % CDMM_DOC)
commit("docs(memory-model): document the assignment's field transfer",
       "%s:3" % CDMM_DOC)
commit("docs(version): summarise the registry expansion", "%s:2" % VERSION)
commit("docs(version): record micro-phase 10a", "%s:1" % VERSION)
