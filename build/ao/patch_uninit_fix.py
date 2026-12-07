import io, re

def read(p):
    raw = io.open(p, encoding='utf-8', newline='').read()
    return raw, '\r\n' in raw

def write(p, s, crlf):
    io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)

# ---- Symbol state ----
raw, crlf = read('compiler/include/nirqoba/Sema/SymbolTable.h')
s = raw.replace('\r\n', '\n')
old = '  std::unordered_set<std::string> definitely_moved_fields;\n'
assert old in s
s = s.replace(old, old +
 '  // Fields of an aggregate declared with `uninit` that have not been assigned\n'
 '  // yet. Reads are rejected; destruction is safe because the slot is zeroed.\n'
 '  std::unordered_set<std::string> uninitialized_fields;\n', 1)
m = re.search(r'  void clear_field_moved\([^;]*\);\n', s)
assert m
s = s[:m.end()] + (
 '  void mark_field_uninitialized(const std::string& name, const std::string& path);\n'
 '  bool field_is_uninitialized(const std::string& name, const std::string& path) const;\n'
 '  void clear_field_uninitialized(const std::string& name, const std::string& path);\n'
) + s[m.end():]
write('compiler/include/nirqoba/Sema/SymbolTable.h', s, crlf)

raw, crlf = read('compiler/lib/Sema/SymbolTable.cpp')
s = raw.replace('\r\n', '\n')
anchor = 'void SymbolTable::merge_conditional_ownership('
assert anchor in s
impl = '''void SymbolTable::mark_field_uninitialized(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found != scope->end()) {
      found->second.uninitialized_fields.insert(path);
      return;
    }
  }
}

bool SymbolTable::field_is_uninitialized(const string& name, const string& path) const {
  const Symbol* symbol = lookup(name);
  if (!symbol) return false;
  if (symbol->uninitialized_fields.find(path) != symbol->uninitialized_fields.end())
    return true;
  for (const string& pending : symbol->uninitialized_fields)
    if (path.size() > pending.size() &&
        path.compare(0, pending.size(), pending) == 0 &&
        path[pending.size()] == '.') return true;
  return false;
}

void SymbolTable::clear_field_uninitialized(const string& name, const string& path) {
  for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
    auto found = scope->find(name);
    if (found == scope->end()) continue;
    auto& fields = found->second.uninitialized_fields;
    for (auto it = fields.begin(); it != fields.end();) {
      if (it->size() > path.size() && it->compare(0, path.size(), path) == 0 &&
          (*it)[path.size()] == '.')
        it = fields.erase(it);
      else
        ++it;
    }
    fields.erase(path);
    return;
  }
}

'''
s = s.replace(anchor, impl + anchor, 1)
write('compiler/lib/Sema/SymbolTable.cpp', s, crlf)

# ---- Sema ----
p = 'compiler/lib/Sema/TypeChecker.cpp'
raw, crlf = read(p)
s = raw.replace('\r\n', '\n')

old = '''    if (binding_type.is_struct() &&
        (contains_owned_array(binding_type) || contains_shared_pointer(binding_type)))
      symbol.cleanup_callee = "aggregate.owned_drop";'''
new = '''    if (binding_type.is_struct() &&
        (contains_owned_array(binding_type) || contains_shared_pointer(binding_type))) {
      symbol.cleanup_callee = "aggregate.owned_drop";
      symbol.owns_allocation = true;
    }'''
assert old in s
s = s.replace(old, new, 1)

old = '        symbols_.mark_field_moved(declaration.name(), field.name);'
new = '        symbols_.mark_field_uninitialized(declaration.name(), field.name);'
assert old in s
s = s.replace(old, new, 1)

old = '''  // Assigning a field initializes it (or reinitializes a moved field), clearing
  // that field's subtree so later reads are allowed.
  if (assignment.target().kind() == Expr::Kind::MemberAccess) {
    string field_root;
    string field_target;
    if (field_path(assignment.target(), field_root, field_target)) {
      const Symbol* owner_symbol = symbols_.lookup(field_root);
      if (owner_symbol != nullptr && !owner_symbol->moved)
        symbols_.clear_field_moved(field_root, field_target);
    }
  }'''
new = '''  // Assigning a non-owned field initializes it, clearing that field's subtree so
  // later reads are allowed. Owned fields clear this on their reinit path, after
  // the moved/not-yet-initialized precondition has been checked.
  if (assignment.target().kind() == Expr::Kind::MemberAccess &&
      !contains_owned_array(target_type)) {
    string field_root;
    string field_target;
    if (field_path(assignment.target(), field_root, field_target))
      symbols_.clear_field_uninitialized(field_root, field_target);
  }'''
assert old in s
s = s.replace(old, new, 1)

old = '''    if (!symbols_.field_is_definitely_moved(field_owner, field_name)) {'''
new = '''    if (!symbols_.field_is_definitely_moved(field_owner, field_name) &&
        !symbols_.field_is_uninitialized(field_owner, field_name)) {'''
assert old in s
s = s.replace(old, new, 1)

old = '    symbols_.clear_field_moved(field_owner, field_name);\n    return;'
new = ('    symbols_.clear_field_moved(field_owner, field_name);\n'
       '    symbols_.clear_field_uninitialized(field_owner, field_name);\n    return;')
assert old in s
s = s.replace(old, new, 1)

# Reads of uninitialized fields are rejected like reads of moved fields.
old = '''        if (!checking_lvalue_ && field_path(expr, root, path) &&
            symbols_.field_is_moved(root, path)) {
          diagnostics_.error(diag::kUseAfterFree, expr.location(),
                             "use of an aggregate field after it was moved");
        }'''
new = '''        if (!checking_lvalue_ && field_path(expr, root, path) &&
            symbols_.field_is_moved(root, path)) {
          diagnostics_.error(diag::kUseAfterFree, expr.location(),
                             "use of an aggregate field after it was moved");
        }
        string uninitialized_root;
        string uninitialized_path;
        if (!checking_lvalue_ &&
            field_path(expr, uninitialized_root, uninitialized_path) &&
            symbols_.field_is_uninitialized(uninitialized_root, uninitialized_path)) {
          diagnostics_.error(diag::kUseAfterFree, expr.location(),
                             "read of uninitialized aggregate field '" +
                                 uninitialized_path + "'");
        }'''
n = s.count(old)
assert n == 2, n
s = s.replace(old, new)

old = '''  } else if (target_type.is_valid() && value_type.is_valid() && target_type != value_type) {'''
new = '''  } else if (target_type.is_valid() && value_type.is_valid() &&
             target_type != value_type &&
             !(target_type.is_shared_pointer() && value_type.is_pointer() &&
               !value_type.is_shared_pointer() &&
               value_type.element_type() == target_type.element_type())) {'''
assert old in s
s = s.replace(old, new, 1)
write(p, s, crlf)

# ---- Test expectation ----
raw, crlf = read('tests/integration/negative/uninit_read_before_init/expect.json')
s = raw.replace('\r\n', '\n').replace(
    'use of an aggregate field after it was moved',
    "read of uninitialized aggregate field 'tag'")
write('tests/integration/negative/uninit_read_before_init/expect.json', s, crlf)

print('uninit fixes applied')
