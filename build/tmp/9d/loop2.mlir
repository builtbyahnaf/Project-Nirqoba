// === Unlowered MLIR (nrq dialect) ===
module {
  llvm.func @nrq_runtime_shutdown()
  llvm.func @nrq_cdmm_arena_destroy(!llvm.ptr) -> i32
  llvm.func @nrq_cdmm_arena_create(i64, i64) -> !llvm.ptr
  llvm.func @nrq_runtime_abi_v1_production() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func @nrq_memory_allocate(i64, i64) -> (!llvm.ptr {llvm.align = 8 : i64, llvm.noalias}) attributes {no_unwind, passthrough = ["nounwind"]}
  llvm.func @nrq_cdmm_arena_allocate(!llvm.ptr, i64, i64) -> (!llvm.ptr {llvm.align = 8 : i64, llvm.noalias})
  func.func @alloc_and_return(%arg0: !llvm.ptr) -> !llvm.ptr attributes {nirqoba.destruction_obligations = 1 : i32, passthrough = ["nounwind"]} {
    %0 = llvm.mlir.constant(8 : i64) : i64
    %1 = llvm.mlir.constant(8 : i64) : i64
    %2 = llvm.mlir.zero : !llvm.ptr
    %3 = llvm.icmp "eq" %arg0, %2 : !llvm.ptr
    llvm.cond_br %3, ^bb2, ^bb1
  ^bb1:  // pred: ^bb0
    %4 = llvm.call @nrq_cdmm_arena_allocate(%arg0, %0, %1) : (!llvm.ptr, i64, i64) -> !llvm.ptr
    llvm.br ^bb3(%4 : !llvm.ptr)
  ^bb2:  // pred: ^bb0
    %5 = llvm.call @nrq_memory_allocate(%0, %1) : (i64, i64) -> !llvm.ptr
    llvm.br ^bb3(%5 : !llvm.ptr)
  ^bb3(%6: !llvm.ptr):  // 2 preds: ^bb1, ^bb2
    %7 = llvm.mlir.constant(42 : i64) : i64
    %8 = llvm.mlir.constant(0 : i64) : i64
    %9 = llvm.mlir.constant(0 : i32) : i32
    %10 = llvm.getelementptr %6[%8] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %7, %10 {alignment = 8 : i64} : i64, !llvm.ptr
    return %6 : !llvm.ptr
  }
  func.func @main() -> i64 attributes {nirqoba.destruction_obligations = 1 : i32, passthrough = ["nounwind"]} {
    %0 = llvm.mlir.constant(1 : i64) : i64
    %1 = llvm.alloca %0 x !llvm.ptr : (i64) -> !llvm.ptr
    %2 = llvm.mlir.constant(1 : i64) : i64
    %3 = llvm.alloca %2 x !llvm.ptr : (i64) -> !llvm.ptr
    %4 = llvm.mlir.constant(1 : i64) : i64
    %5 = llvm.alloca %4 x i64 : (i64) -> !llvm.ptr
    llvm.call @nrq_runtime_abi_v1_production() : () -> ()
    %6 = llvm.mlir.constant(1 : i64) : i64
    nrq.print_int %6
    %7 = llvm.mlir.constant(0 : i64) : i64
    llvm.store %7, %5 {alignment = 8 : i64} : i64, !llvm.ptr
    %8 = llvm.mlir.constant(4096 : i64) : i64
    %9 = llvm.mlir.constant(0 : i64) : i64
    %10 = llvm.call @nrq_cdmm_arena_create(%8, %9) {nirqoba.region_scope = "loop"} : (i64, i64) -> !llvm.ptr
    llvm.store %10, %3 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    llvm.br ^bb1
  ^bb1:  // 2 preds: ^bb0, ^bb2
    %11 = llvm.load %5 {alignment = 8 : i64} : !llvm.ptr -> i64
    %12 = llvm.mlir.constant(3 : i64) : i64
    %13 = llvm.icmp "slt" %11, %12 : i64
    llvm.cond_br %13, ^bb2, ^bb4
  ^bb2:  // pred: ^bb1
    %14 = llvm.load %3 {alignment = 8 : i64} : !llvm.ptr -> !llvm.ptr
    %15 = call @alloc_and_return(%14) {nirqoba.ownership = "owned"} : (!llvm.ptr) -> !llvm.ptr
    llvm.store %15, %1 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    %16 = llvm.load %1 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.ptr
    %17 = llvm.mlir.constant(0 : i64) : i64
    %18 = llvm.mlir.constant(0 : i32) : i32
    %19 = llvm.getelementptr %16[%17] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %20 = llvm.load %19 {alignment = 8 : i64} : !llvm.ptr -> i64
    nrq.print_int %20
    %21 = llvm.load %5 {alignment = 8 : i64} : !llvm.ptr -> i64
    %22 = llvm.mlir.constant(1 : i64) : i64
    %23 = llvm.add %21, %22 : i64
    llvm.store %23, %5 {alignment = 8 : i64} : i64, !llvm.ptr
    %24 = llvm.load %1 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.ptr
    %25 = llvm.mlir.zero : !llvm.ptr
    llvm.store %25, %1 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    llvm.br ^bb1
  ^bb3:  // pred: ^bb4
    %26 = llvm.mlir.constant(2 : i64) : i64
    nrq.print_int %26
    %27 = llvm.mlir.constant(0 : i64) : i64
    llvm.call @nrq_runtime_shutdown() : () -> ()
    return %27 : i64
  ^bb4:  // pred: ^bb1
    %28 = llvm.load %3 {alignment = 8 : i64} : !llvm.ptr -> !llvm.ptr
    %29 = llvm.call @nrq_cdmm_arena_destroy(%28) : (!llvm.ptr) -> i32
    llvm.br ^bb3
  }
}


