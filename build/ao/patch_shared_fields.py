import io, os, re

def read(p):
    raw = io.open(p, encoding='utf-8', newline='').read()
    return raw, '\r\n' in raw

def write(p, s, crlf):
    io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)

def edit(p, pairs, crlf_normalize=True):
    raw, crlf = read(p)
    s = raw.replace('\r\n', '\n') if crlf_normalize else raw
    for old, new in pairs:
        assert old in s, (p, old[:80])
        s = s.replace(old, new, 1)
    write(p, s, crlf if crlf_normalize else False)

# ---- Type system ----
edit('compiler/include/nirqoba/Common/Type.h', [
 ('  OwnedPointer,\n', '  OwnedPointer,\n  SharedPointer,\n'),
 ('  static Type owned_pointer_type(Type element_type);\n',
  '  static Type owned_pointer_type(Type element_type);\n'
  '  static Type shared_pointer_type(Type element_type);\n'),
 ('  bool is_owned_pointer() const { return kind_ == TypeKind::OwnedPointer; }\n',
  '  bool is_owned_pointer() const { return kind_ == TypeKind::OwnedPointer; }\n'
  '  bool is_shared_pointer() const { return kind_ == TypeKind::SharedPointer; }\n'),
 ('    return kind_ == TypeKind::Pointer || kind_ == TypeKind::OwnedPointer;\n',
  '    return kind_ == TypeKind::Pointer || kind_ == TypeKind::OwnedPointer ||\n'
  '           kind_ == TypeKind::SharedPointer;\n'),
])

edit('compiler/lib/Common/Type.cpp', [
 ('''Type Type::array_view_type(Type element_type) {''',
  '''Type Type::shared_pointer_type(Type element_type) {
  Type t(TypeKind::SharedPointer);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::array_view_type(Type element_type) {'''),
 ('''    case TypeKind::OwnedPointer:
      return "owned_ptr<" + element_type().to_string() + ">";''',
  '''    case TypeKind::OwnedPointer:
      return "owned_ptr<" + element_type().to_string() + ">";
    case TypeKind::SharedPointer:
      return "shared_ptr<" + element_type().to_string() + ">";'''),
 ('''    case TypeKind::OwnedPointer:
      return "OP_" + element_type().mangle();''',
  '''    case TypeKind::OwnedPointer:
      return "OP_" + element_type().mangle();
    case TypeKind::SharedPointer:
      return "SP_" + element_type().mangle();'''),
 ('''    case TypeKind::OwnedPointer:
    case TypeKind::ArrayView:''',
  '''    case TypeKind::OwnedPointer:
    case TypeKind::SharedPointer:
    case TypeKind::ArrayView:'''),
])

# ---- Parser: `shared ptr T` field ----
edit('compiler/lib/Frontend/Parser.cpp', [
 ('''    if (owned_field && field_type.is_pointer() && !field_type.is_owned_pointer())
      field_type = Type::owned_pointer_type(field_type.element_type());''',
  '''    if (owned_field && field_type.is_pointer() && !field_type.is_owned_pointer())
      field_type = Type::owned_pointer_type(field_type.element_type());
    // `shared ptr T` becomes the reference-counted pointer type, so copying and
    // destruction can see the field's ownership from the type alone.
    if (shared && field_type.is_pointer() && !field_type.is_shared_pointer())
      field_type = Type::shared_pointer_type(field_type.element_type());'''),
])

# ---- Sema ----
p = 'compiler/lib/Sema/TypeChecker.cpp'
raw, crlf = read(p)
s = raw.replace('\r\n', '\n')

old_contract = '''    if (field.shared) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "shared pointer fields need reference-count release at field "
                        "destruction, which structs do not support yet");
    }'''
new_contract = '''    if (field.shared && !field.type.is_shared_pointer()) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "shared field '" + field.name +
                            "' must be a shared pointer type");
    }'''
assert old_contract in s
s = s.replace(old_contract, new_contract, 1)

old_raw = '''    if (!field.borrowed && !field.shared && field.type.is_pointer() &&
        !field.type.is_owned_pointer()) {'''
new_raw = '''    if (!field.borrowed && !field.shared && field.type.is_pointer() &&
        !field.type.is_owned_pointer() && !field.type.is_shared_pointer()) {'''
