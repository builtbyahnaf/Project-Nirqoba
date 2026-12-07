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
  br i1 %10, label %11, label %16

11:                                               ; preds = %0
  store i64 9, ptr %8, align 8
  %12 = load { ptr, i64 }, ptr %1, align 8
  store { ptr, i64 } zeroinitializer, ptr %1, align 8
  %13 = insertvalue { { ptr, i64 }, i64 } undef, { ptr, i64 } %12, 0
  %14 = insertvalue { { ptr, i64 }, i64 } %13, i64 1, 1
  %15 = insertvalue { { { ptr, i64 }, i64 } } undef, { { ptr, i64 }, i64 } %14, 0
  ret { { { ptr, i64 }, i64 } } %15

16:                                               ; preds = %0
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

define i64 @main() {
  %1 = alloca { { { ptr, i64 }, i64 } }, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %2 = call { { { ptr, i64 }, i64 } } @make()
  store { { { ptr, i64 }, i64 } } %2, ptr %1, align 8
  %3 = load { { { ptr, i64 }, i64 } }, ptr %1, align 8
  %4 = extractvalue { { { ptr, i64 }, i64 } } %3, 0, 0, 0
  %5 = extractvalue { { { ptr, i64 }, i64 } } %3, 0, 0, 1
  %6 = icmp ult i64 0, %5
  br i1 %6, label %7, label %12

7:                                                ; preds = %0
  %8 = load i64, ptr %4, align 8
  %9 = call i32 @nrq_print_int(i64 %8)
  %10 = load { { { ptr, i64 }, i64 } }, ptr %1, align 8
  %11 = extractvalue { { { ptr, i64 }, i64 } } %10, 0, 0, 0
  call void @nrq_memory_deallocate_checked(ptr %11)
  store { { { ptr, i64 }, i64 } } zeroinitializer, ptr %1, align 8
  call void @nrq_runtime_shutdown()
  ret i64 0

12:                                               ; preds = %0
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
