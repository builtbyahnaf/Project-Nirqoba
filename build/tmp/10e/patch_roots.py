import io

path = "compiler/lib/Lowering/TirToMlir.cpp"
text = io.open(path, newline="", encoding="utf-8").read().replace("\r\n", "\n")


def sub(old, new):
    global text
    assert text.count(old) == 1, old[:100]
    text = text.replace(old, new, 1)


# The plan must know that a collected record publishes through a root slot.
sub("""static GcRootPlan analyze_gc_root_plan(const tir::Function& function,
                                       const CollectionSummary& summary) {""",
    """static GcRootPlan analyze_gc_root_plan(const tir::Function& function,
                                       const CollectionSummary& summary,
                                       bool has_collector_allocation = false) {""")

sub("""  for (const tir::Function::Parameter& parameter : function.parameters())
    if (collect_has_managed_reference(parameter.type)) has_managed_parameters = true;

  if (!has_managed_slots && !has_managed_parameters && !has_managed_call_results) {""",
    """  // A collected record publishes its result through an entry root slot for the
  // same reason the heap containers do: the collector reads that slot while the
  // allocation is in flight, so the frame has to exist before the call.
  plan.has_rooted_allocation |= has_collector_allocation;
  for (const tir::Function::Parameter& parameter : function.parameters())
    if (collect_has_managed_reference(parameter.type)) has_managed_parameters = true;

  if (!has_managed_slots && !has_managed_parameters && !has_managed_call_results) {""")

sub("""        gc_roots_(analyze_gc_root_plan(tir_fn, collections)),""",
    """        gc_roots_(analyze_gc_root_plan(tir_fn, collections,
                                       !collector_sites_.empty())),""")

# The collector arm now owns a registered root slot and a frame around its call.
sub("""            const Type& payload = op.result.type.element_type();
            std::vector<uint64_t> reference_offsets;
            collect_managed_reference_offsets(payload, 0, reference_offsets);
            mlir::Value root_slot;
            if (!gc_roots_.only_cold_alloc_roots)
              root_slot = coalesced_allocation_root(op, loc);
            if (!root_slot) {
              root_slot = alloca_at_entry(llvm_ptr_type(ctx_), loc);
              if (root_slot && !gc_roots_.only_cold_alloc_roots)
                register_gc_root(root_slot, op.result.type, loc);
            }
            if (!root_slot) {
              diag_.error("NRQ4005", op.location,
                          "internal: no entry block for a collected allocation");
              return false;
            }""",
    """            const Type& payload = op.result.type.element_type();
            // The slot that holds the object is itself a managed reference: the
            // collector publishes into it, and marking must be able to read it
            // while the allocation is still in flight.
            const Type root_type = Type::managed_pointer_type(payload);
            std::vector<uint64_t> reference_offsets;
            collect_managed_reference_offsets(payload, 0, reference_offsets);
            mlir::Value root_slot = alloca_at_entry(llvm_ptr_type(ctx_), loc);
            if (!root_slot) {
              diag_.error("NRQ4005", op.location,
                          "internal: no entry block for a collected allocation");
              return false;
            }
            mlir::Value cold_marker;
            if (gc_roots_.only_cold_alloc_roots) {
              // Nothing else in this activation holds a managed reference, so the
              // frame covers this one call and closes as soon as the collector
              // has published the object.
              mlir::Value null_ptr = builder_.create<mlir::LLVM::ZeroOp>(
                  loc, llvm_ptr_type(ctx_)).getResult();
              builder_.create<mlir::LLVM::StoreOp>(loc, null_ptr, root_slot)
                  .setAlignment(8);
              auto begin_fn = ensure_runtime_fn(
                  module_, builder_, "nrq_gc_root_frame_begin",
                  builder_.getI64Type(), {});
              cold_marker = builder_.create<mlir::LLVM::CallOp>(
                  loc, begin_fn, mlir::ValueRange{}).getResult();
              emit_gc_root_registration(root_slot, root_type, loc);
            } else {
              // The activation already has a frame; the root joins it and stays
              // published until the frame ends.
              register_gc_root(root_slot, root_type, loc);
            }""")

sub("""            gc_call->setAttr("nirqoba.hybrid_strategy",
                             builder_.getStringAttr("gc"));
            set(op.result, gc_call.getResult());
            return true;""",
    """            gc_call->setAttr("nirqoba.hybrid_strategy",
                             builder_.getStringAttr("gc"));
            if (cold_marker) {
              auto end_fn = ensure_runtime_fn(
                  module_, builder_, "nrq_gc_root_frame_end",
                  mlir::LLVM::LLVMVoidType::get(ctx_), {builder_.getI64Type()});
              builder_.create<mlir::LLVM::CallOp>(loc, end_fn,
                                                  mlir::ValueRange{cold_marker});
            }
            set(op.result, gc_call.getResult());
            return true;""")

io.open(path, "w", newline="", encoding="utf-8").write(text.replace("\n", "\r\n"))
print("root protocol patched")
