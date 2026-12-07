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
    """  if (entity_type.is_struct()) {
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
    """  if (entity_type.is_struct()) {
    // The field walk consumes its argument, and the storage must be freed after the
    // walk reads it, so the address is kept in a slot and reloaded for the free.
    tir::Value slot = body->allocate_value(typed_pointer);
    {
      tir::Op store;
      store.kind = tir::OpKind::Store;
      store.lhs = slot;
      store.operand = self;
      store.result = slot;
      body->add_operation(std::move(store));
    }
    tir::Op fields;
    fields.kind = tir::OpKind::Call;
    fields.callee = "aggregate.owned_drop";
    fields.arguments.push_back(self);
    body->add_operation(std::move(fields));
    tir::Value reloaded = body->allocate_value(typed_pointer);
    {
      tir::Op load;
      load.kind = tir::OpKind::Load;
      load.lhs = slot;
      load.result = reloaded;
      body->add_operation(std::move(load));
    }
    tir::Op release;
    release.kind = tir::OpKind::Call;
    release.callee = "memory.deallocate";
    release.arguments.push_back(reloaded);
    body->add_operation(std::move(release));
  } else {
    tir::Op release;
    release.kind = tir::OpKind::Call;
    release.callee = "memory.deallocate";
    release.arguments.push_back(self);
    body->add_operation(std::move(release));
  }""",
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
    string_owned label;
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
print("fixture")
