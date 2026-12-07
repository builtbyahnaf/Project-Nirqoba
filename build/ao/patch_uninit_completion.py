import io, os, re, glob

def read(p):
    raw = io.open(p, encoding='utf-8', newline='').read()
    return raw, '\r\n' in raw

def write(p, s, crlf):
    io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)

# ---- TypeChecker header ----
raw, crlf = read('compiler/include/nirqoba/Sema/TypeChecker.h')
s = raw.replace('\r\n', '\n')
m = re.search(r'[ ]*bool field_path\([^;]*\) const;\n', s)
assert m, 'field_path declaration missing'
s = s[:m.end()] + (
 '  // Resolves the struct type at a dotted field path (leading dot allowed).\n'
 '  Type type_at_field_path(const Type& type, const std::string& path) const;\n'
 '  // Records a field assignment and propagates completion to enclosing aggregates\n'
 '  // once every child of an aggregate is initialized.\n'
 '  void mark_field_initialized(const std::string& root, const std::string& path);\n'
) + s[m.end():]
write('compiler/include/nirqoba/Sema/TypeChecker.h', s, crlf)

# ---- TypeChecker implementation ----
p = 'compiler/lib/Sema/TypeChecker.cpp'
raw, crlf = read(p)
s = raw.replace('\r\n', '\n')

anchor = 'const Symbol* TypeChecker::find_borrow_origin(const Expr& expression) const {'
assert anchor in s
impl = '''Type TypeChecker::type_at_field_path(const Type& type, const string& path) const {
  Type current = resolve_aggregate_type(type);
  size_t pos = 0;
  while (pos < path.size()) {
    while (pos < path.size() && path[pos] == '.') ++pos;
    if (pos >= path.size()) break;
    const size_t dot = path.find('.', pos);
    const string segment =
        path.substr(pos, dot == string::npos ? string::npos : dot - pos);
    pos = dot == string::npos ? path.size() : dot;
    if (!current.is_struct()) return Type::error();
    const Type* field_type = nullptr;
    if (const StructInfo* info = find_struct(current.struct_name())) {
      for (const Parameter& field : info->fields)
        if (field.name == segment) field_type = &field.type;
    } else {
      for (const auto& field : current.struct_fields())
        if (field.first == segment) field_type = &field.second;
    }
    if (field_type == nullptr) return Type::error();
    current = resolve_aggregate_type(*field_type);
  }
  return current;
}

void TypeChecker::mark_field_initialized(const string& root, const string& path) {
  symbols_.clear_field_uninitialized(root, path);
  const string enclosing = enclosing_aggregate_path(path);
  if (!enclosing.empty()) symbols_.mark_partially_initialized(root, enclosing);
  else symbols_.clear_partially_initialized(root, path);

  // A nested aggregate is complete once every one of its fields is initialized;
  // completion then propagates outward to its own enclosing aggregate.
  string current = path;
  while (true) {
    const string parent = enclosing_aggregate_path(current);
    if (parent.empty()) break;
    const Symbol* symbol = symbols_.lookup(root);
    if (symbol == nullptr) break;
    const Type parent_type = type_at_field_path(symbol->type, parent);
    if (!parent_type.is_struct()) break;
    vector<string> child_names;
    if (const StructInfo* info = find_struct(parent_type.struct_name())) {
      for (const Parameter& field : info->fields) child_names.push_back(field.name);
    } else {
      for (const auto& field : parent_type.struct_fields())
        child_names.push_back(field.first);
    }
    if (child_names.empty()) break;
    bool complete = true;
    for (const string& child : child_names) {
      if (symbols_.field_is_uninitialized(root, parent + "." + child)) {
        complete = false;
        break;
      }
    }
    if (!complete) break;
    symbols_.clear_field_uninitialized(root, parent);
    const string grandparent = enclosing_aggregate_path(parent);
    if (!grandparent.empty())
      symbols_.mark_partially_initialized(root, grandparent);
    current = parent;
  }
}

'''
s = s.replace(anchor, impl + anchor, 1)

