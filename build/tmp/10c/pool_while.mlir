// === Unlowered MLIR (nrq dialect) ===
module {
  llvm.func @nrq_runtime_shutdown()
  llvm.func @nrq_runtime_abi_v1_production() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func @nrq_cdmm_pool_release(!llvm.ptr, !llvm.ptr) -> i32
  llvm.func @nrq_array_live_count() -> i32
  llvm.func @nrq_array_reallocate(!llvm.ptr, i64, i64, i64, i64) -> !llvm.ptr
  llvm.func @nrq_array_create(i64, i64, i64) -> !llvm.ptr
  llvm.func @nrq_cdmm_pool_register_teardown(!llvm.ptr, !llvm.ptr, !llvm.ptr) -> i32
  llvm.func @nrq_cdmm_pool_allocate(!llvm.ptr) -> (!llvm.ptr {llvm.align = 8 : i64, llvm.noalias})
  llvm.func @nrq_cdmm_pool_create(i64, i64, i64, i32, !llvm.ptr, !llvm.ptr) -> !llvm.ptr
  func.func @fill(%arg0: i64) -> i64 attributes {nirqoba.destruction_obligations = 2 : i32, passthrough = ["nounwind"]} {
    %0 = llvm.mlir.constant(1 : i64) : i64
    %1 = llvm.alloca %0 x !llvm.struct<(ptr, i64, i64)> : (i64) -> !llvm.ptr
    %2 = llvm.mlir.constant(1 : i64) : i64
    %3 = llvm.alloca %2 x !llvm.ptr : (i64) -> !llvm.ptr
    %4 = llvm.mlir.constant(1 : i64) : i64
    %5 = llvm.alloca %4 x !llvm.ptr : (i64) -> !llvm.ptr
    %6 = llvm.mlir.constant(1 : i64) : i64
    %7 = llvm.alloca %6 x i64 : (i64) -> !llvm.ptr
    %8 = llvm.mlir.constant(1 : i64) : i64
    %9 = llvm.alloca %8 x i64 : (i64) -> !llvm.ptr
    %10 = llvm.mlir.constant(0 : i64) : i64
    llvm.store %10, %9 {alignment = 8 : i64} : i64, !llvm.ptr
    %11 = llvm.mlir.constant(0 : i64) : i64
    llvm.store %11, %7 {alignment = 8 : i64} : i64, !llvm.ptr
    %12 = llvm.mlir.zero : !llvm.ptr
    %13 = llvm.mlir.constant(8192 : i64) : i64
    %14 = llvm.mlir.constant(8 : i64) : i64
    %15 = llvm.mlir.constant(8 : i64) : i64
    %16 = llvm.mlir.constant(0 : i32) : i32
    %17 = llvm.call @nrq_cdmm_pool_create(%13, %14, %15, %16, %12, %12) {nirqoba.region_scope = "loop"} : (i64, i64, i64, i32, !llvm.ptr, !llvm.ptr) -> !llvm.ptr
    llvm.store %17, %5 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    llvm.br ^bb1
  ^bb1:  // 2 preds: ^bb0, ^bb5
    %18 = llvm.load %7 {alignment = 8 : i64} : !llvm.ptr -> i64
    %19 = llvm.icmp "slt" %18, %arg0 : i64
    llvm.cond_br %19, ^bb2, ^bb3
  ^bb2:  // pred: ^bb1
    %20 = llvm.mlir.constant(8192 : i64) : i64
    %21 = llvm.mlir.constant(8 : i64) : i64
    %22 = llvm.load %5 {alignment = 8 : i64} : !llvm.ptr -> !llvm.ptr
    %23 = llvm.call @nrq_cdmm_pool_allocate(%22) {nirqoba.hybrid_strategy = "pool", nirqoba.ownership = "owned"} : (!llvm.ptr) -> !llvm.ptr
    %24 = llvm.mlir.constant(0 : i32) : i32
    %25 = llvm.mlir.constant(0 : i32) : i32
    %26 = llvm.getelementptr %23[%24, 0] : (!llvm.ptr, i32) -> !llvm.ptr, !llvm.struct<(struct<(ptr, i64, i64)>)>
    %27 = llvm.ptrtoint %26 : !llvm.ptr to i64
    %28 = llvm.mlir.constant(3 : i64) : i64
    %29 = llvm.or %27, %28 : i64
    %30 = llvm.inttoptr %29 : i64 to !llvm.ptr
    %31 = llvm.call @nrq_cdmm_pool_register_teardown(%22, %23, %30) : (!llvm.ptr, !llvm.ptr, !llvm.ptr) -> i32
    llvm.store %23, %3 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    %32 = llvm.mlir.constant(0 : i64) : i64
    %33 = llvm.mlir.constant(8 : i64) : i64
    %34 = llvm.mlir.constant(8 : i64) : i64
    %35 = llvm.call @nrq_array_create(%32, %33, %34) : (i64, i64, i64) -> !llvm.ptr
    %36 = llvm.mlir.undef : !llvm.struct<(ptr, i64, i64)>
    %37 = llvm.insertvalue %35, %36[0] : !llvm.struct<(ptr, i64, i64)> 
    %38 = llvm.insertvalue %32, %37[1] : !llvm.struct<(ptr, i64, i64)> 
    %39 = llvm.insertvalue %32, %38[2] {nirqoba.ownership = "owned"} : !llvm.struct<(ptr, i64, i64)> 
    llvm.store %39, %1 {alignment = 8 : i64} : !llvm.struct<(ptr, i64, i64)>, !llvm.ptr
    %40 = llvm.load %7 {alignment = 8 : i64} : !llvm.ptr -> i64
    %41 = llvm.load %1 : !llvm.ptr -> !llvm.struct<(ptr, i64, i64)>
    %42 = llvm.extractvalue %41[1] : !llvm.struct<(ptr, i64, i64)> 
    %43 = llvm.extractvalue %41[2] : !llvm.struct<(ptr, i64, i64)> 
    %44 = llvm.icmp "eq" %42, %43 : i64
    llvm.cond_br %44, ^bb4, ^bb5
  ^bb3:  // pred: ^bb1
    %45 = llvm.load %9 {alignment = 8 : i64} : !llvm.ptr -> i64
    return %45 : i64
  ^bb4:  // pred: ^bb2
    %46 = llvm.extractvalue %41[0] : !llvm.struct<(ptr, i64, i64)> 
    %47 = llvm.mlir.constant(0 : i64) : i64
    %48 = llvm.icmp "eq" %43, %47 : i64
    %49 = llvm.mlir.constant(2 : i64) : i64
    %50 = llvm.mul %43, %49 : i64
    %51 = llvm.mlir.constant(8 : i64) : i64
    %52 = llvm.select %48, %51, %50 : i1, i64
    %53 = llvm.mlir.constant(8 : i64) : i64
    %54 = llvm.mlir.constant(8 : i64) : i64
    %55 = llvm.call @nrq_array_reallocate(%46, %43, %52, %53, %54) : (!llvm.ptr, i64, i64, i64, i64) -> !llvm.ptr
    %56 = llvm.insertvalue %55, %41[0] : !llvm.struct<(ptr, i64, i64)> 
    %57 = llvm.insertvalue %52, %56[2] : !llvm.struct<(ptr, i64, i64)> 
    llvm.store %57, %1 : !llvm.struct<(ptr, i64, i64)>, !llvm.ptr
    llvm.br ^bb5
  ^bb5:  // 2 preds: ^bb2, ^bb4
    %58 = llvm.load %1 : !llvm.ptr -> !llvm.struct<(ptr, i64, i64)>
    %59 = llvm.extractvalue %58[0] : !llvm.struct<(ptr, i64, i64)> 
    %60 = llvm.extractvalue %58[1] : !llvm.struct<(ptr, i64, i64)> 
    %61 = llvm.getelementptr %59[%60] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %40, %61 {alignment = 8 : i64} : i64, !llvm.ptr
    %62 = llvm.mlir.constant(1 : i64) : i64
    %63 = llvm.add %60, %62 : i64
    %64 = llvm.insertvalue %63, %58[1] : !llvm.struct<(ptr, i64, i64)> 
    llvm.store %64, %1 : !llvm.struct<(ptr, i64, i64)>, !llvm.ptr
    %65 = llvm.load %1 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.struct<(ptr, i64, i64)>
    %66 = llvm.mlir.undef : !llvm.struct<(struct<(ptr, i64, i64)>)>
    %67 = llvm.insertvalue %65, %66[0] : !llvm.struct<(struct<(ptr, i64, i64)>)> 
    %68 = llvm.load %3 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.ptr
    %69 = llvm.mlir.constant(0 : i64) : i64
    %70 = llvm.mlir.constant(0 : i32) : i32
    %71 = llvm.getelementptr %68[%69] : (!llvm.ptr, i64) -> !llvm.ptr, !llvm.struct<(struct<(ptr, i64, i64)>)>
    llvm.store %67, %71 {alignment = 8 : i64} : !llvm.struct<(struct<(ptr, i64, i64)>)>, !llvm.ptr
    %72 = llvm.load %9 {alignment = 8 : i64} : !llvm.ptr -> i64
    %73 = llvm.load %3 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.ptr
    %74 = llvm.mlir.constant(0 : i64) : i64
    %75 = llvm.mlir.constant(0 : i32) : i32
    %76 = llvm.getelementptr %73[%74] : (!llvm.ptr, i64) -> !llvm.ptr, !llvm.struct<(struct<(ptr, i64, i64)>)>
    %77 = llvm.load %76 {alignment = 8 : i64} : !llvm.ptr -> !llvm.struct<(struct<(ptr, i64, i64)>)>
    %78 = llvm.extractvalue %77[0] : !llvm.struct<(struct<(ptr, i64, i64)>)> 
    %79 = llvm.extractvalue %78[1] : !llvm.struct<(ptr, i64, i64)> 
    %80 = llvm.add %72, %79 : i64
    llvm.store %80, %9 {alignment = 8 : i64} : i64, !llvm.ptr
    %81 = llvm.call @nrq_array_live_count() : () -> i32
    %82 = llvm.sext %81 : i32 to i64
    nrq.print_int %82
    %83 = llvm.load %7 {alignment = 8 : i64} : !llvm.ptr -> i64
    %84 = llvm.mlir.constant(1 : i64) : i64
    %85 = llvm.add %83, %84 : i64
    llvm.store %85, %7 {alignment = 8 : i64} : i64, !llvm.ptr
    %86 = llvm.load %3 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.ptr
    %87 = llvm.load %5 {alignment = 8 : i64} : !llvm.ptr -> !llvm.ptr
    %88 = llvm.call @nrq_cdmm_pool_release(%87, %86) : (!llvm.ptr, !llvm.ptr) -> i32
    %89 = llvm.mlir.zero : !llvm.ptr
    llvm.store %89, %3 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    llvm.br ^bb1
  }
  func.func @main() -> i64 attributes {passthrough = ["nounwind"]} {
    llvm.call @nrq_runtime_abi_v1_production() : () -> ()
    %0 = llvm.mlir.constant(4 : i64) : i64
    %1 = call @fill(%0) : (i64) -> i64
    nrq.print_int %1
    %2 = llvm.call @nrq_array_live_count() : () -> i32
    %3 = llvm.sext %2 : i32 to i64
    nrq.print_int %3
    %4 = llvm.mlir.constant(0 : i64) : i64
    llvm.call @nrq_runtime_shutdown() : () -> ()
    return %4 : i64
  }
}


