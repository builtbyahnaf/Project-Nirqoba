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


p, t, crlf = load("compiler/lib/TIR/Builder.cpp")
t = sub(
    t,
    """  // The concrete type's teardown: one call with the object pointer. It is a real
  // function in the module so the table can hold its address, and every table the
  // type appears in shares it.
  auto body = std::make_unique<tir::Function>(symbol, Type::void_type());
  const Type object_pointer = Type::pointer_type(Type::void_type());
  tir::Value self = body->allocate_value(object_pointer);
  body->add_parameter("self", object_pointer, self);
  tir::Op release;
  release.kind = tir::OpKind::Call;
  release.callee = "memory.deallocate";
  release.arguments.push_back(self);
  body->add_operation(std::move(release));""",
    """  // The concrete type's teardown: the fields it owns are released, then the
  // object's own storage. The pointer is typed by the aggregate so the field walk
  // knows what it is releasing. It is a real function in the module so the table
  // can hold its address, and every table the type appears in shares it.
  auto body = std::make_unique<tir::Function>(symbol, Type::void_type());
  const Type typed_pointer =
      Type::pointer_type(entity_type.is_struct() ? entity_type
                                                 : Type::void_type());
  tir::Value self = body->allocate_value(typed_pointer);
  body->add_parameter("self", typed_pointer, self);
  if (entity_type.is_struct()) {
    tir::Op fields;
    fields.kind = tir::OpKind::Call;
    fields.callee = "aggregate.owned_drop";
    fields.arguments.push_back(self);
    body->add_operation(std::move(fields));
  }
  tir::Op release;
  release.kind = tir::OpKind::Call;
  release.callee = "memory.deallocate";
  release.arguments.push_back(self);
  body->add_operation(std::move(release));""",
)
t = sub(
    t,
    """std::string TirBuilder::ensure_drop_function(const Type& concrete_type) {
  const std::string target =
      concrete_type.is_struct() ? concrete_type.struct_name() : concrete_type.to_string();""",
    """std::string TirBuilder::ensure_drop_function(const Type& entity_type) {
  const std::string target = entity_type.is_struct() ? entity_type.struct_name()
                                                     : entity_type.to_string();""",
)
save(p, t, crlf)
print("Builder.cpp")

fixture = pathlib.Path("tests/integration/positive/interface_drop_heap_lifetime")
(fixture / "main.nrqba").write_text(
    """// An object allocated straight into an interface has no binding of its own, so
// the interface owns it: the table's drop entry walks the fields the object owns
// and releases its storage when the interface leaves scope. The owned text is the
// observable, since it is released only by that walk.
struct Holder {
    label: string_owned;
}

interface Sized {
    int function size();
}

impl Sized for Holder {
    int function size() {
        return 42;
    }
}

ptr Holder function make_holder() {
    var holder = memory.allocate<Holder>(sizeof(Holder));
    *holder = Holder { label: "owned" + "-payload" };
    return holder;
}

int function main() {
    let i32 baseline = file.text_live_count();
    {
        let Sized sized = make_holder();
        print(sized.size());
        print(file.text_live_count() > baseline);
    }
    print(file.text_live_count() - baseline);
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
print("fixture")