old = '''    if (field_path(assignment.target(), field_root, field_target)) {
      symbols_.clear_field_uninitialized(field_root, field_target);
      const string enclosing = enclosing_aggregate_path(field_target);
      if (!enclosing.empty())
        symbols_.mark_partially_initialized(field_root, enclosing);
      else
        symbols_.clear_partially_initialized(field_root, field_target);
    }'''
new = '''    if (field_path(assignment.target(), field_root, field_target))
      mark_field_initialized(field_root, field_target);'''
assert old in s
s = s.replace(old, new, 1)

old = '''    symbols_.clear_field_moved(field_owner, field_name);
    symbols_.clear_field_uninitialized(field_owner, field_name);
    const string enclosing = enclosing_aggregate_path(field_name);
    if (!enclosing.empty())
      symbols_.mark_partially_initialized(field_owner, enclosing);
    else
      symbols_.clear_partially_initialized(field_owner, field_name);
    return;'''
new = '''    symbols_.clear_field_moved(field_owner, field_name);
    mark_field_initialized(field_owner, field_name);
    return;'''
assert old in s
s = s.replace(old, new, 1)

# Whole-value copies of a completed shared aggregate carry shared ownership.
old = '''    if (contains_owned_array(field_type))
      expr.set_ownership(ValueOwnership::Owned);'''
new = '''    if (contains_owned_array(field_type))
      expr.set_ownership(ValueOwnership::Owned);
    else if (contains_shared_pointer(field_type))
      expr.set_ownership(ValueOwnership::Shared);'''
assert old in s
s = s.replace(old, new, 1)

old = '''        if (contains_owned_array(field_type))
          expr.set_ownership(ValueOwnership::Owned);'''
new = '''        if (contains_owned_array(field_type))
          expr.set_ownership(ValueOwnership::Owned);
        else if (contains_shared_pointer(field_type))
          expr.set_ownership(ValueOwnership::Shared);'''
assert old in s
s = s.replace(old, new, 1)
write(p, s, crlf)

# ---- TIR builder: retain on member-access aggregate copies too ----
p = 'compiler/lib/TIR/Builder.cpp'
raw, crlf = read(p)
s = raw.replace('\r\n', '\n')

old = '''      if (contains_shared_pointer(slot_type) &&
          declaration.initializer().kind() == Expr::Kind::Name &&
          !declaration.initializer().transfers_ownership() &&
          declaration.initializer().ownership() == ValueOwnership::Shared) {'''
new = '''      const Expr& copy_source = declaration.initializer();
      const bool copies_shared_aggregate =
          copy_source.kind() == Expr::Kind::MemberAccess ||
          (copy_source.kind() == Expr::Kind::Name &&
           copy_source.ownership() == ValueOwnership::Shared);
      if (contains_shared_pointer(slot_type) && copies_shared_aggregate &&
          !copy_source.transfers_ownership()) {'''
assert old in s
s = s.replace(old, new, 1)

old = '''      if (contains_shared_pointer(slot.type) &&
          assignment.value().kind() == Expr::Kind::Name &&
          !assignment.value().transfers_ownership() &&
          assignment.value().ownership() == ValueOwnership::Shared) {'''
new = '''      const Expr& copy_source = assignment.value();
      const bool copies_shared_aggregate =
          copy_source.kind() == Expr::Kind::MemberAccess ||
          (copy_source.kind() == Expr::Kind::Name &&
           copy_source.ownership() == ValueOwnership::Shared);
      if (contains_shared_pointer(slot.type) && copies_shared_aggregate &&
          !copy_source.transfers_ownership()) {'''
assert old in s
s = s.replace(old, new, 1)
write(p, s, crlf)

# ---- Version ----
raw, crlf = read('CMakeLists.txt')
s = raw.replace('\r\n', '\n')
for old, new in [
    ('project(nirqoba VERSION 0.397.0 LANGUAGES C CXX)',
     'project(nirqoba VERSION 0.398.0 LANGUAGES C CXX)'),
    ('set(NIRQOBA_VERSION_LABEL "0.397-beta")',
     'set(NIRQOBA_VERSION_LABEL "0.398-beta")')]:
    assert old in s
    s = s.replace(old, new, 1)
write('CMakeLists.txt', s, crlf)

