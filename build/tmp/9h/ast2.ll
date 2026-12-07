; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_array_live_count()

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

define internal i64 @use_ast() {
  %1 = alloca { ptr, i64, i64 }, i64 1, align 8
  %2 = alloca [24 x i8], i64 1, align 8
  %3 = getelementptr [24 x i8], ptr %2, i32 0, i32 0
  %4 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %5 = insertvalue { ptr, i64, i64 } undef, ptr %4, 0
  %6 = insertvalue { ptr, i64, i64 } %5, i64 0, 1
  %7 = insertvalue { ptr, i64, i64 } %6, i64 0, 2
  store { ptr, i64, i64 } %7, ptr %1, align 8
  %8 = load { ptr, i64, i64 }, ptr %1, align 8
  %9 = extractvalue { ptr, i64, i64 } %8, 1
  %10 = extractvalue { ptr, i64, i64 } %8, 2
  %11 = icmp eq i64 %9, %10
  br i1 %11, label %12, label %20

12:                                               ; preds = %0
  %13 = extractvalue { ptr, i64, i64 } %8, 0
  %14 = icmp eq i64 %10, 0
  %15 = mul i64 %10, 2
  %16 = select i1 %14, i64 8, i64 %15
  %17 = call ptr @nrq_array_reallocate(ptr %13, i64 %10, i64 %16, i64 8, i64 8)
  %18 = insertvalue { ptr, i64, i64 } %8, ptr %17, 0
  %19 = insertvalue { ptr, i64, i64 } %18, i64 %16, 2
  store { ptr, i64, i64 } %19, ptr %1, align 8
  br label %20

20:                                               ; preds = %12, %0
  %21 = load { ptr, i64, i64 }, ptr %1, align 8
  %22 = extractvalue { ptr, i64, i64 } %21, 0
  %23 = extractvalue { ptr, i64, i64 } %21, 1
  %24 = getelementptr i64, ptr %22, i64 %23
  store i64 7, ptr %24, align 8
  %25 = add i64 %23, 1
  %26 = insertvalue { ptr, i64, i64 } %21, i64 %25, 1
  store { ptr, i64, i64 } %26, ptr %1, align 8
  %27 = load { ptr, i64, i64 }, ptr %1, align 8
  %28 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %27, 0
  store { { ptr, i64, i64 } } %28, ptr %3, align 8
  %29 = call i32 @nrq_array_live_count()
  %30 = sext i32 %29 to i64
  %31 = call i32 @nrq_print_int(i64 %30)
  %32 = load { { ptr, i64, i64 } }, ptr %3, align 8
  %33 = extractvalue { { ptr, i64, i64 } } %32, 0, 1
  %34 = call i32 @nrq_print_int(i64 %33)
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

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
