import io, os, sys

def edit(path, subs, count_first=False):
    raw = io.open(path, encoding='utf-8', newline='').read()
    crlf = '\r\n' in raw
    s = raw.replace('\r\n', '\n')
    for old, new in subs:
        if old not in s:
            sys.exit('anchor missing in %s: %r' % (path, old[:80]))
        s = s.replace(old, new, 1)
    if crlf:
        s = s.replace('\n', '\r\n')
    io.open(path, 'w', encoding='utf-8', newline='').write(s)
    print('edited', path)

# 1. Parser: ownership qualifiers before struct field types, same grammar as parameters.
edit('compiler/lib/Frontend/Parser.cpp', [(
"""  vector<Parameter> fields;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    Type field_type = parse_type_annotation();
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken, "expected field name in struct");
      synchronize();
      break;
    }
    Token field_name = advance();
    expect(TokenKind::Semicolon, "after struct field declaration");
    fields.push_back(Parameter{field_name.text, field_type, field_name.location});
  }""",
"""  vector<Parameter> fields;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    // 17.1: fields use the same ownership qualifier grammar as parameters. `owned`
    // takes an optional resource domain; a borrowed field may also name one.
    bool borrowed = false;
    bool mutable_borrow = false;
    bool shared = false;
    std::string resource_domain;
    if (check(TokenKind::Identifier) && peek().text == "borrow") {
      advance();
      borrowed = true;
      if (check(TokenKind::Identifier) && peek().text == "mut") {
        advance();
        mutable_borrow = true;
      }
      if (check(TokenKind::Identifier) &&
          (peek().text == "file" || peek().text == "socket" ||
           peek().text == "mutex" || peek().text == "mapping" ||
           peek().text == "secure"))
        resource_domain = advance().text;
    } else if (check(TokenKind::Identifier) && peek().text == "shared") {
      advance();
      shared = true;
    } else if (check(TokenKind::Identifier) && peek().text == "owned") {
      advance();
      if (check(TokenKind::Identifier) &&
          (peek().text == "file" || peek().text == "socket" ||
           peek().text == "mutex" || peek().text == "mapping" ||
           peek().text == "secure"))
        resource_domain = advance().text;
    }
    Type field_type = parse_type_annotation();
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken, "expected field name in struct");
      synchronize();
      break;
    }
    Token field_name = advance();
    expect(TokenKind::Semicolon, "after struct field declaration");
    fields.push_back(Parameter{field_name.text, field_type, field_name.location,
                               borrowed, mutable_borrow, shared, resource_domain});
  }""")])

