; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare i32 @nrq_cdmm_arena_destroy(ptr)

declare ptr @nrq_cdmm_arena_allocate(ptr, i64, i64)

declare ptr @nrq_cdmm_arena_create(i64, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %4, ptr %3, align 8
  call void @nrq_runtime_abi_v1_production()
  %5 = load ptr, ptr %3, align 8
  %6 = call ptr @nrq_cdmm_arena_allocate(ptr %5, i64 8192, i64 8)
  %7 = load ptr, ptr %3, align 8
  %8 = call ptr @nrq_cdmm_arena_allocate(ptr %7, i64 8192, i64 8)
  store ptr %8, ptr %2, align 8
  %9 = load ptr, ptr %3, align 8
  %10 = call ptr @nrq_cdmm_arena_allocate(ptr %9, i64 8192, i64 8)
  store ptr %10, ptr %1, align 8
  store i64 1, ptr %6, align 8
  %11 = load ptr, ptr %2, align 8
  store i64 2, ptr %11, align 8
  %12 = load ptr, ptr %1, align 8
  store i64 3, ptr %12, align 8
  %13 = load i64, ptr %6, align 8
  %14 = load ptr, ptr %2, align 8
  %15 = load i64, ptr %14, align 8
  %16 = add i64 %13, %15
  %17 = load ptr, ptr %1, align 8
  %18 = load i64, ptr %17, align 8
  %19 = add i64 %16, %18
  %20 = call i32 @nrq_print_int(i64 %19)
  store ptr null, ptr %1, align 8
  store ptr null, ptr %2, align 8
  %21 = load ptr, ptr %3, align 8
  %22 = call i32 @nrq_cdmm_arena_destroy(ptr %21)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
