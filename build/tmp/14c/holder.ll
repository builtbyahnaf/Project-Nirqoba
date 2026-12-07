; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_uint(i64) #0

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare void @nrq_memory_deallocate_checked(ptr)

declare i32 @nrq_memory_shared_release(ptr)

declare void @nrq_array_free(ptr)

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

declare i64 @nrq_memory_shared_count(ptr)

declare ptr @nrq_memory_shared_retain(ptr)

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_shared_allocate(i64, i64) #1

; Function Attrs: nounwind
declare noalias align 8 ptr @nrq_memory_allocate(i64, i64) #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca { ptr, i64, i64 }, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %3 = call ptr @nrq_memory_allocate(i64 64, i64 8)
  %4 = call ptr @nrq_memory_shared_allocate(i64 4, i64 8)
  store ptr %4, ptr %2, align 8
  %5 = load ptr, ptr %2, align 8
  store i64 11, ptr %5, align 8
  %6 = load ptr, ptr %2, align 8
  %7 = getelementptr { ptr }, ptr %3, i32 0, i32 0
  %8 = call ptr @nrq_memory_shared_retain(ptr %6)
  store ptr %6, ptr %7, align 8
  %9 = load { ptr }, ptr %3, align 8
  %10 = extractvalue { ptr } %9, 0
  %11 = load i64, ptr %10, align 8
  %12 = call i32 @nrq_print_int(i64 %11)
  %13 = load ptr, ptr %2, align 8
  %14 = call i64 @nrq_memory_shared_count(ptr %13)
  %15 = call i32 @nrq_print_uint(i64 %14)
  %16 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %17 = insertvalue { ptr, i64, i64 } undef, ptr %16, 0
  %18 = insertvalue { ptr, i64, i64 } %17, i64 0, 1
  %19 = insertvalue { ptr, i64, i64 } %18, i64 0, 2
  store { ptr, i64, i64 } %19, ptr %1, align 8
  %20 = load { ptr, i64, i64 }, ptr %1, align 8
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
  store { ptr, i64, i64 } %31, ptr %1, align 8
  br label %32

32:                                               ; preds = %24, %0
  %33 = load { ptr, i64, i64 }, ptr %1, align 8
  %34 = extractvalue { ptr, i64, i64 } %33, 0
  %35 = extractvalue { ptr, i64, i64 } %33, 1
  %36 = getelementptr ptr, ptr %34, i64 %35
  store ptr %3, ptr %36, align 8
  %37 = add i64 %35, 1
  %38 = insertvalue { ptr, i64, i64 } %33, i64 %37, 1
  store { ptr, i64, i64 } %38, ptr %1, align 8
  %39 = load { ptr, i64, i64 }, ptr %1, align 8
  %40 = extractvalue { ptr, i64, i64 } %39, 1
  %41 = call i32 @nrq_print_int(i64 %40)
  %42 = load { ptr, i64, i64 }, ptr %1, align 8
  %43 = extractvalue { ptr, i64, i64 } %42, 0
  call void @nrq_array_free(ptr %43)
  store { ptr, i64, i64 } zeroinitializer, ptr %1, align 8
  %44 = load ptr, ptr %2, align 8
  %45 = call i32 @nrq_memory_shared_release(ptr %44)
  store ptr null, ptr %2, align 8
  call void @nrq_drop_payload_Holder(ptr %3)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

define internal void @nrq_drop_payload_Holder(ptr %0) {
  %2 = icmp eq ptr %0, null
  br i1 %2, label %7, label %3

3:                                                ; preds = %1
  %4 = getelementptr { ptr }, ptr %0, i32 0, i32 0
  %5 = load ptr, ptr %4, align 8
  %6 = call i32 @nrq_memory_shared_release(ptr %5)
  call void @nrq_memory_deallocate_checked(ptr %0)
  br label %7

7:                                                ; preds = %3, %1
  ret void
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
