; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

declare void @nrq_runtime_shutdown()

declare i32 @nrq_cdmm_arena_destroy(ptr)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_cstr(ptr captures(none)) #0

declare ptr @nrq_cdmm_arena_create(i64, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #1

declare ptr @get_c_string()

declare i32 @nrq_cdmm_arena_register_teardown(ptr, ptr, ptr)

; Function Attrs: nounwind
declare noalias align 8 ptr @nrq_memory_allocate(i64, i64) #2

declare noalias align 8 ptr @nrq_cdmm_arena_allocate(ptr, i64, i64)

define internal ptr @build_ast(i64 %0, ptr %1) {
  %3 = alloca ptr, i64 1, align 8
  %4 = call ptr @nrq_cdmm_arena_allocate(ptr %1, i64 32, i64 8)
  %5 = getelementptr { ptr, ptr }, ptr %4, i32 0, i32 0
  %6 = ptrtoint ptr %5 to i64
  %7 = or i64 %6, 1
  %8 = inttoptr i64 %7 to ptr
  %9 = call i32 @nrq_cdmm_arena_register_teardown(ptr %1, ptr %4, ptr %8)
  %10 = call i32 @nrq_cdmm_arena_register_teardown(ptr %1, ptr %4, ptr %8)
  %11 = icmp sgt i64 %0, 0
  br i1 %11, label %12, label %19

12:                                               ; preds = %2
  %13 = sub i64 %0, 1
  %14 = call ptr @build_ast(i64 %13, ptr %1)
  store ptr %14, ptr %3, align 8
  %15 = call ptr @get_c_string()
  %16 = load ptr, ptr %3, align 8
  store ptr null, ptr %3, align 8
  %17 = insertvalue { ptr, ptr } undef, ptr %15, 0
  %18 = insertvalue { ptr, ptr } %17, ptr %16, 1
  store { ptr, ptr } %18, ptr %4, align 8
  store ptr null, ptr %3, align 8
  br label %23

19:                                               ; preds = %2
  %20 = call ptr @get_c_string()
  %21 = insertvalue { ptr, ptr } undef, ptr %20, 0
  %22 = insertvalue { ptr, ptr } %21, ptr null, 1
  store { ptr, ptr } %22, ptr %4, align 8
  br label %23

23:                                               ; preds = %12, %19
  ret ptr %4
}

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %2, ptr %1, align 8
  call void @nrq_runtime_abi_v1_production()
  %3 = load ptr, ptr %1, align 8
  %4 = call ptr @build_ast(i64 2, ptr %3)
  %5 = load { ptr, ptr }, ptr %4, align 8
  %6 = extractvalue { ptr, ptr } %5, 0
  %7 = call i32 @nrq_print_cstr(ptr %6)
  %8 = load ptr, ptr %1, align 8
  %9 = call i32 @nrq_cdmm_arena_destroy(ptr %8)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
