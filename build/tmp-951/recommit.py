import subprocess


def run(*args):
    result = subprocess.run(list(args), capture_output=True, text=True)
    if result.returncode != 0:
        raise SystemExit("FAILED: " + " ".join(args) + "\n" + result.stdout + result.stderr)
    return result.stdout


def commit(message, paths):
    for path in paths:
        run("git", "add", "--", path)
    run("git", "commit", "-q", "-m", message)


def write_lf(path, source):
    with open(source, "r", newline="") as handle:
        text = handle.read()
    with open(path, "r", newline="") as handle:
        current = handle.read()
    if "\r\n" in current:
        text = text.replace("\n", "\r\n")
    with open(path, "w", newline="") as handle:
        handle.write(text)


# Code.
commit("build(release): bump version to 0.951-beta", ["CMakeLists.txt"])
commit("feat(tir): record that a store replaces a live allocation",
       ["compiler/include/nirqoba/TIR/IR.h"])
commit("feat(tir): mark an owned-field re-point as a handoff",
       ["compiler/lib/TIR/Builder.cpp"])

# GEP fix only first.
def stage_intermediate():
    path = "compiler/lib/Lowering/TirToMlir.cpp"
    with open(path, "r", newline="") as handle:
        text = handle.read()
    start = text.index("        // An owned field being pointed at a fresh block")
    end = text.index("        // A store into a field that holds a reference count")
    with open(path, "w", newline="") as handle:
        handle.write(text[:start] + text[end:])


def restore_final():
    path = "compiler/lib/Lowering/TirToMlir.cpp"
    with open(path, "r", newline="") as handle:
        text = handle.read()
    marker = "\r\n        if (!ptr || !val) return true;" if "\r\n" in text else "\n        if (!ptr || !val) return true;"
    assert text.count(marker) == 1
    nl = "\r\n" if "\r\n" in text else "\n"
    release = nl.join([
        "        // An owned field being pointed at a fresh block: release the block it held",
        "        // first, or the storage it named is unreachable. The elements moved into",
        "        // the new block run no destructor here - the field's teardown is what",
        "        // destroys whatever the field ends up holding.",
        "        if (op.releases_previous_allocation) {",
        "          auto previous_load = builder_.create<mlir::LLVM::LoadOp>(",
        "              loc, llvm_ptr_type(ctx_), ptr);",
        "          previous_load.setAlignment(8);",
        "          mlir::Value previous = previous_load.getResult();",
        "          auto release = ensure_runtime_fn(module_, builder_,",
        "                                           \"nrq_memory_deallocate_checked\",",
        "                                           mlir::LLVM::LLVMVoidType::get(ctx_),",
        "                                           {llvm_ptr_type(ctx_)});",
        "          builder_.create<mlir::LLVM::CallOp>(loc, release,",
        "                                              mlir::ValueRange{previous});",
        "        }",
    ])
    with open(path, "w", newline="") as handle:
        handle.write(text.replace(marker, marker + nl + release))


stage_intermediate()
commit("fix(lowering): step through the aggregate when addressing a field via a pointer",
       ["compiler/lib/Lowering/TirToMlir.cpp"])
restore_final()
commit("feat(tir): release the block an owned field held before storing",
       ["compiler/lib/Lowering/TirToMlir.cpp"])

commit("docs(layout): name the physical index as the GEP index",
       ["compiler/include/nirqoba/Lowering/DataLayout.h"])

# Sema stages.
def stage_file(path, source):
    write_lf(path, source)
    run("git", "add", "--", path)


sema = "compiler/lib/Sema/TypeChecker.cpp"
stage_file(sema, "build/tmp-951/stage_sema_1.txt")
run("git", "commit", "-q", "-m", "feat(sema): let a mutable borrowed receiver grow an owned field")
stage_file(sema, "build/tmp-951/stage_sema_2.txt")
run("git", "commit", "-q", "-m", "feat(sema): give the joining block its new owner")
stage_file(sema, "build/tmp-951/stage_sema_3.txt")
run("git", "commit", "-q", "-m", "feat(sema): diagnose a replacement block of another element type")

# Stdlib stages.
stdlib = "lib/std/collections/list.nrqba"
stage_file(stdlib, "build/tmp-951/stage_list_1.txt")
run("git", "commit", "-q", "-m", "feat(std): note that a push into a full list grows")
stage_file(stdlib, "build/tmp-951/stage_list_2.txt")
run("git", "commit", "-q", "-m", "feat(std): add list_grow")
stage_file(stdlib, "build/tmp-951/stage_list_3.txt")
run("git", "commit", "-q", "-m", "feat(std): grow a full list on push")

# Fixtures.
commit("test(layout): mixed-size fields read directly and through a method",
       ["tests/integration/positive/layout_mixed_fields"])
commit("test(layout): nested mixed-width fields through a method",
       ["tests/integration/positive/layout_nested_fields"])
commit("test(layout): pointer receiver reaches nested fields",
       ["tests/integration/positive/layout_pointer_chain"])
commit("test(collections): a list grows and carries its elements over",
       ["tests/integration/positive/collections_list_growth"])
commit("test(collections): push into a full list now grows",
       ["tests/integration/positive/collections_list/expect.json"])
commit("test(realloc): reallocating a field leaves its siblings alone",
       ["tests/integration/positive/realloc_sibling_fields"])
commit("test(memory): three reallocations release each block once",
       ["tests/memory_model/realloc_owned_field"])
commit("test(memory): record the reallocation case in the memory-model README",
       ["tests/memory_model/README.md"])
commit("test(realloc): reject growing through an immutable borrow",
       ["tests/integration/negative/realloc_immutable_receiver"])
commit("test(realloc): reject replacing a field of a value binding",
       ["tests/integration/negative/realloc_value_field_needs_move"])
commit("test(realloc): reject a replacement block of another element type",
       ["tests/integration/negative/realloc_element_type_mismatch"])

# Docs.
commit("docs(release): record the phase in the version log", ["docs/VERSION_LOG.md"])
commit("docs(phase): report the layout and reallocation phase", ["reports/phase-951.md"])

print(run("git", "log", "--oneline", "-27"))
print(run("git", "status", "--short"))
