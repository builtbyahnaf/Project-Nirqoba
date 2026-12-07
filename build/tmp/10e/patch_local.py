import io

path = "compiler/lib/Lowering/TirToMlir.cpp"
text = io.open(path, newline="", encoding="utf-8").read().replace("\r\n", "\n")


def sub(old, new):
    global text
    assert text.count(old) == 1, old[:90]
    text = text.replace(old, new, 1)


sub("""                     std::unordered_set<int> activation_sites,
                     bool activation_handle_guaranteed,""",
    """                     std::unordered_set<int> activation_sites,
                     std::unordered_set<int> collector_sites,
                     bool activation_handle_guaranteed,""")

sub("""        activation_sites_(std::move(activation_sites)),
        activation_handle_guaranteed_(activation_handle_guaranteed),""",
    """        activation_sites_(std::move(activation_sites)),
        collector_sites_(std::move(collector_sites)),
        activation_handle_guaranteed_(activation_handle_guaranteed),""")

sub("""  std::unordered_set<int> activation_sites_;""",
    """  std::unordered_set<int> activation_sites_;
  // Allocation sites the collector owns: their payload's type can close a cycle
  // through a reference count, so no deterministic release describes them.
  std::unordered_set<int> collector_sites_;""")

sub("""          } else {
            auto fn = ensure_runtime_fn(module_, builder_, "nrq_memory_allocate",
                llvm_ptr_type(ctx_), {builder_.getI64Type(), builder_.getI64Type()});
            auto call = builder_.create<mlir::LLVM::CallOp>(
                loc, fn, mlir::ValueRange{bytes, alignment});
            mark_fresh_allocation(
                fn, type_alignment(op.result.type.element_type()));
            result = call.getResult();
          }""",
    """          } else if (collector_sites_.count(op.result.id) != 0) {
            // The collector owns this storage. Every cheaper strategy had its
            // say and declined - a cyclic payload escapes by construction, a
            // stack copy would dangle, an arena would free it wholesale - so the
            // allocation goes to the managed heap with the object's reference
            // offsets attached, and the collector walks those fields itself.
            const Type& payload = op.result.type.element_type();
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
            }
            // One read-only descriptor per payload layout, and one
            // zero-initialised cache word per site: the runtime resolves the
            // layout once and the site reuses it.
            constexpr uint32_t kHasReferencesPlanBit = 1u << 3;
            mlir::Value offsets_pointer = builder_.create<mlir::LLVM::ZeroOp>(
                loc, llvm_ptr_type(ctx_)).getResult();
            if (!reference_offsets.empty()) {
              offsets_pointer = reference_layout_descriptor(reference_offsets, loc);
              if (!offsets_pointer) {
                diag_.error("NRQ4005", op.location,
                            "internal: no descriptor for the collected layout");
                return false;
              }
            }
            AllocationSiteGlobals site = allocation_site_globals(loc);
            mlir::Value reference_count = builder_.create<mlir::LLVM::ConstantOp>(
                loc, builder_.getI64Type(),
                builder_.getI64IntegerAttr(
                    static_cast<int64_t>(reference_offsets.size()))).getResult();
            mlir::Value plan = builder_.create<mlir::LLVM::ConstantOp>(
                loc, builder_.getI32Type(),
                builder_.getI32IntegerAttr(
                    reference_offsets.empty()
                        ? 0
                        : static_cast<int32_t>(kHasReferencesPlanBit))).getResult();
            auto gc_fn = ensure_runtime_fn(
                module_, builder_, "nrq_gc_allocate_planned",
                llvm_ptr_type(ctx_),
                {llvm_ptr_type(ctx_), builder_.getI64Type(),
                 llvm_ptr_type(ctx_), builder_.getI64Type(),
                 llvm_ptr_type(ctx_), builder_.getI32Type()});
            auto gc_call = builder_.create<mlir::LLVM::CallOp>(
                loc, gc_fn,
                mlir::ValueRange{root_slot, bytes, offsets_pointer,
                                 reference_count, site.site_cache, plan});
            // Names the decision for the pass that audits it and for anyone
            // reading the emitted IR.
            gc_call->setAttr("nirqoba.hybrid_strategy",
                             builder_.getStringAttr("gc"));
            set(op.result, gc_call.getResult());
            return true;
          } else {
            auto fn = ensure_runtime_fn(module_, builder_, "nrq_memory_allocate",
                llvm_ptr_type(ctx_), {builder_.getI64Type(), builder_.getI64Type()});
            auto call = builder_.create<mlir::LLVM::CallOp>(
                loc, fn, mlir::ValueRange{bytes, alignment});
            mark_fresh_allocation(
                fn, type_alignment(op.result.type.element_type()));
            result = call.getResult();
          }""")

sub("""    // Both region kinds own the storage, so neither may also see a per-binding
    // release: the Drop keeps its record and lowers into the region's own path.
    std::unordered_set<int> suppressed = selection.region_aliases;
    suppressed.insert(selection.pool_aliases.begin(), selection.pool_aliases.end());""",
    """    // Phase 10e: a payload whose type can close a cycle through a reference
    // count has no deterministic release to run, so a site every cheaper strategy
    // declined is collector storage. The answer is read from the struct catalog
    // the checker published, so Sema's gate, the report and this lowering agree
    // about which sites the collector owns.
    std::unordered_set<int> collector_sites;
    std::unordered_set<int> collector_owned;
    if (struct_types) {
      std::unordered_set<int> deterministic_owners = selection.region_aliases;
      deterministic_owners.insert(selection.pool_aliases.begin(),
                                  selection.pool_aliases.end());
      deterministic_owners.insert(selection.activation_sites.begin(),
                                  selection.activation_sites.end());
      deterministic_owners.insert(arena_param_sites.begin(),
                                  arena_param_sites.end());
      deterministic_owners.insert(arena_param_aliases.begin(),
                                  arena_param_aliases.end());
      for (const RegionSelection& region : selection.regions) {
        deterministic_owners.insert(region.sites.begin(), region.sites.end());
        deterministic_owners.insert(region.aliases.begin(), region.aliases.end());
      }
      for (const auto& entry : stack_allocations)
        deterministic_owners.insert(entry.first);
      const tir::LifetimeAnalysis collector_lifetimes =
          tir::LifetimeAnalysis::analyze(lowered_fn, struct_types);
      for (const auto& entry : collector_lifetimes.sites()) {
        if (!entry.second.cyclic_payload) continue;
        if (deterministic_owners.count(entry.first) != 0) continue;
        collector_sites.insert(entry.first);
        collector_owned.insert(entry.first);
        collector_owned.insert(entry.second.aliases.begin(),
                               entry.second.aliases.end());
      }
    }
    // Both region kinds own the storage, so neither may also see a per-binding
    // release: the Drop keeps its record and lowers into the region's own path.
    // A collected site is the same case for a stronger reason - the collector
    // reclaims it, so a deterministic free would return its block while the
    // collector still traces it.
    std::unordered_set<int> suppressed = selection.region_aliases;
    suppressed.insert(selection.pool_aliases.begin(), selection.pool_aliases.end());
    suppressed.insert(collector_owned.begin(), collector_owned.end());""")

sub("""        std::move(selection.activation_sites), serves_from_caller,
        payload_field_releases);""",
    """        std::move(selection.activation_sites), std::move(collector_sites),
        serves_from_caller, payload_field_releases);""")

io.open(path, "w", newline="", encoding="utf-8").write(text.replace("\n", "\r\n"))
print("lowering patched")
