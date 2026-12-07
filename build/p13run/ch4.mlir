// === Unlowered MLIR (nrq dialect) ===
module {
  llvm.func @nrq_task_set_current_result(i64)
  llvm.func @nrq_task_poll_step_status() -> i64
  llvm.func @nrq_task_extract_result(!llvm.ptr) -> i64
  llvm.func @nrq_task_check_cancel() -> i32
  llvm.func @nrq_task_suspend_on(!llvm.ptr) -> i32
  llvm.func @nrq_task_handle_from_i64(i64) -> !llvm.ptr
  llvm.func @nrq_task_handle_to_i64(!llvm.ptr) -> i64
  llvm.func @nrq_channel_send(!llvm.ptr, i64) -> !llvm.ptr
  llvm.func @nrq_runtime_shutdown()
  llvm.func @nrq_scope_exit(!llvm.ptr)
  llvm.func @nrq_task_release(!llvm.ptr)
  llvm.func @nrq_channel_try_receive(!llvm.ptr, !llvm.ptr, i64) -> i32
  llvm.func @nrq_task_await_sync(!llvm.ptr) -> i64
  llvm.func @nrq_task_spawn(!llvm.ptr, i64, !llvm.ptr, i32) -> !llvm.ptr
  llvm.func @nrq_scope_enter() -> !llvm.ptr
  llvm.func @nrq_channel_is_closed(!llvm.ptr) -> i32
  llvm.func @nrq_channel_length(!llvm.ptr) -> i64
  llvm.func @nrq_channel_create(i64) -> !llvm.ptr
  llvm.func @nrq_runtime_abi_v1_production() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  func.func @producer(%arg0: !llvm.ptr) -> !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> attributes {passthrough = ["nounwind"]} {
    %0 = llvm.mlir.constant(0 : i64) : i64
    %1 = llvm.mlir.constant(false) : i1
    %2 = llvm.mlir.constant(false) : i1
    %3 = llvm.mlir.constant(0 : i64) : i64
    %4 = llvm.mlir.constant(0 : i64) : i64
    %5 = llvm.mlir.constant(0 : i64) : i64
    %6 = llvm.mlir.undef : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)>
    %7 = llvm.insertvalue %0, %6[0] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %8 = llvm.insertvalue %arg0, %7[4] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %9 = llvm.insertvalue %1, %8[5] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %10 = llvm.insertvalue %2, %9[6] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %11 = llvm.insertvalue %3, %10[1] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %12 = llvm.insertvalue %4, %11[2] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %13 = llvm.insertvalue %5, %12[3] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    return %13 : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)>
  }
  func.func @main() -> i64 attributes {nirqoba.lifetime_relations = "lexical:mutable", passthrough = ["nounwind"]} {
    %0 = llvm.mlir.constant(1 : i64) : i64
    %1 = llvm.alloca %0 x i64 {nirqoba.ownership = "mutable_borrowed"} : (i64) -> !llvm.ptr
    llvm.call @nrq_runtime_abi_v1_production() : () -> ()
    %2 = llvm.mlir.constant(2 : i64) : i64
    %3 = llvm.call @nrq_channel_create(%2) : (i64) -> !llvm.ptr
    %4 = llvm.call @nrq_channel_length(%3) : (!llvm.ptr) -> i64
    nrq.print_int %4
    %5 = llvm.call @nrq_channel_is_closed(%3) : (!llvm.ptr) -> i32
    %6 = llvm.mlir.constant(0 : i32) : i32
    %7 = llvm.icmp "ne" %5, %6 : i32
    nrq.print_bool %7
    %8 = llvm.call @nrq_scope_enter() : () -> !llvm.ptr
    %9 = call @producer(%3) : (!llvm.ptr) -> !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)>
    %10 = llvm.mlir.constant(0 : i32) : i32
    %11 = llvm.mlir.constant(1 : i64) : i64
    %12 = llvm.alloca %11 x !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> {alignment = 8 : i64} : (i64) -> !llvm.ptr
    llvm.store %9, %12 : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)>, !llvm.ptr
    %13 = llvm.mlir.constant(40 : i64) : i64
    %14 = llvm.mlir.addressof @__nrq_trampoline___nrq_async_step_producer : !llvm.ptr
    %15 = llvm.call @nrq_task_spawn(%12, %13, %14, %10) : (!llvm.ptr, i64, !llvm.ptr, i32) -> !llvm.ptr
    %16 = llvm.call @nrq_task_await_sync(%15) : (!llvm.ptr) -> i64
    nrq.print_int %16
    %17 = llvm.call @nrq_channel_length(%3) : (!llvm.ptr) -> i64
    nrq.print_int %17
    %18 = llvm.mlir.constant(0 : i64) : i64
    llvm.store %18, %1 {alignment = 8 : i64} : i64, !llvm.ptr
    %19 = llvm.mlir.constant(8 : i64) : i64
    %20 = llvm.call @nrq_channel_try_receive(%3, %1, %19) : (!llvm.ptr, !llvm.ptr, i64) -> i32
    %21 = llvm.sext %20 : i32 to i64
    nrq.print_int %21
    %22 = llvm.load %1 {alignment = 8 : i64} : !llvm.ptr -> i64
    nrq.print_int %22
    llvm.call @nrq_task_release(%15) : (!llvm.ptr) -> ()
    llvm.call @nrq_scope_exit(%8) : (!llvm.ptr) -> ()
    %23 = llvm.mlir.constant(0 : i64) : i64
    llvm.call @nrq_runtime_shutdown() : () -> ()
    return %23 : i64
  }
  func.func @AsyncState_producer_resume(%arg0: !llvm.ptr {llvm.noalias, llvm.nocapture, nirqoba.ownership = "mutable_borrowed"}) attributes {nirqoba.lifetime_relations = "parameter:self:mutable", passthrough = ["nounwind"]} {
    %0 = llvm.mlir.constant(0 : i64) : i64
    %1 = llvm.mlir.constant(0 : i32) : i32
    %2 = llvm.getelementptr %arg0[%0] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %3 = llvm.load %2 {alignment = 8 : i64} : !llvm.ptr -> i64
    llvm.br ^bb1
  ^bb1:  // pred: ^bb0
    %4 = llvm.mlir.constant(1 : i64) : i64
    %5 = llvm.icmp "eq" %3, %4 : i64
    llvm.cond_br %5, ^bb2, ^bb3
  ^bb2:  // pred: ^bb1
    llvm.br ^bb6
  ^bb3:  // pred: ^bb1
    %6 = llvm.mlir.constant(2 : i64) : i64
    %7 = llvm.icmp "eq" %3, %6 : i64
    llvm.cond_br %7, ^bb4, ^bb5
  ^bb4:  // pred: ^bb3
    llvm.br ^bb7
  ^bb5:  // pred: ^bb3
    llvm.br ^bb8
  ^bb6:  // 2 preds: ^bb2, ^bb10
    %8 = llvm.call @nrq_task_check_cancel() : () -> i32
    %9 = llvm.mlir.constant(0 : i32) : i32
    %10 = llvm.icmp "ne" %8, %9 : i32
    llvm.cond_br %10, ^bb11, ^bb12
  ^bb7:  // 2 preds: ^bb4, ^bb16
    %11 = llvm.call @nrq_task_check_cancel() : () -> i32
    %12 = llvm.mlir.constant(0 : i32) : i32
    %13 = llvm.icmp "ne" %11, %12 : i32
    llvm.cond_br %13, ^bb17, ^bb18
  ^bb8:  // pred: ^bb5
    %14 = llvm.mlir.constant(1 : i64) : i64
    %15 = llvm.mlir.constant(0 : i32) : i32
    %16 = llvm.getelementptr %arg0[%14] : (!llvm.ptr, i64) -> !llvm.ptr, !llvm.ptr
    %17 = llvm.load %16 : !llvm.ptr -> !llvm.ptr
    %18 = llvm.call @nrq_channel_length(%17) : (!llvm.ptr) -> i64
    nrq.print_int %18
    %19 = llvm.mlir.constant(1 : i64) : i64
    %20 = llvm.mlir.constant(0 : i32) : i32
    %21 = llvm.getelementptr %arg0[%19] : (!llvm.ptr, i64) -> !llvm.ptr, !llvm.ptr
    %22 = llvm.load %21 : !llvm.ptr -> !llvm.ptr
    %23 = llvm.mlir.constant(41 : i64) : i64
    %24 = llvm.call @nrq_channel_send(%22, %23) : (!llvm.ptr, i64) -> !llvm.ptr
    %25 = llvm.call @nrq_task_handle_to_i64(%24) : (!llvm.ptr) -> i64
    %26 = llvm.mlir.constant(4 : i64) : i64
    %27 = llvm.mlir.constant(0 : i32) : i32
    %28 = llvm.getelementptr %arg0[%26] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %25, %28 {alignment = 8 : i64} : i64, !llvm.ptr
    %29 = llvm.mlir.constant(4 : i64) : i64
    %30 = llvm.mlir.constant(0 : i32) : i32
    %31 = llvm.getelementptr %arg0[%29] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %32 = llvm.load %31 {alignment = 8 : i64} : !llvm.ptr -> i64
    %33 = llvm.call @nrq_task_handle_from_i64(%32) : (i64) -> !llvm.ptr
    %34 = llvm.call @nrq_task_suspend_on(%33) : (!llvm.ptr) -> i32
    %35 = llvm.mlir.constant(0 : i32) : i32
    %36 = llvm.icmp "ne" %34, %35 : i32
    llvm.cond_br %36, ^bb9, ^bb10
  ^bb9:  // pred: ^bb8
    %37 = llvm.mlir.constant(1 : i64) : i64
    %38 = llvm.mlir.constant(0 : i64) : i64
    %39 = llvm.mlir.constant(0 : i32) : i32
    %40 = llvm.getelementptr %arg0[%38] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %37, %40 {alignment = 8 : i64} : i64, !llvm.ptr
    return
  ^bb10:  // pred: ^bb8
    llvm.br ^bb6
  ^bb11:  // pred: ^bb6
    %41 = llvm.mlir.constant(4 : i64) : i64
    %42 = llvm.mlir.constant(0 : i32) : i32
    %43 = llvm.getelementptr %arg0[%41] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %44 = llvm.load %43 {alignment = 8 : i64} : !llvm.ptr -> i64
    %45 = llvm.call @nrq_task_handle_from_i64(%44) : (i64) -> !llvm.ptr
    llvm.call @nrq_task_release(%45) : (!llvm.ptr) -> ()
    %46 = llvm.mlir.constant(-1 : i64) : i64
    %47 = llvm.mlir.constant(0 : i64) : i64
    %48 = llvm.mlir.constant(0 : i32) : i32
    %49 = llvm.getelementptr %arg0[%47] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %46, %49 {alignment = 8 : i64} : i64, !llvm.ptr
    return
  ^bb12:  // pred: ^bb6
    %50 = llvm.mlir.constant(4 : i64) : i64
    %51 = llvm.mlir.constant(0 : i32) : i32
    %52 = llvm.getelementptr %arg0[%50] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %53 = llvm.load %52 {alignment = 8 : i64} : !llvm.ptr -> i64
    %54 = llvm.call @nrq_task_handle_from_i64(%53) : (i64) -> !llvm.ptr
    %55 = llvm.call @nrq_task_extract_result(%54) : (!llvm.ptr) -> i64
    %56 = llvm.mlir.constant(0 : i64) : i64
    %57 = llvm.icmp "ne" %55, %56 : i64
    %58 = llvm.mlir.constant(2 : i64) : i64
    %59 = llvm.mlir.constant(0 : i32) : i32
    %60 = llvm.getelementptr %arg0[%58] : (!llvm.ptr, i64) -> !llvm.ptr, i1
    llvm.store %57, %60 : i1, !llvm.ptr
    %61 = llvm.mlir.constant(4 : i64) : i64
    %62 = llvm.mlir.constant(0 : i32) : i32
    %63 = llvm.getelementptr %arg0[%61] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %64 = llvm.load %63 {alignment = 8 : i64} : !llvm.ptr -> i64
    %65 = llvm.call @nrq_task_handle_from_i64(%64) : (i64) -> !llvm.ptr
    llvm.call @nrq_task_release(%65) : (!llvm.ptr) -> ()
    %66 = llvm.call @nrq_task_check_cancel() : () -> i32
    %67 = llvm.mlir.constant(0 : i32) : i32
    %68 = llvm.icmp "ne" %66, %67 : i32
    llvm.cond_br %68, ^bb13, ^bb14
  ^bb13:  // pred: ^bb12
    %69 = llvm.mlir.constant(-1 : i64) : i64
    %70 = llvm.mlir.constant(0 : i64) : i64
    %71 = llvm.mlir.constant(0 : i32) : i32
    %72 = llvm.getelementptr %arg0[%70] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %69, %72 {alignment = 8 : i64} : i64, !llvm.ptr
    return
  ^bb14:  // pred: ^bb12
    %73 = llvm.mlir.constant(2 : i64) : i64
    %74 = llvm.mlir.constant(0 : i32) : i32
    %75 = llvm.getelementptr %arg0[%73] : (!llvm.ptr, i64) -> !llvm.ptr, i1
    %76 = llvm.load %75 : !llvm.ptr -> i1
    nrq.print_bool %76
    %77 = llvm.mlir.constant(1 : i64) : i64
    %78 = llvm.mlir.constant(0 : i32) : i32
    %79 = llvm.getelementptr %arg0[%77] : (!llvm.ptr, i64) -> !llvm.ptr, !llvm.ptr
    %80 = llvm.load %79 : !llvm.ptr -> !llvm.ptr
    %81 = llvm.call @nrq_channel_length(%80) : (!llvm.ptr) -> i64
    nrq.print_int %81
    %82 = llvm.mlir.constant(1 : i64) : i64
    %83 = llvm.mlir.constant(0 : i32) : i32
    %84 = llvm.getelementptr %arg0[%82] : (!llvm.ptr, i64) -> !llvm.ptr, !llvm.ptr
    %85 = llvm.load %84 : !llvm.ptr -> !llvm.ptr
    %86 = llvm.mlir.constant(42 : i64) : i64
    %87 = llvm.call @nrq_channel_send(%85, %86) : (!llvm.ptr, i64) -> !llvm.ptr
    %88 = llvm.call @nrq_task_handle_to_i64(%87) : (!llvm.ptr) -> i64
    %89 = llvm.mlir.constant(5 : i64) : i64
    %90 = llvm.mlir.constant(0 : i32) : i32
    %91 = llvm.getelementptr %arg0[%89] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %88, %91 {alignment = 8 : i64} : i64, !llvm.ptr
    %92 = llvm.mlir.constant(5 : i64) : i64
    %93 = llvm.mlir.constant(0 : i32) : i32
    %94 = llvm.getelementptr %arg0[%92] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %95 = llvm.load %94 {alignment = 8 : i64} : !llvm.ptr -> i64
    %96 = llvm.call @nrq_task_handle_from_i64(%95) : (i64) -> !llvm.ptr
    %97 = llvm.call @nrq_task_suspend_on(%96) : (!llvm.ptr) -> i32
    %98 = llvm.mlir.constant(0 : i32) : i32
    %99 = llvm.icmp "ne" %97, %98 : i32
    llvm.cond_br %99, ^bb15, ^bb16
  ^bb15:  // pred: ^bb14
    %100 = llvm.mlir.constant(2 : i64) : i64
    %101 = llvm.mlir.constant(0 : i64) : i64
    %102 = llvm.mlir.constant(0 : i32) : i32
    %103 = llvm.getelementptr %arg0[%101] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %100, %103 {alignment = 8 : i64} : i64, !llvm.ptr
    return
  ^bb16:  // pred: ^bb14
    llvm.br ^bb7
  ^bb17:  // pred: ^bb7
    %104 = llvm.mlir.constant(5 : i64) : i64
    %105 = llvm.mlir.constant(0 : i32) : i32
    %106 = llvm.getelementptr %arg0[%104] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %107 = llvm.load %106 {alignment = 8 : i64} : !llvm.ptr -> i64
    %108 = llvm.call @nrq_task_handle_from_i64(%107) : (i64) -> !llvm.ptr
    llvm.call @nrq_task_release(%108) : (!llvm.ptr) -> ()
    %109 = llvm.mlir.constant(-1 : i64) : i64
    %110 = llvm.mlir.constant(0 : i64) : i64
    %111 = llvm.mlir.constant(0 : i32) : i32
    %112 = llvm.getelementptr %arg0[%110] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %109, %112 {alignment = 8 : i64} : i64, !llvm.ptr
    return
  ^bb18:  // pred: ^bb7
    %113 = llvm.mlir.constant(5 : i64) : i64
    %114 = llvm.mlir.constant(0 : i32) : i32
    %115 = llvm.getelementptr %arg0[%113] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %116 = llvm.load %115 {alignment = 8 : i64} : !llvm.ptr -> i64
    %117 = llvm.call @nrq_task_handle_from_i64(%116) : (i64) -> !llvm.ptr
    %118 = llvm.call @nrq_task_extract_result(%117) : (!llvm.ptr) -> i64
    %119 = llvm.mlir.constant(0 : i64) : i64
    %120 = llvm.icmp "ne" %118, %119 : i64
    %121 = llvm.mlir.constant(3 : i64) : i64
    %122 = llvm.mlir.constant(0 : i32) : i32
    %123 = llvm.getelementptr %arg0[%121] : (!llvm.ptr, i64) -> !llvm.ptr, i1
    llvm.store %120, %123 : i1, !llvm.ptr
    %124 = llvm.mlir.constant(5 : i64) : i64
    %125 = llvm.mlir.constant(0 : i32) : i32
    %126 = llvm.getelementptr %arg0[%124] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %127 = llvm.load %126 {alignment = 8 : i64} : !llvm.ptr -> i64
    %128 = llvm.call @nrq_task_handle_from_i64(%127) : (i64) -> !llvm.ptr
    llvm.call @nrq_task_release(%128) : (!llvm.ptr) -> ()
    %129 = llvm.call @nrq_task_check_cancel() : () -> i32
    %130 = llvm.mlir.constant(0 : i32) : i32
    %131 = llvm.icmp "ne" %129, %130 : i32
    llvm.cond_br %131, ^bb19, ^bb20
  ^bb19:  // pred: ^bb18
    %132 = llvm.mlir.constant(-1 : i64) : i64
    %133 = llvm.mlir.constant(0 : i64) : i64
    %134 = llvm.mlir.constant(0 : i32) : i32
    %135 = llvm.getelementptr %arg0[%133] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %132, %135 {alignment = 8 : i64} : i64, !llvm.ptr
    return
  ^bb20:  // pred: ^bb18
    %136 = llvm.mlir.constant(3 : i64) : i64
    %137 = llvm.mlir.constant(0 : i32) : i32
    %138 = llvm.getelementptr %arg0[%136] : (!llvm.ptr, i64) -> !llvm.ptr, i1
    %139 = llvm.load %138 : !llvm.ptr -> i1
    nrq.print_bool %139
    %140 = llvm.mlir.constant(1 : i64) : i64
    %141 = llvm.mlir.constant(0 : i32) : i32
    %142 = llvm.getelementptr %arg0[%140] : (!llvm.ptr, i64) -> !llvm.ptr, !llvm.ptr
    %143 = llvm.load %142 : !llvm.ptr -> !llvm.ptr
    %144 = llvm.call @nrq_channel_length(%143) : (!llvm.ptr) -> i64
    nrq.print_int %144
    %145 = llvm.mlir.constant(1 : i64) : i64
    %146 = llvm.mlir.constant(6 : i64) : i64
    %147 = llvm.mlir.constant(0 : i32) : i32
    %148 = llvm.getelementptr %arg0[%146] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %145, %148 {alignment = 8 : i64} : i64, !llvm.ptr
    %149 = llvm.mlir.constant(-1 : i64) : i64
    %150 = llvm.mlir.constant(0 : i64) : i64
    %151 = llvm.mlir.constant(0 : i32) : i32
    %152 = llvm.getelementptr %arg0[%150] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    llvm.store %149, %152 {alignment = 8 : i64} : i64, !llvm.ptr
    return
  }
  func.func @__nrq_async_step_producer(%arg0: !llvm.ptr {llvm.noalias, llvm.nocapture, nirqoba.ownership = "mutable_borrowed"}) -> i64 attributes {nirqoba.lifetime_relations = "parameter:self:mutable", passthrough = ["nounwind"]} {
    call @AsyncState_producer_resume(%arg0) : (!llvm.ptr) -> ()
    %0 = llvm.call @nrq_task_poll_step_status() : () -> i64
    %1 = llvm.mlir.constant(0 : i64) : i64
    %2 = llvm.icmp "slt" %0, %1 : i64
    llvm.cond_br %2, ^bb1, ^bb2
  ^bb1:  // pred: ^bb0
    return %0 : i64
  ^bb2:  // pred: ^bb0
    %3 = llvm.mlir.constant(0 : i64) : i64
    %4 = llvm.mlir.constant(0 : i32) : i32
    %5 = llvm.getelementptr %arg0[%3] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %6 = llvm.load %5 {alignment = 8 : i64} : !llvm.ptr -> i64
    %7 = llvm.mlir.constant(-1 : i64) : i64
    %8 = llvm.icmp "eq" %6, %7 : i64
    llvm.cond_br %8, ^bb3, ^bb4
  ^bb3:  // pred: ^bb2
    %9 = llvm.mlir.constant(6 : i64) : i64
    %10 = llvm.mlir.constant(0 : i32) : i32
    %11 = llvm.getelementptr %arg0[%9] : (!llvm.ptr, i64) -> !llvm.ptr, i64
    %12 = llvm.load %11 {alignment = 8 : i64} : !llvm.ptr -> i64
    llvm.call @nrq_task_set_current_result(%12) : (i64) -> ()
    %13 = llvm.mlir.constant(0 : i64) : i64
    return %13 : i64
  ^bb4:  // pred: ^bb2
    return %0 : i64
  }
  llvm.func internal @__nrq_trampoline___nrq_async_step_producer(%arg0: !llvm.ptr) -> i64 {
    %0 = func.call @__nrq_async_step_producer(%arg0) : (!llvm.ptr) -> i64
    llvm.return %0 : i64
  }
}


