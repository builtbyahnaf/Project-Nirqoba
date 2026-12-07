; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_cdmm_pool_release(ptr, ptr)

declare i32 @nrq_array_live_count()

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

declare i32 @nrq_cdmm_pool_register_teardown(ptr, ptr, ptr)

declare noalias align 8 ptr @nrq_cdmm_pool_allocate(ptr)

declare ptr @nrq_cdmm_pool_create(i64, i64, i64, i32, ptr, ptr)

define internal i64 @fill(i64 %0) {
  %2 = alloca { ptr, i64, i64 }, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = alloca i64, i64 1, align 8
  %6 = alloca i64, i64 1, align 8
  store i64 0, ptr %6, align 8
  store i64 0, ptr %5, align 8
  %7 = call ptr @nrq_cdmm_pool_create(i64 8192, i64 8, i64 8, i32 0, ptr null, ptr null)
  store ptr %7, ptr %4, align 8
  br label %8

8:                                                ; preds = %59, %1
  %9 = load i64, ptr %5, align 8
  %10 = icmp slt i64 %9, %0
  br i1 %10, label %11, label %28

11:                                               ; preds = %8
  %12 = load ptr, ptr %4, align 8
  %13 = call ptr @nrq_cdmm_pool_allocate(ptr %12)
  %14 = getelementptr { { ptr, i64, i64 } }, ptr %13, i32 0, i32 0
  %15 = ptrtoint ptr %14 to i64
  %16 = or i64 %15, 3
  %17 = inttoptr i64 %16 to ptr
  %18 = call i32 @nrq_cdmm_pool_register_teardown(ptr %12, ptr %13, ptr %17)
  store ptr %13, ptr %3, align 8
  %19 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %20 = insertvalue { ptr, i64, i64 } undef, ptr %19, 0
  %21 = insertvalue { ptr, i64, i64 } %20, i64 0, 1
  %22 = insertvalue { ptr, i64, i64 } %21, i64 0, 2
  store { ptr, i64, i64 } %22, ptr %2, align 8
  %23 = load i64, ptr %5, align 8
  %24 = load { ptr, i64, i64 }, ptr %2, align 8
  %25 = extractvalue { ptr, i64, i64 } %24, 1
  %26 = extractvalue { ptr, i64, i64 } %24, 2
  %27 = icmp eq i64 %25, %26
  br i1 %27, label %30, label %38

28:                                               ; preds = %8
  %29 = load i64, ptr %6, align 8
  ret i64 %29

30:                                               ; preds = %11
  %31 = extractvalue { ptr, i64, i64 } %24, 0
  %32 = icmp eq i64 %26, 0
  %33 = mul i64 %26, 2
  %34 = select i1 %32, i64 8, i64 %33
  %35 = call ptr @nrq_array_reallocate(ptr %31, i64 %26, i64 %34, i64 8, i64 8)
  %36 = insertvalue { ptr, i64, i64 } %24, ptr %35, 0
  %37 = insertvalue { ptr, i64, i64 } %36, i64 %34, 2
  store { ptr, i64, i64 } %37, ptr %2, align 8
  br label %38

38:                                               ; preds = %30, %11
  %39 = load { ptr, i64, i64 }, ptr %2, align 8
  %40 = extractvalue { ptr, i64, i64 } %39, 0
  %41 = extractvalue { ptr, i64, i64 } %39, 1
  %42 = getelementptr i64, ptr %40, i64 %41
  store i64 %23, ptr %42, align 8
  %43 = add i64 %41, 1
  %44 = insertvalue { ptr, i64, i64 } %39, i64 %43, 1
  store { ptr, i64, i64 } %44, ptr %2, align 8
  %45 = load { ptr, i64, i64 }, ptr %2, align 8
  %46 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %45, 0
  %47 = load ptr, ptr %3, align 8
  store { { ptr, i64, i64 } } %46, ptr %47, align 8
  %48 = load i64, ptr %6, align 8
  %49 = load ptr, ptr %3, align 8
  %50 = load { { ptr, i64, i64 } }, ptr %49, align 8
  %51 = extractvalue { { ptr, i64, i64 } } %50, 0, 1
  %52 = add i64 %48, %51
  store i64 %52, ptr %6, align 8
  %53 = call i32 @nrq_array_live_count()
  %54 = sext i32 %53 to i64
  %55 = call i32 @nrq_print_int(i64 %54)
  %56 = load ptr, ptr %3, align 8
  %57 = load ptr, ptr %4, align 8
  %58 = call i32 @nrq_cdmm_pool_release(ptr %57, ptr %56)
  store ptr null, ptr %3, align 8
  br label %59

59:                                               ; preds = %38
  %60 = load i64, ptr %5, align 8
  %61 = add i64 %60, 1
  store i64 %61, ptr %5, align 8
  br label %8
}

define i64 @main() {
  call void @nrq_runtime_abi_v1_production()
  %1 = call i64 @fill(i64 4)
  %2 = call i32 @nrq_print_int(i64 %1)
  %3 = call i32 @nrq_array_live_count()
  %4 = sext i32 %3 to i64
  %5 = call i32 @nrq_print_int(i64 %4)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