# ---- Version log (0.378 format) ----
raw, crlf = read('docs/VERSION_LOG.md')
s = raw.replace('\r\n', '\n')
section = '''## Version 0.398-beta (working build)

### Summary of Changes (since `0.397-beta`):

*Opened after initialization completion propagates through nested aggregates.*

- **A completed nested aggregate counts as initialized.** When every field of a nested
  aggregate has been assigned individually, the enclosing path is cleared from the
  uninitialized set, so whole-value reads and copies of the nested aggregate are
  allowed again.
- **Completion propagates to enclosing aggregates.** The same check then runs on the
  parent path, so a fully initialized `Outer` becomes usable as a whole even though its
  nested field was filled in field by field.
- **Completed aggregates participate in the existing ownership rules.** Whole-value
  copies of a completed nested aggregate retain its shared fields, and whole-value
  moves of an owned nested aggregate transfer them without retaining.
- **The guards are unchanged for incomplete aggregates.** Partially initialized
  whole-value use, reads of uninitialized fields and whole-field overwrites of
  aggregates initialized field by field remain rejected.

Still unimplemented: native-resource owned fields.

'''
idx = s.index('## Version 0.397-beta')
s = s[:idx] + section + s[idx:]
write('docs/VERSION_LOG.md', s, crlf)

# ---- Memory documentation ----
raw, crlf = read('docs/memory/management.md')
s = raw.replace('\r\n', '\n').rstrip('\n')
s += '''

## Initialization completion (0.398-beta)

Field-by-field initialization now completes a nested aggregate. After each field
assignment the checker tests whether every child of the enclosing aggregate is
initialized; when it is, the enclosing path leaves the uninitialized set and the test
repeats for its own parent. A completed nested aggregate can therefore be read or
copied as a whole, and a parent whose fields were all completed that way can be used
as a whole as well.

Completion feeds the existing ownership paths rather than adding new ones: copying a
completed aggregate with shared fields retains them, and moving a completed aggregate
with owned fields transfers them. Aggregates that are still incomplete keep every
guard: whole-value use, reads of uninitialized fields and whole-field overwrites stay
rejected.
'''
write('docs/memory/management.md', s + '\n', crlf)

# ---- Roadmap ----
raw, crlf = read('project_context/Pre-MMM_ROADMAP.md')
s = raw.replace('\r\n', '\n')
old = '''  partial-overwrite guards in `0.397-beta`. Resource-domain owned
  fields remain open.'''
new = '''  partial-overwrite guards in `0.397-beta`, and nested completion propagation in
  `0.398-beta`. Resource-domain owned fields remain open.'''
assert old in s, 'roadmap anchor missing'
s = s.replace(old, new, 1)
write('project_context/Pre-MMM_ROADMAP.md', s, crlf)

# ---- Phase report ----
raw, crlf = read('reports/pre-mmm/phase-01.md')
s = raw.replace('\r\n', '\n')
s = s.replace('**Version:** 0.397-beta', '**Version:** 0.398-beta', 1)
old = '''  are rejected, and overwriting a partially initialized nested aggregate is rejected
  instead of leaking (0.397-beta).'''
new = '''  are rejected, and overwriting a partially initialized nested aggregate is rejected
  instead of leaking (0.397-beta). A nested aggregate whose fields are all initialized
  is recognized as complete, and completion propagates to its enclosing aggregate, so
  whole-value reads, copies and moves become valid again (0.398-beta).'''
assert old in s, 'phase report anchor missing'
s = s.replace(old, new, 1)
old2 = '''- `positive/uninit_nested_fieldwise_ok`: nested fields initialized one by one (9).'''
new2 = old2 + '''
- `positive/uninit_nested_complete_copy`: completed nested aggregate copied as a whole
  (shared count 2, value 8).
- `positive/uninit_nested_complete_parent`: completed parent copied as a whole
  (shared count 2, value 8).
- `positive/uninit_nested_complete_move`: completed owned nested aggregate moved out
  (11).
- `negative/uninit_nested_incomplete_copy`: an incomplete nested aggregate cannot be
  copied.
- `negative/uninit_parent_incomplete_copy`: a parent with one field still
  uninitialized cannot be copied.'''
assert old2 in s, 'test list anchor missing'
s = s.replace(old2, new2, 1)
write('reports/pre-mmm/phase-01.md', s, crlf)

