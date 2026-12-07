; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

@__nrq_strlit_0 = private constant [59 x i8] c"tests/integration/positive/arena_hybrid_payload_text/a.txt\00"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_cdmm_arena_destroy(ptr)

declare i64 @nrq_strlen(ptr)

declare i32 @nrq_file_text_live_count()

declare ptr @nrq_cdmm_arena_create(i64, i64)

declare ptr @nrq_file_read_text_owned(ptr)

declare i32 @nrq_cdmm_arena_register_teardown(ptr, ptr, ptr)

; Function Attrs: nounwind
declare noalias align 8 ptr @nrq_memory_allocate(i64, i64) #1

declare noalias align 8 ptr @nrq_cdmm_arena_allocate(ptr, i64, i64)

define internal ptr @build_chain(i64 %0, ptr %1) {
  %3 = alloca ptr, i64 1, align 8
  %4 = call ptr @nrq_cdmm_arena_allocate(ptr %1, i64 32, i64 8)
  %5 = getelementptr { ptr, ptr }, ptr %4, i32 0, i32 0
  %6 = ptrtoint ptr %5 to i64
  %7 = or i64 %6, 2
  %8 = inttoptr i64 %7 to ptr
  %9 = call i32 @nrq_cdmm_arena_register_teardown(ptr %1, ptr %4, ptr %8)
  %10 = call ptr @nrq_file_read_text_owned(ptr @__nrq_strlit_0)
  %11 = icmp sgt i64 %0, 0
  br i1 %11, label %12, label %18

12:                                               ; preds = %2
  %13 = sub i64 %0, 1
  %14 = call ptr @build_chain(i64 %13, ptr %1)
  store ptr %14, ptr %3, align 8
  %15 = load ptr, ptr %3, align 8
  store ptr null, ptr %3, align 8
  %16 = insertvalue { ptr, ptr } undef, ptr %10, 0
  %17 = insertvalue { ptr, ptr } %16, ptr %15, 1
  store { ptr, ptr } %17, ptr %4, align 8
  store ptr null, ptr %3, align 8
  br label %21

18:                                               ; preds = %2
  %19 = insertvalue { ptr, ptr } undef, ptr %10, 0
  %20 = insertvalue { ptr, ptr } %19, ptr null, 1
  store { ptr, ptr } %20, ptr %4, align 8
  br label %21

21:                                               ; preds = %12, %18
  ret ptr %4
}

define internal i64 @use_chain() {
  %1 = alloca ptr, i64 1, align 8
  %2 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %2, ptr %1, align 8
  %3 = load ptr, ptr %1, align 8
  %4 = call ptr @build_chain(i64 2, ptr %3)
  %5 = call i32 @nrq_file_text_live_count()
  %6 = sext i32 %5 to i64
  %7 = call i32 @nrq_print_int(i64 %6)
  %8 = load { ptr, ptr }, ptr %4, align 8
  %9 = extractvalue { ptr, ptr } %8, 0
  %10 = call i64 @nrq_strlen(ptr %9)
  %11 = call i32 @nrq_print_int(i64 %10)
  %12 = load ptr, ptr %1, align 8
  %13 = call i32 @nrq_cdmm_arena_destroy(ptr %12)
  ret i64 0
}

define i64 @main() {
  call void @nrq_runtime_abi_v1_production()
  %1 = call i64 @use_chain()
  %2 = call i32 @nrq_file_text_live_count()
  %3 = sext i32 %2 to i64
  %4 = call i32 @nrq_print_int(i64 %3)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
