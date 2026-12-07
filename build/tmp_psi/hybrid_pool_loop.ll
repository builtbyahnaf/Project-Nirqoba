; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare i32 @nrq_cdmm_pool_destroy(ptr)

declare i32 @nrq_cdmm_pool_release(ptr, ptr)

declare ptr @nrq_cdmm_pool_allocate(ptr)

declare ptr @nrq_cdmm_pool_create(i64, i64, i64, i32, ptr, ptr)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca i64, i64 1, align 8
  %3 = alloca i64, i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = call ptr @nrq_cdmm_pool_create(i64 8192, i64 8, i64 8, i32 0, ptr null, ptr null)
  store ptr %5, ptr %4, align 8
  call void @nrq_runtime_abi_v1_production()
  store i64 0, ptr %3, align 8
  store i64 0, ptr %2, align 8
  br label %6

6:                                                ; preds = %9, %0
  %7 = load i64, ptr %2, align 8
  %8 = icmp slt i64 %7, 4
  br i1 %8, label %9, label %23

9:                                                ; preds = %6
  %10 = load ptr, ptr %4, align 8
  %11 = call ptr @nrq_cdmm_pool_allocate(ptr %10)
  store ptr %11, ptr %1, align 8
  %12 = load i64, ptr %2, align 8
  %13 = load ptr, ptr %1, align 8
  store i64 %12, ptr %13, align 8
  %14 = load i64, ptr %3, align 8
  %15 = load ptr, ptr %1, align 8
  %16 = load i64, ptr %15, align 8
  %17 = add i64 %14, %16
  store i64 %17, ptr %3, align 8
  %18 = load i64, ptr %2, align 8
  %19 = add i64 %18, 1
  store i64 %19, ptr %2, align 8
  %20 = load ptr, ptr %1, align 8
  %21 = load ptr, ptr %4, align 8
  %22 = call i32 @nrq_cdmm_pool_release(ptr %21, ptr %20)
  store ptr null, ptr %1, align 8
  br label %6

23:                                               ; preds = %6
  %24 = load i64, ptr %3, align 8
  %25 = call i32 @nrq_print_int(i64 %24)
  %26 = load ptr, ptr %4, align 8
  %27 = call i32 @nrq_cdmm_pool_destroy(ptr %26)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
