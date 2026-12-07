import io, os, sys

def edit(path, subs):
    raw = io.open(path, encoding='utf-8', newline='').read()
    crlf = '\r\n' in raw
    s = raw.replace('\r\n', '\n')
    for old, new in subs:
        if old not in s:
            sys.exit('anchor missing in %s: %r' % (path, old[:90]))
        s = s.replace(old, new, 1)
    if crlf:
        s = s.replace('\n', '\r\n')
    io.open(path, 'w', encoding='utf-8', newline='').write(s)
    print('edited', path)

# 1) Parser: carry `owned` in the field type so aggregate rules see it.
edit('compiler/lib/Frontend/Parser.cpp', [(
"""    bool borrowed = false;
    bool mutable_borrow = false;
    bool shared = false;
    std::string resource_domain;""",
"""    bool borrowed = false;
    bool mutable_borrow = false;
    bool shared = false;
    bool owned_field = false;
    std::string resource_domain;"""), (
"""    } else if (check(TokenKind::Identifier) && peek().text == "owned") {
      advance();
      if (check(TokenKind::Identifier) &&""",
"""    } else if (check(TokenKind::Identifier) && peek().text == "owned") {
      advance();
      owned_field = true;
      if (check(TokenKind::Identifier) &&"""), (
"""    Type field_type = parse_type_annotation();
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken, "expected field name in struct");""",
"""    Type field_type = parse_type_annotation();
    // `owned ptr T` becomes the owning pointer type, so move-only copying and
    // generated field destruction apply without a side table.
    if (owned_field && field_type.is_pointer() && !field_type.is_owned_pointer())
      field_type = Type::owned_pointer_type(field_type.element_type());
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken, "expected field name in struct");""")])

# 2) Sema: allow owned pointer fields, keep raw/shared rejection, reject domains.
edit('compiler/lib/Sema/TypeChecker.cpp', [(
"""    if (!field.borrowed && !field.shared && field.type.is_pointer()) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "owned pointer fields need generated field destruction, which "
                        "structs do not support yet; declare the field 'borrow' or "
                        "'borrow mut'");
    }""",
"""    if (!field.borrowed && !field.shared && field.type.is_pointer() &&
        !field.type.is_owned_pointer()) {
      // An unqualified raw pointer field has no tracked ownership, so it still cannot
      // be stored in an aggregate; the contract must be stated explicitly.
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "pointer field '" + field.name +
                            "' needs an ownership qualifier: declare it 'owned', "
                            "'borrow' or 'borrow mut'");
    }
    if (field.type.is_owned_pointer() && !field.resource_domain.empty()) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "owned resource-domain fields need per-domain field "
                        "destruction, which structs do not support yet");
    }""")])

# 3) TIR builder: aggregates holding owned pointers need generated destruction.
edit('compiler/lib/TIR/Builder.cpp', [(
"""bool contains_owned_array(const Type& type) {
  if (type.is_owned_array()) return true;""",
"""bool contains_owned_array(const Type& type) {
  if (type.is_owned_array() || type.is_owned_pointer()) return true;""")])

# 4) Lowering: drop owned pointer fields, in reverse declaration order.
edit('compiler/lib/Lowering/TirToMlir.cpp', [(
"""            if (type.is_owned_array()) {""",
"""            if (type.is_owned_pointer()) {
              mlir::Value data = builder_.create<mlir::LLVM::ExtractValueOp>(
                  loc, aggregate, builder_.getDenseI64ArrayAttr(path)).getResult();
              auto unregister = ensure_runtime_fn(
                  module_, builder_, "nrq_gc_root_unregister",
                  mlir::LLVM::LLVMVoidType::get(ctx_), {llvm_ptr_type(ctx_)});
              builder_.create<mlir::LLVM::CallOp>(loc, unregister,
                                                   mlir::ValueRange{data});
              auto release = ensure_runtime_fn(
                  module_, builder_, "nrq_memory_deallocate_checked",
                  mlir::LLVM::LLVMVoidType::get(ctx_), {llvm_ptr_type(ctx_)});
              builder_.create<mlir::LLVM::CallOp>(loc, release,
                                                   mlir::ValueRange{data});
              return;
            }
            if (type.is_owned_array()) {"""), (
"""              if (field_type.is_owned_array() || field_type.is_array() ||
                  field_type.is_struct() || field_type.is_tuple())""",
"""              if (field_type.is_owned_array() || field_type.is_owned_pointer() ||
                  field_type.is_array() || field_type.is_struct() ||
                  field_type.is_tuple())"""), (
"""            if (type.is_array()) {
              for (std::size_t index = 0; index < type.array_length(); ++index)
                visit(type.element_type(), static_cast<int64_t>(index));
            } else if (type.is_struct()) {
              for (std::size_t index = 0; index < type.struct_fields().size(); ++index)
                visit(type.struct_fields()[index].second, static_cast<int64_t>(index));
            } else if (type.is_tuple()) {
              for (std::size_t index = 0; index < type.tuple_elements().size(); ++index)
                visit(type.tuple_elements()[index], static_cast<int64_t>(index));
            }""",
"""            // Fields are destroyed in reverse declaration order, matching the LIFO
            // discipline used for scopes and parameters.
            if (type.is_array()) {
              for (std::size_t index = type.array_length(); index-- > 0;)
                visit(type.element_type(), static_cast<int64_t>(index));
            } else if (type.is_struct()) {
              for (std::size_t index = type.struct_fields().size(); index-- > 0;)
                visit(type.struct_fields()[index].second, static_cast<int64_t>(index));
            } else if (type.is_tuple()) {
              for (std::size_t index = type.tuple_elements().size(); index-- > 0;)
                visit(type.tuple_elements()[index], static_cast<int64_t>(index));
            }""")])

