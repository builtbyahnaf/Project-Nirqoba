; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

@__nrq_strlit_0 = private constant [45 x i8] c"tests/integration/positive/hello/expect.json\00"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_cdmm_arena_destroy(ptr)

declare i32 @nrq_array_live_count()

declare ptr @nrq_file_open_handle(ptr, i32)

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate_array(i64, i64, i64) #1

declare i32 @nrq_cdmm_arena_register_teardown(ptr, ptr, ptr)

declare noalias align 8 ptr @nrq_cdmm_arena_allocate(ptr, i64, i64)

declare ptr @nrq_cdmm_arena_create(i64, i64)

define internal i64 @hold() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca { ptr, i64 }, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %4, ptr %3, align 8
  %5 = load ptr, ptr %3, align 8
  %6 = call ptr @nrq_cdmm_arena_allocate(ptr %5, i64 64, i64 8)
  %7 = getelementptr { { ptr, i64 }, ptr }, ptr %6, i32 0, i32 0
  %8 = ptrtoint ptr %7 to i64
  %9 = or i64 %8, 4
  %10 = inttoptr i64 %9 to ptr
  %11 = call i32 @nrq_cdmm_arena_register_teardown(ptr %5, ptr %6, ptr %10)
  %12 = getelementptr { { ptr, i64 }, ptr }, ptr %6, i32 0, i32 1
  %13 = ptrtoint ptr %12 to i64
  %14 = or i64 %13, 5
  %15 = inttoptr i64 %14 to ptr
  %16 = call i32 @nrq_cdmm_arena_register_teardown(ptr %5, ptr %6, ptr %15)
  %17 = call ptr @nrq_memory_allocate_array(i64 3, i64 8, i64 8)
  %18 = icmp ne ptr %17, null
  %19 = select i1 %18, i64 3, i64 0
  %20 = insertvalue { ptr, i64 } undef, ptr %17, 0
  %21 = insertvalue { ptr, i64 } %20, i64 %19, 1
  store { ptr, i64 } %21, ptr %2, align 8
  %22 = call ptr @nrq_file_open_handle(ptr @__nrq_strlit_0, i32 0)
  store ptr %22, ptr %1, align 8
  %23 = load { ptr, i64 }, ptr %2, align 8
  store { ptr, i64 } zeroinitializer, ptr %2, align 8
  %24 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  %25 = insertvalue { { ptr, i64 }, ptr } undef, { ptr, i64 } %23, 0
  %26 = insertvalue { { ptr, i64 }, ptr } %25, ptr %24, 1
  store { { ptr, i64 }, ptr } %26, ptr %6, align 8
  %27 = call i32 @nrq_array_live_count()
  %28 = sext i32 %27 to i64
  %29 = call i32 @nrq_print_int(i64 %28)
  %30 = load { { ptr, i64 }, ptr }, ptr %6, align 8
  %31 = extractvalue { { ptr, i64 }, ptr } %30, 0, 1
  %32 = call i32 @nrq_print_int(i64 %31)
  %33 = load ptr, ptr %3, align 8
  %34 = call i32 @nrq_cdmm_arena_destroy(ptr %33)
  ret i64 0
}

define i64 @main() {
  call void @nrq_runtime_abi_v1_production()
  %1 = call i64 @hold()
  %2 = call i32 @nrq_array_live_count()
  %3 = sext i32 %2 to i64
  %4 = call i32 @nrq_print_int(i64 %3)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
