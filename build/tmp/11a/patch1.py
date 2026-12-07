import io

path = "compiler/lib/Lowering/TirToMlir.cpp"
text = io.open(path, newline="", encoding="utf-8").read().replace("\r\n", "\n")


def sub(old, new):
    global text
    assert text.count(old) == 1, old[:100]
    text = text.replace(old, new, 1)


# 1. Offset collector for reference-counted fields, next to the managed one.
sub("""static bool collect_has_managed_reference(const Type& type) {""",
    """// Payload words that hold a reference count rather than a traced edge. The
// collector walks managed references while marking, but a count has to be dropped
// by whoever owns it: an object the collector reclaims is the last owner of its
// shared fields, so the runtime needs their offsets to release them at sweep.
static void collect_shared_reference_offsets(const Type& type, uint64_t base,
                                             std::vector<uint64_t>& offsets) {
  if (type.is_shared_pointer()) {
    offsets.push_back(base);
    return;
  }
  if (type.is_array()) {
    const uint64_t stride = type_size(type.element_type());
    for (std::size_t index = 0; index < type.array_length(); ++index)
      collect_shared_reference_offsets(type.element_type(),
                                       base + index * stride, offsets);
    return;
  }
  if (type.is_struct() || type.is_tuple()) {
    uint64_t field_offset = 0;
    for_each_field_in_layout_order(type, [&](const Type& field_type) {
      const uint64_t alignment = type_alignment(field_type);
      field_offset = (field_offset + alignment - 1) & ~(alignment - 1);
      collect_shared_reference_offsets(field_type, base + field_offset, offsets);
      field_offset += type_size(field_type);
    });
  }
}

static bool collect_has_managed_reference(const Type& type) {""")

# 2. The overwrite protocol, as a translator member next to the aggregate walks.
sub("""  // Copying an aggregate retains every shared pointer field it carries, in
  // declaration order. Like destruction this is a plain recursion, not a
  // heap-allocated callable.""",
    """  // Overwriting a managed field is two ownership operations, not one store: the
  // value already in the field has to be dropped, and the value arriving has to
  // join the field's ownership. Retain runs first so `field = field` stays correct,
  // and both runtime entry points accept null, which is what an uninitialized
  // field holds.
  void emit_managed_field_overwrite(mlir::Value address, mlir::Value value,
                                    const Type& field_type,
                                    mlir::Location loc) {
    if (field_type.is_shared_pointer()) {
      if (value) {
        auto retain = ensure_runtime_fn(
            module_, builder_, "nrq_memory_shared_retain",
            llvm_ptr_type(ctx_), {llvm_ptr_type(ctx_)});
        builder_.create<mlir::LLVM::CallOp>(loc, retain,
                                            mlir::ValueRange{value});
      }
      auto previous = builder_.create<mlir::LLVM::LoadOp>(
          loc, llvm_ptr_type(ctx_), address);
      previous.setAlignment(8);
      auto release = ensure_runtime_fn(
          module_, builder_, "nrq_memory_shared_release",
          builder_.getI32Type(), {llvm_ptr_type(ctx_)});
      builder_.create<mlir::LLVM::CallOp>(loc, release,
                                          mlir::ValueRange{previous.getResult()});
      return;
    }
    if (field_type.is_owned_pointer()) {
      auto previous = builder_.create<mlir::LLVM::LoadOp>(
          loc, llvm_ptr_type(ctx_), address);
      previous.setAlignment(8);
      if (release_payload_has_managed_reference(field_type)) {
        auto unregister = ensure_runtime_fn(
            module_, builder_, "nrq_gc_root_unregister",
            mlir::LLVM::LLVMVoidType::get(ctx_), {llvm_ptr_type(ctx_)});
        builder_.create<mlir::LLVM::CallOp>(
            loc, unregister, mlir::ValueRange{previous.getResult()});
      }
      auto release = ensure_runtime_fn(
          module_, builder_, "nrq_memory_deallocate_checked",
          mlir::LLVM::LLVMVoidType::get(ctx_), {llvm_ptr_type(ctx_)});
      builder_.create<mlir::LLVM::CallOp>(loc, release,
                                          mlir::ValueRange{previous.getResult()});
    }
  }

  // Copying an aggregate retains every shared pointer field it carries, in
  // declaration order. Like destruction this is a plain recursion, not a
  // heap-allocated callable.""")

