; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare i32 @nrq_array_live_count()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_cdmm_pool_release(ptr, ptr)

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

declare i32 @nrq_cdmm_pool_register_teardown(ptr, ptr, ptr)

declare noalias align 8 ptr @nrq_cdmm_pool_allocate(ptr)

declare i32 @nrq_cdmm_pool_destroy(ptr)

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

8:                                                ; preds = %68, %1
  %9 = load i64, ptr %5, align 8
  %10 = icmp slt i64 %9, %0
  br i1 %10, label %11, label %30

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
  br i1 %27, label %33, label %41

28:                                               ; preds = %58, %30
  %29 = load i64, ptr %6, align 8
  ret i64 %29

30:                                               ; preds = %8
  %31 = load ptr, ptr %4, align 8
  %32 = call i32 @nrq_cdmm_pool_destroy(ptr %31)
  br label %28

33:                                               ; preds = %11
  %34 = extractvalue { ptr, i64, i64 } %24, 0
  %35 = icmp eq i64 %26, 0
  %36 = mul i64 %26, 2
  %37 = select i1 %35, i64 8, i64 %36
  %38 = call ptr @nrq_array_reallocate(ptr %34, i64 %26, i64 %37, i64 8, i64 8)
  %39 = insertvalue { ptr, i64, i64 } %24, ptr %38, 0
  %40 = insertvalue { ptr, i64, i64 } %39, i64 %37, 2
  store { ptr, i64, i64 } %40, ptr %2, align 8
  br label %41

41:                                               ; preds = %33, %11
  %42 = load { ptr, i64, i64 }, ptr %2, align 8
  %43 = extractvalue { ptr, i64, i64 } %42, 0
  %44 = extractvalue { ptr, i64, i64 } %42, 1
  %45 = getelementptr i64, ptr %43, i64 %44
  store i64 %23, ptr %45, align 8
  %46 = add i64 %44, 1
  %47 = insertvalue { ptr, i64, i64 } %42, i64 %46, 1
  store { ptr, i64, i64 } %47, ptr %2, align 8
  %48 = load { ptr, i64, i64 }, ptr %2, align 8
  %49 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %48, 0
  %50 = load ptr, ptr %3, align 8
  store { { ptr, i64, i64 } } %49, ptr %50, align 8
  %51 = load i64, ptr %6, align 8
  %52 = load ptr, ptr %3, align 8
  %53 = load { { ptr, i64, i64 } }, ptr %52, align 8
  %54 = extractvalue { { ptr, i64, i64 } } %53, 0, 1
  %55 = add i64 %51, %54
  store i64 %55, ptr %6, align 8
  %56 = load i64, ptr %5, align 8
  %57 = icmp eq i64 %56, 2
  br i1 %57, label %58, label %64

58:                                               ; preds = %41
  %59 = load ptr, ptr %3, align 8
  %60 = load ptr, ptr %4, align 8
  %61 = call i32 @nrq_cdmm_pool_release(ptr %60, ptr %59)
  store ptr null, ptr %3, align 8
  %62 = load ptr, ptr %4, align 8
  %63 = call i32 @nrq_cdmm_pool_destroy(ptr %62)
  br label %28

64:                                               ; preds = %41
  %65 = load ptr, ptr %3, align 8
  %66 = load ptr, ptr %4, align 8
  %67 = call i32 @nrq_cdmm_pool_release(ptr %66, ptr %65)
  store ptr null, ptr %3, align 8
  br label %68

68:                                               ; preds = %64
  %69 = load i64, ptr %5, align 8
  %70 = add i64 %69, 1
  store i64 %70, ptr %5, align 8
  br label %8
}

define i64 @main() {
  call void @nrq_runtime_abi_v1_production()
  %1 = call i64 @fill(i64 6)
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
