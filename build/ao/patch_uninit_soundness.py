import io, os, re

def read(p):
    raw = io.open(p, encoding='utf-8', newline='').read()
    return raw, '\r\n' in raw

def write(p, s, crlf):
    io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)

# ---- Symbol state ----
raw, crlf = read('compiler/include/nirqoba/Sema/SymbolTable.h')
s = raw.replace('\r\n', '\n')
old = '  std::unordered_set<std::string> uninitialized_fields;\n'
assert old in s
s = s.replace(old, old +
 '  // Nested aggregates with some, but not all, fields initialized. Assigning the\n'
 '  // whole field would overwrite the initialized parts without destroying them.\n'
 '  std::unordered_set<std::string> partially_initialized_fields;\n', 1)
m = re.search(r'  void clear_field_uninitialized\([^;]*\);\n', s)
assert m
s = s[:m.end()] + (
 '  void mark_partially_initialized(const std::string& name, const std::string& path);\n'
 '  bool is_partially_initialized(const std::string& name, const std::string& path) const;\n'
 '  void clear_partially_initialized(const std::string& name, const std::string& path);\n'
) + s[m.end():]
write('compiler/include/nirqoba/Sema/SymbolTable.h', s, crlf)

raw, crlf = read('compiler/lib/Sema/SymbolTable.cpp')
s = raw.replace('\r\n', '\n')
anchor = 'void SymbolTable::merge_conditional_ownership('
assert anchor in s
impl = '''void SymbolTable::mark_partially_initialized(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.partially_initialized_fields.insert(path);
      return;
    }
  }
}

bool SymbolTable::is_partially_initialized(const string& name, const string& path) const {
  const Symbol* symbol = lookup(name);
  return symbol &&
         symbol->partially_initialized_fields.find(path) !=
             symbol->partially_initialized_fields.end();
}

void SymbolTable::clear_partially_initialized(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found == scope->end()) continue;
    auto& fields = found->second.partially_initialized_fields;
    for (auto it = fields.begin(); it != fields.end();) {
      if (it->size() >= path.size() && it->compare(0, path.size(), path) == 0)
        it = fields.erase(it);
      else
        ++it;
    }
    return;
  }
}

'''
s = s.replace(anchor, impl + anchor, 1)
write('compiler/lib/Sema/SymbolTable.cpp', s, crlf)

# ---- TypeChecker flag ----
raw, crlf = read('compiler/include/nirqoba/Sema/TypeChecker.h')
s = raw.replace('\r\n', '\n')
m = re.search(r'[ ]*bool checking_soa_column_base_[^;]*;\n', s)
assert m, 'soa flag declaration not found'
s = s[:m.end()] + (
 '  // True while checking the base of a member access, which is not a whole-value\n'
 '  // use of a partially initialized aggregate.\n'
 '  bool checking_aggregate_base_ = false;\n'
) + s[m.end():]
write('compiler/include/nirqoba/Sema/TypeChecker.h', s, crlf)

# ---- Sema ----
p = 'compiler/lib/Sema/TypeChecker.cpp'
raw, crlf = read(p)
s = raw.replace('\r\n', '\n')

helper_anchor = 'bool TypeChecker::field_path(const Expr& expression, string& root,\n'
assert helper_anchor in s
helper = '''// ".inner.data" -> ".inner": the aggregate whose whole-field assignment would
// overwrite the initialized descendant.
static string enclosing_aggregate_path(const string& path) {
  if (path.empty() || path[0] != '.') return {};
  const size_t next = path.find('.', 1);
  return next == string::npos ? string{} : path.substr(0, next);
}

'''
s = s.replace(helper_anchor, helper + helper_anchor, 1)

old = '''  const bool enclosing_soa_column = checking_soa_column_base_;
  checking_soa_column_base_ = expr.base().kind() == Expr::Kind::Index;
  const Type base_type = check_expression(const_cast<Expr&>(expr.base()));
  checking_soa_column_base_ = enclosing_soa_column;'''
new = '''  const bool enclosing_soa_column = checking_soa_column_base_;
  const bool enclosing_aggregate_base = checking_aggregate_base_;
  checking_soa_column_base_ = expr.base().kind() == Expr::Kind::Index;
  checking_aggregate_base_ = true;
  const Type base_type = check_expression(const_cast<Expr&>(expr.base()));
  checking_aggregate_base_ = enclosing_aggregate_base;
  checking_soa_column_base_ = enclosing_soa_column;'''
assert old in s
s = s.replace(old, new, 1)

old = '''        if (symbol->moved) {
          diagnostics_.error(diag::kUseAfterFree, name.location(),
                             "use of '" + name.name() +
                                 "' after its allocation was deallocated");
        }'''
