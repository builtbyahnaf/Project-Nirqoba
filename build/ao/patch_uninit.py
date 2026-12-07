import io, os

def read(p):
    raw = io.open(p, encoding='utf-8', newline='').read()
    return raw, '\r\n' in raw

def write(p, s, crlf):
    io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)

def edit(p, pairs):
    raw, crlf = read(p)
    s = raw.replace('\r\n', '\n')
    for old, new in pairs:
        assert old in s, (p, old[:100])
        s = s.replace(old, new, 1)
    write(p, s, crlf)

# ---- AST ----
edit('compiler/include/nirqoba/Frontend/Ast.h', [
 ('''  const std::string& struct_name() const { return struct_name_; }
  bool is_positional() const { return is_positional_; }''',
  '''  // `uninit`: zero-initialized aggregate whose fields are assigned individually.
  explicit StructInitExpr(SourceLocation location, std::string struct_name)
      : Expr(Kind::StructInit, std::move(location)), struct_name_(std::move(struct_name)),
        is_positional_(false), is_uninitialized_(true) {}

  const std::string& struct_name() const { return struct_name_; }
  bool is_positional() const { return is_positional_; }
  bool is_uninitialized() const { return is_uninitialized_; }'''),
 ('''  std::vector<ExprPtr> positional_inits_;
  bool is_positional_;
};''',
  '''  std::vector<ExprPtr> positional_inits_;
  bool is_positional_;
  bool is_uninitialized_ = false;
};'''),
])

# ---- Parser ----
edit('compiler/lib/Frontend/Parser.cpp', [
 ('''  ExprPtr initializer;
  if (check(TokenKind::LBrace)) {''',
  '''  ExprPtr initializer;
  if (check(TokenKind::Identifier) && peek().text == "uninit") {
    const Token uninit_token = advance();
    if (!annotation.is_struct())
      error_at(uninit_token.location, diag::kTypeMismatch,
               "'uninit' requires a struct type, not '" + annotation.to_string() + "'");
    initializer = make_unique<StructInitExpr>(uninit_token.location,
                                              annotation.to_string());
  } else if (check(TokenKind::LBrace)) {'''),
 ('''  advance();  // '='
  ExprPtr initializer = parse_expression();
  expect(TokenKind::Semicolon, "after the variable initializer");
  return make_unique<VariableDeclarationStmt>(keyword.location, binding, name.text,''',
  '''  advance();  // '='
  ExprPtr initializer;
  if (check(TokenKind::Identifier) && peek().text == "uninit") {
    const Token uninit_token = advance();
    if (!has_annotation || !annotation.is_struct())
      error_at(uninit_token.location, diag::kTypeMismatch,
               "'uninit' requires an explicit struct type annotation");
    initializer = make_unique<StructInitExpr>(uninit_token.location,
                                              annotation.to_string());
  } else {
    initializer = parse_expression();
  }
  expect(TokenKind::Semicolon, "after the variable initializer");
  return make_unique<VariableDeclarationStmt>(keyword.location, binding, name.text,'''),
])

# ---- SymbolTable: assigning a whole field clears its descendants too ----
edit('compiler/lib/Sema/SymbolTable.cpp', [
 ('''    if (found != scope->end()) {
      found->second.moved_fields.erase(path);
      found->second.definitely_moved_fields.erase(path);
      return;
    }''',
  '''    if (found != scope->end()) {
      auto erase_subtree = [&](std::unordered_set<std::string>& fields) {
        for (auto it = fields.begin(); it != fields.end();) {
          if (it->size() > path.size() &&
              it->compare(0, path.size(), path) == 0 &&
              (*it)[path.size()] == '.')
            it = fields.erase(it);
          else
            ++it;
        }
        fields.erase(path);
      };
      erase_subtree(found->second.moved_fields);
      erase_subtree(found->second.definitely_moved_fields);
      return;
    }'''),
])

# ---- Sema ----
p = 'compiler/lib/Sema/TypeChecker.cpp'
raw, crlf = read(p)
s = raw.replace('\r\n', '\n')

old = '''Type TypeChecker::check_struct_init(StructInitExpr& expr) {'''
new = '''Type TypeChecker::check_struct_init(StructInitExpr& expr) {
  if (expr.is_uninitialized()) {
    if (find_struct(expr.struct_name()) == nullptr) {
      diagnostics_.error(diag::kUnknownType, expr.location(),
                         "unknown struct type '" + expr.struct_name() + "'");
      return Type::error();
    }
    return resolve_aggregate_type(Type::struct_type(expr.struct_name()));
  }'''
