; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare i32 @nrq_cdmm_arena_destroy(ptr)

declare noalias align 8 ptr @nrq_cdmm_arena_allocate(ptr, i64, i64)

declare ptr @nrq_cdmm_arena_create(i64, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca i64, i64 1, align 8
  %4 = alloca i64, i64 1, align 8
  %5 = alloca ptr, i64 1, align 8
  %6 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %6, ptr %5, align 8
  call void @nrq_runtime_abi_v1_production()
  store i64 0, ptr %4, align 8
  store i64 0, ptr %3, align 8
  %7 = load ptr, ptr %5, align 8
  %8 = call ptr @nrq_cdmm_arena_allocate(ptr %7, i64 8192, i64 8)
  store i64 7, ptr %8, align 8
  %9 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %9, ptr %2, align 8
  br label %10

10:                                               ; preds = %13, %0
  %11 = load i64, ptr %3, align 8
  %12 = icmp slt i64 %11, 3
  br i1 %12, label %13, label %31

13:                                               ; preds = %10
  %14 = load ptr, ptr %2, align 8
  %15 = call ptr @nrq_cdmm_arena_allocate(ptr %14, i64 8192, i64 8)
  store ptr %15, ptr %1, align 8
  %16 = load i64, ptr %3, align 8
  %17 = load ptr, ptr %1, align 8
  store i64 %16, ptr %17, align 8
  %18 = load i64, ptr %4, align 8
  %19 = load ptr, ptr %1, align 8
  %20 = load i64, ptr %19, align 8
  %21 = add i64 %18, %20
  store i64 %21, ptr %4, align 8
  %22 = load i64, ptr %3, align 8
  %23 = add i64 %22, 1
  store i64 %23, ptr %3, align 8
  store ptr null, ptr %1, align 8
  br label %10

24:                                               ; preds = %31
  %25 = load i64, ptr %4, align 8
  %26 = load i64, ptr %8, align 8
  %27 = add i64 %25, %26
  %28 = call i32 @nrq_print_int(i64 %27)
  %29 = load ptr, ptr %5, align 8
  %30 = call i32 @nrq_cdmm_arena_destroy(ptr %29)
  call void @nrq_runtime_shutdown()
  ret i64 0

31:                                               ; preds = %10
  %32 = load ptr, ptr %2, align 8
  %33 = call i32 @nrq_cdmm_arena_destroy(ptr %32)
  br label %24
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
