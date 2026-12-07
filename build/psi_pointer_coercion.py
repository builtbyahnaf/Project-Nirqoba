import pathlib


def load(path):
    p = pathlib.Path(path)
    raw = p.read_bytes().decode("utf-8")
    return p, raw.replace("\r\n", "\n"), ("\r\n" in raw)


def save(p, t, crlf):
    p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:160])
    return t.replace(old, new)


# ------------------------------------------------------------------ Sema
p, t, crlf = load("compiler/lib/Sema/TypeChecker.cpp")
t = sub(
    t,
    """  // A concrete value stands for its interface when an `impl` exists. The value is
  // addressed, not copied: the interface keeps the object it was made from.
  if (!actual.is_struct()) return false;""",
    """  // A concrete value stands for its interface when an `impl` exists. The value is
  // addressed, not copied: the interface keeps the object it was made from. A
  // pointer to the aggregate is already that address, so it stands for the
  // interface too, and the interface becomes the pointer's owner.
  Type entity = actual;
  if (entity.is_pointer() && !entity.is_c_function_pointer() && entity.depth() == 1 &&
      entity.element_type().is_struct())
    entity = entity.element_type();
  if (!entity.is_struct()) return false;""",
)
t = sub(
    t,
    '  return impls_.count(wanted->name + " for " + actual.struct_name()) != 0;',
    '  return impls_.count(wanted->name + " for " + entity.struct_name()) != 0;',
)
save(p, t, crlf)
print("TypeChecker.cpp")

# ------------------------------------------------------------------ Builder
p, t, crlf = load("compiler/lib/TIR/Builder.cpp")
t = sub(
    t,
    """  const std::string interface_name = interface_name_of(interface_type);
  const std::string target_name =
      concrete_type.is_struct() ? concrete_type.struct_name() : concrete_type.to_string();""",
    """  const std::string interface_name = interface_name_of(interface_type);
  // A pointer to the aggregate is the object's address, so the implementation is
  // the element type's and the pointer is used as the data half unchanged.
  Type entity_type = concrete_type;
  if (entity_type.is_pointer() && !entity_type.is_c_function_pointer() &&
      entity_type.depth() == 1 && entity_type.element_type().is_struct())
    entity_type = entity_type.element_type();
  const std::string target_name =
      entity_type.is_struct() ? entity_type.struct_name() : entity_type.to_string();""",
)
t = sub(
    t,
    "  entries.push_back(ensure_drop_function(concrete_type));",
    "  entries.push_back(ensure_drop_function(entity_type));",
)
save(p, t, crlf)
print("Builder.cpp")

fixture = pathlib.Path("tests/integration/positive/interface_drop_heap_lifetime")
(fixture / "main.nrqba").write_text(
    """// An object allocated straight into an interface has no binding of its own, so
// the interface owns it: the table's drop entry releases it when the interface
// leaves scope.
struct Payload {
    int value;
}

interface Sized {
    int function size();
}

impl Sized for Payload {
    int function size() {
        return 42;
    }
}

int function main() {
    let u64 baseline = memory.profiler.live_bytes();
    {
        let Sized sized = memory.allocate<Payload>(1);
        print(sized.size());
        print(memory.profiler.live_bytes() > baseline);
    }
    print(memory.profiler.live_bytes() > baseline);
    return 0;
}
""",
    encoding="utf-8",
)
(fixture / "expect.json").write_text(
    """{
  "mode": "build_and_run",
  "expect_exit": 0,
  "expect_stdout": "42\\ntrue\\nfalse\\n"
}
""",
    encoding="utf-8",
)
print("fixture")
