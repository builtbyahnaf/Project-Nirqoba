import pathlib


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:120])
    return t.replace(old, new)


# The return diagnostic names the interface, not its internal object type.
p = pathlib.Path("compiler/lib/Sema/TypeChecker.cpp")
raw = p.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
t = raw.replace("\r\n", "\n")
t = sub(
    t,
    """                       "cannot return '" + value_type.to_string() + "' as '" +
                           current_return_type_.to_string() +
                           "': the interface would refer to an object that dies "
                           "with this function");""",
    """                       "cannot return '" + value_type.to_string() + "' as '" +
                           interface_of(current_return_type_)->name +
                           "': the interface would refer to an object that dies "
                           "with this function");""",
)
p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))
print("message")

p = pathlib.Path("CMakeLists.txt")
raw = p.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
t = raw.replace("\r\n", "\n")
t = sub(t, 'set(NIRQOBA_VERSION_LABEL "0.883-beta")',
        'set(NIRQOBA_VERSION_LABEL "0.891-beta")')
p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))
print("CMakeLists.txt")

entry = """## Version 0.891-beta

### Summary of Changes (since `0.883-beta`)

Release label `0.883-beta` -> `0.891-beta`. Macro Phase 16d delivers interfaces and
dynamic dispatch: a declaration says which methods a type must provide, an `impl`
block provides them, and a call through the interface reaches the right body at run
time through a table. The `NRQ3036` reservation for `interface` and `trait` is gone.

#### Declarations

- `interface Shape { int function area(); }` declares method signatures and no state.
  `trait` declares the same thing under the other spelling.
- `impl Shape for Circle { int function area() { ... } }` implements one interface for
  one struct. Each method becomes an ordinary function `Circle_Shape_area` whose first
  parameter is the receiver, so the body is checked and lowered like any other.
- The methods an impl provides are also the type's own: `circle.area()` resolves
  statically to the same function the table entry points at.

#### Validation

- Every interface method must be implemented, with the same return type and the same
  parameter types; a missing method names the ones the interface declares, and an
  extra method is rejected as not belonging to the interface.
- A type may implement one interface once; a second `impl` of the same pair is a
  duplicate. The target must be a struct and the named interface must exist.
- An interface value is a two-word object: the address of the concrete value and the
  address of its method table. A concrete value stands for an interface it implements
  in a binding, an argument, an assignment, and a `return` of a value already shaped as
  the interface. Returning a concrete local as an interface is rejected: the object
  would die with the returning frame.

#### Dispatch

- A call on an interface value extracts the object pointer and the table pointer, reads
  the entry for the method's declared position, and calls through it with the object
  pointer as the implicit receiver.
- The table is built where the coercion happens: one function pointer per interface
  method, in declaration order. An `impl` that does not exist for the pair is a
  semantic error before lowering is reached.
- Members are addressed by declaration order rather than by name, so two types
  implementing the same interface agree on every index.

#### Tests

- Two types implementing one interface, dispatched through a function parameter.
- A trait implemented for a struct, with the concrete value coerced at the call.
- A local binding coerced to its interface and called through it.
- Rejection of an incomplete impl, a signature mismatch, an unknown method, and a
  concrete value returned as an interface.

---

"""
p = pathlib.Path("docs/VERSION_LOG.md")
raw = p.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
t = raw.replace("\r\n", "\n")
t = sub(t, "## Version 0.883-beta", entry + "## Version 0.883-beta")
p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))
print("docs/VERSION_LOG.md")