// === Lowered MLIR (LLVM dialect) ===
module {
  llvm.func @nrq_print_bool(i32) -> i32 attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func @nrq_print_int(i64) -> i32 attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func @nrq_task_set_current_result(i64)
  llvm.func @nrq_task_poll_step_status() -> i64
  llvm.func @nrq_task_extract_result(!llvm.ptr) -> i64
  llvm.func @nrq_task_check_cancel() -> i32
  llvm.func @nrq_task_suspend_on(!llvm.ptr) -> i32
  llvm.func @nrq_task_handle_from_i64(i64) -> !llvm.ptr
  llvm.func @nrq_task_handle_to_i64(!llvm.ptr) -> i64
  llvm.func @nrq_channel_send(!llvm.ptr, i64) -> !llvm.ptr
  llvm.func @nrq_runtime_shutdown()
  llvm.func @nrq_scope_exit(!llvm.ptr)
  llvm.func @nrq_task_release(!llvm.ptr)
  llvm.func @nrq_channel_try_receive(!llvm.ptr, !llvm.ptr, i64) -> i32
  llvm.func @nrq_task_await_sync(!llvm.ptr) -> i64
  llvm.func @nrq_task_spawn(!llvm.ptr, i64, !llvm.ptr, i32) -> !llvm.ptr
  llvm.func @nrq_scope_enter() -> !llvm.ptr
  llvm.func @nrq_channel_is_closed(!llvm.ptr) -> i32
  llvm.func @nrq_channel_length(!llvm.ptr) -> i64
  llvm.func @nrq_channel_create(i64) -> !llvm.ptr
  llvm.func @nrq_runtime_abi_v1_production() attributes {memory_effects = #llvm.memory_effects<other = readwrite, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>, no_unwind, passthrough = ["nounwind", "willreturn"], will_return}
  llvm.func internal @producer(%arg0: !llvm.ptr) -> !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> attributes {memory_effects = #llvm.memory_effects<other = none, argMem = none, inaccessibleMem = none, errnoMem = none, targetMem0 = none, targetMem1 = none>} {
    %0 = llvm.mlir.constant(0 : i64) : i64
    %1 = llvm.mlir.constant(false) : i1
    %2 = llvm.mlir.undef : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)>
    %3 = llvm.insertvalue %0, %2[0] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %4 = llvm.insertvalue %arg0, %3[4] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %5 = llvm.insertvalue %1, %4[5] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %6 = llvm.insertvalue %1, %5[6] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %7 = llvm.insertvalue %0, %6[1] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %8 = llvm.insertvalue %0, %7[2] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    %9 = llvm.insertvalue %0, %8[3] : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> 
    llvm.return %9 : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)>
  }
  llvm.func @main() -> i64 attributes {nirqoba.lifetime_relations = "lexical:mutable"} {
    %0 = llvm.mlir.constant(8 : i64) : i64
    %1 = llvm.mlir.constant(0 : i64) : i64
    %2 = llvm.mlir.addressof @__nrq_trampoline___nrq_async_step_producer : !llvm.ptr
    %3 = llvm.mlir.constant(40 : i64) : i64
    %4 = llvm.mlir.constant(0 : i32) : i32
    %5 = llvm.mlir.constant(2 : i64) : i64
    %6 = llvm.mlir.constant(1 : i64) : i64
    %7 = llvm.alloca %6 x i64 {nirqoba.ownership = "mutable_borrowed"} : (i64) -> !llvm.ptr
    llvm.call @nrq_runtime_abi_v1_production() : () -> ()
    %8 = llvm.call @nrq_channel_create(%5) : (i64) -> !llvm.ptr
    %9 = llvm.call @nrq_channel_length(%8) : (!llvm.ptr) -> i64
    %10 = llvm.call @nrq_print_int(%9) : (i64) -> i32
    %11 = llvm.call @nrq_channel_is_closed(%8) : (!llvm.ptr) -> i32
    %12 = llvm.icmp "ne" %11, %4 : i32
    %13 = llvm.zext %12 : i1 to i32
    %14 = llvm.call @nrq_print_bool(%13) : (i32) -> i32
    %15 = llvm.call @nrq_scope_enter() : () -> !llvm.ptr
    %16 = llvm.call @producer(%8) : (!llvm.ptr) -> !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)>
    %17 = llvm.alloca %6 x !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)> {alignment = 8 : i64} : (i64) -> !llvm.ptr
    llvm.store %16, %17 : !llvm.struct<(i64, i64, i64, i64, ptr, i1, i1)>, !llvm.ptr
    %18 = llvm.call @nrq_task_spawn(%17, %3, %2, %4) : (!llvm.ptr, i64, !llvm.ptr, i32) -> !llvm.ptr
    %19 = llvm.call @nrq_task_await_sync(%18) : (!llvm.ptr) -> i64
    %20 = llvm.call @nrq_print_int(%19) : (i64) -> i32
    %21 = llvm.call @nrq_channel_length(%8) : (!llvm.ptr) -> i64
    %22 = llvm.call @nrq_print_int(%21) : (i64) -> i32
    llvm.store %1, %7 {alignment = 8 : i64} : i64, !llvm.ptr
    %23 = llvm.call @nrq_channel_try_receive(%8, %7, %0) : (!llvm.ptr, !llvm.ptr, i64) -> i32
    %24 = llvm.sext %23 : i32 to i64
    %25 = llvm.call @nrq_print_int(%24) : (i64) -> i32
    %26 = llvm.load %7 {alignment = 8 : i64} : !llvm.ptr -> i64
    %27 = llvm.call @nrq_print_int(%26) : (i64) -> i32
    llvm.call @nrq_task_release(%18) : (!llvm.ptr) -> ()
    llvm.call @nrq_scope_exit(%15) : (!llvm.ptr) -> ()
    llvm.call @nrq_runtime_shutdown() : () -> ()
    llvm.return %1 : i64
  }
  llvm.func internal @AsyncState_producer_resume(%arg0: !llvm.ptr {llvm.noalias, llvm.nocapture, nirqoba.ownership = "mutable_borrowed"}) attributes {nirqoba.lifetime_relations = "parameter:self:mutable"} {
    %0 = llvm.mlir.constant(42 : i64) : i64
    %1 = llvm.mlir.constant(-1 : i64) : i64
    %2 = llvm.mlir.constant(41 : i64) : i64
    %3 = llvm.mlir.constant(2 : i64) : i64
    %4 = llvm.mlir.constant(1 : i64) : i64
    %5 = llvm.mlir.constant(0 : i64) : i64
    %6 = llvm.mlir.constant(0 : i32) : i32
    %7 = llvm.load %arg0 {alignment = 8 : i64} : !llvm.ptr -> i64
    llvm.br ^bb1
  ^bb1:  // pred: ^bb0
    %8 = llvm.icmp "eq" %7, %4 : i64
    llvm.cond_br %8, ^bb2, ^bb3
  ^bb2:  // pred: ^bb1
    llvm.br ^bb6
  ^bb3:  // pred: ^bb1
    %9 = llvm.icmp "eq" %7, %3 : i64
    llvm.cond_br %9, ^bb4, ^bb5
  ^bb4:  // pred: ^bb3
    llvm.br ^bb7
  ^bb5:  // pred: ^bb3
    llvm.br ^bb8
  ^bb6:  // 2 preds: ^bb2, ^bb10
    %10 = llvm.call @nrq_task_check_cancel() : () -> i32
    %11 = llvm.icmp "ne" %10, %6 : i32
    llvm.cond_br %11, ^bb11, ^bb12
  ^bb7:  // 2 preds: ^bb4, ^bb16
    %12 = llvm.call @nrq_task_check_cancel() : () -> i32
    %13 = llvm.icmp "ne" %12, %6 : i32
    llvm.cond_br %13, ^bb17, ^bb18
  ^bb8:  // pred: ^bb5
    %14 = llvm.getelementptr %arg0[1] : (!llvm.ptr) -> !llvm.ptr, !llvm.ptr
    %15 = llvm.load %14 : !llvm.ptr -> !llvm.ptr
    %16 = llvm.call @nrq_channel_length(%15) : (!llvm.ptr) -> i64
    %17 = llvm.call @nrq_print_int(%16) : (i64) -> i32
    %18 = llvm.load %14 : !llvm.ptr -> !llvm.ptr
    %19 = llvm.call @nrq_channel_send(%18, %2) : (!llvm.ptr, i64) -> !llvm.ptr
    %20 = llvm.call @nrq_task_handle_to_i64(%19) : (!llvm.ptr) -> i64
    %21 = llvm.getelementptr %arg0[4] : (!llvm.ptr) -> !llvm.ptr, i64
    llvm.store %20, %21 {alignment = 8 : i64} : i64, !llvm.ptr
    %22 = llvm.load %21 {alignment = 8 : i64} : !llvm.ptr -> i64
    %23 = llvm.call @nrq_task_handle_from_i64(%22) : (i64) -> !llvm.ptr
    %24 = llvm.call @nrq_task_suspend_on(%23) : (!llvm.ptr) -> i32
    %25 = llvm.icmp "ne" %24, %6 : i32
    llvm.cond_br %25, ^bb9, ^bb10
  ^bb9:  // pred: ^bb8
    llvm.store %4, %arg0 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.return
  ^bb10:  // pred: ^bb8
    llvm.br ^bb6
  ^bb11:  // pred: ^bb6
    %26 = llvm.getelementptr %arg0[4] : (!llvm.ptr) -> !llvm.ptr, i64
    %27 = llvm.load %26 {alignment = 8 : i64} : !llvm.ptr -> i64
    %28 = llvm.call @nrq_task_handle_from_i64(%27) : (i64) -> !llvm.ptr
    llvm.call @nrq_task_release(%28) : (!llvm.ptr) -> ()
    llvm.store %1, %arg0 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.return
  ^bb12:  // pred: ^bb6
    %29 = llvm.getelementptr %arg0[4] : (!llvm.ptr) -> !llvm.ptr, i64
    %30 = llvm.load %29 {alignment = 8 : i64} : !llvm.ptr -> i64
    %31 = llvm.call @nrq_task_handle_from_i64(%30) : (i64) -> !llvm.ptr
    %32 = llvm.call @nrq_task_extract_result(%31) : (!llvm.ptr) -> i64
    %33 = llvm.icmp "ne" %32, %5 : i64
    %34 = llvm.getelementptr %arg0[2] : (!llvm.ptr) -> !llvm.ptr, i1
    llvm.store %33, %34 : i1, !llvm.ptr
    %35 = llvm.load %29 {alignment = 8 : i64} : !llvm.ptr -> i64
    %36 = llvm.call @nrq_task_handle_from_i64(%35) : (i64) -> !llvm.ptr
    llvm.call @nrq_task_release(%36) : (!llvm.ptr) -> ()
    %37 = llvm.call @nrq_task_check_cancel() : () -> i32
    %38 = llvm.icmp "ne" %37, %6 : i32
    llvm.cond_br %38, ^bb13, ^bb14
  ^bb13:  // pred: ^bb12
    llvm.store %1, %arg0 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.return
  ^bb14:  // pred: ^bb12
    %39 = llvm.load %34 : !llvm.ptr -> i1
    %40 = llvm.zext %39 : i1 to i32
    %41 = llvm.call @nrq_print_bool(%40) : (i32) -> i32
    %42 = llvm.getelementptr %arg0[1] : (!llvm.ptr) -> !llvm.ptr, !llvm.ptr
    %43 = llvm.load %42 : !llvm.ptr -> !llvm.ptr
    %44 = llvm.call @nrq_channel_length(%43) : (!llvm.ptr) -> i64
    %45 = llvm.call @nrq_print_int(%44) : (i64) -> i32
    %46 = llvm.load %42 : !llvm.ptr -> !llvm.ptr
    %47 = llvm.call @nrq_channel_send(%46, %0) : (!llvm.ptr, i64) -> !llvm.ptr
    %48 = llvm.call @nrq_task_handle_to_i64(%47) : (!llvm.ptr) -> i64
    %49 = llvm.getelementptr %arg0[5] : (!llvm.ptr) -> !llvm.ptr, i64
    llvm.store %48, %49 {alignment = 8 : i64} : i64, !llvm.ptr
    %50 = llvm.load %49 {alignment = 8 : i64} : !llvm.ptr -> i64
    %51 = llvm.call @nrq_task_handle_from_i64(%50) : (i64) -> !llvm.ptr
    %52 = llvm.call @nrq_task_suspend_on(%51) : (!llvm.ptr) -> i32
    %53 = llvm.icmp "ne" %52, %6 : i32
    llvm.cond_br %53, ^bb15, ^bb16
  ^bb15:  // pred: ^bb14
    llvm.store %3, %arg0 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.return
  ^bb16:  // pred: ^bb14
    llvm.br ^bb7
  ^bb17:  // pred: ^bb7
    %54 = llvm.getelementptr %arg0[5] : (!llvm.ptr) -> !llvm.ptr, i64
    %55 = llvm.load %54 {alignment = 8 : i64} : !llvm.ptr -> i64
    %56 = llvm.call @nrq_task_handle_from_i64(%55) : (i64) -> !llvm.ptr
    llvm.call @nrq_task_release(%56) : (!llvm.ptr) -> ()
    llvm.store %1, %arg0 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.return
  ^bb18:  // pred: ^bb7
    %57 = llvm.getelementptr %arg0[5] : (!llvm.ptr) -> !llvm.ptr, i64
    %58 = llvm.load %57 {alignment = 8 : i64} : !llvm.ptr -> i64
    %59 = llvm.call @nrq_task_handle_from_i64(%58) : (i64) -> !llvm.ptr
    %60 = llvm.call @nrq_task_extract_result(%59) : (!llvm.ptr) -> i64
    %61 = llvm.icmp "ne" %60, %5 : i64
    %62 = llvm.getelementptr %arg0[3] : (!llvm.ptr) -> !llvm.ptr, i1
    llvm.store %61, %62 : i1, !llvm.ptr
    %63 = llvm.load %57 {alignment = 8 : i64} : !llvm.ptr -> i64
    %64 = llvm.call @nrq_task_handle_from_i64(%63) : (i64) -> !llvm.ptr
    llvm.call @nrq_task_release(%64) : (!llvm.ptr) -> ()
    %65 = llvm.call @nrq_task_check_cancel() : () -> i32
    %66 = llvm.icmp "ne" %65, %6 : i32
    llvm.cond_br %66, ^bb19, ^bb20
  ^bb19:  // pred: ^bb18
    llvm.store %1, %arg0 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.return
  ^bb20:  // pred: ^bb18
    %67 = llvm.load %62 : !llvm.ptr -> i1
    %68 = llvm.zext %67 : i1 to i32
    %69 = llvm.call @nrq_print_bool(%68) : (i32) -> i32
    %70 = llvm.getelementptr %arg0[1] : (!llvm.ptr) -> !llvm.ptr, !llvm.ptr
    %71 = llvm.load %70 : !llvm.ptr -> !llvm.ptr
    %72 = llvm.call @nrq_channel_length(%71) : (!llvm.ptr) -> i64
    %73 = llvm.call @nrq_print_int(%72) : (i64) -> i32
    %74 = llvm.getelementptr %arg0[6] : (!llvm.ptr) -> !llvm.ptr, i64
    llvm.store %4, %74 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.store %1, %arg0 {alignment = 8 : i64} : i64, !llvm.ptr
    llvm.return
  }
  llvm.func internal @__nrq_async_step_producer(%arg0: !llvm.ptr {llvm.noalias, llvm.nocapture, nirqoba.ownership = "mutable_borrowed"}) -> i64 attributes {nirqoba.lifetime_relations = "parameter:self:mutable"} {
    %0 = llvm.mlir.constant(-1 : i64) : i64
    %1 = llvm.mlir.constant(0 : i64) : i64
    llvm.call @AsyncState_producer_resume(%arg0) : (!llvm.ptr) -> ()
    %2 = llvm.call @nrq_task_poll_step_status() : () -> i64
    %3 = llvm.icmp "slt" %2, %1 : i64
    llvm.cond_br %3, ^bb1, ^bb2
  ^bb1:  // pred: ^bb0
    llvm.return %2 : i64
  ^bb2:  // pred: ^bb0
    %4 = llvm.load %arg0 {alignment = 8 : i64} : !llvm.ptr -> i64
    %5 = llvm.icmp "eq" %4, %0 : i64
    llvm.cond_br %5, ^bb3, ^bb4
  ^bb3:  // pred: ^bb2
    %6 = llvm.getelementptr %arg0[6] : (!llvm.ptr) -> !llvm.ptr, i64
    %7 = llvm.load %6 {alignment = 8 : i64} : !llvm.ptr -> i64
    llvm.call @nrq_task_set_current_result(%7) : (i64) -> ()
    llvm.return %1 : i64
  ^bb4:  // pred: ^bb2
    llvm.return %2 : i64
  }
  llvm.func internal @__nrq_trampoline___nrq_async_step_producer(%arg0: !llvm.ptr) -> i64 {
    %0 = llvm.call tail @__nrq_async_step_producer(%arg0) : (!llvm.ptr) -> i64
    llvm.return %0 : i64
  }
}