// === Lowered MLIR (LLVM dialect) ===
module {
  llvm.func @nrq_print_int(i64) -> i32 attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func @nrq_runtime_shutdown()
  llvm.func @nrq_cdmm_arena_destroy(!llvm.ptr) -> i32
  llvm.func @nrq_cdmm_arena_create(i64, i64) -> !llvm.ptr
  llvm.func @nrq_runtime_abi_v1_production() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func @nrq_memory_allocate(i64, i64) -> (!llvm.ptr {llvm.align = 8 : i64, llvm.noalias}) attributes {no_unwind, passthrough = ["nounwind"]}
  llvm.func @nrq_cdmm_arena_allocate(!llvm.ptr, i64, i64) -> (!llvm.ptr {llvm.align = 8 : i64, llvm.noalias})
  llvm.func internal @alloc_and_return(%arg0: !llvm.ptr) -> !llvm.ptr attributes {nirqoba.destruction_obligations = 1 : i32} {
    %0 = llvm.mlir.constant(42 : i64) : i64
    %1 = llvm.mlir.constant(8 : i64) : i64
    %2 = llvm.mlir.zero : !llvm.ptr
    %3 = llvm.icmp "eq" %arg0, %2 : !llvm.ptr
    llvm.cond_br %3, ^bb2, ^bb1
  ^bb1:  // pred: ^bb0
    %4 = llvm.call @nrq_cdmm_arena_allocate(%arg0, %1, %1) : (!llvm.ptr, i64, i64) -> !llvm.ptr
    llvm.br ^bb3(%4 : !llvm.ptr)
  ^bb2:  // pred: ^bb0
    %5 = llvm.call @nrq_memory_allocate(%1, %1) : (i64, i64) -> !llvm.ptr
    llvm.br ^bb3(%5 : !llvm.ptr)
  ^bb3(%6: !llvm.ptr):  // 2 preds: ^bb1, ^bb2
    llvm.store %0, %6 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.return %6 : !llvm.ptr
  }
  llvm.func @main() -> i64 attributes {nirqoba.destruction_obligations = 1 : i32} {
    %0 = llvm.mlir.constant(2 : i64) : i64
    %1 = llvm.mlir.zero : !llvm.ptr
    %2 = llvm.mlir.constant(3 : i64) : i64
    %3 = llvm.mlir.constant(4096 : i64) : i64
    %4 = llvm.mlir.constant(0 : i64) : i64
    %5 = llvm.mlir.constant(1 : i64) : i64
    %6 = llvm.alloca %5 x !llvm.ptr : (i64) -> !llvm.ptr
    %7 = llvm.alloca %5 x !llvm.ptr : (i64) -> !llvm.ptr
    %8 = llvm.alloca %5 x i64 : (i64) -> !llvm.ptr
    llvm.call @nrq_runtime_abi_v1_production() : () -> ()
    %9 = llvm.call @nrq_print_int(%5) : (i64) -> i32
    llvm.store %4, %8 {alignment = 8 : i64} : i64, !llvm.ptr
    %10 = llvm.call @nrq_cdmm_arena_create(%3, %4) {nirqoba.region_scope = "loop"} : (i64, i64) -> !llvm.ptr
    llvm.store %10, %7 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    llvm.br ^bb1
  ^bb1:  // 2 preds: ^bb0, ^bb2
    %11 = llvm.load %8 {alignment = 8 : i64} : !llvm.ptr -> i64
    %12 = llvm.icmp "slt" %11, %2 : i64
    llvm.cond_br %12, ^bb2, ^bb4
  ^bb2:  // pred: ^bb1
    %13 = llvm.load %7 {alignment = 8 : i64} : !llvm.ptr -> !llvm.ptr
    %14 = llvm.call @alloc_and_return(%13) {nirqoba.ownership = "owned"} : (!llvm.ptr) -> !llvm.ptr
    llvm.store %14, %6 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    %15 = llvm.load %6 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.ptr
    %16 = llvm.load %15 {alignment = 8 : i64} : !llvm.ptr -> i64
    %17 = llvm.call @nrq_print_int(%16) : (i64) -> i32
    %18 = llvm.load %8 {alignment = 8 : i64} : !llvm.ptr -> i64
    %19 = llvm.add %18, %5 : i64
    llvm.store %19, %8 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.store %1, %6 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    llvm.br ^bb1
  ^bb3:  // pred: ^bb4
    %20 = llvm.call @nrq_print_int(%0) : (i64) -> i32
    llvm.call @nrq_runtime_shutdown() : () -> ()
    llvm.return %4 : i64
  ^bb4:  // pred: ^bb1
    %21 = llvm.load %7 {alignment = 8 : i64} : !llvm.ptr -> !llvm.ptr
    %22 = llvm.call @nrq_cdmm_arena_destroy(%21) : (!llvm.ptr) -> i32
    llvm.br ^bb3
  }
}

