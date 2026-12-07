; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare i32 @nrq_cdmm_arena_destroy(ptr)

declare ptr @nrq_cdmm_arena_create(i64, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

; Function Attrs: nounwind
declare noalias align 8 ptr @nrq_memory_allocate(i64, i64) #1

declare noalias align 8 ptr @nrq_cdmm_arena_allocate(ptr, i64, i64)

define internal ptr @build_list(i64 %0, ptr %1) {
  %3 = alloca ptr, i64 1, align 8
  %4 = call ptr @nrq_cdmm_arena_allocate(ptr %1, i64 16, i64 8)
  %5 = icmp sgt i64 %0, 0
  br i1 %5, label %6, label %12

6:                                                ; preds = %2
  %7 = sub i64 %0, 1
  %8 = call ptr @build_list(i64 %7, ptr %1)
  store ptr %8, ptr %3, align 8
  %9 = load ptr, ptr %3, align 8
  store ptr null, ptr %3, align 8
  %10 = insertvalue { i64, ptr } undef, i64 %0, 0
  %11 = insertvalue { i64, ptr } %10, ptr %9, 1
  store { i64, ptr } %11, ptr %4, align 8
  store ptr null, ptr %3, align 8
  br label %15

12:                                               ; preds = %2
  %13 = insertvalue { i64, ptr } undef, i64 %0, 0
  %14 = insertvalue { i64, ptr } %13, ptr null, 1
  store { i64, ptr } %14, ptr %4, align 8
  br label %15

15:                                               ; preds = %6, %12
  ret ptr %4
}

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %2, ptr %1, align 8
  call void @nrq_runtime_abi_v1_production()
  %3 = load ptr, ptr %1, align 8
  %4 = call ptr @build_list(i64 5, ptr %3)
  %5 = load { i64, ptr }, ptr %4, align 8
  %6 = extractvalue { i64, ptr } %5, 0
  %7 = call i32 @nrq_print_int(i64 %6)
  %8 = load ptr, ptr %1, align 8
  %9 = call i32 @nrq_cdmm_arena_destroy(ptr %8)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
