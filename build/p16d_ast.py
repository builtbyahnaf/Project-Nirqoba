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


# ---------------------------------------------------------------- Ast.h
p, t, crlf = load("compiler/include/nirqoba/Frontend/Ast.h")
t = sub(
    t,
    "class Program {\n public:",
    """// `impl Shape for Circle { f64 function area() { ... } }`: the methods one type
// provides for one interface. The parser moves the bodies out as ordinary
// functions, the way a class method becomes one, so Sema and lowering see a
// method as a function whose first parameter is the receiver.
class ImplDecl {
 public:
  ImplDecl(std::string interface_name, std::string target_name,
           std::vector<std::unique_ptr<FunctionDecl>> methods,
           SourceLocation location, Visibility visibility = Visibility::Public)
      : interface_name_(std::move(interface_name)),
        target_name_(std::move(target_name)),
        methods_(std::move(methods)),
        location_(std::move(location)),
        visibility_(visibility) {}

  const std::string& interface_name() const { return interface_name_; }
  const std::string& target_name() const { return target_name_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }
  std::vector<std::unique_ptr<FunctionDecl>>& methods() { return methods_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }

 private:
  std::string interface_name_;
  std::string target_name_;
  std::vector<std::unique_ptr<FunctionDecl>> methods_;
  SourceLocation location_;
  Visibility visibility_;
};

class Program {
 public:""",
)
t = sub(
    t,
    "  std::vector<std::unique_ptr<InterfaceDecl>>& interfaces() { return interfaces_; }",
    """  // The method each `impl` provided, as the ordinary function it became.
  struct ImplMethodLink {
    std::string interface_name;
    std::string target_name;
    std::string method_name;
    FunctionDecl* declaration = nullptr;
  };
  std::vector<ImplMethodLink>& impl_methods() { return impl_methods_; }
  const std::vector<ImplMethodLink>& impl_methods() const { return impl_methods_; }

  std::vector<std::unique_ptr<ImplDecl>>& impls() { return impls_; }
  const std::vector<std::unique_ptr<ImplDecl>>& impls() const { return impls_; }

  std::vector<std::unique_ptr<InterfaceDecl>>& interfaces() { return interfaces_; }""",
)
t = sub(
    t,
    "  std::vector<std::unique_ptr<InterfaceDecl>> interfaces_;\n  std::vector<MethodLink> methods_;",
    """  std::vector<std::unique_ptr<InterfaceDecl>> interfaces_;
  std::vector<std::unique_ptr<ImplDecl>> impls_;
  std::vector<ImplMethodLink> impl_methods_;
  std::vector<MethodLink> methods_;""",
)
save(p, t, crlf)
print("Ast.h")

# ---------------------------------------------------------------- Parser.h
p, t, crlf = load("compiler/include/nirqoba/Frontend/Parser.h")
t = sub(
    t,
    "  std::unique_ptr<InterfaceDecl> parse_interface(Visibility visibility);",
    """  std::unique_ptr<InterfaceDecl> parse_interface(Visibility visibility);
  std::unique_ptr<ImplDecl> parse_impl(Visibility visibility);""",
)
save(p, t, crlf)
print("Parser.h")