assert old in s
s = s.replace(old, new, 1)

old = '  const uint64_t allocation_id = symbol.allocation_id;\n'
new = '''  const bool uninitialized_declaration =
      declaration.initializer().kind() == Expr::Kind::StructInit &&
      static_cast<const StructInitExpr&>(declaration.initializer()).is_uninitialized();
  if (uninitialized_declaration) {
    if (declaration.binding() != BindingKind::Var)
      diagnostics_.error(diag::kImmutableAssignment, declaration.location(),
                         "'uninit' requires a mutable 'var' binding");
    if (binding_type.is_struct() &&
        (contains_owned_array(binding_type) || contains_shared_pointer(binding_type)))
      symbol.cleanup_callee = "aggregate.owned_drop";
  }
  const uint64_t allocation_id = symbol.allocation_id;
'''
assert old in s
s = s.replace(old, new, 1)

old = '''  } else if (transferred_owner) {
    symbols_.mark_allocation_moved(allocation_id);
    symbols_.rebind_pointer(new_name, allocation_id);
  }
'''
new = '''  } else if (transferred_owner) {
    symbols_.mark_allocation_moved(allocation_id);
    symbols_.rebind_pointer(new_name, allocation_id);
  }
  // Every field starts uninitialized: it reads as a moved field until assigned,
  // and the zeroed slot makes destruction of the untouched fields a no-op.
  if (uninitialized_declaration && binding_type.is_struct()) {
    if (const StructInfo* info = find_struct(binding_type.struct_name()))
      for (const Parameter& field : info->fields)
        symbols_.mark_field_moved(declaration.name(), field.name);
  }
'''
assert old in s
s = s.replace(old, new, 1)

old = '''  const Symbol* symbol = find_root_symbol(assignment.target(), symbols_);
  if (assignment.target().kind() == Expr::Kind::Index &&'''
new = '''  // Assigning a field initializes it (or reinitializes a moved field), clearing
  // that field's subtree so later reads are allowed.
  if (assignment.target().kind() == Expr::Kind::MemberAccess) {
    string field_root;
    string field_target;
    if (field_path(assignment.target(), field_root, field_target)) {
      const Symbol* owner_symbol = symbols_.lookup(field_root);
      if (owner_symbol != nullptr && !owner_symbol->moved)
        symbols_.clear_field_moved(field_root, field_target);
    }
  }
  const Symbol* symbol = find_root_symbol(assignment.target(), symbols_);
  if (assignment.target().kind() == Expr::Kind::Index &&'''
assert old in s
s = s.replace(old, new, 1)
write(p, s, crlf)

# ---- TIR ----
edit('compiler/lib/TIR/Builder.cpp', [
 ('''      std::vector<tir::Value> field_vals;
      if (si.is_positional()) {''',
  '''      if (si.is_uninitialized()) {
        // Zero the slot so untouched fields are null and destruction is a no-op.
        tir::Value result = function.allocate_value(struct_type);
        tir::Op zero;
        zero.kind = tir::OpKind::ConstantNull;
        zero.location = si.location();
        zero.result = result;
        function.add_operation(std::move(zero));
        return result;
      }

      std::vector<tir::Value> field_vals;
      if (si.is_positional()) {'''),
])

# ---- Version and docs ----
edit('CMakeLists.txt', [
 ('project(nirqoba VERSION 0.391.0 LANGUAGES C CXX)',
  'project(nirqoba VERSION 0.396.0 LANGUAGES C CXX)'),
 ('set(NIRQOBA_VERSION_LABEL "0.391-beta")',
  'set(NIRQOBA_VERSION_LABEL "0.396-beta")'),
])

raw, crlf = read('docs/VERSION_LOG.md')
s = raw.replace('\r\n', '\n')
section = '''## 0.396-beta - `uninit` partial struct initialization

`var h: T = uninit;` declares a zero-initialized aggregate whose fields are then
assigned individually. Each field starts in the same moved/not-live state the compiler
already tracks for moved fields, so a read before initialization is rejected with
NRQ3033 and `uninit` requires a mutable `var` binding (otherwise no field could be
initialized).

Assignment to `h.field` (or a nested path such as `h.inner.data`) initializes that
field and clears its subtree from the not-live set. The slot itself is zeroed, so
destruction only releases the fields that were actually initialized: untouched owned
and shared fields are null and their release is a no-op, while nested aggregates drop
recursively. Moved and reinitialized fields keep their existing semantics, and fully
initialized aggregates are unchanged with no added runtime state.

Limitation: a partially initialized aggregate must not be used as a whole value
(copied, moved, returned or passed), which is not yet rejected; initialize all fields
before such a use. Native-resource fields remain unimplemented.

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

## Partial initialization with `uninit` (0.396-beta)

`var aggregate: T = uninit;` creates a zero-initialized aggregate and marks every
field as not live, reusing the moved-field state rather than introducing a runtime
mask. Field assignment initializes the field and clears that path (and its
descendants); reading a field before it is initialized is NRQ3033. Destruction runs
the normal recursive `aggregate.owned_drop`, which releases only fields holding a
non-null owner: uninitialized fields are null because the slot was zeroed, so they are
skipped by the runtime without extra checks. Ordinary fully initialized aggregates are
unaffected and carry no additional state.
'''
write('docs/memory/management.md', s + '\n', crlf)