# ---- Progress records, if a progress file exists ----
for path in glob.glob('project_context/*') + glob.glob('reports/**/*', recursive=True):
    name = os.path.basename(path).lower()
    if 'progress' not in name or not path.lower().endswith('.md'):
        continue
    raw, crlf = read(path)
    if '0.398-beta' in raw:
        continue
    s = raw.replace('\r\n', '\n').rstrip('\n')
    s += ('\n\n- 0.398-beta: nested aggregates completed field by field are recognized '
          'as fully initialized, and completion propagates to enclosing aggregates.\n')
    write(path, s, crlf)
    print('progress updated:', path)

# ---- Tests ----
def positive(name, body, expected):
    d = 'tests/integration/positive/' + name
    os.makedirs(d, exist_ok=True)
    io.open(d + '/main.nrqba', 'w', encoding='utf-8', newline='\n').write(body)
    io.open(d + '/expect.json', 'w', encoding='utf-8', newline='\n').write(
        '{\n  "mode": "build_and_run",\n  "expect_exit": 0,\n'
        '  "expect_stdout_contains": [' +
        ', '.join('"%s"' % e for e in expected) + ']\n}\n')

def negative(name, body, message):
    d = 'tests/integration/negative/' + name
    os.makedirs(d, exist_ok=True)
    io.open(d + '/main.nrqba', 'w', encoding='utf-8', newline='\n').write(body)
    io.open(d + '/expect.json', 'w', encoding='utf-8', newline='\n').write(
        '{\n  "mode": "check",\n  "expect_exit": 1,\n'
        '  "expect_stderr_contains": "' + message + '"\n}\n')

positive('uninit_nested_complete_copy', '''// A nested aggregate completed field by field can be copied as a whole.
struct Inner { shared ptr int data; int tag; }
struct Outer { Inner inner; int extra; }
int function main() {
    var o: Outer = uninit;
    o.inner.data = memory.shared_allocate<int>(1);
    *o.inner.data = 4;
    o.inner.tag = 3;
    o.extra = 1;
    var copy: Inner = o.inner;
    print(memory.shared_count(copy.data));
    print(*copy.data + copy.tag + o.extra);
    return 0;
}
''', ['2', '8'])

positive('uninit_nested_complete_parent', '''// Completion of the nested field completes the parent as well.
struct Inner { shared ptr int data; int tag; }
struct Outer { Inner inner; int extra; }
int function main() {
    var o: Outer = uninit;
    o.inner.data = memory.shared_allocate<int>(1);
    *o.inner.data = 5;
    o.inner.tag = 2;
    o.extra = 1;
    var p = o;
    print(memory.shared_count(p.inner.data));
    print(*p.inner.data + p.inner.tag + p.extra);
    return 0;
}
''', ['2', '8'])

positive('uninit_nested_complete_move', '''// A completed owned nested aggregate moves as a whole.
struct Inner { owned ptr int data; int tag; }
struct Outer { Inner inner; int extra; }
int function main() {
    var o: Outer = uninit;
    o.inner.data = memory.allocate<int>(1);
    *o.inner.data = 7;
    o.inner.tag = 3;
    o.extra = 1;
    var moved: Inner = o.inner;
    print(*moved.data + moved.tag + o.extra);
    return 0;
}
''', ['11'])

negative('uninit_nested_incomplete_copy', '''// An incomplete nested aggregate cannot be copied as a whole.
struct Inner { shared ptr int data; int tag; }
struct Outer { Inner inner; int extra; }
int function main() {
    var o: Outer = uninit;
    o.inner.data = memory.shared_allocate<int>(1);
    var copy: Inner = o.inner;
    return 0;
}
''', 'uninitialized aggregate field')

negative('uninit_parent_incomplete_copy', '''// A parent with one field uninitialized cannot be copied as a whole.
struct Inner { shared ptr int data; int tag; }
struct Outer { Inner inner; int extra; }
int function main() {
    var o: Outer = uninit;
    o.inner.data = memory.shared_allocate<int>(1);
    o.inner.tag = 2;
    var p = o;
    return 0;
}
''', 'is partially initialized; initialize all of its fields')

print('uninit completion patched')
