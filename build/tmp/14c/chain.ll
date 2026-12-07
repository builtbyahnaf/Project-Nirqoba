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
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = alloca ptr, i64 1, align 8
  %6 = alloca { ptr, i64, i64 }, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %7 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %8 = insertvalue { ptr, i64, i64 } undef, ptr %7, 0
  %9 = insertvalue { ptr, i64, i64 } %8, i64 0, 1
  %10 = insertvalue { ptr, i64, i64 } %9, i64 0, 2
  store { ptr, i64, i64 } %10, ptr %6, align 8
  %11 = call ptr @nrq_memory_allocate(i64 16, i64 8)
  store ptr %11, ptr %5, align 8
  %12 = load ptr, ptr %5, align 8
  %13 = getelementptr { i64, ptr }, ptr %12, i32 0, i32 0
  store i64 3, ptr %13, align 8
  %14 = load ptr, ptr %5, align 8
  %15 = getelementptr { i64, ptr }, ptr %14, i32 0, i32 1
  store ptr null, ptr %15, align 8
  %16 = call ptr @nrq_memory_allocate(i64 16, i64 8)
  store ptr %16, ptr %4, align 8
  %17 = load ptr, ptr %4, align 8
  %18 = getelementptr { i64, ptr }, ptr %17, i32 0, i32 0
  store i64 2, ptr %18, align 8
  %19 = load ptr, ptr %5, align 8
  store ptr null, ptr %5, align 8
  %20 = load ptr, ptr %4, align 8
  %21 = getelementptr { i64, ptr }, ptr %20, i32 0, i32 1
  store ptr %19, ptr %21, align 8
  %22 = call ptr @nrq_memory_allocate(i64 16, i64 8)
  store ptr %22, ptr %3, align 8
  %23 = load ptr, ptr %3, align 8
  %24 = getelementptr { i64, ptr }, ptr %23, i32 0, i32 0
  store i64 1, ptr %24, align 8
  %25 = load ptr, ptr %4, align 8
  store ptr null, ptr %4, align 8
  %26 = load ptr, ptr %3, align 8
  %27 = getelementptr { i64, ptr }, ptr %26, i32 0, i32 1
  store ptr %25, ptr %27, align 8
  %28 = load ptr, ptr %3, align 8
  %29 = load { ptr, i64, i64 }, ptr %6, align 8
  %30 = extractvalue { ptr, i64, i64 } %29, 1
  %31 = extractvalue { ptr, i64, i64 } %29, 2
  %32 = icmp eq i64 %30, %31
  br i1 %32, label %33, label %41

33:                                               ; preds = %0
  %34 = extractvalue { ptr, i64, i64 } %29, 0
  %35 = icmp eq i64 %31, 0
  %36 = mul i64 %31, 2
  %37 = select i1 %35, i64 8, i64 %36
  %38 = call ptr @nrq_array_reallocate(ptr %34, i64 %31, i64 %37, i64 8, i64 8)
  %39 = insertvalue { ptr, i64, i64 } %29, ptr %38, 0
  %40 = insertvalue { ptr, i64, i64 } %39, i64 %37, 2
  store { ptr, i64, i64 } %40, ptr %6, align 8
  br label %41

41:                                               ; preds = %33, %0
  %42 = load { ptr, i64, i64 }, ptr %6, align 8
  %43 = extractvalue { ptr, i64, i64 } %42, 0
  %44 = extractvalue { ptr, i64, i64 } %42, 1
  %45 = getelementptr ptr, ptr %43, i64 %44
  store ptr %28, ptr %45, align 8
  %46 = add i64 %44, 1
  %47 = insertvalue { ptr, i64, i64 } %42, i64 %46, 1
  store { ptr, i64, i64 } %47, ptr %6, align 8
  %48 = load ptr, ptr %3, align 8
  %49 = load { i64, ptr }, ptr %48, align 8
  %50 = extractvalue { i64, ptr } %49, 1
  %51 = getelementptr { i64, ptr }, ptr %48, i32 0, i32 1
  store ptr null, ptr %51, align 8
  store ptr %50, ptr %2, align 8
  %52 = load ptr, ptr %2, align 8
  %53 = load { i64, ptr }, ptr %52, align 8
  %54 = extractvalue { i64, ptr } %53, 1
  %55 = getelementptr { i64, ptr }, ptr %52, i32 0, i32 1
  store ptr null, ptr %55, align 8
  store ptr %54, ptr %1, align 8
  %56 = load ptr, ptr %3, align 8
  %57 = load { i64, ptr }, ptr %56, align 8
  %58 = extractvalue { i64, ptr } %57, 0
  %59 = call i32 @nrq_print_int(i64 %58)
  %60 = load ptr, ptr %2, align 8
  %61 = load { i64, ptr }, ptr %60, align 8
  %62 = extractvalue { i64, ptr } %61, 0
  %63 = call i32 @nrq_print_int(i64 %62)
  %64 = load ptr, ptr %1, align 8
  %65 = load { i64, ptr }, ptr %64, align 8
  %66 = extractvalue { i64, ptr } %65, 0
  %67 = call i32 @nrq_print_int(i64 %66)
  %68 = load ptr, ptr %1, align 8
  %69 = load { i64, ptr }, ptr %68, align 8
  %70 = extractvalue { i64, ptr } %69, 0
  %71 = load ptr, ptr %2, align 8
  %72 = load { i64, ptr }, ptr %71, align 8
  %73 = extractvalue { i64, ptr } %72, 0
  %74 = add i64 %70, %73
  %75 = load ptr, ptr %3, align 8
  %76 = load { i64, ptr }, ptr %75, align 8
  %77 = extractvalue { i64, ptr } %76, 0
  %78 = add i64 %74, %77
  %79 = call i32 @nrq_print_int(i64 %78)
  %80 = load ptr, ptr %1, align 8
  call void @nrq_drop_payload_Node(ptr %80)
  store ptr null, ptr %1, align 8
  %81 = load ptr, ptr %2, align 8
  call void @nrq_drop_payload_Node(ptr %81)
  store ptr null, ptr %2, align 8
  %82 = load ptr, ptr %3, align 8
  call void @nrq_drop_payload_Node(ptr %82)
  store ptr null, ptr %3, align 8
  %83 = load { ptr, i64, i64 }, ptr %6, align 8
  %84 = extractvalue { ptr, i64, i64 } %83, 0
  call void @nrq_array_free(ptr %84)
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
