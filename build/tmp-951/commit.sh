set -e

stage() {  # stage <path> <lf-text-source-file>
  python - "$1" "$2" <<'PY'
import sys
path, src = sys.argv[1], sys.argv[2]
with open(src, "r", newline="") as f:
    text = f.read()
with open(path, "r", newline="") as f:
    current = f.read()
if "\r\n" in current:
    text = text.replace("\n", "\r\n")
with open(path, "w", newline="") as f:
    f.write(text)
PY
  git add "$1"
}

commit() { git commit -q -m "$1"; }

# 1
git add CMakeLists.txt
commit "build(release): bump version to 0.951-beta"

# 2
git add compiler/include/nirqoba/TIR/IR.h
commit "feat(tir): record that a store replaces a live allocation"

# 3
git add compiler/lib/TIR/Builder.cpp
commit "feat(tir): mark an owned-field re-point as a handoff"

# 4 intermediate TirToMlir (GEP fix only)
python - <<'PY'
path = "compiler/lib/Lowering/TirToMlir.cpp"
with open(path, "r", newline="") as f:
    text = f.read()
start = text.index("        // An owned field being pointed at a fresh block")
end = text.index("        // A store into a field that holds a reference count")
text = text[:start] + text[end:]
with open(path, "w", newline="") as f:
    f.write(text)
PY
git add compiler/lib/Lowering/TirToMlir.cpp
commit "fix(lowering): step through the aggregate when addressing a field via a pointer"

# 5 final TirToMlir
git add compiler/lib/Lowering/TirToMlir.cpp
commit "feat(tir): release the block an owned field held before storing"

# 6
git add compiler/include/nirqoba/Lowering/DataLayout.h
commit "docs(layout): name the physical index as the GEP index"

# 7-9 Sema
stage compiler/lib/Sema/TypeChecker.cpp build/tmp-951/stage_sema_1.txt
commit "feat(sema): let a mutable borrowed receiver grow an owned field"
stage compiler/lib/Sema/TypeChecker.cpp build/tmp-951/stage_sema_2.txt
commit "feat(sema): give the joining block its new owner"
stage compiler/lib/Sema/TypeChecker.cpp build/tmp-951/stage_sema_3.txt
commit "feat(sema): diagnose a replacement block of another element type"

# 10-12 stdlib
stage lib/std/collections/list.nrqba build/tmp-951/stage_list_1.txt
commit "feat(std): note that a push into a full list grows"
stage lib/std/collections/list.nrqba build/tmp-951/stage_list_2.txt
commit "feat(std): add list_grow"
stage lib/std/collections/list.nrqba build/tmp-951/stage_list_3.txt
commit "feat(std): grow a full list on push"

# 13-17 fixtures
git add tests/integration/positive/layout_mixed_fields
commit "test(layout): mixed-size fields read directly and through a method"
git add tests/integration/positive/layout_nested_fields
commit "test(layout): nested mixed-width fields through a method"
git add tests/integration/positive/layout_pointer_chain
commit "test(layout): pointer receiver reaches nested fields"
git add tests/integration/positive/collections_list_growth
commit "test(collections): a list grows and carries its elements over"
git add tests/integration/positive/collections_list/expect.json
commit "test(collections): push into a full list now grows"

# 18-20 memory model
git add tests/integration/positive/realloc_sibling_fields
commit "test(realloc): reallocating a field leaves its siblings alone"
git add tests/memory_model/realloc_owned_field
commit "test(memory): three reallocations release each block once"
git add tests/memory_model/README.md
commit "test(memory): record the reallocation case in the memory-model README"

# 21-23 negatives
git add tests/integration/negative/realloc_immutable_receiver
commit "test(realloc): reject growing through an immutable borrow"
git add tests/integration/negative/realloc_value_field_needs_move
commit "test(realloc): reject replacing a field of a value binding"
git add tests/integration/negative/realloc_element_type_mismatch
commit "test(realloc): reject a replacement block of another element type"

# 24-25 docs
git add docs/VERSION_LOG.md
commit "docs(release): record the phase in the version log"
git add reports/phase-951.md
commit "docs(phase): report the layout and reallocation phase"

git status --short | head -5
git log --oneline -3
git log --oneline HEAD~25..HEAD | wc -l
