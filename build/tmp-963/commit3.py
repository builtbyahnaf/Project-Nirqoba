import pathlib
import subprocess


def run(*args, check=True):
    result = subprocess.run(list(args), capture_output=True, text=True)
    if check and result.returncode != 0:
        raise SystemExit("FAILED: " + " ".join(args) + "\n" + result.stdout + result.stderr)
    return result.stdout


def diff_hunks(path):
    diff = run("git", "diff", "--", path)
    lines = diff.splitlines(keepends=True)
    header = []
    hunks = []
    current = None
    for line in lines:
        if line.startswith("@@"):
            current = [line]
            hunks.append(current)
        elif current is None:
            header.append(line)
        else:
            current.append(line)
    return "".join(header), ["".join(h) for h in hunks]


def write_stage(path, saved):
    # The patches carry LF context, so the file is staged in LF and git normalises
    # the ending on add.
    with open(path, "w", newline="", encoding="utf-8") as handle:
        handle.write(saved.decode("utf-8").replace("\r\n", "\n"))


def restore_final(path, saved):
    with open(path, "wb") as handle:
        handle.write(saved)


def split_commit(path, messages):
    header, hunks = diff_hunks(path)
    if not hunks:
        raise SystemExit("no hunks for " + path)
    if len(messages) > len(hunks):
        raise SystemExit("too many messages for %s: %d vs %d" % (path, len(messages), len(hunks)))
    saved = pathlib.Path(path).read_bytes()
    stage_bytes = saved.replace(b"\r\n", b"\n")
    groups = [[] for _ in messages]
    for index, hunk in enumerate(hunks):
        groups[min(len(messages) - 1, index * len(messages) // len(hunks))].append(index)
    boundaries = []
    for group in groups:
        boundaries.append(group[-1] if group else -1)
    for step, message in enumerate(messages):
        last = boundaries[step]
        pathlib.Path(path).write_bytes(saved.replace(b"
", b"
"))
        for index in reversed(range(last + 1, len(hunks))):
            proc = subprocess.run(["git", "apply", "-R", "-"], input=header + hunks[index],
                                  capture_output=True, text=True)
            if proc.returncode != 0:
                raise SystemExit("revert failed for %s hunk %d\n%s" % (path, index, proc.stderr))
        run("git", "add", "--", path)
        run("git", "commit", "-q", "-m", message)
    pathlib.Path(path).write_bytes(stage_bytes)


def whole(path, message):
    run("git", "add", "--", path)
    run("git", "commit", "-q", "-m", message)


split_commit("compiler/lib/Frontend/Token.cpp", [
    "feat(frontend): name the new keywords",
    "feat(frontend): recognise the new type keywords",
])

split_commit("compiler/include/nirqoba/Common/Type.h", [
    "feat(types): add the quantized, ternary and float16 kinds",
    "feat(types): classify odd and quantized widths",
    "feat(types): size the new scalar widths",
])

split_commit("compiler/lib/Common/Type.cpp", [
    "feat(types): print the canonical width spellings",
    "feat(types): mangle the quantized widths",
    "feat(types): parse the canonical and deprecated spellings",
])

split_commit("compiler/lib/Frontend/Lexer.cpp", [
    "feat(lexer): recognise every numeric literal suffix",
    "feat(lexer): keep the longest suffix match",
    "feat(lexer): classify the float spellings",
])

split_commit("compiler/lib/Frontend/Parser.cpp", [
    "feat(parser): accept every numeric type keyword",
    "feat(parser): parse register before let and var",
])

split_commit("compiler/include/nirqoba/Frontend/Ast.h", [
    "feat(ast): record a register binding",
    "feat(ast): keep the register keyword location",
])

whole("compiler/include/nirqoba/Sema/SymbolTable.h",
      "feat(sema): track a register binding on the symbol")

split_commit("compiler/lib/Sema/TypeChecker.cpp", [
    "feat(sema): declare a register binding as a scalar",
    "feat(sema): reject the address of a register binding",
    "feat(sema): reject capturing a register binding",
])

whole("compiler/lib/Lowering/TirToMlir.cpp",
      "feat(lowering): map every width to its LLVM type")

split_commit("compiler/lib/Lowering/DataLayout.cpp", [
    "fix(layout): size the quantized scalar widths",
    "fix(layout): align the quantized scalar widths",
])

whole("tests/integration/positive/numeric_widths",
      "test(numerics): pin the canonical widths, casts and sizes")
whole("tests/integration/positive/register_bindings",
      "test(register): a register binding computes like any other")
whole("tests/integration/negative/register_address_of",
      "test(register): reject the address of a register binding")
whole("tests/integration/negative/register_capture",
      "test(register): reject capturing a register binding")
whole("tests/integration/negative/register_aggregate",
      "test(register): reject a register aggregate")

run("git", "add", "-A", "--",
    "lib/std", "tests/integration/positive", "tests/integration/negative",
    "tests/memory_model", "tests/integration/cli")
run("git", "commit", "-q", "-m",
    "test(fixtures): migrate the standard library and fixtures to the canonical names")

whole("tests/integration/negative/realloc_element_type_mismatch/expect.json",
      "test(realloc): expect the canonical element spelling")

whole("docs/VERSION_LOG.md", "docs(release): record the phase in the version log")
whole("reports/phase-963.md", "docs(phase): report the width and register phase")

print(run("git", "log", "--oneline", "-40"))
print(run("git", "status", "--short"))
