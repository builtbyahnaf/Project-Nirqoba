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
  store i64 0, ptr %5, align 8
  %6 = call ptr @nrq_cdmm_pool_create(i64 8192, i64 8, i64 8, i32 0, ptr null, ptr null)
  store ptr %6, ptr %4, align 8
  br label %7

7:                                                ; preds = %56, %1
  %8 = icmp slt i64 0, %0
  br i1 %8, label %9, label %25

9:                                                ; preds = %7
  %10 = load ptr, ptr %4, align 8
  %11 = call ptr @nrq_cdmm_pool_allocate(ptr %10)
  %12 = getelementptr { { ptr, i64, i64 } }, ptr %11, i32 0, i32 0
  %13 = ptrtoint ptr %12 to i64
  %14 = or i64 %13, 3
  %15 = inttoptr i64 %14 to ptr
  %16 = call i32 @nrq_cdmm_pool_register_teardown(ptr %10, ptr %11, ptr %15)
  store ptr %11, ptr %3, align 8
  %17 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %18 = insertvalue { ptr, i64, i64 } undef, ptr %17, 0
  %19 = insertvalue { ptr, i64, i64 } %18, i64 0, 1
  %20 = insertvalue { ptr, i64, i64 } %19, i64 0, 2
  store { ptr, i64, i64 } %20, ptr %2, align 8
  %21 = load { ptr, i64, i64 }, ptr %2, align 8
  %22 = extractvalue { ptr, i64, i64 } %21, 1
  %23 = extractvalue { ptr, i64, i64 } %21, 2
  %24 = icmp eq i64 %22, %23
  br i1 %24, label %27, label %35

25:                                               ; preds = %7
  %26 = load i64, ptr %5, align 8
  ret i64 %26

27:                                               ; preds = %9
  %28 = extractvalue { ptr, i64, i64 } %21, 0
  %29 = icmp eq i64 %23, 0
  %30 = mul i64 %23, 2
  %31 = select i1 %29, i64 8, i64 %30
  %32 = call ptr @nrq_array_reallocate(ptr %28, i64 %23, i64 %31, i64 8, i64 8)
  %33 = insertvalue { ptr, i64, i64 } %21, ptr %32, 0
  %34 = insertvalue { ptr, i64, i64 } %33, i64 %31, 2
  store { ptr, i64, i64 } %34, ptr %2, align 8
  br label %35

35:                                               ; preds = %27, %9
  %36 = load { ptr, i64, i64 }, ptr %2, align 8
  %37 = extractvalue { ptr, i64, i64 } %36, 0
  %38 = extractvalue { ptr, i64, i64 } %36, 1
  %39 = getelementptr i64, ptr %37, i64 %38
  store i64 0, ptr %39, align 8
  %40 = add i64 %38, 1
  %41 = insertvalue { ptr, i64, i64 } %36, i64 %40, 1
  store { ptr, i64, i64 } %41, ptr %2, align 8
  %42 = load { ptr, i64, i64 }, ptr %2, align 8
  %43 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %42, 0
  %44 = load ptr, ptr %3, align 8
  store { { ptr, i64, i64 } } %43, ptr %44, align 8
  %45 = load i64, ptr %5, align 8
  %46 = load ptr, ptr %3, align 8
  %47 = load { { ptr, i64, i64 } }, ptr %46, align 8
  %48 = extractvalue { { ptr, i64, i64 } } %47, 0, 1
  %49 = add i64 %45, %48
  store i64 %49, ptr %5, align 8
  %50 = call i32 @nrq_array_live_count()
  %51 = sext i32 %50 to i64
  %52 = call i32 @nrq_print_int(i64 %51)
  %53 = load ptr, ptr %3, align 8
  %54 = load ptr, ptr %4, align 8
  %55 = call i32 @nrq_cdmm_pool_release(ptr %54, ptr %53)
  store ptr null, ptr %3, align 8
  br label %56

56:                                               ; preds = %35
  br label %7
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