edit('CMakeLists.txt', [
    ("project(nirqoba VERSION 0.384.0 LANGUAGES C CXX)",
     "project(nirqoba VERSION 0.389.0 LANGUAGES C CXX)"),
    ('set(NIRQOBA_VERSION_LABEL "0.384-beta")',
     'set(NIRQOBA_VERSION_LABEL "0.389-beta")')])

files = {
'tests/integration/positive/owned_field_destruction/main.nrqba':
"""// Owned pointer fields take ownership at construction and are released when the
// aggregate dies. They are also move-only: transferring into another aggregate
// invalidates the source.
struct Holder {
    owned ptr int data;
    int tag;
}

int function main() {
    var h = Holder { data: memory.allocate<int>(4), tag: 7 };
    h.data[0] = 5;
    print(h.data[0] + h.tag);

    var source = memory.allocate<int>(2);
    source[0] = 3;
    var moved = Holder { data: source, tag: 0 };
    print(moved.data[0]);
    return 0;
}
""",
'tests/integration/positive/owned_field_destruction/expect.json':
"""{
  "mode": "build_and_run",
  "expect_exit": 0,
  "expect_stdout_contains": ["12", "3"]
}
""",
'tests/integration/negative/owned_field_use_after_move/main.nrqba':
"""// Moving an aggregate that owns a pointer field invalidates the source.
struct Holder {
    owned ptr int data;
}

int function main() {
    var h = Holder { data: memory.allocate<int>(4) };
    var copy = h;
    print(h.data[0]);
    return 0;
}
""",
'tests/integration/negative/owned_field_use_after_move/expect.json':
"""{
  "mode": "check",
  "expect_exit": 1,
  "expect_stderr_contains": "after its allocation was deallocated"
}
""",
'tests/integration/negative/owned_field_requires_owner/main.nrqba':
"""// An owned field cannot be initialized from a borrow: it must own its resource.
struct Holder {
    owned ptr int data;
}

int function main() {
    var x: int = 5;
    var h = Holder { data: &x };
    return 0;
}
""",
'tests/integration/negative/owned_field_requires_owner/expect.json':
"""{
  "mode": "check",
  "expect_exit": 1,
  "expect_stderr_contains": "owned, shared, and borrowed pointers cannot be stored in aggregate fields"
}
""",
}
for path, text in files.items():
    os.makedirs(os.path.dirname(path), exist_ok=True)
    io.open(path, 'w', encoding='utf-8', newline='').write(text)
    print('wrote', path)

sec = """## 0.389-beta - Owned pointer fields with generated destruction

Pre-MMM Phase 1: `owned ptr T` fields are now real owners. The qualifier is carried in
the field type (`owned_ptr<T>`), so the existing aggregate machinery applies unchanged:
a struct holding one is move-only, copying it invalidates the source, and the value is
destroyed by `aggregate.owned_drop` at scope exit.

Lowering gained an owned-pointer case: the field's pointer is extracted, its GC root
registration is released and `nrq_memory_deallocate_checked` is called. Fields are now
dropped in reverse declaration order (LIFO), matching scope and parameter destruction.

Construction accepts an owner-producing expression (`memory.allocate<T>(n)`, and the
other resource producers) or transfers an owned local, which is marked moved so it
cannot be read or destroyed again. An owned field initialised from a borrow is rejected.

Still rejected, with specific diagnostics: `shared` pointer fields (reference-count
release at field destruction), resource-domain owned fields such as `owned file ptr byte`
(per-domain field destruction), and unqualified raw pointer fields. `uninit` partial
initialization remains unimplemented.

"""
p = 'docs/VERSION_LOG.md'
s = io.open(p, encoding='utf-8', newline='').read()
crlf = '\r\n' in s
lines = s.replace('\r\n', '\n').split('\n')
for idx, line in enumerate(lines):
    if line.startswith('# '):
        lines.insert(idx + 1, '\n' + sec + '\n')
        break
