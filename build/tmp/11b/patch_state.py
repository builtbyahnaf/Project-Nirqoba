import io


def patch(path, pairs):
    text = io.open(path, newline="", encoding="utf-8").read().replace("\r\n", "\n")
    for old, new in pairs:
        assert text.count(old) == 1, (path, old[:100])
        text = text.replace(old, new, 1)
    io.open(path, "w", newline="", encoding="utf-8").write(text.replace("\n", "\r\n"))


# --- 1. AST carries the fact Sema proved about the destination --------------
patch("compiler/include/nirqoba/Frontend/Ast.h", [
    (""" private:
  ExprPtr target_;
  ExprPtr value_;
  std::string cleanup_callee_;
};""",
     """  // Sema's definite-assignment answer about the destination: true when the field
  // this statement writes already held a live value, so releasing the old value is
  // this statement's job. A field of a partially initialized aggregate is not, and
  // neither is one the symbol table never saw written.
  bool destination_holds_live_value() const {
    return destination_holds_live_value_;
  }
  void set_destination_holds_live_value(bool live) {
    destination_holds_live_value_ = live;
  }

 private:
  ExprPtr target_;
  ExprPtr value_;
  std::string cleanup_callee_;
  bool destination_holds_live_value_ = false;
};"""),
])

# --- 2. TIR keeps the fact on the store it belongs to ----------------------
patch("compiler/include/nirqoba/TIR/IR.h", [
    ("""  // Ownership metadata carried by Move/Borrow/Drop operations.
  TransferKind transfer_kind = TransferKind::Local;""",
     """  // Store: true when the destination already held a live value, so the store
  // inherits an obligation to release what was there. False for the first write
  // into a field, where the bytes are undefined and releasing them would be a
  // use of uninitialized storage.
  bool destination_holds_live_value = false;

  // Ownership metadata carried by Move/Borrow/Drop operations.
  TransferKind transfer_kind = TransferKind::Local;"""),
])

# --- 3. TIR builder copies it onto the store -------------------------------
patch("compiler/lib/TIR/Builder.cpp", [
    ("""      store.operand = value;
      store.lhs = slot;
      store.result = slot;
      function.add_operation(std::move(store));""",
     """      store.operand = value;
      store.lhs = slot;
      store.result = slot;
      store.destination_holds_live_value =
          assignment.destination_holds_live_value();
      function.add_operation(std::move(store));"""),
])

# --- 4. Sema answers the question it already tracks ------------------------
patch("compiler/lib/Sema/TypeChecker.cpp", [
    ("""  if (assignment.target().kind() == Expr::Kind::MemberAccess) {
    string target_root;
    string target_path;
    if (field_path(assignment.target(), target_root, target_path) &&
        symbols_.is_partially_initialized(target_root, target_path)) {""",
     """  if (assignment.target().kind() == Expr::Kind::MemberAccess) {
    string live_root;
    string live_path;
    // The destination owns a release only when it already held a value. A field
    // the symbol table still lists as uninitialized has never been written, so
    // the first store into it is an initialization, not an overwrite.
    if (field_path(assignment.target(), live_root, live_path) &&
        !symbols_.field_is_uninitialized(live_root, live_path))
      const_cast<AssignmentStmt&>(assignment).set_destination_holds_live_value(
          true);
    string target_root;
    string target_path;
    if (field_path(assignment.target(), target_root, target_path) &&
        symbols_.is_partially_initialized(target_root, target_path)) {"""),
])
print("ast, tir and sema patched")