assert old_raw in s
s = s.replace(old_raw, new_raw, 1)

helper = '''// True when an aggregate owns reference-counted pointer fields at any depth.
// Shared fields retain on copy and release on destruction, so aggregates holding
// them are copyable rather than move-only.
static bool contains_shared_pointer(const Type& type) {
  if (type.is_shared_pointer()) return true;
  if (type.is_array()) return contains_shared_pointer(type.element_type());
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_shared_pointer(element)) return true;
  }
  if (type.is_struct()) {
    for (const auto& field : type.struct_fields())
      if (contains_shared_pointer(field.second)) return true;
  }
  return false;
}

'''
anchor = '// The nested-allocation restriction applies to owned arrays (and aggregates holding\n'
assert anchor in s
s = s.replace(anchor, helper + anchor, 1)

# Only a shared pointer field accepts a shared value; every other pointer field
# keeps the existing untracked-ownership rejection.
s, n = re.subn(r'(static bool has_untracked_pointer_ownership\([^)]*\)\s*\{)',
               r'\1\n  if (type.is_shared_pointer())\n    return ownership != ValueOwnership::Shared;',
               s, count=1)
assert n == 1

old_pos = '''      if (init_type.is_valid() && init_type != field_type &&
          !(field_type.is_owned_pointer() && init_type.is_pointer() &&
            !init_type.is_owned_pointer() &&
            init_type.element_type() == field_type.element_type())) {'''
new_pos = '''      if (init_type.is_valid() && init_type != field_type &&
          !(field_type.is_owned_pointer() && init_type.is_pointer() &&
            !init_type.is_owned_pointer() &&
            init_type.element_type() == field_type.element_type()) &&
          !(field_type.is_shared_pointer() && init_type.is_pointer() &&
            !init_type.is_shared_pointer() &&
            init_type.element_type() == field_type.element_type())) {'''
assert old_pos in s
s = s.replace(old_pos, new_pos, 1)

old_named = '''      } else if (init_type.is_valid() &&
                 init_type != resolve_aggregate_type(field_def->type) &&
                 !(resolve_aggregate_type(field_def->type).is_owned_pointer() &&
                   init_type.is_pointer() && !init_type.is_owned_pointer() &&
                   init_type.element_type() ==
                       resolve_aggregate_type(field_def->type).element_type())) {'''
new_named = '''      } else if (init_type.is_valid() &&
                 init_type != resolve_aggregate_type(field_def->type) &&
                 !(resolve_aggregate_type(field_def->type).is_owned_pointer() &&
                   init_type.is_pointer() && !init_type.is_owned_pointer() &&
                   init_type.element_type() ==
                       resolve_aggregate_type(field_def->type).element_type()) &&
                 !(resolve_aggregate_type(field_def->type).is_shared_pointer() &&
                   init_type.is_pointer() && !init_type.is_shared_pointer() &&
                   init_type.element_type() ==
                       resolve_aggregate_type(field_def->type).element_type())) {'''
assert old_named in s
s = s.replace(old_named, new_named, 1)

old_decl = '  const uint64_t allocation_id = symbol.allocation_id;\n'
new_decl = '''  if (contains_shared_pointer(binding_type)) {
    symbol.shared_allocation = true;
    if (symbol.cleanup_callee.empty()) symbol.cleanup_callee = "aggregate.owned_drop";
  }
  const uint64_t allocation_id = symbol.allocation_id;
'''
assert old_decl in s
s = s.replace(old_decl, new_decl, 1)

write(p, s, crlf)

