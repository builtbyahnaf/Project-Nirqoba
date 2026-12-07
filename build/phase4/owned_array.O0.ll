; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_memory_array_bounds_fail() #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca { ptr, i64 }, i64 1, align 8
  %2 = alloca [2 x i64], i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %3 = getelementptr [2 x i64], ptr %2, i32 0, i32 0
  %4 = insertvalue { ptr, i64 } undef, ptr %3, 0
  %5 = insertvalue { ptr, i64 } %4, i64 2, 1
  store { ptr, i64 } %5, ptr %1, align 8
  %6 = load { ptr, i64 }, ptr %1, align 8
  %7 = extractvalue { ptr, i64 } %6, 0
  %8 = extractvalue { ptr, i64 } %6, 1
  %9 = icmp ult i64 0, %8
  br i1 %9, label %10, label %36

10:                                               ; preds = %0
  %11 = getelementptr i64, ptr %7, i64 0
  store i64 9, ptr %11, align 8
  %12 = load { ptr, i64 }, ptr %1, align 8
  %13 = extractvalue { ptr, i64 } %12, 0
  %14 = extractvalue { ptr, i64 } %12, 1
  %15 = icmp ult i64 1, %14
  br i1 %15, label %16, label %36

16:                                               ; preds = %10
  %17 = getelementptr i64, ptr %13, i64 1
  store i64 4, ptr %17, align 8
  %18 = load { ptr, i64 }, ptr %1, align 8
  %19 = extractvalue { ptr, i64 } %18, 0
  %20 = extractvalue { ptr, i64 } %18, 1
  %21 = icmp ult i64 0, %20
  br i1 %21, label %22, label %36

22:                                               ; preds = %16
  %23 = getelementptr i64, ptr %19, i64 0
  %24 = load i64, ptr %23, align 8
  %25 = load { ptr, i64 }, ptr %1, align 8
  %26 = extractvalue { ptr, i64 } %25, 0
  %27 = extractvalue { ptr, i64 } %25, 1
  %28 = icmp ult i64 1, %27
  br i1 %28, label %29, label %36

29:                                               ; preds = %22
  %30 = getelementptr i64, ptr %26, i64 1
  %31 = load i64, ptr %30, align 8
  %32 = add i64 %24, %31
  %33 = call i32 @nrq_print_int(i64 %32)
  %34 = load { ptr, i64 }, ptr %1, align 8
  %35 = extractvalue { ptr, i64 } %34, 0
  store { ptr, i64 } zeroinitializer, ptr %1, align 8
  call void @nrq_runtime_shutdown()
  ret i64 0

36:                                               ; preds = %22, %16, %10, %0
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
