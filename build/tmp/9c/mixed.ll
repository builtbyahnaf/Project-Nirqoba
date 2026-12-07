; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare i32 @nrq_cdmm_arena_destroy(ptr)

declare ptr @nrq_cdmm_arena_create(i64, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare void @nrq_memory_deallocate_checked(ptr)

; Function Attrs: nounwind
declare noalias align 8 ptr @nrq_memory_allocate(i64, i64) #1

declare noalias align 8 ptr @nrq_cdmm_arena_allocate(ptr, i64, i64)

define internal ptr @alloc_and_return(ptr %0) {
  %2 = icmp eq ptr %0, null
  br i1 %2, label %5, label %3

3:                                                ; preds = %1
  %4 = call ptr @nrq_cdmm_arena_allocate(ptr %0, i64 8, i64 8)
  br label %7

5:                                                ; preds = %1
  %6 = call ptr @nrq_memory_allocate(i64 8, i64 8)
  br label %7

7:                                                ; preds = %5, %3
  %8 = phi ptr [ %6, %5 ], [ %4, %3 ]
  store i64 42, ptr %8, align 8
  ret ptr %8
}

define internal i64 @keep(ptr noalias %0) {
  %2 = load i64, ptr %0, align 8
  %3 = call i32 @nrq_print_int(i64 %2)
  call void @nrq_memory_deallocate_checked(ptr %0)
  ret i64 0
}

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %3, ptr %2, align 8
  call void @nrq_runtime_abi_v1_production()
  %4 = load ptr, ptr %2, align 8
  %5 = call ptr @alloc_and_return(ptr %4)
  %6 = load i64, ptr %5, align 8
  %7 = call i32 @nrq_print_int(i64 %6)
  %8 = call ptr @alloc_and_return(ptr null)
  store ptr %8, ptr %1, align 8
  %9 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  %10 = call i64 @keep(ptr %9)
  %11 = load ptr, ptr %2, align 8
  %12 = call i32 @nrq_cdmm_arena_destroy(ptr %11)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