new = '''        if (symbol->moved) {
          diagnostics_.error(diag::kUseAfterFree, name.location(),
                             "use of '" + name.name() +
                                 "' after its allocation was deallocated");
        }
        // A partially initialized aggregate may only be used field by field; copy,
        // move, return, argument passing and other whole-value uses are rejected.
        if (!checking_lvalue_ && !checking_aggregate_base_ &&
            symbol->type.is_struct() && !symbol->uninitialized_fields.empty()) {
          diagnostics_.error(diag::kTypeMismatch, name.location(),
                             "aggregate '" + name.name() +
                                 "' is partially initialized; initialize all of its "
                                 "fields before using it as a whole");
        }'''
assert old in s
s = s.replace(old, new, 1)

# Reject overwriting a nested aggregate that already has initialized fields.
old = '''  string field_owner;
  string field_name;
  const bool assigning_owned_field ='''
new = '''  if (assignment.target().kind() == Expr::Kind::MemberAccess) {
    string target_root;
    string target_path;
    if (field_path(assignment.target(), target_root, target_path) &&
        symbols_.is_partially_initialized(target_root, target_path)) {
      diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                         "cannot overwrite partially initialized aggregate field '" +
                             target_path.substr(1) +
                             "'; initialize its remaining fields instead");
      return;
    }
  }
  string field_owner;
  string field_name;
  const bool assigning_owned_field ='''
assert old in s
s = s.replace(old, new, 1)

old = '''    if (field_path(assignment.target(), field_root, field_target))
      symbols_.clear_field_uninitialized(field_root, field_target);
  }'''
new = '''    if (field_path(assignment.target(), field_root, field_target)) {
      symbols_.clear_field_uninitialized(field_root, field_target);
      const string enclosing = enclosing_aggregate_path(field_target);
      if (!enclosing.empty())
        symbols_.mark_partially_initialized(field_root, enclosing);
      else
        symbols_.clear_partially_initialized(field_root, field_target);
    }
  }'''
assert old in s
s = s.replace(old, new, 1)

old = '''    symbols_.clear_field_moved(field_owner, field_name);
    symbols_.clear_field_uninitialized(field_owner, field_name);
    return;'''
new = '''    symbols_.clear_field_moved(field_owner, field_name);
    symbols_.clear_field_uninitialized(field_owner, field_name);
    const string enclosing = enclosing_aggregate_path(field_name);
    if (!enclosing.empty())
      symbols_.mark_partially_initialized(field_owner, enclosing);
    else
      symbols_.clear_partially_initialized(field_owner, field_name);
    return;'''
assert old in s
s = s.replace(old, new, 1)

write(p, s, crlf)

# ---- Version and docs ----
edit_cmake = [
 ('project(nirqoba VERSION 0.396.0 LANGUAGES C CXX)',
  'project(nirqoba VERSION 0.397.0 LANGUAGES C CXX)'),
 ('set(NIRQOBA_VERSION_LABEL "0.396-beta")',
  'set(NIRQOBA_VERSION_LABEL "0.397-beta")'),
]
raw, crlf = read('CMakeLists.txt')
s = raw.replace('\r\n', '\n')
for old, new in edit_cmake:
    assert old in s
    s = s.replace(old, new, 1)
write('CMakeLists.txt', s, crlf)

raw, crlf = read('docs/VERSION_LOG.md')
s = raw.replace('\r\n', '\n')
section = '''## 0.397-beta - `uninit` soundness guards

Two gaps in the 0.396 partial-initialization support are closed.

A partially initialized aggregate can no longer be used as a whole: copy, move,
return, argument passing and any other whole-value context are rejected with a
diagnostic naming the binding. Member access remains valid (it is what initializes
fields), and assignment targets remain valid.

Overwriting a nested aggregate that already has some fields initialized is rejected
with a precise diagnostic instead of silently leaking the initialized contents.
Per-symbol state now records the enclosing aggregate when a nested field is
initialized (`o.inner.data` records `o.inner`); assigning the whole field checks that
state first. Valid field-by-field initialization of nested aggregates, nested
destruction, shared retain/release and moved-field reinitialization are unchanged.

Remaining Phase 1 gap: native-resource owned fields.

'''
lines = s.split('\n')
for i, line in enumerate(lines):
    if line.startswith('# '):
        lines.insert(i + 1, '\n' + section + '\n')
        break
write('docs/VERSION_LOG.md', '\n'.join(lines), crlf)

raw, crlf = read('docs/memory/management.md')
s = raw.replace('\r\n', '\n').rstrip('\n')
s += '''

## Partial-initialization guards (0.397-beta)

`uninit` keeps its zeroed-slot, field-by-field model, but two unsafe uses are now
rejected at compile time.

- **Whole-value use:** a Name expression naming an aggregate with any uninitialized
  field is rejected unless it is an assignment target or the base of a member access.
  This covers copies, moves, returns, argument passing and other consuming contexts.
- **Partial overwrite:** when a nested field is initialized (`o.inner.data = ...`), the
  enclosing path (`o.inner`) is recorded as partially initialized. Assigning the whole
  field afterwards is rejected, because replacing it would overwrite the initialized
  contents without releasing them. Assigning the remaining fields individually stays
  valid.

Neither guard adds runtime state: both are semantic checks over the existing
per-symbol field sets, and destruction remains the zeroed-slot recursive drop.
'''
write('docs/memory/management.md', s + '\n', crlf)

