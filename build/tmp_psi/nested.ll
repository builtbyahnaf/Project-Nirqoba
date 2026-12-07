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
  %4 = alloca ptr, i64 1, align 8
  %5 = alloca ptr, i64 1, align 8
  %6 = alloca i64, i64 1, align 8
  %7 = alloca i64, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  store i64 0, ptr %7, align 8
  store i64 0, ptr %6, align 8
  %8 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %8, ptr %5, align 8
  br label %9

9:                                                ; preds = %42, %0
  %10 = load i64, ptr %6, align 8
  %11 = icmp slt i64 %10, 2
  br i1 %11, label %12, label %25

12:                                               ; preds = %9
  %13 = load ptr, ptr %5, align 8
  %14 = call ptr @nrq_cdmm_arena_allocate(ptr %13, i64 8192, i64 8)
  store ptr %14, ptr %4, align 8
  %15 = load i64, ptr %6, align 8
  %16 = load ptr, ptr %4, align 8
  store i64 %15, ptr %16, align 8
  %17 = load i64, ptr %7, align 8
  %18 = load ptr, ptr %4, align 8
  %19 = load i64, ptr %18, align 8
  %20 = add i64 %17, %19
  store i64 %20, ptr %7, align 8
  store i64 0, ptr %3, align 8
  %21 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %21, ptr %2, align 8
  br label %28

22:                                               ; preds = %25
  %23 = load i64, ptr %7, align 8
  %24 = call i32 @nrq_print_int(i64 %23)
  call void @nrq_runtime_shutdown()
  ret i64 0

25:                                               ; preds = %9
  %26 = load ptr, ptr %5, align 8
  %27 = call i32 @nrq_cdmm_arena_destroy(ptr %26)
  br label %22

28:                                               ; preds = %31, %12
  %29 = load i64, ptr %3, align 8
  %30 = icmp slt i64 %29, 3
  br i1 %30, label %31, label %45

31:                                               ; preds = %28
  %32 = load ptr, ptr %2, align 8
  %33 = call ptr @nrq_cdmm_arena_allocate(ptr %32, i64 8192, i64 8)
  store ptr %33, ptr %1, align 8
  %34 = load i64, ptr %3, align 8
  %35 = load ptr, ptr %1, align 8
  store i64 %34, ptr %35, align 8
  %36 = load i64, ptr %7, align 8
  %37 = load ptr, ptr %1, align 8
  %38 = load i64, ptr %37, align 8
  %39 = add i64 %36, %38
  store i64 %39, ptr %7, align 8
  %40 = load i64, ptr %3, align 8
  %41 = add i64 %40, 1
  store i64 %41, ptr %3, align 8
  store ptr null, ptr %1, align 8
  br label %28

42:                                               ; preds = %45
  %43 = load i64, ptr %6, align 8
  %44 = add i64 %43, 1
  store i64 %44, ptr %6, align 8
  store ptr null, ptr %4, align 8
  br label %9

45:                                               ; preds = %28
  %46 = load ptr, ptr %2, align 8
  %47 = call i32 @nrq_cdmm_arena_destroy(ptr %46)
  br label %42
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
