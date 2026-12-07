; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare void @nrq_array_free(ptr)

declare i32 @nrq_array_live_count()

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

; Function Attrs: nounwind
declare noalias align 8 ptr @nrq_memory_allocate_from(ptr captures(none), i64, i64) #1

declare ptr @nrq_allocator_create(i32, i64)

define internal i64 @fill() {
  %1 = alloca { ptr, i64, i64 }, i64 1, align 8
  %2 = call ptr @nrq_allocator_create(i32 1, i64 40)
  %3 = ptrtoint ptr %2 to i64
  %4 = inttoptr i64 %3 to ptr
  %5 = call ptr @nrq_memory_allocate_from(ptr %4, i64 32, i64 8)
  %6 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %7 = insertvalue { ptr, i64, i64 } undef, ptr %6, 0
  %8 = insertvalue { ptr, i64, i64 } %7, i64 0, 1
  %9 = insertvalue { ptr, i64, i64 } %8, i64 0, 2
  store { ptr, i64, i64 } %9, ptr %1, align 8
  %10 = load { ptr, i64, i64 }, ptr %1, align 8
  %11 = extractvalue { ptr, i64, i64 } %10, 1
  %12 = extractvalue { ptr, i64, i64 } %10, 2
  %13 = icmp eq i64 %11, %12
  br i1 %13, label %14, label %22

14:                                               ; preds = %0
  %15 = extractvalue { ptr, i64, i64 } %10, 0
  %16 = icmp eq i64 %12, 0
  %17 = mul i64 %12, 2
  %18 = select i1 %16, i64 8, i64 %17
  %19 = call ptr @nrq_array_reallocate(ptr %15, i64 %12, i64 %18, i64 8, i64 8)
  %20 = insertvalue { ptr, i64, i64 } %10, ptr %19, 0
  %21 = insertvalue { ptr, i64, i64 } %20, i64 %18, 2
  store { ptr, i64, i64 } %21, ptr %1, align 8
  br label %22

22:                                               ; preds = %14, %0
  %23 = load { ptr, i64, i64 }, ptr %1, align 8
  %24 = extractvalue { ptr, i64, i64 } %23, 0
  %25 = extractvalue { ptr, i64, i64 } %23, 1
  %26 = getelementptr i64, ptr %24, i64 %25
  store i64 7, ptr %26, align 8
  %27 = add i64 %25, 1
  %28 = insertvalue { ptr, i64, i64 } %23, i64 %27, 1
  store { ptr, i64, i64 } %28, ptr %1, align 8
  %29 = load { ptr, i64, i64 }, ptr %1, align 8
  %30 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %29, 0
  store { { ptr, i64, i64 } } %30, ptr %5, align 8
  %31 = call i32 @nrq_array_live_count()
  %32 = sext i32 %31 to i64
  %33 = call i32 @nrq_print_int(i64 %32)
  %34 = load { { ptr, i64, i64 } }, ptr %5, align 8
  %35 = extractvalue { { ptr, i64, i64 } } %34, 0, 1
  %36 = call i32 @nrq_print_int(i64 %35)
  %37 = load { ptr, i64, i64 }, ptr %5, align 8
  %38 = extractvalue { ptr, i64, i64 } %37, 0
  call void @nrq_array_free(ptr %38)
  ret i64 0
}

define i64 @main() {
  call void @nrq_runtime_abi_v1_production()
  %1 = call i64 @fill()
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
