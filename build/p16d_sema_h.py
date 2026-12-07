import pathlib


def load(path):
    p = pathlib.Path(path)
    raw = p.read_bytes().decode("utf-8")
    return p, raw.replace("\r\n", "\n"), ("\r\n" in raw)


def save(p, t, crlf):
    p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:120])
    return t.replace(old, new)


# ------------------------------------------------------------------ header
p, t, crlf = load("compiler/include/nirqoba/Sema/TypeChecker.h")
t = sub(
    t,
    "  const AsyncInfo* find_async_function(const std::string& name) const;",
    """  const AsyncInfo* find_async_function(const std::string& name) const;
  // An `interface` (or `trait`) declaration: a set of method signatures a type
  // may promise to provide. The order is the vtable's order.
  struct InterfaceInfo {
    std::string name;
    std::vector<const FunctionDecl*> methods;
    std::unordered_map<std::string, size_t> method_index;
    SourceLocation location;
  };
  // One type's implementation of one interface.
  struct ImplInfo {
    std::string interface_name;
    std::string target_name;
    std::unordered_map<std::string, const FunctionDecl*> methods;
  };
  const InterfaceInfo* find_interface(const std::string& name) const;
  // The value an interface is at run time: `{ data_ptr, vtable_ptr }`.
  static Type interface_object_type(const std::string& name);
  const InterfaceInfo* interface_of(const Type& type) const;
  // True when a value of `actual` may stand where `expected` is wanted, either
  // because both are the same interface or because `actual` implements it.
  bool interface_accepts(const Type& expected, const Type& actual) const;""",
)
t = sub(
    t,
    "  void register_async_links(Program& program, bool register_bare);",
    """  void register_async_links(Program& program, bool register_bare);
  // Catalogs every interface (and trait) signature set, then validates each
  // `impl` against it: every method present, matching, and nothing extra.
  void register_interfaces(Program& program);
  void check_impls(Program& program);""",
)
t = sub(
    t,
    "  std::unordered_map<std::string, AsyncInfo> async_functions_;",
    """  std::unordered_map<std::string, AsyncInfo> async_functions_;
  std::unordered_map<std::string, InterfaceInfo> interfaces_;
  std::unordered_map<std::string, ImplInfo> impls_;""",
)
save(p, t, crlf)
print("TypeChecker.h re-applied")