# 2. Sema: contract validation and the borrowed-init rule.
edit('compiler/lib/Sema/TypeChecker.cpp', [(
"static bool statement_can_fall_through(const Stmt& stmt);",
"""static bool statement_can_fall_through(const Stmt& stmt);

// 17.1/17.5: validate each field against its declared ownership contract. Owned and
// shared pointer fields still lack generated field destruction, so they are rejected
// with a diagnostic that names the actual missing capability instead of the old
// nested-allocation message.
static void validate_struct_field_contracts(const std::vector<Parameter>& fields,
                                            DiagnosticEngine& diagnostics) {
  for (const Parameter& field : fields) {
    if (field.borrowed && (!field.type.is_pointer() ||
                           field.type.is_owned_pointer() ||
                           field.type.is_managed_pointer())) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "borrowed field '" + field.name +
                            "' must be a raw pointer type");
    }
    if (field.shared) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "shared pointer fields need reference-count release at field "
                        "destruction, which structs do not support yet");
    }
    if (!field.borrowed && !field.shared && field.type.is_pointer()) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "owned pointer fields need generated field destruction, which "
                        "structs do not support yet; declare the field 'borrow' or "
                        "'borrow mut'");
    }
    if (!field.resource_domain.empty() &&
        (!field.type.is_pointer() || field.borrowed))
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "resource domain '" + field.resource_domain +
                            "' requires an owned pointer field");
  }
}

// A borrowed field holds a non-owning reference, so it may only be initialized from a
// borrow. A mutable borrow may receive a mutable borrow; an immutable one may not.
static bool borrowed_field_value_violation(const Parameter& field,
                                           ValueOwnership ownership) {
  if (!field.borrowed) return false;
  if (ownership == ValueOwnership::Borrowed) return false;
  if (field.mutable_borrow && ownership == ValueOwnership::MutableBorrowed) return false;
  return true;
}"""), (
"""  for (const auto& decl : program.structs()) {
    for (const Parameter& field : decl->fields()) {""",
"""  for (const auto& decl : program.structs()) {
    validate_struct_field_contracts(decl->fields(), diagnostics_);
    for (const Parameter& field : decl->fields()) {"""), (
"""    for (const auto& decl : unit->ast->structs()) {
      for (const Parameter& field : decl->fields()) {""",
"""    for (const auto& decl : unit->ast->structs()) {
      validate_struct_field_contracts(decl->fields(), diagnostics_);
      for (const Parameter& field : decl->fields()) {"""), (
"""      if (has_untracked_pointer_ownership(fields[i].type,
                                          expr.positional_inits()[i]->ownership()))
        diagnostics_.error(diag::kTypeMismatch,
                           expr.positional_inits()[i]->location(),
                           "owned, shared, and borrowed pointers cannot be stored in aggregate fields");""",
"""      const ValueOwnership positional_ownership =
          expr.positional_inits()[i]->ownership();
      if (borrowed_field_value_violation(fields[i], positional_ownership)) {
        diagnostics_.error(diag::kTypeMismatch,
                           expr.positional_inits()[i]->location(),
                           "borrowed field '" + fields[i].name +
                               "' must be initialized with a borrow");
      } else if (!fields[i].borrowed &&
                 has_untracked_pointer_ownership(fields[i].type, positional_ownership)) {
        diagnostics_.error(diag::kTypeMismatch,
                           expr.positional_inits()[i]->location(),
                           "owned, shared, and borrowed pointers cannot be stored in aggregate fields");
      }"""), (
"""      if (field_def && has_untracked_pointer_ownership(field_def->type,
                                                       kv.second->ownership()))
        diagnostics_.error(diag::kTypeMismatch, kv.second->location(),
                           "owned, shared, and borrowed pointers cannot be stored in aggregate fields");""",
"""      if (field_def && borrowed_field_value_violation(*field_def,
                                                      kv.second->ownership())) {
        diagnostics_.error(diag::kTypeMismatch, kv.second->location(),
                           "borrowed field '" + field_def->name +
                               "' must be initialized with a borrow");
      } else if (field_def &&
                 !field_def->borrowed &&
                 has_untracked_pointer_ownership(field_def->type,
                                                 kv.second->ownership())) {
        diagnostics_.error(diag::kTypeMismatch, kv.second->location(),
                           "owned, shared, and borrowed pointers cannot be stored in aggregate fields");
      }"""), (
"""  string field_owner;
  string field_name;
  const bool assigning_owned_field =""",
"""  // 17.1: a write through an immutable borrowed field is a mutation of the borrowed
  // owner, so only `borrow mut` fields allow it.
  if (assignment.target().kind() == Expr::Kind::Index) {
    const Expr& index_base =
        static_cast<const IndexExpr&>(assignment.target()).base();
    if (index_base.kind() == Expr::Kind::MemberAccess) {
      const auto& member = static_cast<const MemberAccessExpr&>(index_base);
      if (member.base().type().is_struct()) {
        const StructInfo* info =
            find_struct(member.base().type().struct_name());
        if (info != nullptr) {
          for (const Parameter& candidate : info->fields) {
            if (candidate.name != member.member()) continue;
            if (candidate.borrowed && !candidate.mutable_borrow) {
              diagnostics_.error(diag::kTypeMismatch, assignment.target().location(),
                                 "cannot write through borrowed field '" +
                                     candidate.name + "'; declare it 'borrow mut'");
              return;
            }
          }
        }
      }
    }
  }

  string field_owner;
  string field_name;
  const bool assigning_owned_field =""")])

edit('CMakeLists.txt', [
    ("project(nirqoba VERSION 0.380.0 LANGUAGES C CXX)",
     "project(nirqoba VERSION 0.384.0 LANGUAGES C CXX)"),
    ('set(NIRQOBA_VERSION_LABEL "0.380-beta")',
     'set(NIRQOBA_VERSION_LABEL "0.384-beta")')])

