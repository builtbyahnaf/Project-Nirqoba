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

define internal ptr @build_list(i64 %0, ptr %1) {
  %3 = icmp eq ptr %1, null
  br i1 %3, label %6, label %4

4:                                                ; preds = %2
  %5 = call ptr @nrq_cdmm_arena_allocate(ptr %1, i64 8, i64 8)
  br label %8

6:                                                ; preds = %2
  %7 = call ptr @nrq_memory_allocate(i64 8, i64 8)
  br label %8

8:                                                ; preds = %6, %4
  %9 = phi ptr [ %7, %6 ], [ %5, %4 ]
  store i64 %0, ptr %9, align 8
  %10 = icmp sgt i64 %0, 0
  br i1 %10, label %11, label %14

11:                                               ; preds = %8
  %12 = sub i64 %0, 1
  %13 = call ptr @build_list(i64 %12, ptr %1)
  br i1 %3, label %15, label %16

14:                                               ; preds = %8
  ret ptr %9

15:                                               ; preds = %11
  call void @nrq_memory_deallocate_checked(ptr %9)
  br label %16

16:                                               ; preds = %15, %11
  ret ptr %13
}

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %2, ptr %1, align 8
  call void @nrq_runtime_abi_v1_production()
  %3 = load ptr, ptr %1, align 8
  %4 = call ptr @build_list(i64 5, ptr %3)
  %5 = load i64, ptr %4, align 8
  %6 = call i32 @nrq_print_int(i64 %5)
  %7 = load ptr, ptr %1, align 8
  %8 = call i32 @nrq_cdmm_arena_destroy(ptr %7)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
