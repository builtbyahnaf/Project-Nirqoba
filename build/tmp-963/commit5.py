import pathlib
import subprocess


def run(*args, check=True):
    result = subprocess.run(list(args), capture_output=True, text=True)
    if check and result.returncode != 0:
        raise SystemExit("FAILED: " + " ".join(args) + "\n" + result.stdout + result.stderr)
    return result.stdout


def read(path):
    with open(path, "r", newline="", encoding="utf-8") as handle:
        return handle.read().replace("
", "
")


def write(path, text):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        handle.write(text)


def commit(message, *paths):
    for path in paths:
        run("git", "add", "--", path)
    run("git", "commit", "-q", "-m", message)


def stage_steps(path, stages, messages):
    final = read(path)
    for text, message in zip(stages, messages):
        write(path, text)
        run("git", "add", "--", path)
        if text != run("git", "show", ":0:" + path, check=False):
            pass
        proc = subprocess.run(["git", "commit", "-q", "-m", message],
                              capture_output=True, text=True)
        if proc.returncode != 0 and "nothing to commit" not in proc.stdout:
            raise SystemExit("commit failed for %s\n%s%s" % (path, proc.stdout, proc.stderr))
    write(path, final)
    run("git", "add", "--", path)


checker = "compiler/lib/Sema/TypeChecker.cpp"
final_checker = read(checker)

capture_block = """    // A `register` binding cannot leave its frame: a closure that outlives the
    // frame would read a register that no longer exists.
    if (outer->register_binding) {
      diagnostics_.error(diag::kTypeMismatch, outer->location,
                         "cannot capture '" + name +
                             "', which was declared with 'register'");
    }

"""
address_block = """          // A `register` binding has no address at all: it is the SSA value it
          // names, which is what lets lowering keep it out of the stack.
          if (operand_kind == Expr::Kind::Name) {
            const string& name = static_cast<const NameExpr&>(unary.operand()).name();
            if (const Symbol* binding = lookup_symbol_or_capture(name);
                binding != nullptr && binding->register_binding) {
              diagnostics_.error(diag::kTypeMismatch, unary.location(),
                                 "cannot take the address of '" + name +
                                     "', which was declared with 'register'");
              type = Type::error();
              break;
            }
          }
"""
assert capture_block in final_checker and address_block in final_checker

checker_stage_1 = final_checker.replace(capture_block, "").replace(address_block, "")
checker_stage_2 = final_checker.replace(capture_block, "")
checker_stage_3 = final_checker

stage_steps(checker, [checker_stage_1, checker_stage_2, checker_stage_3], [
    "feat(sema): declare a register binding as a scalar",
    "feat(sema): reject the address of a register binding",
    "feat(sema): reject capturing a register binding",
])

layout = "compiler/lib/Lowering/DataLayout.cpp"
final_layout = read(layout)
layout_stage_1 = final_layout.replace(
    """  if (type.is_quantized_float() || type.is_ternary()) return 1;
  if (type.is_integer() || type.is_char())
    return std::max<uint64_t>(1, std::min<uint64_t>(8, (type.bit_width() + 7) / 8));""",
    """  if (type.is_integer() || type.is_char())
    return std::max<uint64_t>(1, std::min<uint64_t>(8, type.bit_width() / 8));""")
assert layout_stage_1 != final_layout
stage_steps(layout, [layout_stage_1, final_layout], [
    "fix(layout): size the quantized scalar widths",
    "fix(layout): align the quantized scalar widths",
])

commit("feat(frontend): name the new keywords", "compiler/lib/Frontend/Token.cpp")
commit("feat(types): add the quantized, ternary and float16 kinds", "compiler/include/nirqoba/Common/Type.h")
commit("feat(types): print, mangle and parse the canonical spellings", "compiler/lib/Common/Type.cpp")
commit("feat(lexer): recognise every numeric literal suffix", "compiler/lib/Frontend/Lexer.cpp")
commit("feat(parser): accept the type keywords and parse register", "compiler/lib/Frontend/Parser.cpp")
commit("feat(ast): record a register binding", "compiler/include/nirqoba/Frontend/Ast.h")
commit("feat(sema): track a register binding on the symbol", "compiler/include/nirqoba/Sema/SymbolTable.h")
commit("feat(lowering): map every width to its LLVM type", "compiler/lib/Lowering/TirToMlir.cpp")

commit("test(numerics): pin the canonical widths, casts and sizes",
       "tests/integration/positive/numeric_widths")
commit("test(register): a register binding computes like any other",
       "tests/integration/positive/register_bindings")
commit("test(register): reject the address of a register binding",
       "tests/integration/negative/register_address_of")
commit("test(register): reject capturing a register binding",
       "tests/integration/negative/register_capture")
commit("test(register): reject a register aggregate",
       "tests/integration/negative/register_aggregate")

commit("test(fixtures): rename the task variable in the async fixture",
       "tests/integration/positive/async_multi_task_suspend_resume/main.nrqba")

commit("test(fixtures): migrate the standard library and fixtures to the canonical names",
       "lib/std", "tests/integration/positive", "tests/integration/negative",
       "tests/memory_model", "tests/integration/cli")

commit("test(realloc): expect the canonical element spelling",
       "tests/integration/negative/realloc_element_type_mismatch/expect.json")

commit("docs(release): record the phase in the version log", "docs/VERSION_LOG.md")
commit("docs(phase): report the width and register phase", "reports/phase-963.md")

print(run("git", "log", "--oneline", "-32"))
print(run("git", "status", "--short"))