raw, crlf = read('project_context/Pre-MMM_ROADMAP.md')
s = raw.replace('\r\n', '\n')
old = '''  release-on-destruction in `0.391-beta`. Resource-domain owned fields remain open.'''
new = '''  release-on-destruction in `0.391-beta`; `uninit` partial initialization with
  destruction limited to initialized fields in `0.396-beta`. Resource-domain owned
  fields remain open.'''
assert old in s
s = s.replace(old, new, 1)
write('project_context/Pre-MMM_ROADMAP.md', s, crlf)

raw, crlf = read('reports/pre-mmm/phase-01.md')
s = raw.replace('\r\n', '\n')
s = s.replace('**Version:** 0.391-beta', '**Version:** 0.396-beta', 1)
old = '''  depth (0.391-beta).'''
new = '''  depth (0.391-beta).
- `var h: T = uninit;` declares a zero-initialized aggregate, tracks each field as not
  live until assigned, and destroys only initialized fields because untouched fields
  are null (0.396-beta).'''
assert old in s
s = s.replace(old, new, 1)
old2 = '''- `negative/shared_field_requires_shared`: an owned allocation in a shared field is
  rejected.'''
new2 = '''- `negative/shared_field_requires_shared`: an owned allocation in a shared field is
  rejected.
- `positive/uninit_partial_initialization`: fields initialized one at a time, then
  released (9).
- `positive/uninit_nested_cleanup`: nested aggregate assigned as a whole, recursive
  release (8).
- `positive/uninit_moved_field_reinit`: a field initialized, moved out and
  reinitialized (12).
- `negative/uninit_read_before_init`: reading an uninitialized field is NRQ3033.
- `negative/uninit_requires_var`: `let`/`const` partial aggregates are rejected.'''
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

positive('uninit_partial_initialization', '''// Fields are initialized individually after `uninit`.
struct Holder { owned ptr int data; shared ptr int count; int tag; }
int function main() {
    var h: Holder = uninit;
    h.tag = 3;
    h.data = memory.allocate<int>(1);
    *h.data = 4;
    h.count = memory.shared_allocate<int>(1);
    *h.count = 2;
    print(*h.data + *h.count + h.tag);
    return 0;
}
''', ['9'])

positive('uninit_nested_cleanup', '''// A nested aggregate is assigned as a whole and destroyed recursively.
struct Inner { owned ptr int data; }
struct Outer { Inner inner; shared ptr int extra; int tag; }
int function main() {
    var o: Outer = uninit;
    o.inner = Inner { data: memory.allocate<int>(1) };
    *o.inner.data = 5;
    o.extra = memory.shared_allocate<int>(1);
    *o.extra = 2;
    o.tag = 1;
    print(*o.inner.data + *o.extra + o.tag);
    return 0;
}
''', ['8'])

positive('uninit_moved_field_reinit', '''// An initialized field can be moved out and reinitialized.
struct Holder { owned ptr int data; int tag; }
int function main() {
    var h: Holder = uninit;
    h.tag = 1;
    h.data = memory.allocate<int>(1);
    *h.data = 7;
    var moved = h.data;
    h.data = memory.allocate<int>(1);
    *h.data = 4;
    print(*moved + *h.data + h.tag);
    return 0;
}
''', ['12'])

negative('uninit_read_before_init', '''// Reading a field before it is initialized is rejected.
struct Holder { owned ptr int data; int tag; }
int function main() {
    var h: Holder = uninit;
    print(h.tag);
    return 0;
}
''', 'use of an aggregate field after it was moved')

negative('uninit_requires_var', '''// A partial aggregate must be mutable so its fields can be initialized.
struct Holder { owned ptr int data; }
int function main() {
    let h: Holder = uninit;
    return 0;
}
''', "'uninit' requires a mutable 'var' binding")

print('uninit partial initialization patched')