# ---- TIR builder ----
edit('compiler/lib/TIR/Builder.cpp', [
 ('void TirBuilder::lower_block(const BlockStmt& block, tir::Function& function) {',
  '''static bool contains_shared_pointer(const Type& type) {
  if (type.is_shared_pointer()) return true;
  if (type.is_array()) return contains_shared_pointer(type.element_type());
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_shared_pointer(element)) return true;
  }
  if (type.is_struct()) {
    for (const auto& field : type.struct_fields())
      if (contains_shared_pointer(field.second)) return true;
  }
  return false;
}

void TirBuilder::lower_block(const BlockStmt& block, tir::Function& function) {'''),
 ('''      scopes_.back().emplace(declaration.name(), slot);
      if (!declaration.cleanup_callee().empty()) {''',
  '''      // Copying an aggregate with shared fields acquires one reference per copied
      // field; a transferring initializer moves them instead and must not retain.
      if (contains_shared_pointer(slot_type) &&
          declaration.initializer().kind() == Expr::Kind::Name &&
          !declaration.initializer().transfers_ownership() &&
          declaration.initializer().ownership() == ValueOwnership::Shared) {
        tir::Op retain;
        retain.kind = tir::OpKind::Call;
        retain.location = declaration.location();
        retain.callee = "aggregate.shared_retain";
        retain.arguments.push_back(initial);
        function.add_operation(std::move(retain));
      }

      scopes_.back().emplace(declaration.name(), slot);
      if (!declaration.cleanup_callee().empty()) {'''),
 ('''      if (!assignment.cleanup_callee().empty()) {
        std::size_t owner_scope''',
  '''      if (contains_shared_pointer(slot.type) &&
          assignment.value().kind() == Expr::Kind::Name &&
          !assignment.value().transfers_ownership() &&
          assignment.value().ownership() == ValueOwnership::Shared) {
        tir::Op retain;
        retain.kind = tir::OpKind::Call;
        retain.location = assignment.location();
        retain.callee = "aggregate.shared_retain";
        retain.arguments.push_back(value);
        function.add_operation(std::move(retain));
      }
      if (!assignment.cleanup_callee().empty()) {
        std::size_t owner_scope'''),
])

# ---- MLIR lowering ----
p = 'compiler/lib/Lowering/TirToMlir.cpp'
raw, crlf = read(p)
s = raw.replace('\r\n', '\n')

helper = '''static bool contains_shared_pointer(const Type& type) {
  if (type.is_shared_pointer()) return true;
  if (type.is_array()) return contains_shared_pointer(type.element_type());
  if (type.is_tuple()) {
    for (const Type& element : type.tuple_elements())
      if (contains_shared_pointer(element)) return true;
  }
  if (type.is_struct()) {
    for (const auto& field : type.struct_fields())
      if (contains_shared_pointer(field.second)) return true;
  }
  return false;
}

'''
anchor = 'static bool borrowed_pointer_parameter_does_not_escape('
assert anchor in s
s = s.replace(anchor, helper + anchor, 1)

old_case = '''            if (type.is_owned_pointer()) {
              mlir::Value data = builder_.create<mlir::LLVM::ExtractValueOp>(
                  loc, aggregate, builder_.getDenseI64ArrayAttr(path)).getResult();'''
new_case = '''            if (type.is_shared_pointer()) {
              mlir::Value data = builder_.create<mlir::LLVM::ExtractValueOp>(
                  loc, aggregate, builder_.getDenseI64ArrayAttr(path)).getResult();
              auto release = ensure_runtime_fn(
                  module_, builder_, "nrq_memory_shared_release",
                  builder_.getI32Type(), {llvm_ptr_type(ctx_)});
              builder_.create<mlir::LLVM::CallOp>(loc, release,
                                                   mlir::ValueRange{data});
              return;
            }
            if (type.is_owned_pointer()) {
              mlir::Value data = builder_.create<mlir::LLVM::ExtractValueOp>(
                  loc, aggregate, builder_.getDenseI64ArrayAttr(path)).getResult();'''
assert old_case in s
s = s.replace(old_case, new_case, 1)

old_visit = '''              if (field_type.is_owned_array() || field_type.is_owned_pointer() ||
                  field_type.is_array() || field_type.is_struct() ||
                  field_type.is_tuple())'''
new_visit = '''              if (field_type.is_owned_array() || field_type.is_owned_pointer() ||
                  field_type.is_shared_pointer() || field_type.is_array() ||
                  field_type.is_struct() || field_type.is_tuple())'''
assert old_visit in s
s = s.replace(old_visit, new_visit, 1)