files = {
'tests/integration/positive/borrowed_field_write/main.nrqba':
"""// A `borrow mut` field holds a non-owning reference that may be written through.
struct Doc {
    int tag;
    borrow mut ptr int value;
}

int function main() {
    var x: int = 5;
    var d = Doc { tag: 1, value: &x };
    d.value[0] = 9;
    print(x + d.tag);
    return 0;
}
""",
'tests/integration/positive/borrowed_field_write/expect.json':
"""{
  "mode": "build_and_run",
  "expect_exit": 0,
  "expect_stdout_contains": ["10"]
}
""",
'tests/integration/negative/borrowed_field_write/main.nrqba':
"""// An immutable borrowed field is read-only through the borrow.
struct Doc {
    borrow ptr int value;
}

int function main() {
    var x: int = 5;
    var d = Doc { value: &x };
    d.value[0] = 9;
    return 0;
}
""",
'tests/integration/negative/borrowed_field_write/expect.json':
"""{
  "mode": "check",
  "expect_exit": 1,
  "expect_stderr_contains": "cannot write through borrowed field 'value'; declare it 'borrow mut'"
}
""",
'tests/integration/negative/borrowed_field_non_pointer/main.nrqba':
"""// A borrowed field must reference something; it cannot be a plain value.
struct Doc {
    borrow int value;
}

int function main() {
    return 0;
}
""",
'tests/integration/negative/borrowed_field_non_pointer/expect.json':
"""{
  "mode": "check",
  "expect_exit": 1,
  "expect_stderr_contains": "borrowed field 'value' must be a raw pointer type"
}
""",
}
for path, text in files.items():
    os.makedirs(os.path.dirname(path), exist_ok=True)
    io.open(path, 'w', encoding='utf-8', newline='').write(text)
    print('wrote', path)

sec = """## 0.384-beta - Borrowed pointer fields

First Pre-MMM Phase 1 item: explicit ownership contracts for struct fields. Fields use
the same qualifier grammar as parameters (`borrow`, `borrow mut`, `shared`, `owned` with
an optional resource domain).

`borrow` and `borrow mut` pointer fields are implemented. The parser records the
qualifier on the field, the checker requires a raw pointer type, and construction must
supply a borrow rather than an owned value. Writes through an immutable borrowed field
are rejected; `borrow mut` allows them. Borrowed fields are non-owning, so aggregate
destruction is unchanged and no cleanup is generated for them.

`owned` and `shared` pointer fields are still rejected, now with diagnostics that name
the missing capability (generated field destruction and reference-count release)
instead of the misleading nested-allocation message.

Not implemented: borrowed-field lifetime enforcement across scopes and returns,
`uninit` partial initialization, and owned field destruction.

"""
p = 'docs/VERSION_LOG.md'
s = io.open(p, encoding='utf-8', newline='').read()
crlf = '\r\n' in s
s = s.replace('\r\n', '\n').split('\n')
for idx, line in enumerate(s):
    if line.startswith('# '):
        s.insert(idx + 1, '\n' + sec + '\n')
        break
s = '\n'.join(s)
io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)
print('version log updated')

p = 'docs/memory/management.md'
s = io.open(p, encoding='utf-8', newline='').read()
crlf = '\r\n' in s
s = s.replace('\r\n', '\n').rstrip('\n') + """

## Borrowed struct fields (0.384-beta)

A struct field may be `borrow ptr T` or `borrow mut ptr T`. The qualifier lives on the
field description (the same `Parameter` record used for function parameters), so no
separate field-ownership representation exists. Construction requires a borrow for the
field; an owned value is rejected. Reading through both forms is allowed, writing
through `borrow` is rejected, and `borrow mut` permits writes. Borrowed fields own
nothing, so destruction generates no cleanup for them and no reference counting is
involved. Field lifetimes are not yet checked against the containing value, and `owned`
or `shared` pointer fields remain rejected until field destruction exists.
"""
io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)
print('memory doc updated')

p = 'project_context/Pre-MMM_ROADMAP.md'
s = io.open(p, encoding='utf-8', newline='').read()
crlf = '\r\n' in s
s = s.replace('\r\n', '\n')
old = "- [ ] Support owned and borrowed pointer fields."
new = ("- [ ] Support owned and borrowed pointer fields. **Borrowed half implemented in\n"
       "  `0.384-beta`**: `borrow`/`borrow mut` fields parse, validate as raw pointers,\n"
       "  require a borrow at construction and enforce read-only access for `borrow`. Owned\n"
       "  fields remain rejected pending generated field destruction.")
if old not in s:
    print('WARN roadmap anchor missing')
else:
    s = s.replace(old, new, 1)
    io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)
    print('roadmap updated')
