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
    """  // Growth. The element is stored through the array's own buffer, so this is a""",
    """  // Live bytes are a snapshot of the allocators, so a program can observe whether
  // a value released the object it owned.
  if (call.callee() == "memory.profiler.live_bytes") {
    if (!call.arguments().empty())
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'memory.profiler.live_bytes' takes no arguments");
    return Type::u64_type();
  }

  // Growth. The element is stored through the array's own buffer, so this is a""",
)
save(p, t, crlf)
print("TypeChecker.cpp")

# ------------------------------------------------------------------ MLIR
p, t, crlf = load("compiler/lib/Lowering/TirToMlir.cpp")
t = sub(
    t,
    """        } else if (callee == "memory.array_live_count") {
          runtime_sym = "nrq_array_live_count";
          runtime_ret_ty = builder_.getI32Type();
          runtime_arg_tys = {};""",
    """        } else if (callee == "memory.array_live_count") {
          runtime_sym = "nrq_array_live_count";
          runtime_ret_ty = builder_.getI32Type();
          runtime_arg_tys = {};
        } else if (callee == "memory.profiler.live_bytes") {
          runtime_sym = "nrq_memory_profiler_get_current_bytes";
          runtime_ret_ty = builder_.getI64Type();
          runtime_arg_tys = {};""",
)
t = sub(
    t,
    '      "memory.profiler.stop", "memory.profiler.capture",',
    '      "memory.profiler.stop", "memory.profiler.capture",\n'
    '      "memory.profiler.live_bytes",',
)
save(p, t, crlf)
print("TirToMlir.cpp")

# ------------------------------------------------------------------ Builder
p, t, crlf = load("compiler/lib/TIR/Builder.cpp")
t = sub(
    t,
    """      // An interface made from an allocated object owns that object: the object has
      // no other binding to release it, so the interface's own table carries the
      // teardown that scope exit invokes.
      if (is_interface_object(slot_type) &&
          declaration.initializer().type().is_pointer() &&
          !declaration.initializer().transfers_ownership()) {""",
    """      // An interface made from an allocated temporary owns that object: no binding
      // names the object, so only the interface can release it. A coercion of a
      // named allocation leaves ownership with that binding, which already frees
      // the object on its own scope exit.
      if (is_interface_object(slot_type) &&
          declaration.initializer().kind() == Expr::Kind::Call &&
          declaration.initializer().type().is_pointer() &&
          declaration.cleanup_callee().empty() &&
          !declaration.initializer().transfers_ownership()) {""",
)
save(p, t, crlf)
print("Builder.cpp")

# ------------------------------------------------------------------ fixtures
pos = pathlib.Path("tests/integration/positive")
fixture = pos / "interface_drop_heap_lifetime"
fixture.mkdir(parents=True, exist_ok=True)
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
    let uint baseline = memory.profiler.live_bytes();
    {
        let Sized sized = memory.allocate<Payload>(1);
        print(sized.size());
        print(memory.profiler.live_bytes() > baseline);
    }
    print(memory.profiler.live_bytes() - baseline);
    return 0;
}
""",
    encoding="utf-8",
)
(fixture / "expect.json").write_text(
    """{
  "mode": "build_and_run",
  "expect_exit": 0,
  "expect_stdout": "42\\ntrue\\n0\\n"
}
""",
    encoding="utf-8",
)

fixture = pos / "interface_dispatch_loop"
fixture.mkdir(parents=True, exist_ok=True)
(fixture / "main.nrqba").write_text(
    """// Repeated coercion dispatches through one table per type, so the loop is a
// multiply and an indirect call rather than a table built on every pass.
struct Counter {
    int base;
}

interface Scale {
    int function scaled();
}

impl Scale for Counter {
    int function scaled() {
        return self.base * 2;
    }
}

int function main() {
    let Counter counter = Counter { base: 3 };
    var total = 0;
    var i = 0;
    while (i < 20000) {
        let Scale scale = counter;
        total = total + scale.scaled();
        i = i + 1;
    }
    print(total);
    return 0;
}
""",
    encoding="utf-8",
)
(fixture / "expect.json").write_text(
    """{
  "mode": "build_and_run",
  "expect_exit": 0,
  "expect_stdout": "120000\\n"
}
""",
    encoding="utf-8",
)
print("fixtures")
