import pathlib
import subprocess

root = pathlib.Path(".")


def head_of(path):
    return subprocess.run(
        ["git", "show", f"HEAD:{path}"], capture_output=True, text=True, check=True
    ).stdout


def read_all(path):
    with open(path, "r", newline="") as f:
        return f.read()


def write_all(path, content):
    with open(path, "w", newline="") as f:
        f.write(content)


def write_stage(path, content):
    p = root / path
    text = p.read_text(newline="")
    if "\r\n" in text:
        content = content.replace("\n", "\r\n")
    p.write_text(content, newline="")


# ---- TypeChecker.cpp: three stages -------------------------------------------
sema = "compiler/lib/Sema/TypeChecker.cpp"
final_sema = (root / sema).read_text(newline="").replace("\r\n", "\n")

move_block = """      // The new block's ownership joins the field. A local that held it gives it
      // up here, or its own teardown would free the block the field now owns.
      if (assignment.value().kind() == Expr::Kind::Name) {
        const auto& name = static_cast<const NameExpr&>(assignment.value());
        if (const Symbol* source = symbols_.lookup(name.name())) {
          if (source->owns_allocation)
            symbols_.mark_allocation_moved(source->allocation_id);
          symbols_.mark_name_moved(name.name());
        }
        // The handoff is a move, not a copy: lowering turns the read into a Move
        // and clears the slot, which is what stops the local's own teardown from
        // freeing the block the field now owns.
        const_cast<Expr&>(assignment.value()).set_transfers_ownership(true);
      }
"""

mismatch_block = """    const bool block_matches =
        value_type == target_type ||
        (target_type.is_owned_pointer() && value_type.is_pointer() &&
         value_type.element_type() == target_type.element_type());
    if (borrowed_owner && fresh_block && !block_matches) {
      diagnostics_.error(diag::kTypeMismatch, assignment.value().location(),
                         "an owned field of type '" + target_type.to_string() +
                             "' takes a block of that type, found '" +
                             value_type.to_string() + "'");
      return;
    }
    if (borrowed_owner && fresh_block && block_matches) {
"""

stage_b = final_sema  # stage C == final
assert move_block in final_sema and mismatch_block in final_sema
stage_a = final_sema.replace(move_block, "")
stage_beta = stage_a  # without mismatch, without move
stage_a_accept = final_sema.replace(move_block, "").replace(
    mismatch_block,
    """    const bool block_matches =
        value_type == target_type ||
        (target_type.is_owned_pointer() && value_type.is_pointer() &&
         value_type.element_type() == target_type.element_type());
    if (borrowed_owner && fresh_block && block_matches) {
""",
)
# stage 1: acceptance only; stage 2: + move marking; stage 3: + mismatch diagnostic
stage_1 = stage_a_accept
stage_2 = final_sema.replace(
    mismatch_block,
    """    const bool block_matches =
        value_type == target_type ||
        (target_type.is_owned_pointer() && value_type.is_pointer() &&
         value_type.element_type() == target_type.element_type());
    if (borrowed_owner && fresh_block && block_matches) {
""",
)

# ---- list.nrqba: three stages ------------------------------------------------
stdlib = "lib/std/collections/list.nrqba"
final_list = (root / stdlib).read_text(newline="").replace("\r\n", "\n")
head_list = head_of(stdlib).replace("\r\n", "\n")

grow_function = final_list[
    final_list.index("// One more slot in the block") : final_list.index(
        "// True when the value was stored."
    )
]
old_push = """// True when the value was stored. A full list stores nothing and says so.
bool function list_push<T>(borrow mut ptr List<T> list, T value) {
    if ((*list).len == (*list).cap) {
        return false;
    }
"""
new_push = """// True when the value was stored. A full list grows first, so the answer is true
// unless growing fails.
bool function list_push<T>(borrow mut ptr List<T> list, T value) {
    if ((*list).len == (*list).cap) {
        if (!list.list_grow<T>(list)) {
            return false;
        }
    }
"""
assert old_push in head_list and new_push in final_list and grow_function

header_old = head_list[head_list.index("// A list of `T`.") : head_list.index("struct List<T> {")]
header_new = final_list[final_list.index("// A list of `T`.") : final_list.index("struct List<T> {")]

list_stage_1 = head_list.replace(header_old, header_new)
list_stage_2 = list_stage_1.replace(
    "// True when the value was stored. A full list stores nothing and says so.",
    grow_function + "// True when the value was stored. A full list stores nothing and says so.",
)
list_stage_3 = final_list

write_all("build/tmp-951/stage_sema_1.txt", stage_1)
write_all("build/tmp-951/stage_sema_2.txt", stage_2)
write_all("build/tmp-951/stage_sema_3.txt", final_sema)
write_all("build/tmp-951/stage_list_1.txt", list_stage_1)
write_all("build/tmp-951/stage_list_2.txt", list_stage_2)
write_all("build/tmp-951/stage_list_3.txt", list_stage_3)
print("stages written")
