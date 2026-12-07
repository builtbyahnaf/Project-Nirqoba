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
        return handle.read().replace(CR + LF, LF)


def write(path, text):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        handle.write(text)


def commit(message, *paths):
    for path in paths:
        run("git", "add", "--", path)
    run("git", "commit", "-q", "-m", message)


commit("build(release): bump version to 0.969-beta", "CMakeLists.txt")

parser = "compiler/lib/Frontend/Parser.cpp"
final_parser = read(parser)
import_hunk = """  if (!check(TokenKind::Identifier) && !check(TokenKind::KwString)) {\n    error_at(peek(), diag::kExpectedToken, "expected module name after 'import'");"""
module_hunk = """  // `string` is a type keyword, but it is also the standard text module's name,\n  // so a module may be spelled with it exactly as an import may.\n  if (!check(TokenKind::Identifier) && !check(TokenKind::KwString)) {\n    error_at(peek(), diag::kExpectedToken, "expected module name after 'module'");"""
if import_hunk not in final_parser:
    raise SystemExit("parser marker missing")
write(parser, final_parser.replace(import_hunk, """  if (!check(TokenKind::Identifier)) {\n    error_at(peek(), diag::kExpectedToken, "expected module name after 'import'");""", 1))
commit("feat(parser): accept string as a module name", parser)
write(parser, final_parser)
commit("feat(parser): import the string module by its own name", parser)

commit("feat(driver): resolve a builtin namespace once a module backs it",
       "compiler/lib/Driver/ModuleResolver.cpp")
commit("feat(runtime): declare the text kernels",
       "runtime/include/nirqoba/runtime/string_ops.h")
commit("feat(runtime): declare the directory and metadata calls",
       "runtime/include/nirqoba/runtime/file.h")
commit("feat(runtime): fold, replace, split and decode text",
       "runtime/src/string_windows.cpp")
commit("feat(runtime): enumerate, measure and remember file errors",
       "runtime/src/file_windows.cpp")
commit("feat(std): add the text module", "lib/std/string.nrqba")
commit("feat(std): add the file module", "lib/std/file.nrqba")

sema = "compiler/lib/Sema/TypeChecker.cpp"
final_sema = read(sema)
start = final_sema.index("  // Case folding, affixes and replacement return owned buffers")
end = final_sema.index('  if (call.callee() == "string.trim") {')
string_block = final_sema[start:end]
without_string = final_sema[:start] + final_sema[end:]
start2 = without_string.index("  // The fallible file operations answer with a Win32 error code")
end2 = without_string.index("  // File I/O builtins: file.read_text")
file_block = without_string[start2:end2]
without_builtins = without_string[:start2] + without_string[end2:]
transfer = " ||\n        wanted.is_soa() || wanted.is_struct())"
if transfer not in without_builtins:
    raise SystemExit("struct transfer marker missing")
without_struct = without_builtins.replace(transfer, " ||\n        wanted.is_soa())", 1)

write(sema, without_struct)
commit("feat(sema): move a struct payload out of its binding", sema)
write(sema, without_builtins)
commit("fix(sema): move the payload with the Result at unwrap", sema)
write(sema, final_sema)
commit("feat(sema): type the text and fs intrinsics", sema)

commit("feat(lowering): lower the text and fs intrinsics",
       "compiler/lib/Lowering/TirToMlir.cpp")

fixtures = [
    ("string_split_and_join", "Split and join the text"),
    ("string_case_affixes_replace", "Fold the ASCII case and test affixes"),
    ("string_code_point_iteration", "Iterate UTF-8 code points"),
    ("file_operations", "Wrap the directory operations in Result"),
    ("file_handle_drop", "Close the handle with Drop"),
]
for name, summary in fixtures:
    commit("test(std): " + summary.lower(), f"tests/integration/positive/{name}/main.nrqba")
    commit("test(std): expect the " + name.replace("_", " ") + " output",
           f"tests/integration/positive/{name}/expect.json")

commit("docs(release): record the phase in the version log", "docs/VERSION_LOG.md")
commit("docs(phase): report the string and file phase", "reports/phase-969.md")

print("commits:", run("git", "log", "--oneline", "0c489430..HEAD").count("\n"))
print(run("git", "log", "--oneline", "-3"))
print(run("git", "status", "--short"))