// === Lowered MLIR (LLVM dialect) ===
module {
  llvm.func @nrq_print_int(i64) -> i32 attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func @nrq_runtime_shutdown()
  llvm.func @nrq_runtime_abi_v1_production() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func @nrq_cdmm_pool_release(!llvm.ptr, !llvm.ptr) -> i32
  llvm.func @nrq_array_live_count() -> i32
  llvm.func @nrq_array_reallocate(!llvm.ptr, i64, i64, i64, i64) -> !llvm.ptr
  llvm.func @nrq_array_create(i64, i64, i64) -> !llvm.ptr
  llvm.func @nrq_cdmm_pool_register_teardown(!llvm.ptr, !llvm.ptr, !llvm.ptr) -> i32
  llvm.func @nrq_cdmm_pool_allocate(!llvm.ptr) -> (!llvm.ptr {llvm.align = 8 : i64, llvm.noalias})
  llvm.func @nrq_cdmm_pool_create(i64, i64, i64, i32, !llvm.ptr, !llvm.ptr) -> !llvm.ptr
  llvm.func internal @fill(%arg0: i64) -> i64 attributes {nirqoba.destruction_obligations = 2 : i32} {
    %0 = llvm.mlir.undef : !llvm.struct<(struct<(ptr, i64, i64)>)>
    %1 = llvm.mlir.constant(2 : i64) : i64
    %2 = llvm.mlir.undef : !llvm.struct<(ptr, i64, i64)>
    %3 = llvm.mlir.constant(3 : i64) : i64
    %4 = llvm.mlir.constant(0 : i32) : i32
    %5 = llvm.mlir.constant(8 : i64) : i64
    %6 = llvm.mlir.constant(8192 : i64) : i64
    %7 = llvm.mlir.zero : !llvm.ptr
    %8 = llvm.mlir.constant(0 : i64) : i64
    %9 = llvm.mlir.constant(1 : i64) : i64
    %10 = llvm.alloca %9 x !llvm.struct<(ptr, i64, i64)> : (i64) -> !llvm.ptr
    %11 = llvm.alloca %9 x !llvm.ptr : (i64) -> !llvm.ptr
    %12 = llvm.alloca %9 x !llvm.ptr : (i64) -> !llvm.ptr
    %13 = llvm.alloca %9 x i64 : (i64) -> !llvm.ptr
    %14 = llvm.alloca %9 x i64 : (i64) -> !llvm.ptr
    llvm.store %8, %14 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.store %8, %13 {alignment = 8 : i64} : i64, !llvm.ptr
    %15 = llvm.call @nrq_cdmm_pool_create(%6, %5, %5, %4, %7, %7) {nirqoba.region_scope = "loop"} : (i64, i64, i64, i32, !llvm.ptr, !llvm.ptr) -> !llvm.ptr
    llvm.store %15, %12 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    llvm.br ^bb1
  ^bb1:  // 2 preds: ^bb0, ^bb5
    %16 = llvm.load %13 {alignment = 8 : i64} : !llvm.ptr -> i64
    %17 = llvm.icmp "slt" %16, %arg0 : i64
    llvm.cond_br %17, ^bb2, ^bb3
  ^bb2:  // pred: ^bb1
    %18 = llvm.load %12 {alignment = 8 : i64} : !llvm.ptr -> !llvm.ptr
    %19 = llvm.call @nrq_cdmm_pool_allocate(%18) {nirqoba.hybrid_strategy = "pool", nirqoba.ownership = "owned"} : (!llvm.ptr) -> !llvm.ptr
    %20 = llvm.getelementptr %19[0, 0] : (!llvm.ptr) -> !llvm.ptr, !llvm.struct<(struct<(ptr, i64, i64)>)>
    %21 = llvm.ptrtoint %20 : !llvm.ptr to i64
    %22 = llvm.or %21, %3 : i64
    %23 = llvm.inttoptr %22 : i64 to !llvm.ptr
    %24 = llvm.call @nrq_cdmm_pool_register_teardown(%18, %19, %23) : (!llvm.ptr, !llvm.ptr, !llvm.ptr) -> i32
    llvm.store %19, %11 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    %25 = llvm.call @nrq_array_create(%8, %5, %5) : (i64, i64, i64) -> !llvm.ptr
    %26 = llvm.insertvalue %25, %2[0] : !llvm.struct<(ptr, i64, i64)> 
    %27 = llvm.insertvalue %8, %26[1] : !llvm.struct<(ptr, i64, i64)> 
    %28 = llvm.insertvalue %8, %27[2] {nirqoba.ownership = "owned"} : !llvm.struct<(ptr, i64, i64)> 
    llvm.store %28, %10 {alignment = 8 : i64} : !llvm.struct<(ptr, i64, i64)>, !llvm.ptr
    %29 = llvm.load %13 {alignment = 8 : i64} : !llvm.ptr -> i64
    %30 = llvm.load %10 : !llvm.ptr -> !llvm.struct<(ptr, i64, i64)>
    %31 = llvm.extractvalue %30[1] : !llvm.struct<(ptr, i64, i64)> 
    %32 = llvm.extractvalue %30[2] : !llvm.struct<(ptr, i64, i64)> 
    %33 = llvm.icmp "eq" %31, %32 : i64
    llvm.cond_br %33, ^bb4, ^bb5
  ^bb3:  // pred: ^bb1
    %34 = llvm.load %14 {alignment = 8 : i64} : !llvm.ptr -> i64
    llvm.return %34 : i64
  ^bb4:  // pred: ^bb2
    %35 = llvm.extractvalue %30[0] : !llvm.struct<(ptr, i64, i64)> 
    %36 = llvm.icmp "eq" %32, %8 : i64
    %37 = llvm.mul %32, %1 : i64
    %38 = llvm.select %36, %5, %37 : i1, i64
    %39 = llvm.call @nrq_array_reallocate(%35, %32, %38, %5, %5) : (!llvm.ptr, i64, i64, i64, i64) -> !llvm.ptr
    %40 = llvm.insertvalue %39, %30[0] : !llvm.struct<(ptr, i64, i64)> 
    %41 = llvm.insertvalue %38, %40[2] : !llvm.struct<(ptr, i64, i64)> 
    llvm.store %41, %10 : !llvm.struct<(ptr, i64, i64)>, !llvm.ptr
    llvm.br ^bb5
  ^bb5:  // 2 preds: ^bb2, ^bb4
    %42 = llvm.load %10 : !llvm.ptr -> !llvm.struct<(ptr, i64, i64)>
    %43 = llvm.extractvalue %42[0] : !llvm.struct<(ptr, i64, i64)> 
    %44 = llvm.extractvalue %42[1] : !llvm.struct<(ptr, i64, i64)> 
    %45 = llvm.getelementptr %43[%44] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %29, %45 {alignment = 8 : i64} : i64, !llvm.ptr
    %46 = llvm.add %44, %9 : i64
    %47 = llvm.insertvalue %46, %42[1] : !llvm.struct<(ptr, i64, i64)> 
    llvm.store %47, %10 : !llvm.struct<(ptr, i64, i64)>, !llvm.ptr
    %48 = llvm.load %10 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.struct<(ptr, i64, i64)>
    %49 = llvm.insertvalue %48, %0[0] : !llvm.struct<(struct<(ptr, i64, i64)>)> 
    %50 = llvm.load %11 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.ptr
    llvm.store %49, %50 {alignment = 8 : i64} : !llvm.struct<(struct<(ptr, i64, i64)>)>, !llvm.ptr
    %51 = llvm.load %14 {alignment = 8 : i64} : !llvm.ptr -> i64
    %52 = llvm.load %11 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.ptr
    %53 = llvm.load %52 {alignment = 8 : i64} : !llvm.ptr -> !llvm.struct<(struct<(ptr, i64, i64)>)>
    %54 = llvm.extractvalue %53[0, 1] : !llvm.struct<(struct<(ptr, i64, i64)>)> 
    %55 = llvm.add %51, %54 : i64
    llvm.store %55, %14 {alignment = 8 : i64} : i64, !llvm.ptr
    %56 = llvm.call @nrq_array_live_count() : () -> i32
    %57 = llvm.sext %56 : i32 to i64
    %58 = llvm.call @nrq_print_int(%57) : (i64) -> i32
    %59 = llvm.load %13 {alignment = 8 : i64} : !llvm.ptr -> i64
    %60 = llvm.add %59, %9 : i64
    llvm.store %60, %13 {alignment = 8 : i64} : i64, !llvm.ptr
    %61 = llvm.load %11 {alignment = 8 : i64, nirqoba.ownership = "owned"} : !llvm.ptr -> !llvm.ptr
    %62 = llvm.load %12 {alignment = 8 : i64} : !llvm.ptr -> !llvm.ptr
    %63 = llvm.call @nrq_cdmm_pool_release(%62, %61) : (!llvm.ptr, !llvm.ptr) -> i32
    llvm.store %7, %11 {alignment = 8 : i64} : !llvm.ptr, !llvm.ptr
    llvm.br ^bb1
  }
  llvm.func @main() -> i64 {
    %0 = llvm.mlir.constant(0 : i64) : i64
    %1 = llvm.mlir.constant(4 : i64) : i64
    llvm.call @nrq_runtime_abi_v1_production() : () -> ()
    %2 = llvm.call @fill(%1) : (i64) -> i64
    %3 = llvm.call @nrq_print_int(%2) : (i64) -> i32
    %4 = llvm.call @nrq_array_live_count() : () -> i32
    %5 = llvm.sext %4 : i32 to i64
    %6 = llvm.call @nrq_print_int(%5) : (i64) -> i32
    llvm.call @nrq_runtime_shutdown() : () -> ()
    llvm.return %0 : i64
  }
}