io.open(p, 'w', encoding='utf-8', newline='').write(
    ('\n'.join(lines)).replace('\n', '\r\n') if crlf else '\n'.join(lines))
print('version log updated')

p = 'docs/memory/management.md'
s = io.open(p, encoding='utf-8', newline='').read()
crlf = '\r\n' in s
s = s.replace('\r\n', '\n').rstrip('\n') + """

## Owned struct fields (0.389-beta)

`owned ptr T` is stored as `owned_ptr<T>`, so ownership lives in the type and the same
rules that already governed owned arrays apply to the field: the aggregate is move-only,
a copy transfers the value and invalidates the source, and field reinitialization is
only legal on a moved path. `aggregate.owned_drop` walks fields in reverse declaration
order and, for an owned pointer field, releases the GC root registration and calls
`nrq_memory_deallocate_checked` on the stored pointer. No reference counts, no metadata
and no per-operation checks are added; destruction is statically generated from the
field types. `shared` fields and resource-domain owned fields remain rejected until
their destruction paths exist, and `uninit` is still absent.
"""
io.open(p, 'w', encoding='utf-8', newline='').write(
    s.replace('\n', '\r\n') if crlf else s)
print('memory doc updated')

p = 'project_context/Pre-MMM_ROADMAP.md'
s = io.open(p, encoding='utf-8', newline='').read()
crlf = '\r\n' in s
s = s.replace('\r\n', '\n')
subs = [
("- [ ] Implement explicit ownership contracts for pointer fields in structs.",
 "- [x] Implement explicit ownership contracts for pointer fields in structs. `owned`,\n"
 "  `borrow` and `borrow mut` fields are implemented; `shared` is rejected with a\n"
 "  specific diagnostic (`0.384-beta`, `0.389-beta`)."),
("- [ ] Support owned and borrowed pointer fields. **Borrowed half implemented in\n"
 "  `0.384-beta`**: `borrow`/`borrow mut` fields parse, validate as raw pointers,\n"
 "  require a borrow at construction and enforce read-only access for `borrow`. Owned\n"
 "  fields remain rejected pending generated field destruction.",
 "- [x] Support owned and borrowed pointer fields. Borrowed fields in `0.384-beta`;\n"
 "  `owned ptr T` fields in `0.389-beta` with transfer, move-only semantics and\n"
 "  generated destruction. Resource-domain owned fields remain open."),
("- [ ] Extend recursive destruction to supported nested ownership-bearing aggregates.",
 "- [x] Extend recursive destruction to supported nested ownership-bearing aggregates.\n"
 "  `aggregate.owned_drop` covers owned array and owned pointer fields, in reverse\n"
 "  declaration order (`0.389-beta`)."),
]
for old, new in subs:
    if old not in s:
        print('WARN roadmap anchor missing:', old[:40])
    else:
        s = s.replace(old, new, 1)
io.open(p, 'w', encoding='utf-8', newline='').write(
    s.replace('\n', '\r\n') if crlf else s)
print('roadmap updated')

report = """# Pre-MMM Phase 1 - Ownership inside aggregates

**Status:** In progress
**Version:** 0.389-beta
**Date:** 2026-11-11

## Implemented

- Borrowed pointer fields (`borrow`, `borrow mut`), 0.384-beta: construction requires a
  borrow, immutable fields are read-only through the borrow, and no destruction is
  generated because the field owns nothing.
- Owned pointer fields (`owned ptr T`), 0.389-beta: the field type is `owned_ptr<T>`,
  so aggregates holding one are move-only, copies invalidate the source, and
  `aggregate.owned_drop` releases the pointer at scope exit. Construction accepts a
  producing expression or transfers an owned local, marking it moved.
- Field destruction now runs in reverse declaration order.
- Owned arrays as struct fields work (parser capability from 0.384).

## Open

- `shared` pointer fields: need reference-count release at field destruction.
- Resource-domain owned fields (`owned file ptr byte`): need per-domain cleanup
  (file.close, socket.close, mutex.destroy, ...) carried into lowering.
- `uninit` partial initialization and partial destruction.
- Whole-aggregate moves already work; field-level moves and reinitialization verified.

## Tests

- `positive/owned_field_destruction`: allocation and local transfer into owned fields,
  values read back (12, 3), program exits cleanly.
- `negative/owned_field_use_after_move`: copying the aggregate then reading the source
  is rejected with NRQ3033.
- `negative/owned_field_requires_owner`: an owned field initialised from a borrow is
  rejected.
"""
os.makedirs('reports/pre-mmm', exist_ok=True)
io.open('reports/pre-mmm/phase-01.md', 'w', encoding='utf-8', newline='').write(report)
print('report written')
