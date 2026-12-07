import io, re

p = 'docs/VERSION_LOG.md'
raw = io.open(p, encoding='utf-8', newline='').read()
crlf = '\r\n' in raw
s = raw.replace('\r\n', '\n')

start = s.index('## 0.397-beta')
end = s.index('**Author:**')

block = '''## Version 0.397-beta (working build)

### Summary of Changes (since `0.396-beta`):

*Opened after two soundness fixes to the `uninit` support.*

- **A partially initialized aggregate cannot be used as a whole.** Copying, moving,
  returning, passing it as an argument or consuming it in any other whole-value
  context reports a diagnostic naming the binding. Member access stays valid because
  it is what initializes fields, and assignment targets stay valid.
- **Overwriting a partially initialized nested aggregate is rejected.** Assigning
  `o.inner` after `o.inner.data` was initialized would overwrite the initialized
  contents without releasing them, so the assignment fails with a precise diagnostic.
  Per-symbol state records the enclosing aggregate whenever a nested field is
  initialized.
- **Existing behavior is preserved.** Field-by-field initialization, nested
  destruction, shared retain/release and moved-field reinitialization are unchanged,
  and neither guard adds runtime state.

Still unimplemented: native-resource owned fields.

## Version 0.396-beta (working build)

### Summary of Changes (since `0.391-beta`):

*Opened after the `uninit` partial-initialization slice.*

- **`var h: T = uninit;` declares a partially initialized aggregate.** Both declaration
  forms accept it, an explicit struct annotation is required, and the binding must be
  `var` because otherwise no field could be initialized.
- **Fields are initialized individually.** Each field starts in the moved/not-live
  state the compiler already tracks, so reading it before assignment is rejected with
  NRQ3033. Assigning `h.field` or a nested path clears that field and its subtree.
- **Destruction releases only initialized fields.** The slot is zeroed, so untouched
  owned and shared fields are null and their release is a no-op, while initialized
  fields and nested aggregates drop recursively in reverse declaration order.
- **Moved and reinitialized fields keep their semantics.** An owned field accepts its
  first assignment because reinitialization now allows a field that is either moved or
  not yet initialized.
- **No cost for ordinary aggregates.** Fully initialized structs are unchanged and
  carry no extra runtime state.

Limitation: a partially initialized aggregate is not yet rejected when used as a whole
value; copying, moving, returning or passing one must be avoided until all fields are
assigned. Native-resource fields remain unimplemented.

## Version 0.391-beta (working build)

### Summary of Changes (since `0.390-beta`):

*Opened after the shared pointer field slice.*

- **Sharedness is part of the type.** `shared ptr T` fields resolve to
  `TypeKind::SharedPointer` (`shared_ptr<T>`), so it survives type resolution and
  `aggregate.owned_drop` can see it. The type is an ordinary pointer for dereference,
  printing, equality, sizing, alignment and LLVM lowering.
- **Copy retains.** Copying an aggregate with shared fields emits
  `aggregate.shared_retain`, which calls `nrq_memory_shared_retain` once per shared
  field at any nesting depth. Construction from `memory.shared_allocate` or
  `memory.shared_retain` takes the initial reference without an extra retain.
- **Destruction releases exactly once.** `nrq_memory_shared_release` runs once per
  shared field in reverse declaration order, recursing into nested aggregates.
- **Move transfers references.** A moved aggregate zeroes its source, so no retain is
  emitted and only the destination releases.
- **Ownership is validated.** Shared fields accept only shared values; owned, borrowed
  and plain raw pointers are rejected. Shared-containing aggregates are copyable,
  while aggregates with owned fields keep their move-only rules.
- **Existing pointers and APIs are unchanged.** `memory.shared_*` and ordinary
  pointers behave as before; `shared` locals keep their move-on-copy semantics.

Still unimplemented: `uninit` partial initialization and native-resource owned fields.

## Version 0.390-beta (working build)

### Summary of Changes (since `0.389-beta`):

*Opened after the owned-pointer-field contract landed.*

- **A moved owned field can be reinitialized from a fresh owner.**
  `h.data = memory.allocate<int>(2)` now uses the same raw-to-owned coercion as struct
  construction instead of requiring an existing `owned_ptr<T>` value. The field must
  still be moved on every path and the owner live and mutable.
- **The nested-allocation restriction is narrower.** It now applies only to owned
  arrays whose elements own resources, including through aggregates.
- **Aggregates holding owned pointers can be nested.** A struct field whose type holds
  `owned ptr` fields is accepted, and recursive destruction already drops it; this
  also removes the earlier one-off field-level exemption.

Still unimplemented: `shared` pointer fields, resource-domain owned fields
(`owned file ptr byte` and friends), and `uninit` partial initialization.

## Version 0.389-beta (working build)

### Summary of Changes (since `0.384-beta`):

*Opened after the first Pre-MMM Phase 1 ownership slice.*

- **`owned ptr T` fields are real owners.** The qualifier is carried in the field type
  (`owned_ptr<T>`), so existing aggregate rules apply unchanged: a struct holding one
  is move-only, copying invalidates the source, and the value is destroyed by
  `aggregate.owned_drop` at scope exit.
- **Destruction gained an owned-pointer case.** The field pointer is extracted, its GC
  root registration released and `nrq_memory_deallocate_checked` called. Fields are
  now dropped in reverse declaration order (LIFO), matching scope and parameter
  destruction.
- **Construction accepts an owner-producing expression** (`memory.allocate<T>(n)` and
  the other resource producers) or transfers an owned local, which is marked moved so
  it cannot be read or destroyed again. An owned field initialized from a borrow is
  rejected.
- **Rejections name the missing capability:** `shared` pointer fields (reference-count
  release at field destruction), resource-domain owned fields such as
  `owned file ptr byte` (per-domain field destruction), and unqualified raw pointer
  fields.

Still unimplemented: `uninit` partial initialization.

## Version 0.384-beta (working build)

### Summary of Changes (since `0.380-beta`):

*Opened after the first Pre-MMM Phase 1 item.*

- **Fields use the same ownership grammar as parameters.** `borrow`, `borrow mut`,
  `shared` and `owned` with an optional resource domain are accepted on struct fields.
- **`borrow` and `borrow mut` pointer fields are implemented.** The parser records the
  qualifier on the field, the checker requires a raw pointer type, and construction
  must supply a borrow rather than an owned value. Writes through an immutable
  borrowed field are rejected; `borrow mut` allows them.
- **Borrowed fields are non-owning.** Aggregate destruction is unchanged and no
  cleanup is generated for them.
- **`owned` and `shared` fields are rejected with named diagnostics** that state the
  missing capability (generated field destruction and reference-count release)
  instead of the misleading nested-allocation message.

Not implemented: borrowed-field lifetime enforcement across scopes and returns,
`uninit` partial initialization, and owned field destruction.

## Version 0.380-beta (working build)

### Summary of Changes (since `0.379-beta`):

*Opened after two declaration upgrades.*

- **Type-first declarations and brace initializers.** `Point p = {1, 2};`,
  `ptr int g = NULL;` and `@Nullable ptr int h = NULL;` are accepted. Braces are
  positional or named (`{ x: 1, y: 2 }`) and the declared type supplies the struct;
  `var`/`let` keep their form and gain `var ptr int g = nullptr;`.
- **`NULL` is an alias of `nullptr`.**
- **Declaration detection is by shape.** A statement starting with a type keyword,
  `ptr`, a generic builtin or two identifiers in a row is a declaration; anything else
  stays an expression statement, so no backtracking is needed.
- **Hardening:** a type-first declaration is recognized only when the name is followed
  by `=` (or `;` for the missing-initializer diagnostic), lookahead is bounded by the
  token count, and a brace initializer on a non-struct type reports its own
  diagnostic and recovers at the closing brace.

Still unsupported: call-style construction `Point(1, 2)`, `Point p = {};` with no
initializer list, and uninitialized declarations (`int x;` is an error).

## Version 0.379-beta (working build)

### Summary of Changes (since `0.378-beta`):

*Opened after two upgrades: qualified builtin generic annotations and `@Nullable`
narrowing.*

- **Qualified builtin generic type annotations (17.4).**
- **`@Nullable` pointer bindings (8.7).** Pointers are non-nullable by default;
  initializing one with `nullptr` requires `@Nullable`.
- **Dereference of a nullable pointer needs a proof.** `p is not nullptr` narrows the
  then-branch, `p is nullptr` narrows the else-branch and the code after an early
  exit.
- **Proofs are branch-scoped** and cleared by any assignment.

Not implemented: `@Nullable` on parameters, returns and fields; narrowing through
`&&`, `||`, `while`, ternaries or helper predicates; nullability as part of the type
itself (a nullable and a plain pointer share one TIR type); interpolation.

'''

s = s[:start] + block + s[end:]
io.open(p, 'w', encoding='utf-8', newline='').write(
    s.replace('\n', '\r\n') if crlf else s)

check = io.open(p, encoding='utf-8', newline='').read().replace('\r\n', '\n')
heads = [l for l in check.split('\n') if l.startswith('## Version')]
print('version sections:', len(heads))
print('first five:', heads[:5])
print('multi-blank gaps before sections:',
      len(re.findall(r'\n{3,}## Version', check)))
print('legacy titled headings left:',
      len(re.findall(r'^## 0\.\d+-beta - ', check, flags=re.M)))
