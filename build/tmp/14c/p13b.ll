; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare void @nrq_array_free(ptr)

declare void @nrq_memory_deallocate_checked(ptr)

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

; Function Attrs: nounwind
declare noalias align 8 ptr @nrq_memory_allocate(i64, i64) #1

declare ptr @nrq_array_create(i64, i64, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca { ptr, i64, i64 }, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %4 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %5 = insertvalue { ptr, i64, i64 } undef, ptr %4, 0
  %6 = insertvalue { ptr, i64, i64 } %5, i64 0, 1
  %7 = insertvalue { ptr, i64, i64 } %6, i64 0, 2
  store { ptr, i64, i64 } %7, ptr %3, align 8
  %8 = call ptr @nrq_memory_allocate(i64 16, i64 8)
  store ptr %8, ptr %2, align 8
  %9 = load ptr, ptr %2, align 8
  %10 = getelementptr { i64, ptr }, ptr %9, i32 0, i32 0
  store i64 2, ptr %10, align 8
  %11 = load ptr, ptr %2, align 8
  %12 = getelementptr { i64, ptr }, ptr %11, i32 0, i32 1
  store ptr null, ptr %12, align 8
  %13 = call ptr @nrq_memory_allocate(i64 16, i64 8)
  store ptr %13, ptr %1, align 8
  %14 = load ptr, ptr %1, align 8
  %15 = getelementptr { i64, ptr }, ptr %14, i32 0, i32 0
  store i64 1, ptr %15, align 8
  %16 = load ptr, ptr %2, align 8
  store ptr null, ptr %2, align 8
  %17 = load ptr, ptr %1, align 8
  %18 = getelementptr { i64, ptr }, ptr %17, i32 0, i32 1
  store ptr %16, ptr %18, align 8
  %19 = load ptr, ptr %1, align 8
  %20 = load { ptr, i64, i64 }, ptr %3, align 8
  %21 = extractvalue { ptr, i64, i64 } %20, 1
  %22 = extractvalue { ptr, i64, i64 } %20, 2
  %23 = icmp eq i64 %21, %22
  br i1 %23, label %24, label %32

24:                                               ; preds = %0
  %25 = extractvalue { ptr, i64, i64 } %20, 0
  %26 = icmp eq i64 %22, 0
  %27 = mul i64 %22, 2
  %28 = select i1 %26, i64 8, i64 %27
  %29 = call ptr @nrq_array_reallocate(ptr %25, i64 %22, i64 %28, i64 8, i64 8)
  %30 = insertvalue { ptr, i64, i64 } %20, ptr %29, 0
  %31 = insertvalue { ptr, i64, i64 } %30, i64 %28, 2
  store { ptr, i64, i64 } %31, ptr %3, align 8
  br label %32

32:                                               ; preds = %24, %0
  %33 = load { ptr, i64, i64 }, ptr %3, align 8
  %34 = extractvalue { ptr, i64, i64 } %33, 0
  %35 = extractvalue { ptr, i64, i64 } %33, 1
  %36 = getelementptr ptr, ptr %34, i64 %35
  store ptr %19, ptr %36, align 8
  %37 = add i64 %35, 1
  %38 = insertvalue { ptr, i64, i64 } %33, i64 %37, 1
  store { ptr, i64, i64 } %38, ptr %3, align 8
  %39 = load ptr, ptr %1, align 8
  %40 = load { i64, ptr }, ptr %39, align 8
  %41 = extractvalue { i64, ptr } %40, 1
  %42 = load { i64, ptr }, ptr %41, align 8
  %43 = extractvalue { i64, ptr } %42, 0
  %44 = call i32 @nrq_print_int(i64 %43)
  %45 = load ptr, ptr %1, align 8
  call void @nrq_drop_payload_Node(ptr %45)
  store ptr null, ptr %1, align 8
  %46 = load { ptr, i64, i64 }, ptr %3, align 8
  %47 = extractvalue { ptr, i64, i64 } %46, 0
  call void @nrq_array_free(ptr %47)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

define internal void @nrq_drop_payload_Node(ptr %0) {
  %2 = icmp eq ptr %0, null
  br i1 %2, label %6, label %3

3:                                                ; preds = %1
  %4 = getelementptr { i64, ptr }, ptr %0, i32 0, i32 1
  %5 = load ptr, ptr %4, align 8
  call void @nrq_drop_payload_Node(ptr %5)
  call void @nrq_memory_deallocate_checked(ptr %0)
  br label %6

6:                                                ; preds = %3, %1
  ret void
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
