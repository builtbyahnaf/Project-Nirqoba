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
  br i1 %9, label %10, label %24

10:                                               ; preds = %0
  store i64 9, ptr %7, align 8
  %11 = load { ptr, i64 }, ptr %1, align 8
  %12 = extractvalue { ptr, i64 } %11, 0
  %13 = extractvalue { ptr, i64 } %11, 1
  %14 = icmp ult i64 1, %13
  br i1 %14, label %15, label %24

15:                                               ; preds = %10
  %16 = getelementptr i64, ptr %12, i32 1
  store i64 0, ptr %16, align 8
  %17 = load { ptr, i64 }, ptr %1, align 8
  %18 = extractvalue { ptr, i64 } %17, 0
  %19 = extractvalue { ptr, i64 } %17, 1
  %20 = icmp ult i64 0, %19
  br i1 %20, label %21, label %24

21:                                               ; preds = %15
  %22 = load i64, ptr %18, align 8
  %23 = call i32 @nrq_print_int(i64 %22)
  store { ptr, i64 } zeroinitializer, ptr %1, align 8
  call void @nrq_runtime_shutdown()
  ret i64 0

24:                                               ; preds = %15, %10, %0
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
