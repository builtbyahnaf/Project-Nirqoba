import sys

stage = sys.argv[1]


def rd(p):
    with open(p, newline="", encoding="utf-8") as f:
        return f.read().replace("\r\n", "\n")


def wr(p, s):
    with open(p, "w", newline="", encoding="utf-8") as f:
        f.write(s.replace("\n", "\r\n"))


TIR = "compiler/lib/Lowering/TirToMlir.cpp"
SEMA = "compiler/lib/Sema/TypeChecker.cpp"

# The shared-field store change, undone for the first commit.
SHARED_STORE_NEW = """        // A store into a field that holds a reference count is two ownership
        // operations: the value joins the field's ownership and whatever the field
        // held leaves it. `nullptr` is the case the value's own type cannot announce
        // - it joins nothing - but the destination still holds a count to drop, which
        // is how a program breaks a reference cycle.
        if (shared_field_addresses_.count(op.lhs.id) != 0 &&
            (op.stores_shared_reference || op.destination_holds_live_value))
          emit_managed_field_store(ptr, op.stores_shared_reference ? val : nullptr,
                                   op.destination_holds_live_value, loc);"""

SHARED_STORE_OLD = """        // A shared reference written into an aggregate field: the field takes a
        // count and, when it already held one, releases it.
        if (op.stores_shared_reference &&
            shared_field_addresses_.count(op.lhs.id) != 0)
          emit_managed_field_store(ptr, val, op.destination_holds_live_value,
                                   loc);"""

# The foreign C string binding, undone for the first two commits.
SEMA_FLAG_NEW = """  // A binding of C text borrows a buffer the foreign function owns; it registers
  // no release, so the symbol must not be treated as the buffer's owner.
  bool foreign_c_string_binding = false;
"""
SEMA_FLAG_OLD = ""

SEMA_SYMBOL_NEW = """  if (foreign_c_string_binding) {
    symbol.borrowed = true;
    symbol.owns_allocation = false;
    symbol.cleanup_callee.clear();
    symbol.explicit_borrow = true;
  }
"""
SEMA_SYMBOL_OLD = ""

SEMA_CONVERT_NEW = """      // A C function returning `char*` hands back a NUL-terminated buffer this
      // language did not allocate. Reading it as a `string` borrows the text: the
      // bytes are already the representation a string uses, so nothing is copied,
      // nothing is freed, and the binding lives as long as C keeps the pointer
      // valid. The alternative - owning it - would free memory it never allocated.
      const bool foreign_c_string = [&] {
        if (!annotation.is_string() || annotation.is_owned_string()) return false;
        if (!initializer_type.is_pointer()) return false;
        const Type element = initializer_type.element_type();
        if (!((element.is_integer() && element.bit_width() == 8) ||
              element.is_char())) return false;
        if (declaration.initializer().kind() != Expr::Kind::Call) return false;
        const auto& call =
            static_cast<const CallExpr&>(declaration.initializer());
        const FunctionSignature* signature = find_function(call.callee());
        return signature != nullptr && signature->is_external;
      }();
      if (foreign_c_string) {
        const_cast<Expr&>(declaration.initializer()).set_type(annotation);
        // The value is a view of someone else's buffer, and the ownership travels
        // with it so no stage downstream registers a release.
        const_cast<Expr&>(declaration.initializer())
            .set_ownership(ValueOwnership::Borrowed);
        foreign_c_string_binding = true;
      } else {
        diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                           "cannot initialize '" + declaration.name() + "' of type '" +
                               annotation.to_string() + "' with a value of type '" +
                               initializer_type.to_string() + "'");
      }"""

SEMA_CONVERT_OLD = """      diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                         "cannot initialize '" + declaration.name() + "' of type '" +
                             annotation.to_string() + "' with a value of type '" +
                             initializer_type.to_string() + "'");"""

tir = rd(TIR)
sema = rd(SEMA)

if stage == "1":
    assert SHARED_STORE_NEW in tir
    tir = tir.replace(SHARED_STORE_NEW, SHARED_STORE_OLD)
    assert SEMA_CONVERT_NEW in sema and SEMA_FLAG_NEW in sema and SEMA_SYMBOL_NEW in sema
    sema = sema.replace(SEMA_CONVERT_NEW, SEMA_CONVERT_OLD)
    sema = sema.replace(SEMA_FLAG_NEW, SEMA_FLAG_OLD)
    sema = sema.replace(SEMA_SYMBOL_NEW, SEMA_SYMBOL_OLD)
    wr(TIR, tir)
    wr(SEMA, sema)
    print("stage 1: recursive fields only")
elif stage == "2":
    assert SHARED_STORE_OLD in tir
    tir = tir.replace(SHARED_STORE_OLD, SHARED_STORE_NEW)
    assert SEMA_CONVERT_NEW in sema
    sema = sema.replace(SEMA_CONVERT_NEW, SEMA_CONVERT_OLD)
    sema = sema.replace(SEMA_FLAG_NEW, SEMA_FLAG_OLD)
    sema = sema.replace(SEMA_SYMBOL_NEW, SEMA_SYMBOL_OLD)
    wr(TIR, tir)
    wr(SEMA, sema)
    print("stage 2: adds the shared-field cycle release")
else:
    raise SystemExit("unknown stage")
