import io, re

p = 'compiler/lib/Sema/TypeChecker.cpp'
raw = io.open(p, encoding='utf-8', newline='').read()
crlf = '\r\n' in raw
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

old = '''  if (uninitialized_declaration && binding_type.is_struct()) {
    if (const StructInfo* info = find_struct(binding_type.struct_name()))
      for (const Parameter& field : info->fields)
        symbols_.mark_field_moved(declaration.name(), field.name);
  }'''
new = '''  if (uninitialized_declaration && binding_type.is_struct()) {
    if (const StructInfo* info = find_struct(binding_type.struct_name())) {
      for (const Parameter& field : info->fields)
        symbols_.mark_field_uninitialized(declaration.name(), field.name);
    } else {
      for (const auto& field : binding_type.struct_fields())
        symbols_.mark_field_uninitialized(declaration.name(), field.first);
    }
  }'''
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

# Reject reads of uninitialized fields next to the existing moved-field check.
pattern = re.compile(
    r'(?P<indent>[ ]*)if \(!checking_lvalue_ && field_path\(expr, root, path\) &&\n'
    r'[ ]*symbols_\.field_is_moved\(root, path\)\) \{\n'
    r'[ ]*diagnostics_\.error\(diag::kUseAfterFree, expr\.location\(\),\n'
    r'[ ]*"use of an aggregate field after it was moved"\);\n'
    r'[ ]*\}')
def add_uninitialized(match):
    block = match.group(0)
    indent = match.group('indent')
    extra = (
        '\n' + indent +
        'string uninitialized_root;\n' + indent +
        'string uninitialized_path;\n' + indent +
        'if (!checking_lvalue_ &&\n' + indent +
        '    field_path(expr, uninitialized_root, uninitialized_path) &&\n' + indent +
        '    symbols_.field_is_uninitialized(uninitialized_root, uninitialized_path)) {\n' + indent +
        '  diagnostics_.error(diag::kUseAfterFree, expr.location(),\n' + indent +
        '                     "read of uninitialized aggregate field \'" +\n' + indent +
        '                         uninitialized_path + "\'");\n' + indent +
        '}')
    return block + extra
s, n = pattern.subn(add_uninitialized, s)
assert n >= 1, n

old = '''  } else if (target_type.is_valid() && value_type.is_valid() && target_type != value_type) {'''
new = '''  } else if (target_type.is_valid() && value_type.is_valid() &&
             target_type != value_type &&
             !(target_type.is_shared_pointer() && value_type.is_pointer() &&
               !value_type.is_shared_pointer() &&
               value_type.element_type() == target_type.element_type())) {'''
assert old in s
s = s.replace(old, new, 1)

io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)

p = 'tests/integration/negative/uninit_read_before_init/expect.json'
raw = io.open(p, encoding='utf-8', newline='').read()
s = raw.replace('use of an aggregate field after it was moved',
                "read of uninitialized aggregate field 'tag'")
io.open(p, 'w', encoding='utf-8', newline='').write(s)
print('remaining uninit fixes applied; read checks:', n)