raw, crlf = read('project_context/Pre-MMM_ROADMAP.md')
s = raw.replace('\r\n', '\n')
old = '''  destruction limited to initialized fields in `0.396-beta`. Resource-domain owned
  fields remain open.'''
new = '''  destruction limited to initialized fields in `0.396-beta`, with whole-value and
  partial-overwrite guards in `0.397-beta`. Resource-domain owned fields remain open.'''
assert old in s
s = s.replace(old, new, 1)
write('project_context/Pre-MMM_ROADMAP.md', s, crlf)

raw, crlf = read('reports/pre-mmm/phase-01.md')
s = raw.replace('\r\n', '\n')
s = s.replace('**Version:** 0.396-beta', '**Version:** 0.397-beta', 1)
old = '''  fields are null (0.396-beta).'''
new = '''  fields are null (0.396-beta). Whole-value uses of a partially initialized aggregate
  are rejected, and overwriting a partially initialized nested aggregate is rejected
  instead of leaking (0.397-beta).'''
assert old in s
s = s.replace(old, new, 1)
old2 = '''- `negative/uninit_requires_var`: `let`/`const` partial aggregates are rejected.'''
new2 = old2 + '''
- `negative/uninit_whole_value_copy`: copying a partial aggregate is rejected.
- `negative/uninit_whole_value_move`: moving a partial owned aggregate is rejected.
- `negative/uninit_whole_value_return`: returning a partial aggregate is rejected.
- `negative/uninit_whole_value_argument`: passing a partial aggregate is rejected.
- `negative/uninit_partial_nested_overwrite`: overwriting a partially initialized
  nested aggregate is rejected.
- `positive/uninit_full_then_copy_ok`: a fully initialized aggregate can be copied
  (shared count 2, value 6).
- `positive/uninit_nested_fieldwise_ok`: nested fields initialized one by one (9).'''
assert old2 in s
s = s.replace(old2, new2, 1)
write('reports/pre-mmm/phase-01.md', s, crlf)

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

positive('uninit_full_then_copy_ok', '''// Once every field is initialized, whole-value copy is valid again.
struct Holder { shared ptr int data; int tag; }
int function main() {
    var h: Holder = uninit;
    h.data = memory.shared_allocate<int>(1);
    *h.data = 4;
    h.tag = 2;
    var b = h;
    print(memory.shared_count(b.data));
    print(*b.data + b.tag);
    return 0;
}
''', ['2', '6'])

positive('uninit_nested_fieldwise_ok', '''// Nested fields may be initialized one by one.
struct Inner { owned ptr int data; int tag; }
struct Outer { Inner inner; int extra; }
int function main() {
    var o: Outer = uninit;
    o.inner.data = memory.allocate<int>(1);
    *o.inner.data = 5;
    o.inner.tag = 3;
    o.extra = 1;
    print(*o.inner.data + o.inner.tag + o.extra);
    return 0;
}
''', ['9'])

negative('uninit_whole_value_copy', '''// Copying a partially initialized aggregate is rejected.
struct Holder { shared ptr int data; int tag; }
int function main() {
    var h: Holder = uninit;
    h.tag = 1;
    var b = h;
    return 0;
}
''', 'is partially initialized; initialize all of its fields')

negative('uninit_whole_value_move', '''// Moving a partially initialized owned aggregate is rejected.
struct Holder { owned ptr int data; int tag; }
int function main() {
    var h: Holder = uninit;
    h.data = memory.allocate<int>(1);
    var b = h;
    return 0;
}
''', 'is partially initialized; initialize all of its fields')

negative('uninit_whole_value_return', '''// Returning a partially initialized aggregate is rejected.
struct Holder { int tag; int other; }
Holder function make() {
    var h: Holder = uninit;
    h.tag = 1;
    return h;
}
int function main() { return 0; }
''', 'is partially initialized; initialize all of its fields')

negative('uninit_whole_value_argument', '''// Passing a partially initialized aggregate is rejected.
struct Holder { shared ptr int data; int tag; }
void function sink(value: Holder) { }
int function main() {
    var h: Holder = uninit;
    h.tag = 1;
    sink(h);
    return 0;
}
''', 'is partially initialized; initialize all of its fields')

negative('uninit_partial_nested_overwrite', '''// Overwriting a partially initialized nested aggregate would leak its fields.
struct Inner { owned ptr int data; int tag; }
struct Outer { Inner inner; int extra; }
int function main() {
    var o: Outer = uninit;
    o.inner.data = memory.allocate<int>(1);
    o.inner = Inner { data: memory.allocate<int>(1), tag: 0 };
    return 0;
}
''', 'cannot overwrite partially initialized aggregate field')

print('uninit soundness guards patched')
