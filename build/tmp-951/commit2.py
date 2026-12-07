import subprocess

def run(*args):
    result = subprocess.run(list(args), capture_output=True, text=True)
    if result.returncode != 0:
        raise SystemExit("failed: " + " ".join(args) + "\n" + result.stdout + result.stderr)
    return result.stdout


def commit(message):
    subprocess.run(["git", "add", "-A"], check=True)
    run("git", "commit", "-q", "-m", message)


def write_lf(path, text):
    with open(path, "r", newline="") as handle:
        current = handle.read()
    if "\r\n" in current:
        text = text.replace("\n", "\r\n")
    with open(path, "w", newline="") as handle:
        handle.write(text)


def stage(path, source):
    with open(source, "r", newline="") as handle:
        text = handle.read()
    write_lf(path, text)
    run("git", "add", path)


path = "compiler/lib/Lowering/TirToMlir.cpp"
with open(path, "r", newline="") as handle:
    text = handle.read()

marker = "        if (!ptr || !val) return true;\n"
if text.count(marker) != 1:
    marker = marker.replace("\n", "\r\n")
assert text.count(marker) == 1, "marker"

release = """        // An owned field being pointed at a fresh block: release the block it held
        // first, or the storage it named is unreachable. The elements moved into
        // the new block run no destructor here - the field's teardown is what
        // destroys whatever the field ends up holding.
        if (op.releases_previous_allocation) {
          auto previous_load = builder_.create<mlir::LLVM::LoadOp>(
              loc, llvm_ptr_type(ctx_), ptr);
          previous_load.setAlignment(8);
          mlir::Value previous = previous_load.getResult();
          auto release = ensure_runtime_fn(module_, builder_,
                                           "nrq_memory_deallocate_checked",
                                           mlir::LLVM::LLVMVoidType::get(ctx_),
                                           {llvm_ptr_type(ctx_)});
          builder_.create<mlir::LLVM::CallOp>(loc, release,
                                              mlir::ValueRange{previous});
        }
"""
if "\r\n" in text:
    release = release.replace("\n", "\r\n")
write_lf(path, text.replace(marker, marker + release))
run("git", "add", path)
run("git", "commit", "-q", "-m",
    "feat(tir): release the block an owned field held before storing")

commit("docs(layout): name the physical index as the GEP index")

stage("compiler/lib/Sema/TypeChecker.cpp", "build/tmp-951/stage_sema_1.txt")
commit("feat(sema): let a mutable borrowed receiver grow an owned field")
stage("compiler/lib/Sema/TypeChecker.cpp", "build/tmp-951/stage_sema_2.txt")
commit("feat(sema): give the joining block its new owner")
stage("compiler/lib/Sema/TypeChecker.cpp", "build/tmp-951/stage_sema_3.txt")
commit("feat(sema): diagnose a replacement block of another element type")

stage("lib/std/collections/list.nrqba", "build/tmp-951/stage_list_1.txt")
commit("feat(std): note that a push into a full list grows")
stage("lib/std/collections/list.nrqba", "build/tmp-951/stage_list_2.txt")
commit("feat(std): add list_grow")
stage("lib/std/collections/list.nrqba", "build/tmp-951/stage_list_3.txt")
commit("feat(std): grow a full list on push")

commit("test(layout): mixed-size fields read directly and through a method")
commit("test(layout): nested mixed-width fields through a method")
commit("test(layout): pointer receiver reaches nested fields")
commit("test(collections): a list grows and carries its elements over")
commit("test(collections): push into a full list now grows")
commit("test(realloc): reallocating a field leaves its siblings alone")
commit("test(memory): three reallocations release each block once")
commit("test(memory): record the reallocation case in the memory-model README")
commit("test(realloc): reject growing through an immutable borrow")
commit("test(realloc): reject replacing a field of a value binding")
commit("test(realloc): reject a replacement block of another element type")
commit("docs(release): record the phase in the version log")
commit("docs(phase): report the layout and reallocation phase")

print(run("git", "log", "--oneline", "-28"))
print(run("git", "status", "--short"))
