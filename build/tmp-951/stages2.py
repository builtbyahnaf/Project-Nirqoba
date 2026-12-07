import pathlib
import subprocess


def read_all(path):
    with open(str(path), "r", newline="") as handle:
        return handle.read()


def write_all(path, content):
    with open(str(path), "w", newline="") as handle:
        handle.write(content)


def head_of(path):
    return subprocess.run(
        ["git", "show", "HEAD:" + path], capture_output=True, text=True, check=True
    ).stdout.replace("\r\n", "\n")


sema = "compiler/lib/Sema/TypeChecker.cpp"
final_sema = read_all(sema).replace("\r\n", "\n")

move_block = (
    "      // The new block's ownership joins the field. A local that held it gives it\n"
    "      // up here, or its own teardown would free the block the field now owns.\n"
    "      if (assignment.value().kind() == Expr::Kind::Name) {\n"
    "        const auto& name = static_cast<const NameExpr&>(assignment.value());\n"
    "        if (const Symbol* source = symbols_.lookup(name.name())) {\n"
    "          if (source->owns_allocation)\n"
    "            symbols_.mark_allocation_moved(source->allocation_id);\n"
    "          symbols_.mark_name_moved(name.name());\n"
    "        }\n"
    "        // The handoff is a move, not a copy: lowering turns the read into a Move\n"
    "        // and clears the slot, which is what stops the local's own teardown from\n"
    "        // freeing the block the field now owns.\n"
    "        const_cast<Expr&>(assignment.value()).set_transfers_ownership(true);\n"
    "      }\n"
)

match_plain = (
    "    const bool block_matches =\n"
    "        value_type == target_type ||\n"
    "        (target_type.is_owned_pointer() && value_type.is_pointer() &&\n"
    "         value_type.element_type() == target_type.element_type());\n"
)

mismatch_block = (
    "    if (borrowed_owner && fresh_block && !block_matches) {\n"
    "      diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),\n"
    "                         \"an owned field of type '\" + target_type.to_string() +\n"
    "                             \"' takes a block of that type, found '\" +\n"
    "                             value_type.to_string() + \"'\");\n"
    "      return;\n"
    "    }\n"
)

assert move_block in final_sema, "move block"
assert match_plain in final_sema, "match block"
assert mismatch_block in final_sema, "mismatch block"

sema_stage_1 = final_sema.replace(move_block, "").replace(mismatch_block, "")
sema_stage_2 = final_sema.replace(mismatch_block, "")
sema_stage_3 = final_sema

stdlib = "lib/std/collections/list.nrqba"
final_list = read_all(stdlib).replace("\r\n", "\n")
head_list = head_of(stdlib)

grow_start = final_list.index("// One more slot in the block")
grow_end = final_list.index("// True when the value was stored.")
grow_function = final_list[grow_start:grow_end]

old_push = (
    "// True when the value was stored. A full list stores nothing and says so.\n"
    "bool function list_push<T>(borrow mut ptr List<T> list, T value) {\n"
    "    if ((*list).len == (*list).cap) {\n"
    "        return false;\n"
    "    }\n"
)
new_push = (
    "// True when the value was stored. A full list grows first, so the answer is true\n"
    "// unless growing fails.\n"
    "bool function list_push<T>(borrow mut ptr List<T> list, T value) {\n"
    "    if ((*list).len == (*list).cap) {\n"
    "        if (!list.list_grow<T>(list)) {\n"
    "            return false;\n"
    "        }\n"
    "    }\n"
)
assert old_push in head_list, "old push"
assert new_push in final_list, "new push"

header_old = head_list[
    head_list.index("// A list of `T`.") : head_list.index("struct List<T> {")
]
header_new = final_list[
    final_list.index("// A list of `T`.") : final_list.index("struct List<T> {")
]
assert header_old != header_new, "header"

list_stage_1 = head_list.replace(header_old, header_new)
list_stage_2 = list_stage_1.replace(old_push, grow_function + old_push)
list_stage_3 = final_list

write_all("build/tmp-951/stage_sema_1.txt", sema_stage_1)
write_all("build/tmp-951/stage_sema_2.txt", sema_stage_2)
write_all("build/tmp-951/stage_sema_3.txt", sema_stage_3)
write_all("build/tmp-951/stage_list_1.txt", list_stage_1)
write_all("build/tmp-951/stage_list_2.txt", list_stage_2)
write_all("build/tmp-951/stage_list_3.txt", list_stage_3)
print("ok")
