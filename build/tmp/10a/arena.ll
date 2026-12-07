; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_array_live_count()

declare void @nrq_memory_deallocate_checked(ptr)

declare void @nrq_array_free(ptr)

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

; Function Attrs: nounwind
declare noalias align 8 ptr @nrq_memory_allocate(i64, i64) #1

define internal ptr @build_ast(i64 %0) {
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca { ptr, i64, i64 }, i64 1, align 8
  %4 = call ptr @nrq_memory_allocate(i64 32, i64 8)
  %5 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %6 = insertvalue { ptr, i64, i64 } undef, ptr %5, 0
  %7 = insertvalue { ptr, i64, i64 } %6, i64 0, 1
  %8 = insertvalue { ptr, i64, i64 } %7, i64 0, 2
  store { ptr, i64, i64 } %8, ptr %3, align 8
  %9 = load { ptr, i64, i64 }, ptr %3, align 8
  %10 = extractvalue { ptr, i64, i64 } %9, 1
  %11 = extractvalue { ptr, i64, i64 } %9, 2
  %12 = icmp eq i64 %10, %11
  br i1 %12, label %13, label %21

13:                                               ; preds = %1
  %14 = extractvalue { ptr, i64, i64 } %9, 0
  %15 = icmp eq i64 %11, 0
  %16 = mul i64 %11, 2
  %17 = select i1 %15, i64 8, i64 %16
  %18 = call ptr @nrq_array_reallocate(ptr %14, i64 %11, i64 %17, i64 8, i64 8)
  %19 = insertvalue { ptr, i64, i64 } %9, ptr %18, 0
  %20 = insertvalue { ptr, i64, i64 } %19, i64 %17, 2
  store { ptr, i64, i64 } %20, ptr %3, align 8
  br label %21

21:                                               ; preds = %13, %1
  %22 = load { ptr, i64, i64 }, ptr %3, align 8
  %23 = extractvalue { ptr, i64, i64 } %22, 0
  %24 = extractvalue { ptr, i64, i64 } %22, 1
  %25 = getelementptr i64, ptr %23, i64 %24
  store i64 %0, ptr %25, align 8
  %26 = add i64 %24, 1
  %27 = insertvalue { ptr, i64, i64 } %22, i64 %26, 1
  store { ptr, i64, i64 } %27, ptr %3, align 8
  %28 = icmp sgt i64 %0, 0
  br i1 %28, label %29, label %40

29:                                               ; preds = %21
  %30 = sub i64 %0, 1
  %31 = call ptr @build_ast(i64 %30)
  store ptr %31, ptr %2, align 8
  %32 = load { ptr, i64, i64 }, ptr %3, align 8
  %33 = load ptr, ptr %2, align 8
  store ptr null, ptr %2, align 8
  %34 = insertvalue { { ptr, i64, i64 }, ptr } undef, { ptr, i64, i64 } %32, 0
  %35 = insertvalue { { ptr, i64, i64 }, ptr } %34, ptr %33, 1
  store { { ptr, i64, i64 }, ptr } %35, ptr %4, align 8
  %36 = getelementptr { { ptr, i64, i64 }, ptr }, ptr %4, i32 0, i32 0
  %37 = load { ptr, i64, i64 }, ptr %36, align 8
  %38 = extractvalue { ptr, i64, i64 } %37, 0
  call void @nrq_array_free(ptr %38)
  store { { ptr, i64, i64 }, ptr } zeroinitializer, ptr %4, align 8
  %39 = load ptr, ptr %2, align 8
  call void @nrq_memory_deallocate_checked(ptr %39)
  store ptr null, ptr %2, align 8
  br label %47

40:                                               ; preds = %21
  %41 = load { ptr, i64, i64 }, ptr %3, align 8
  %42 = insertvalue { { ptr, i64, i64 }, ptr } undef, { ptr, i64, i64 } %41, 0
  %43 = insertvalue { { ptr, i64, i64 }, ptr } %42, ptr null, 1
  store { { ptr, i64, i64 }, ptr } %43, ptr %4, align 8
  %44 = getelementptr { { ptr, i64, i64 }, ptr }, ptr %4, i32 0, i32 0
  %45 = load { ptr, i64, i64 }, ptr %44, align 8
  %46 = extractvalue { ptr, i64, i64 } %45, 0
  call void @nrq_array_free(ptr %46)
  store { { ptr, i64, i64 }, ptr } zeroinitializer, ptr %4, align 8
  br label %47

47:                                               ; preds = %29, %40
  ret ptr %4
}

define internal i64 @use_ast() {
  %1 = call ptr @build_ast(i64 2)
  %2 = call i32 @nrq_array_live_count()
  %3 = sext i32 %2 to i64
  %4 = call i32 @nrq_print_int(i64 %3)
  %5 = load { { ptr, i64, i64 }, ptr }, ptr %1, align 8
  %6 = extractvalue { { ptr, i64, i64 }, ptr } %5, 0, 1
  %7 = call i32 @nrq_print_int(i64 %6)
  call void @nrq_memory_deallocate_checked(ptr %1)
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
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
