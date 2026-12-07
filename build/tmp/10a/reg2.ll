; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

@__nrq_strlit_0 = private constant [45 x i8] c"tests/integration/positive/hello/expect.json\00"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_file_close_handle(ptr)

declare void @nrq_memory_deallocate_checked(ptr)

declare void @nrq_array_free(ptr)

declare i32 @nrq_array_live_count()

declare ptr @nrq_file_open_handle(ptr, i32)

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate_array(i64, i64, i64) #1

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

define internal i64 @hold() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca { ptr, i64 }, i64 1, align 8
  %3 = alloca { ptr, i64, i64 }, i64 1, align 8
  %4 = alloca [64 x i8], i64 1, align 8
  %5 = getelementptr [64 x i8], ptr %4, i32 0, i32 0
  %6 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %7 = insertvalue { ptr, i64, i64 } undef, ptr %6, 0
  %8 = insertvalue { ptr, i64, i64 } %7, i64 0, 1
  %9 = insertvalue { ptr, i64, i64 } %8, i64 0, 2
  store { ptr, i64, i64 } %9, ptr %3, align 8
  %10 = load { ptr, i64, i64 }, ptr %3, align 8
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
  store { ptr, i64, i64 } %21, ptr %3, align 8
  br label %22

22:                                               ; preds = %14, %0
  %23 = load { ptr, i64, i64 }, ptr %3, align 8
  %24 = extractvalue { ptr, i64, i64 } %23, 0
  %25 = extractvalue { ptr, i64, i64 } %23, 1
  %26 = getelementptr i64, ptr %24, i64 %25
  store i64 7, ptr %26, align 8
  %27 = add i64 %25, 1
  %28 = insertvalue { ptr, i64, i64 } %23, i64 %27, 1
  store { ptr, i64, i64 } %28, ptr %3, align 8
  %29 = call ptr @nrq_memory_allocate_array(i64 3, i64 8, i64 8)
  %30 = icmp ne ptr %29, null
  %31 = select i1 %30, i64 3, i64 0
  %32 = insertvalue { ptr, i64 } undef, ptr %29, 0
  %33 = insertvalue { ptr, i64 } %32, i64 %31, 1
  store { ptr, i64 } %33, ptr %2, align 8
  %34 = call ptr @nrq_file_open_handle(ptr @__nrq_strlit_0, i32 0)
  store ptr %34, ptr %1, align 8
  %35 = load { ptr, i64, i64 }, ptr %3, align 8
  %36 = load { ptr, i64 }, ptr %2, align 8
  store { ptr, i64 } zeroinitializer, ptr %2, align 8
  %37 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  %38 = insertvalue { { ptr, i64, i64 }, { ptr, i64 }, ptr } undef, { ptr, i64, i64 } %35, 0
  %39 = insertvalue { { ptr, i64, i64 }, { ptr, i64 }, ptr } %38, { ptr, i64 } %36, 1
  %40 = insertvalue { { ptr, i64, i64 }, { ptr, i64 }, ptr } %39, ptr %37, 2
  store { { ptr, i64, i64 }, { ptr, i64 }, ptr } %40, ptr %5, align 8
  %41 = call i32 @nrq_array_live_count()
  %42 = sext i32 %41 to i64
  %43 = call i32 @nrq_print_int(i64 %42)
  %44 = load { { ptr, i64, i64 }, { ptr, i64 }, ptr }, ptr %5, align 8
  %45 = extractvalue { { ptr, i64, i64 }, { ptr, i64 }, ptr } %44, 1, 1
  %46 = call i32 @nrq_print_int(i64 %45)
  %47 = load { ptr, i64, i64 }, ptr %5, align 8
  %48 = extractvalue { ptr, i64, i64 } %47, 0
  call void @nrq_array_free(ptr %48)
  %49 = getelementptr { ptr, i64 }, ptr %5, i32 1
  %50 = load { ptr, i64 }, ptr %49, align 8
  %51 = extractvalue { ptr, i64 } %50, 0
  call void @nrq_memory_deallocate_checked(ptr %51)
  %52 = getelementptr ptr, ptr %5, i32 2
  %53 = load ptr, ptr %52, align 8
  %54 = call i32 @nrq_file_close_handle(ptr %53)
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
