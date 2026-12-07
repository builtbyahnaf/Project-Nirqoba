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
  %2 = alloca { ptr, i64, i64 }, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %3 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %4 = insertvalue { ptr, i64, i64 } undef, ptr %3, 0
  %5 = insertvalue { ptr, i64, i64 } %4, i64 0, 1
  %6 = insertvalue { ptr, i64, i64 } %5, i64 0, 2
  store { ptr, i64, i64 } %6, ptr %2, align 8
  %7 = call ptr @nrq_memory_allocate(i64 32, i64 8)
  store ptr %7, ptr %1, align 8
  %8 = load ptr, ptr %1, align 8
  store { i64, ptr } { i64 7, ptr null }, ptr %8, align 8
  %9 = load ptr, ptr %1, align 8
  %10 = load { ptr, i64, i64 }, ptr %2, align 8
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
  store { ptr, i64, i64 } %21, ptr %2, align 8
  br label %22

22:                                               ; preds = %14, %0
  %23 = load { ptr, i64, i64 }, ptr %2, align 8
  %24 = extractvalue { ptr, i64, i64 } %23, 0
  %25 = extractvalue { ptr, i64, i64 } %23, 1
  %26 = getelementptr ptr, ptr %24, i64 %25
  store ptr %9, ptr %26, align 8
  %27 = add i64 %25, 1
  %28 = insertvalue { ptr, i64, i64 } %23, i64 %27, 1
  store { ptr, i64, i64 } %28, ptr %2, align 8
  %29 = load ptr, ptr %1, align 8
  %30 = load { i64, ptr }, ptr %29, align 8
  %31 = extractvalue { i64, ptr } %30, 0
  %32 = call i32 @nrq_print_int(i64 %31)
  %33 = load { ptr, i64, i64 }, ptr %2, align 8
  %34 = extractvalue { ptr, i64, i64 } %33, 1
  %35 = call i32 @nrq_print_int(i64 %34)
  %36 = load ptr, ptr %1, align 8
  call void @nrq_memory_deallocate_checked(ptr %36)
  store ptr null, ptr %1, align 8
  %37 = load { ptr, i64, i64 }, ptr %2, align 8
  %38 = extractvalue { ptr, i64, i64 } %37, 0
  call void @nrq_array_free(ptr %38)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
