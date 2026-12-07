; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare ptr @nrq_cdmm_arena_allocate(ptr, i64, i64)

declare i32 @nrq_cdmm_arena_destroy(ptr)

declare ptr @nrq_cdmm_arena_create(i64, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca i64, i64 1, align 8
  %4 = alloca i64, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  store i64 0, ptr %4, align 8
  store i64 0, ptr %3, align 8
  %5 = load i64, ptr %4, align 8
  %6 = icmp eq i64 %5, 0
  br i1 %6, label %7, label %9

7:                                                ; preds = %0
  %8 = call i32 @nrq_print_int(i64 0)
  br label %9

9:                                                ; preds = %7, %0
  %10 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %10, ptr %2, align 8
  br label %11

11:                                               ; preds = %14, %9
  %12 = load i64, ptr %3, align 8
  %13 = icmp slt i64 %12, 4
  br i1 %13, label %14, label %28

14:                                               ; preds = %11
  %15 = load ptr, ptr %2, align 8
  %16 = call ptr @nrq_cdmm_arena_allocate(ptr %15, i64 8192, i64 8)
  store ptr %16, ptr %1, align 8
  %17 = load i64, ptr %3, align 8
  %18 = load ptr, ptr %1, align 8
  store i64 %17, ptr %18, align 8
  %19 = load i64, ptr %4, align 8
  %20 = load ptr, ptr %1, align 8
  %21 = load i64, ptr %20, align 8
  %22 = add i64 %19, %21
  store i64 %22, ptr %4, align 8
  %23 = load i64, ptr %3, align 8
  %24 = add i64 %23, 1
  store i64 %24, ptr %3, align 8
  store ptr null, ptr %1, align 8
  br label %11

25:                                               ; preds = %28
  %26 = load i64, ptr %4, align 8
  %27 = call i32 @nrq_print_int(i64 %26)
  call void @nrq_runtime_shutdown()
  ret i64 0

28:                                               ; preds = %11
  %29 = load ptr, ptr %2, align 8
  %30 = call i32 @nrq_cdmm_arena_destroy(ptr %29)
  br label %25
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