retain = '''        // Copying an aggregate retains every shared pointer field it carries.
        if (op.callee == "aggregate.shared_retain" && args.size() == 1) {
          std::function<void(const Type&, mlir::Value, std::vector<int64_t>&)> retain_fields;
          retain_fields = [&](const Type& type, mlir::Value aggregate,
                              std::vector<int64_t>& path) {
            if (type.is_shared_pointer()) {
              mlir::Value data = builder_.create<mlir::LLVM::ExtractValueOp>(
                  loc, aggregate, builder_.getDenseI64ArrayAttr(path)).getResult();
              auto retain = ensure_runtime_fn(
                  module_, builder_, "nrq_memory_shared_retain",
                  llvm_ptr_type(ctx_), {llvm_ptr_type(ctx_)});
              builder_.create<mlir::LLVM::CallOp>(loc, retain,
                                                   mlir::ValueRange{data});
              return;
            }
            auto visit = [&](const Type& field_type, int64_t index) {
              path.push_back(index);
              if (field_type.is_shared_pointer() || field_type.is_array() ||
                  field_type.is_struct() || field_type.is_tuple())
                retain_fields(field_type, aggregate, path);
              path.pop_back();
            };
            if (type.is_array()) {
              for (std::size_t index = 0; index < type.array_length(); ++index)
                visit(type.element_type(), static_cast<int64_t>(index));
            } else if (type.is_struct()) {
              for (std::size_t index = 0; index < type.struct_fields().size(); ++index)
                visit(type.struct_fields()[index].second, static_cast<int64_t>(index));
            } else if (type.is_tuple()) {
              for (std::size_t index = 0; index < type.tuple_elements().size(); ++index)
                visit(type.tuple_elements()[index], static_cast<int64_t>(index));
            }
          };
          std::vector<int64_t> path;
          retain_fields(op.arguments[0].type, args[0], path);
          return true;
        }

'''
anchor2 = '''        // Memory allocation is exposed as an integer handle in the language,'''
assert anchor2 in s
s = s.replace(anchor2, retain + anchor2, 1)

write(p, s, crlf)

# ---- Version and docs ----
edit('CMakeLists.txt', [
 ('project(nirqoba VERSION 0.390.0 LANGUAGES C CXX)',
  'project(nirqoba VERSION 0.391.0 LANGUAGES C CXX)'),
 ('set(NIRQOBA_VERSION_LABEL "0.390-beta")',
  'set(NIRQOBA_VERSION_LABEL "0.391-beta")'),
])

raw, crlf = read('docs/VERSION_LOG.md')
s = raw.replace('\r\n', '\n')
section = '''## 0.391-beta - Shared pointer fields

`shared ptr T` struct fields now carry a distinct `TypeKind::SharedPointer`, so
sharedness survives type resolution and is visible to aggregate destruction.

Semantics are retain-on-copy and release-on-destruction. Copying an aggregate that
contains shared fields emits `nrq_memory_shared_retain` for every shared field at any
nesting depth; destroying either binding emits `nrq_memory_shared_release` exactly
once per field, reverse declaration order. An aggregate transferred by move (an
aggregate that also owns resources) zeroes its source, so references move without a
retain and are released only by the destination. Construction from
`memory.shared_allocate`/`memory.shared_retain` acquires the initial reference and is
not retained again.

Shared fields must be initialized from a shared value; owned, borrowed, and plain raw
pointers are rejected. Shared pointer types remain ordinary pointers for dereference,
printing, sizing, and lowering, so ordinary pointers and the existing
`memory.shared_*` APIs are unchanged. Shared-containing aggregates are copyable;
aggregates with owned fields keep their move-only rules.

Remaining Phase 1 gaps: `uninit` partial initialization/destruction and
native-resource owned fields.

'''
lines = s.split('\n')
for i, line in enumerate(lines):
    if line.startswith('# '):
        lines.insert(i + 1, '\n' + section + '\n')
        break
s = '\n'.join(lines)
write('docs/VERSION_LOG.md', s, crlf)

raw, crlf = read('docs/memory/management.md')
s = raw.replace('\r\n', '\n').rstrip('\n')
s += '''

## Shared pointer fields (0.391-beta)

A `shared ptr T` field has the type `shared_ptr<T>` (`TypeKind::SharedPointer`). It is
a full pointer for dereference, printing, size and alignment (one word), and lowering,
but it carries ownership in the type itself, so `aggregate.owned_drop` can see it.

- **Construction** takes the initial reference from `memory.shared_allocate` or
  `memory.shared_retain`; no extra retain is emitted.
- **Copy** of an aggregate with shared fields (`var b = a;` or `b = a;`) emits
  `aggregate.shared_retain`, which calls `nrq_memory_shared_retain` once per shared
  field, including fields nested in structs, tuples and arrays.
- **Move** of an aggregate that also owns resources transfers the references: the
  source is zeroed, no retain is emitted, and only the destination releases.
- **Destruction** calls `nrq_memory_shared_release` once per shared field, in reverse
  declaration order, recursing into nested aggregates.
- Only shared values may initialize a shared field; owned, borrowed and unqualified
  raw pointers are rejected. `shared` locals and parameters keep their existing
  move-on-copy behavior.
'''
write('docs/memory/management.md', s + '\n', crlf)

