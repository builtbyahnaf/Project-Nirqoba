import subprocess

CR = chr(13)
LF = chr(10)


def run(*args, check=True):
    result = subprocess.run(list(args), capture_output=True, text=True)
    if check and result.returncode != 0:
        raise SystemExit("FAILED: " + " ".join(args) + "\n" + result.stdout + result.stderr)
    return result.stdout


def read(path):
    with open(path, "r", newline="", encoding="utf-8") as handle:
        return handle.read()


def write(path, text):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        handle.write(text)


def commit(message, *paths):
    for path in paths:
        run("git", "add", "--", path)
    run("git", "commit", "-q", "-m", message)


commit("build(release): bump version to 0.967-beta", "CMakeLists.txt")
commit("feat(tir): add the packed array and minifloat operations",
       "compiler/include/nirqoba/TIR/IR.h")
commit("feat(types): classify packed elements and minifloat formats",
       "compiler/include/nirqoba/Common/Type.h")
commit("feat(layout): size packed arrays densely",
       "compiler/lib/Lowering/DataLayout.cpp")
commit("feat(lowering): pack array accesses and convert minifloats",
       "compiler/lib/Lowering/TirToMlir.cpp")
commit("feat(tir): build packed array accesses and minifloat casts",
       "compiler/lib/TIR/Builder.cpp")
commit("feat(sema): refuse the address of a packed element and measure fixed arrays",
       "compiler/lib/Sema/TypeChecker.cpp")
commit("feat(runtime): declare the minifloat conversion helpers",
       "runtime/include/nirqoba/runtime/math.h")

path = "runtime/src/math.cpp"
final = read(path)
stage = final.replace("#include <limits>" + LF, "")
if stage == final:
    raise SystemExit("limits include not found")
write(path, stage)
run("git", "add", "--", path)
run("git", "commit", "-q", "-m",
    "feat(runtime): encode and decode minifloat bit patterns")
write(path, final)
run("git", "add", "--", path)
run("git", "commit", "-q", "-m",
    "feat(runtime): include the infinity and NaN limits")

commit("feat(frontend): add the machine-word spellings",
       "compiler/include/nirqoba/Frontend/Token.h")
commit("feat(frontend): name and recognise isize and usize",
       "compiler/lib/Frontend/Token.cpp")
commit("feat(parser): accept isize and usize as type keywords",
       "compiler/lib/Frontend/Parser.cpp")
commit("feat(types): resolve isize and usize to the machine words",
       "compiler/lib/Common/Type.cpp")

commit("test(numerics): pin the dense int4 array footprint and values",
       "tests/integration/positive/packed_int4_arrays/main.nrqba")
commit("test(numerics): expect the packed int4 output",
       "tests/integration/positive/packed_int4_arrays/expect.json")
commit("test(numerics): pin the packed ternary array footprint and values",
       "tests/integration/positive/packed_ternary_arrays/main.nrqba")
commit("test(numerics): expect the packed ternary output",
       "tests/integration/positive/packed_ternary_arrays/expect.json")
commit("test(numerics): pin the minifloat round-trip precision",
       "tests/integration/positive/minifloat_precision/main.nrqba")
commit("test(numerics): expect the minifloat round trips",
       "tests/integration/positive/minifloat_precision/expect.json")
commit("test(numerics): pin isize and usize as the machine word",
       "tests/integration/positive/machine_word_aliases/main.nrqba")
commit("test(numerics): expect the machine-word sizes",
       "tests/integration/positive/machine_word_aliases/expect.json")
commit("test(numerics): reject the address of a packed element",
       "tests/integration/negative/packed_element_address/main.nrqba")
commit("test(numerics): expect the packed address diagnostic",
       "tests/integration/negative/packed_element_address/expect.json")

commit("docs(release): record the phase in the version log", "docs/VERSION_LOG.md")
commit("docs(phase): report the packing and minifloat phase", "reports/phase-967.md")

print(run("git", "log", "--oneline", "-30"))
print(run("git", "status", "--short"))
