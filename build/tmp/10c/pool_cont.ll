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

8:                                                ; preds = %21, %47, %1
  %9 = load i64, ptr %5, align 8
  %10 = icmp slt i64 %9, %0
  br i1 %10, label %11, label %18

11:                                               ; preds = %8
  %12 = load i64, ptr %5, align 8
  %13 = add i64 %12, 1
  store i64 %13, ptr %5, align 8
  %14 = load i64, ptr %5, align 8
  %15 = icmp eq i64 %14, 2
  br i1 %15, label %21, label %22

16:                                               ; preds = %18
  %17 = load i64, ptr %6, align 8
  ret i64 %17

18:                                               ; preds = %8
  %19 = load ptr, ptr %4, align 8
  %20 = call i32 @nrq_cdmm_pool_destroy(ptr %19)
  br label %16

21:                                               ; preds = %11
  br label %8

22:                                               ; preds = %11
  %23 = load ptr, ptr %4, align 8
  %24 = call ptr @nrq_cdmm_pool_allocate(ptr %23)
  %25 = getelementptr { { ptr, i64, i64 } }, ptr %24, i32 0, i32 0
  %26 = ptrtoint ptr %25 to i64
  %27 = or i64 %26, 3
  %28 = inttoptr i64 %27 to ptr
  %29 = call i32 @nrq_cdmm_pool_register_teardown(ptr %23, ptr %24, ptr %28)
  store ptr %24, ptr %3, align 8
  %30 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %31 = insertvalue { ptr, i64, i64 } undef, ptr %30, 0
  %32 = insertvalue { ptr, i64, i64 } %31, i64 0, 1
  %33 = insertvalue { ptr, i64, i64 } %32, i64 0, 2
  store { ptr, i64, i64 } %33, ptr %2, align 8
  %34 = load i64, ptr %5, align 8
  %35 = load { ptr, i64, i64 }, ptr %2, align 8
  %36 = extractvalue { ptr, i64, i64 } %35, 1
  %37 = extractvalue { ptr, i64, i64 } %35, 2
  %38 = icmp eq i64 %36, %37
  br i1 %38, label %39, label %47

39:                                               ; preds = %22
  %40 = extractvalue { ptr, i64, i64 } %35, 0
  %41 = icmp eq i64 %37, 0
  %42 = mul i64 %37, 2
  %43 = select i1 %41, i64 8, i64 %42
  %44 = call ptr @nrq_array_reallocate(ptr %40, i64 %37, i64 %43, i64 8, i64 8)
  %45 = insertvalue { ptr, i64, i64 } %35, ptr %44, 0
  %46 = insertvalue { ptr, i64, i64 } %45, i64 %43, 2
  store { ptr, i64, i64 } %46, ptr %2, align 8
  br label %47

47:                                               ; preds = %39, %22
  %48 = load { ptr, i64, i64 }, ptr %2, align 8
  %49 = extractvalue { ptr, i64, i64 } %48, 0
  %50 = extractvalue { ptr, i64, i64 } %48, 1
  %51 = getelementptr i64, ptr %49, i64 %50
  store i64 %34, ptr %51, align 8
  %52 = add i64 %50, 1
  %53 = insertvalue { ptr, i64, i64 } %48, i64 %52, 1
  store { ptr, i64, i64 } %53, ptr %2, align 8
  %54 = load { ptr, i64, i64 }, ptr %2, align 8
  %55 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %54, 0
  %56 = load ptr, ptr %3, align 8
  store { { ptr, i64, i64 } } %55, ptr %56, align 8
  %57 = load i64, ptr %6, align 8
  %58 = load ptr, ptr %3, align 8
  %59 = load { { ptr, i64, i64 } }, ptr %58, align 8
  %60 = extractvalue { { ptr, i64, i64 } } %59, 0, 1
  %61 = add i64 %57, %60
  store i64 %61, ptr %6, align 8
  %62 = load ptr, ptr %3, align 8
  %63 = load ptr, ptr %4, align 8
  %64 = call i32 @nrq_cdmm_pool_release(ptr %63, ptr %62)
  store ptr null, ptr %3, align 8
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
