; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare void @nrq_array_free(ptr)

declare i32 @nrq_array_live_count()

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

define internal i64 @fill(i64 %0) {
  %2 = alloca { ptr, i64, i64 }, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca [4096 x i8], i64 1, align 8
  %5 = alloca i64, i64 1, align 8
  %6 = alloca i64, i64 1, align 8
  store i64 0, ptr %6, align 8
  store i64 0, ptr %5, align 8
  br label %7

7:                                                ; preds = %51, %1
  %8 = load i64, ptr %5, align 8
  %9 = icmp slt i64 %8, %0
  br i1 %9, label %10, label %21

10:                                               ; preds = %7
  %11 = getelementptr [4096 x i8], ptr %4, i32 0, i32 0
  store ptr %11, ptr %3, align 8
  %12 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %13 = insertvalue { ptr, i64, i64 } undef, ptr %12, 0
  %14 = insertvalue { ptr, i64, i64 } %13, i64 0, 1
  %15 = insertvalue { ptr, i64, i64 } %14, i64 0, 2
  store { ptr, i64, i64 } %15, ptr %2, align 8
  %16 = load i64, ptr %5, align 8
  %17 = load { ptr, i64, i64 }, ptr %2, align 8
  %18 = extractvalue { ptr, i64, i64 } %17, 1
  %19 = extractvalue { ptr, i64, i64 } %17, 2
  %20 = icmp eq i64 %18, %19
  br i1 %20, label %23, label %31

21:                                               ; preds = %7
  %22 = load i64, ptr %6, align 8
  ret i64 %22

23:                                               ; preds = %10
  %24 = extractvalue { ptr, i64, i64 } %17, 0
  %25 = icmp eq i64 %19, 0
  %26 = mul i64 %19, 2
  %27 = select i1 %25, i64 8, i64 %26
  %28 = call ptr @nrq_array_reallocate(ptr %24, i64 %19, i64 %27, i64 8, i64 8)
  %29 = insertvalue { ptr, i64, i64 } %17, ptr %28, 0
  %30 = insertvalue { ptr, i64, i64 } %29, i64 %27, 2
  store { ptr, i64, i64 } %30, ptr %2, align 8
  br label %31

31:                                               ; preds = %23, %10
  %32 = load { ptr, i64, i64 }, ptr %2, align 8
  %33 = extractvalue { ptr, i64, i64 } %32, 0
  %34 = extractvalue { ptr, i64, i64 } %32, 1
  %35 = getelementptr i64, ptr %33, i64 %34
  store i64 %16, ptr %35, align 8
  %36 = add i64 %34, 1
  %37 = insertvalue { ptr, i64, i64 } %32, i64 %36, 1
  store { ptr, i64, i64 } %37, ptr %2, align 8
  %38 = load { ptr, i64, i64 }, ptr %2, align 8
  %39 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %38, 0
  %40 = load ptr, ptr %3, align 8
  store { { ptr, i64, i64 } } %39, ptr %40, align 8
  %41 = load i64, ptr %6, align 8
  %42 = load ptr, ptr %3, align 8
  %43 = load { { ptr, i64, i64 } }, ptr %42, align 8
  %44 = extractvalue { { ptr, i64, i64 } } %43, 0, 1
  %45 = add i64 %41, %44
  store i64 %45, ptr %6, align 8
  %46 = call i32 @nrq_array_live_count()
  %47 = sext i32 %46 to i64
  %48 = call i32 @nrq_print_int(i64 %47)
  %49 = load { ptr, i64, i64 }, ptr %40, align 8
  %50 = extractvalue { ptr, i64, i64 } %49, 0
  call void @nrq_array_free(ptr %50)
  store ptr null, ptr %3, align 8
  br label %51

51:                                               ; preds = %31
  %52 = load i64, ptr %5, align 8
  %53 = add i64 %52, 1
  store i64 %53, ptr %5, align 8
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