# 3. Track which addresses name a struct field.
sub("""  // Allocation sites the collector owns: their payload's type can close a cycle
  // through a reference count, so no deterministic release describes them.
  std::unordered_set<int> collector_sites_;""",
    """  // Allocation sites the collector owns: their payload's type can close a cycle
  // through a reference count, so no deterministic release describes them.
  std::unordered_set<int> collector_sites_;
  // Addresses that name one field of an aggregate, with the field's type. A store
  // through one of them overwrites storage an aggregate already owns, which is a
  // different operation from initializing a binding.
  std::unordered_map<int, Type> struct_field_addresses_;""")

# 4. Record field addresses when the GEP is a constant field index on a struct.
sub("""        mlir::Value gep = (base_type.is_pointer() || base_type.is_managed_pointer())""",
    """        const Type base_pointee = (base_type.is_pointer() ||
                                   base_type.is_managed_pointer())
                                      ? base_type.element_type()
                                      : base_type;
        if (!op.operand.is_valid() && op.result.is_valid() &&
            (base_pointee.is_struct() || base_pointee.is_tuple()))
          struct_field_addresses_.emplace(op.result.id, op.result.type);
        mlir::Value gep = (base_type.is_pointer() || base_type.is_managed_pointer())""")

# 5. Apply the protocol before the store itself.
sub("""        mlir::Value ptr = get(op.lhs);
        mlir::Value val = get(op.operand);
        if (!ptr || !val) return true;
        // A destination no collection can observe needs neither a write barrier""",
    """        mlir::Value ptr = get(op.lhs);
        mlir::Value val = get(op.operand);
        if (!ptr || !val) return true;
        // A field the aggregate already owns: the old value leaves, the new one
        // joins. Storage that was never written is out of scope here, which is why
        // this is keyed on a named field rather than on any element address.
        if (const auto field = struct_field_addresses_.find(op.lhs.id);
            field != struct_field_addresses_.end())
          emit_managed_field_overwrite(ptr, val, field->second, loc);
        // A destination no collection can observe needs neither a write barrier""")

# 6. Register the payload's reference-counted fields with the collector.
sub("""            gc_call->setAttr("nirqoba.hybrid_strategy",
                             builder_.getStringAttr("gc"));""",
    """            gc_call->setAttr("nirqoba.hybrid_strategy",
                             builder_.getStringAttr("gc"));
            // A reference count inside collector storage has no deterministic
            // owner left once the object is swept, so the runtime is told which
            // words hold one and drops them when it reclaims the object.
            std::vector<uint64_t> shared_offsets;
            collect_shared_reference_offsets(payload, 0, shared_offsets);
            if (!shared_offsets.empty()) {
              mlir::Value shared_descriptor =
                  reference_layout_descriptor(shared_offsets, loc);
              if (!shared_descriptor) {
                diag_.error("NRQ4005", op.location,
                            "internal: no descriptor for the shared fields");
                return false;
              }
              mlir::Value shared_count = builder_.create<mlir::LLVM::ConstantOp>(
                  loc, builder_.getI64Type(),
                  builder_.getI64IntegerAttr(
                      static_cast<int64_t>(shared_offsets.size()))).getResult();
              auto register_fn = ensure_runtime_fn(
                  module_, builder_, "nrq_gc_register_shared_fields",
                  mlir::LLVM::LLVMVoidType::get(ctx_),
                  {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_),
                   builder_.getI64Type()});
              builder_.create<mlir::LLVM::CallOp>(
                  loc, register_fn,
                  mlir::ValueRange{gc_call.getResult(), shared_descriptor,
                                   shared_count});
            }""")

io.open(path, "w", newline="", encoding="utf-8").write(text.replace("\n", "\r\n"))
print("lowering patched")
