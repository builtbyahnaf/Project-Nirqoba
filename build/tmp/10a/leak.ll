; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_cdmm_arena_destroy(ptr)

declare i32 @nrq_array_live_count()

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

declare i32 @nrq_cdmm_arena_register_teardown(ptr, ptr, ptr)

declare noalias align 8 ptr @nrq_cdmm_arena_allocate(ptr, i64, i64)

declare ptr @nrq_cdmm_arena_create(i64, i64)

define internal i64 @use_ast() {
  %1 = alloca { ptr, i64, i64 }, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %3, ptr %2, align 8
  %4 = load ptr, ptr %2, align 8
  %5 = call ptr @nrq_cdmm_arena_allocate(ptr %4, i64 24, i64 8)
  %6 = getelementptr { { ptr, i64, i64 } }, ptr %5, i32 0, i32 0
  %7 = ptrtoint ptr %6 to i64
  %8 = or i64 %7, 3
  %9 = inttoptr i64 %8 to ptr
  %10 = call i32 @nrq_cdmm_arena_register_teardown(ptr %4, ptr %5, ptr %9)
  %11 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %12 = insertvalue { ptr, i64, i64 } undef, ptr %11, 0
  %13 = insertvalue { ptr, i64, i64 } %12, i64 0, 1
  %14 = insertvalue { ptr, i64, i64 } %13, i64 0, 2
  store { ptr, i64, i64 } %14, ptr %1, align 8
  %15 = load { ptr, i64, i64 }, ptr %1, align 8
  %16 = extractvalue { ptr, i64, i64 } %15, 1
  %17 = extractvalue { ptr, i64, i64 } %15, 2
  %18 = icmp eq i64 %16, %17
  br i1 %18, label %19, label %27

19:                                               ; preds = %0
  %20 = extractvalue { ptr, i64, i64 } %15, 0
  %21 = icmp eq i64 %17, 0
  %22 = mul i64 %17, 2
  %23 = select i1 %21, i64 8, i64 %22
  %24 = call ptr @nrq_array_reallocate(ptr %20, i64 %17, i64 %23, i64 8, i64 8)
  %25 = insertvalue { ptr, i64, i64 } %15, ptr %24, 0
  %26 = insertvalue { ptr, i64, i64 } %25, i64 %23, 2
  store { ptr, i64, i64 } %26, ptr %1, align 8
  br label %27

27:                                               ; preds = %19, %0
  %28 = load { ptr, i64, i64 }, ptr %1, align 8
  %29 = extractvalue { ptr, i64, i64 } %28, 0
  %30 = extractvalue { ptr, i64, i64 } %28, 1
  %31 = getelementptr i64, ptr %29, i64 %30
  store i64 7, ptr %31, align 8
  %32 = add i64 %30, 1
  %33 = insertvalue { ptr, i64, i64 } %28, i64 %32, 1
  store { ptr, i64, i64 } %33, ptr %1, align 8
  %34 = load { ptr, i64, i64 }, ptr %1, align 8
  %35 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %34, 0
  store { { ptr, i64, i64 } } %35, ptr %5, align 8
  %36 = call i32 @nrq_array_live_count()
  %37 = sext i32 %36 to i64
  %38 = call i32 @nrq_print_int(i64 %37)
  %39 = load { { ptr, i64, i64 } }, ptr %5, align 8
  %40 = extractvalue { { ptr, i64, i64 } } %39, 0, 1
  %41 = call i32 @nrq_print_int(i64 %40)
  %42 = load ptr, ptr %2, align 8
  %43 = call i32 @nrq_cdmm_arena_destroy(ptr %42)
  ret i64 0
}

define i64 @main() {
  call void @nrq_runtime_abi_v1_production()
  %1 = call i64 @use_ast()
  %2 = call i32 @nrq_array_live_count()
  %3 = sext i32 %2 to i64
  %4 = call i32 @nrq_print_int(i64 %3)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
