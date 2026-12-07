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
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = alloca ptr, i64 1, align 8
  %6 = call ptr @nrq_cdmm_pool_create(i64 8192, i64 8, i64 8, i32 0, ptr null, ptr null)
  store ptr %6, ptr %5, align 8
  call void @nrq_runtime_abi_v1_production()
  %7 = load ptr, ptr %5, align 8
  %8 = call ptr @nrq_cdmm_pool_allocate(ptr %7)
  %9 = load ptr, ptr %5, align 8
  %10 = call ptr @nrq_cdmm_pool_allocate(ptr %9)
  store ptr %10, ptr %4, align 8
  %11 = load ptr, ptr %5, align 8
  %12 = call ptr @nrq_cdmm_pool_allocate(ptr %11)
  store ptr %12, ptr %3, align 8
  %13 = load ptr, ptr %5, align 8
  %14 = call ptr @nrq_cdmm_pool_allocate(ptr %13)
  store ptr %14, ptr %2, align 8
  %15 = load ptr, ptr %5, align 8
  %16 = call ptr @nrq_cdmm_pool_allocate(ptr %15)
  store ptr %16, ptr %1, align 8
  store i64 1, ptr %8, align 8
  %17 = load ptr, ptr %4, align 8
  store i64 2, ptr %17, align 8
  %18 = load ptr, ptr %3, align 8
  store i64 3, ptr %18, align 8
  %19 = load ptr, ptr %2, align 8
  store i64 4, ptr %19, align 8
  %20 = load ptr, ptr %1, align 8
  store i64 5, ptr %20, align 8
  %21 = load i64, ptr %8, align 8
  %22 = load ptr, ptr %4, align 8
  %23 = load i64, ptr %22, align 8
  %24 = add i64 %21, %23
  %25 = load ptr, ptr %3, align 8
  %26 = load i64, ptr %25, align 8
  %27 = add i64 %24, %26
  %28 = load ptr, ptr %2, align 8
  %29 = load i64, ptr %28, align 8
  %30 = add i64 %27, %29
  %31 = load ptr, ptr %1, align 8
  %32 = load i64, ptr %31, align 8
  %33 = add i64 %30, %32
  %34 = call i32 @nrq_print_int(i64 %33)
  %35 = load ptr, ptr %1, align 8
  %36 = load ptr, ptr %5, align 8
  %37 = call i32 @nrq_cdmm_pool_release(ptr %36, ptr %35)
  store ptr null, ptr %1, align 8
  %38 = load ptr, ptr %2, align 8
  %39 = load ptr, ptr %5, align 8
  %40 = call i32 @nrq_cdmm_pool_release(ptr %39, ptr %38)
  store ptr null, ptr %2, align 8
  %41 = load ptr, ptr %3, align 8
  %42 = load ptr, ptr %5, align 8
  %43 = call i32 @nrq_cdmm_pool_release(ptr %42, ptr %41)
  store ptr null, ptr %3, align 8
  %44 = load ptr, ptr %4, align 8
  %45 = load ptr, ptr %5, align 8
  %46 = call i32 @nrq_cdmm_pool_release(ptr %45, ptr %44)
  store ptr null, ptr %4, align 8
  %47 = load ptr, ptr %5, align 8
  %48 = call i32 @nrq_cdmm_pool_release(ptr %47, ptr %8)
  %49 = load ptr, ptr %5, align 8
  %50 = call i32 @nrq_cdmm_pool_destroy(ptr %49)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
