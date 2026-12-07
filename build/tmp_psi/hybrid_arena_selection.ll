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
  %2 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %2, ptr %1, align 8
  call void @nrq_runtime_abi_v1_production()
  %3 = load ptr, ptr %1, align 8
  %4 = call ptr @nrq_cdmm_arena_allocate(ptr %3, i64 32, i64 8)
  store i64 10, ptr %4, align 8
  %5 = getelementptr i64, ptr %4, i32 1
  store i64 20, ptr %5, align 8
  %6 = getelementptr i64, ptr %4, i32 2
  store i64 30, ptr %6, align 8
  %7 = getelementptr i64, ptr %4, i32 3
  store i64 40, ptr %7, align 8
  %8 = load i64, ptr %4, align 8
  %9 = load i64, ptr %5, align 8
  %10 = add i64 %8, %9
  %11 = load i64, ptr %6, align 8
  %12 = add i64 %10, %11
  %13 = load i64, ptr %7, align 8
  %14 = add i64 %12, %13
  %15 = call i32 @nrq_print_int(i64 %14)
  %16 = load ptr, ptr %1, align 8
  %17 = call i32 @nrq_cdmm_arena_destroy(ptr %16)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
