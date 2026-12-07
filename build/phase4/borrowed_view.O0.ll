; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind memory(none)
declare void @nrq_memory_array_range_check(i64, i64, i64) #1

; Function Attrs: cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_memory_array_bounds_fail() #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca { ptr, i64 }, i64 1, align 8
  %2 = alloca [1 x i64], i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %3 = getelementptr [1 x i64], ptr %2, i32 0, i32 0
  %4 = insertvalue { ptr, i64 } undef, ptr %3, 0
  %5 = insertvalue { ptr, i64 } %4, i64 1, 1
  store { ptr, i64 } %5, ptr %1, align 8
  %6 = load { ptr, i64 }, ptr %1, align 8
  %7 = extractvalue { ptr, i64 } %6, 0
  %8 = extractvalue { ptr, i64 } %6, 1
  %9 = icmp ult i64 0, %8
  br i1 %9, label %10, label %27

10:                                               ; preds = %0
  %11 = getelementptr i64, ptr %7, i64 0
  store i64 9, ptr %11, align 8
  %12 = load { ptr, i64 }, ptr %1, align 8
  %13 = extractvalue { ptr, i64 } %12, 0
  %14 = extractvalue { ptr, i64 } %12, 1
  call void @nrq_memory_array_range_check(i64 0, i64 1, i64 %14)
  %15 = getelementptr i64, ptr %13, i64 0
  %16 = insertvalue { ptr, i64 } undef, ptr %15, 0
  %17 = insertvalue { ptr, i64 } %16, i64 1, 1
  %18 = extractvalue { ptr, i64 } %17, 0
  %19 = extractvalue { ptr, i64 } %17, 1
  %20 = icmp ult i64 0, %19
  br i1 %20, label %21, label %27

21:                                               ; preds = %10
  %22 = getelementptr i64, ptr %18, i64 0
  %23 = load i64, ptr %22, align 8
  %24 = call i32 @nrq_print_int(i64 %23)
  %25 = load { ptr, i64 }, ptr %1, align 8
  %26 = extractvalue { ptr, i64 } %25, 0
  store { ptr, i64 } zeroinitializer, ptr %1, align 8
  call void @nrq_runtime_shutdown()
  ret i64 0

27:                                               ; preds = %10, %0
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind memory(none) }
attributes #2 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
