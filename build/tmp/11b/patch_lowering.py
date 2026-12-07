import io


def patch(path, pairs):
    text = io.open(path, newline="", encoding="utf-8").read().replace("\r\n", "\n")
    for old, new in pairs:
        assert text.count(old) == 1, (path, old[:100])
        text = text.replace(old, new, 1)
    io.open(path, "w", newline="", encoding="utf-8").write(text.replace("\n", "\r\n"))


# --- lowering ---------------------------------------------------------------
patch("compiler/lib/Lowering/TirToMlir.cpp", [
    # A set of addresses that name part of an aggregate, not a binding.
    ("""  // The declared field types of every struct in the program. Aggregate layouts in
  // TIR have their pointer ownership erased, so a store through a field address or
  // a collected payload's reference counts are read from here.
  const StructFieldTable* struct_types_ = nullptr;""",
     """  // The declared field types of every struct in the program. Aggregate layouts in
  // TIR have their pointer ownership erased, so a store through a field address or
  // a collected payload's reference counts are read from here.
  const StructFieldTable* struct_types_ = nullptr;
  // Addresses derived from an aggregate: a store through one of them writes a
  // field, which is a different operation from initializing a binding.
  std::unordered_set<int> derived_addresses_;"""),

    # Record them where the address is formed.
    ("""        mlir::Value gep = (base_type.is_pointer() || base_type.is_managed_pointer())""",
     """        if (op.result.is_valid()) derived_addresses_.insert(op.result.id);
        mlir::Value gep = (base_type.is_pointer() || base_type.is_managed_pointer())"""),

    # The protocol, gated on the fact the store carries.
    ("""  // Copying an aggregate retains every shared pointer field it carries, in
  // declaration order. Like destruction this is a plain recursion, not a
  // heap-allocated callable.""",
     """  // Storing a reference into a field is two ownership operations: the value joins
  // the field's ownership, and whatever the field held leaves it. The second half
  // only applies when the destination already held a value - a field of a
  // partially initialized aggregate holds undefined bytes, and releasing those
  // would be a use of uninitialized storage. Sema answers that question, the store
  // carries the answer here.
  void emit_managed_field_store(mlir::Value address, mlir::Value value,
                                bool destination_holds_live_value,
                                mlir::Location loc) {
    if (value) {
      auto retain = ensure_runtime_fn(module_, builder_,
                                      "nrq_memory_shared_retain",
                                      llvm_ptr_type(ctx_), {llvm_ptr_type(ctx_)});
      builder_.create<mlir::LLVM::CallOp>(loc, retain, mlir::ValueRange{value});
    }
    if (!destination_holds_live_value) return;
    auto previous = builder_.create<mlir::LLVM::LoadOp>(
        loc, llvm_ptr_type(ctx_), address);
    previous.setAlignment(8);
    auto release = ensure_runtime_fn(module_, builder_,
                                     "nrq_memory_shared_release",
                                     builder_.getI32Type(),
                                     {llvm_ptr_type(ctx_)});
    builder_.create<mlir::LLVM::CallOp>(loc, release,
                                        mlir::ValueRange{previous.getResult()});
  }

  // Copying an aggregate retains every shared pointer field it carries, in
  // declaration order. Like destruction this is a plain recursion, not a
  // heap-allocated callable."""),

    # Apply it before the store itself.
    ("""        mlir::Value ptr = get(op.lhs);
        mlir::Value val = get(op.operand);
        if (!ptr || !val) return true;
        // A destination no collection can observe needs neither a write barrier""",
     """        mlir::Value ptr = get(op.lhs);
        mlir::Value val = get(op.operand);
        if (!ptr || !val) return true;
        // A shared reference written into an aggregate field: the field takes a
        // count and, when it already held one, releases it.
        if (op.operand.type.is_shared_pointer() &&
            derived_addresses_.count(op.lhs.id) != 0)
          emit_managed_field_store(ptr, val, op.destination_holds_live_value,
                                   loc);
        // A destination no collection can observe needs neither a write barrier"""),
])

# --- runtime ---------------------------------------------------------------
patch("runtime/src/gc.cpp", [
    ("""    if (sweep_cursor.word == 0 && sweep_cursor.mask == 0) {
      const size_t live = page->live_objects;""",
     """    if (sweep_cursor.word == 0 && sweep_cursor.mask == 0) {
      const size_t live = page->live_objects;"""),

    ("""      const bool all_dead = active_collection_is_minor
          ? (live == young && page->marked_objects == 0 &&
             page->born_this_cycle == 0)
          : (page->marked_objects == 0 && page->born_this_cycle == 0);
      if (all_dead) {""",
     """      const bool all_dead = active_collection_is_minor
          ? (live == young && page->marked_objects == 0 &&
             page->born_this_cycle == 0)
          : (page->marked_objects == 0 && page->born_this_cycle == 0);
      // A page that holds a registered payload cannot take the whole-page path:
      // that path retires the page without reading a header, so a reference count
      // registered for one of its objects would never be dropped. Falling through
      // to the per-object sweep is what runs the finalizer for such a page.
      const bool holds_registered_payloads =
          all_dead && page_holds_shared_field_registrations(*page);
      if (all_dead && !holds_registered_payloads) {"""),

    ("""bool sweep_chunk_locked(size_t budget_bytes) {""",
     """// True when a payload with a registered reference-count table lives inside this
// page's bump area. The whole-page reclaim path has to know: it never visits an
// object, so the tables it holds would survive the storage they describe.
bool page_holds_shared_field_registrations(const GcPage& page) {
  SharedFieldRegistrations& registry = shared_field_registrations();
  std::lock_guard<std::mutex> lock(registry.mutex);
  if (registry.fields.empty()) return false;
  const unsigned char* const begin = page.storage;
  const unsigned char* const end = page.storage + page.used;
  for (const auto& entry : registry.fields) {
    const auto* address = static_cast<const unsigned char*>(entry.first);
    if (address >= begin && address < end) return true;
  }
  return false;
}

bool sweep_chunk_locked(size_t budget_bytes) {"""),
])
print("lowering and runtime patched")