raw, crlf = read('project_context/Pre-MMM_ROADMAP.md')
s = raw.replace('\r\n', '\n')
old = '''  in `0.390-beta`. Resource-domain owned fields remain open.'''
new = '''  in `0.390-beta`; `shared ptr T` fields with retain-on-copy and
  release-on-destruction in `0.391-beta`. Resource-domain owned fields remain open.'''
assert old in s
s = s.replace(old, new, 1)
write('project_context/Pre-MMM_ROADMAP.md', s, crlf)

raw, crlf = read('reports/pre-mmm/phase-01.md')
s = raw.replace('\r\n', '\n')
s = s.replace('**Version:** 0.390-beta', '**Version:** 0.391-beta', 1)
old = '''- Aggregates that own pointer fields may be nested; recursive destruction drops them,
  and owned arrays whose elements own resources remain rejected (0.390-beta).'''
new = '''- Aggregates that own pointer fields may be nested; recursive destruction drops them,
  and owned arrays whose elements own resources remain rejected (0.390-beta).
- `shared ptr T` fields use `TypeKind::SharedPointer`: construction takes the initial
  reference, copies retain every shared field (`aggregate.shared_retain`), moves
  transfer without retaining, and destruction releases once per field at any nesting
  depth (0.391-beta).'''
assert old in s
s = s.replace(old, new, 1)
old2 = '''  read through the aggregate (10).'''
new2 = '''  read through the aggregate (10).
- `positive/shared_field_copy_scope`: copy, nested field access and reference counts
  across a scope exit (2, 14, 1).
- `positive/shared_field_move_owned`: moving an owning aggregate transfers the shared
  reference without retaining (1).
- `positive/shared_field_construction`: construction from `memory.shared_allocate`
  starts at count 1.'''
assert old2 in s
s = s.replace(old2, new2, 1)
write('reports/pre-mmm/phase-01.md', s, crlf)

# ---- Tests ----
def test(name, body, expected):
    d = 'tests/integration/positive/' + name
    os.makedirs(d, exist_ok=True)
    with io.open(d + '/main.nrqba', 'w', encoding='utf-8', newline='\n') as f:
        f.write(body)
    with io.open(d + '/expect.json', 'w', encoding='utf-8', newline='\n') as f:
        f.write('{\n  "mode": "build_and_run",\n  "expect_exit": 0,\n  "expect_stdout_contains": [')
        f.write(', '.join('"%s"' % e for e in expected))
        f.write(']\n}\n')

test('shared_field_construction', '''// Construction acquires the initial reference; no extra retain.
struct Holder { shared ptr int data; int tag; }
int function main() {
    var h = Holder { data: memory.shared_allocate<int>(2), tag: 4 };
    print(memory.shared_count(h.data));
    print(*h.data + h.tag);
    return 0;
}
''', ['1', '4'])

test('shared_field_copy_scope', '''// Copy retains; scope exit releases; nested fields follow the same rule.
struct Inner { shared ptr int data; }
struct Outer { Inner inner; int tag; }
int function main() {
    var a = Outer { inner: Inner { data: memory.shared_allocate<int>(2) }, tag: 5 };
    *a.inner.data = 9;
    {
        var b = a;
        print(memory.shared_count(b.inner.data));
        print(*b.inner.data + b.tag);
    }
    print(memory.shared_count(a.inner.data));
    return 0;
}
''', ['2', '14', '1'])

test('shared_field_move_owned', '''// A move transfers references: no retain, and only the destination releases.
struct Mixed { owned ptr int buffer; shared ptr int data; }
int function main() {
    var m = Mixed { buffer: memory.allocate<int>(1), data: memory.shared_allocate<int>(1) };
    var n = m;
    print(memory.shared_count(n.data));
    return 0;
}
''', ['1'])

print('shared pointer fields patched')
