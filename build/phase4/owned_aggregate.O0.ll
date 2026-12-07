; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare void @nrq_memory_deallocate_checked(ptr)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

; Function Attrs: cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_memory_array_bounds_fail() #1

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate_array(i64, i64, i64) #2

define internal { { { ptr, i64 }, i64 } } @make() {
  %1 = alloca { ptr, i64 }, i64 1, align 8
  %2 = call ptr @nrq_memory_allocate_array(i64 1, i64 8, i64 8)
  %3 = icmp ne ptr %2, null
  %4 = select i1 %3, i64 1, i64 0
  %5 = insertvalue { ptr, i64 } undef, ptr %2, 0
  %6 = insertvalue { ptr, i64 } %5, i64 %4, 1
  store { ptr, i64 } %6, ptr %1, align 8
  %7 = load { ptr, i64 }, ptr %1, align 8
  %8 = extractvalue { ptr, i64 } %7, 0
  %9 = extractvalue { ptr, i64 } %7, 1
  %10 = icmp ult i64 0, %9
  br i1 %10, label %11, label %17

11:                                               ; preds = %0
  %12 = getelementptr i64, ptr %8, i64 0
  store i64 9, ptr %12, align 8
  %13 = load { ptr, i64 }, ptr %1, align 8
  store { ptr, i64 } zeroinitializer, ptr %1, align 8
  %14 = insertvalue { { ptr, i64 }, i64 } undef, { ptr, i64 } %13, 0
  %15 = insertvalue { { ptr, i64 }, i64 } %14, i64 1, 1
  %16 = insertvalue { { { ptr, i64 }, i64 } } undef, { { ptr, i64 }, i64 } %15, 0
  ret { { { ptr, i64 }, i64 } } %16

17:                                               ; preds = %0
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

define i64 @main() {
  %1 = alloca { { { ptr, i64 }, i64 } }, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %2 = call { { { ptr, i64 }, i64 } } @make()
  store { { { ptr, i64 }, i64 } } %2, ptr %1, align 8
  %3 = load { { { ptr, i64 }, i64 } }, ptr %1, align 8
  %4 = extractvalue { { { ptr, i64 }, i64 } } %3, 0
  %5 = extractvalue { { ptr, i64 }, i64 } %4, 0
  %6 = extractvalue { ptr, i64 } %5, 0
  %7 = extractvalue { ptr, i64 } %5, 1
  %8 = icmp ult i64 0, %7
  br i1 %8, label %9, label %16

9:                                                ; preds = %0
  %10 = getelementptr i64, ptr %6, i64 0
  %11 = load i64, ptr %10, align 8
  %12 = call i32 @nrq_print_int(i64 %11)
  %13 = load { { { ptr, i64 }, i64 } }, ptr %1, align 8
  %14 = extractvalue { { { ptr, i64 }, i64 } } %13, 0, 0
  %15 = extractvalue { ptr, i64 } %14, 0
  call void @nrq_memory_deallocate_checked(ptr %15)
  store { { { ptr, i64 }, i64 } } zeroinitializer, ptr %1, align 8
  call void @nrq_runtime_shutdown()
  ret i64 0

16:                                               ; preds = %0
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
