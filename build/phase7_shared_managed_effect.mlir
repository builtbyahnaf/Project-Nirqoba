// === Unlowered MLIR (nrq dialect) ===
module {
  llvm.func @nrq_runtime_shutdown()
  llvm.func @nrq_memory_shared_release(!llvm.ptr) -> i32
  llvm.func @nrq_runtime_abi_v1_production() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func @nrq_gc_mutator_leave() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = readwrite, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind"]}
  llvm.func @nrq_memory_shared_allocate_rooted(i64, i64, i64, !llvm.ptr, i64) -> !llvm.ptr
  llvm.mlir.global private constant @nrq_gc_layout_0(dense<0> : tensor<1xi64>) {addr_space = 0 : i32, alignment = 8 : i64} : !llvm.array<1 x i64>
  llvm.func @nrq_gc_mutator_enter() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = readwrite, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind"]}
  func.func @make_holder() -> !llvm.ptr attributes {nirqoba.return_ownership = "shared", passthrough = ["nounwind"]} {
    llvm.call @nrq_gc_mutator_enter() : () -> ()
    %0 = llvm.mlir.constant(16 : i64) : i64
    %1 = llvm.mlir.constant(8 : i64) : i64
    %2 = llvm.mlir.addressof @nrq_gc_layout_0 : !llvm.ptr
    %3 = llvm.mlir.constant(8 : i64) : i64
    %4 = llvm.mlir.constant(1 : i64) : i64
    %5 = llvm.call @nrq_memory_shared_allocate_rooted(%0, %1, %3, %2, %4) {nirqoba.ownership = "shared"} : (i64, i64, i64, !llvm.ptr, i64) -> !llvm.ptr
    llvm.call @nrq_gc_mutator_leave() : () -> ()
    return %5 : !llvm.ptr
  }
  func.func @main() -> i64 attributes {nirqoba.destruction_obligations = 1 : i32, passthrough = ["nounwind"]} {
    %0 = llvm.mlir.constant(1 : i64) : i64
    %1 = llvm.alloca %0 x !llvm.ptr : (i64) -> !llvm.ptr
    llvm.call @nrq_runtime_abi_v1_production() : () -> ()
    llvm.call @nrq_gc_mutator_enter() : () -> ()
    %2 = call @make_holder() {nirqoba.ownership = "shared"} : () -> !llvm.ptr
    llvm.store %2, %1 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    %3 = llvm.load %1 {alignment = 8 : i64, nirqoba.ownership = "shared"} : !llvm.ptr -> !llvm.ptr
    %4 = llvm.mlir.zero : !llvm.ptr
    llvm.store %4, %1 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    %5 = llvm.call @nrq_memory_shared_release(%3) : (!llvm.ptr) -> i32
    %6 = llvm.mlir.constant(0 : i64) : i64
    llvm.call @nrq_gc_mutator_leave() : () -> ()
    llvm.call @nrq_runtime_shutdown() : () -> ()
    return %6 : i64
  }
}


// === Lowered MLIR (LLVM dialect) ===
module {
  llvm.func @nrq_runtime_shutdown()
  llvm.func @nrq_memory_shared_release(!llvm.ptr) -> i32
  llvm.func @nrq_runtime_abi_v1_production() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func @nrq_gc_mutator_leave() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = readwrite, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind"]}
  llvm.func @nrq_memory_shared_allocate_rooted(i64, i64, i64, !llvm.ptr, i64) -> !llvm.ptr
  llvm.mlir.global private constant @nrq_gc_layout_0(dense<0> : tensor<1xi64>) {addr_space = 0 : i32, alignment = 8 : i64} : !llvm.array<1 x i64>
  llvm.func @nrq_gc_mutator_enter() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = readwrite, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind"]}
  llvm.func internal @make_holder() -> !llvm.ptr attributes {nirqoba.return_ownership = "shared"} {
    %0 = llvm.mlir.constant(1 : i64) : i64
    %1 = llvm.mlir.addressof @nrq_gc_layout_0 : !llvm.ptr
    %2 = llvm.mlir.constant(8 : i64) : i64
    %3 = llvm.mlir.constant(16 : i64) : i64
    %4 = llvm.call @nrq_memory_shared_allocate_rooted(%3, %2, %2, %1, %0) {nirqoba.ownership = "shared"} : (i64, i64, i64, !llvm.ptr, i64) -> !llvm.ptr
    llvm.return %4 : !llvm.ptr
  }
  llvm.func @main() -> i64 attributes {nirqoba.destruction_obligations = 1 : i32} {
    %0 = llvm.mlir.constant(0 : i64) : i64
    %1 = llvm.mlir.zero : !llvm.ptr
    %2 = llvm.mlir.constant(1 : i64) : i64
    %3 = llvm.alloca %2 x !llvm.ptr : (i64) -> !llvm.ptr
    llvm.call @nrq_runtime_abi_v1_production() : () -> ()
    llvm.call @nrq_gc_mutator_enter() : () -> ()
    %4 = llvm.call @make_holder() {nirqoba.ownership = "shared"} : () -> !llvm.ptr
    llvm.store %4, %3 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    %5 = llvm.load %3 {alignment = 8 : i64, nirqoba.ownership = "shared"} : !llvm.ptr -> !llvm.ptr
    llvm.store %1, %3 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    %6 = llvm.call @nrq_memory_shared_release(%5) : (!llvm.ptr) -> i32
    llvm.call @nrq_gc_mutator_leave() : () -> ()
    llvm.call @nrq_runtime_shutdown() : () -> ()
    llvm.return %0 : i64
  }
}

