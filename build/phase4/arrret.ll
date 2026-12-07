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

define internal { ptr, i64 } @make_values() {
  %1 = alloca { ptr, i64 }, i64 1, align 8
  %2 = call ptr @nrq_memory_allocate_array(i64 2, i64 8, i64 8)
  %3 = icmp ne ptr %2, null
  %4 = select i1 %3, i64 2, i64 0
  %5 = insertvalue { ptr, i64 } undef, ptr %2, 0
  %6 = insertvalue { ptr, i64 } %5, i64 %4, 1
  store { ptr, i64 } %6, ptr %1, align 8
  %7 = load { ptr, i64 }, ptr %1, align 8
  %8 = extractvalue { ptr, i64 } %7, 0
  %9 = extractvalue { ptr, i64 } %7, 1
  %10 = icmp ult i64 0, %9
  br i1 %10, label %11, label %19

11:                                               ; preds = %0
  store i64 9, ptr %8, align 8
  %12 = load { ptr, i64 }, ptr %1, align 8
  %13 = extractvalue { ptr, i64 } %12, 0
  %14 = extractvalue { ptr, i64 } %12, 1
  %15 = icmp ult i64 1, %14
  br i1 %15, label %16, label %19

16:                                               ; preds = %11
  %17 = getelementptr i64, ptr %13, i32 1
  store i64 4, ptr %17, align 8
  %18 = load { ptr, i64 }, ptr %1, align 8
  store { ptr, i64 } zeroinitializer, ptr %1, align 8
  ret { ptr, i64 } %18

19:                                               ; preds = %11, %0
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

define i64 @main() {
  %1 = alloca { ptr, i64 }, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %2 = call { ptr, i64 } @make_values()
  store { ptr, i64 } %2, ptr %1, align 8
  %3 = load { ptr, i64 }, ptr %1, align 8
  %4 = extractvalue { ptr, i64 } %3, 0
  %5 = extractvalue { ptr, i64 } %3, 1
  %6 = icmp ult i64 0, %5
  br i1 %6, label %7, label %20

7:                                                ; preds = %0
  %8 = load i64, ptr %4, align 8
  %9 = load { ptr, i64 }, ptr %1, align 8
  %10 = extractvalue { ptr, i64 } %9, 0
  %11 = extractvalue { ptr, i64 } %9, 1
  %12 = icmp ult i64 1, %11
  br i1 %12, label %13, label %20

13:                                               ; preds = %7
  %14 = getelementptr i64, ptr %10, i32 1
  %15 = load i64, ptr %14, align 8
  %16 = add i64 %8, %15
  %17 = call i32 @nrq_print_int(i64 %16)
  %18 = load { ptr, i64 }, ptr %1, align 8
  %19 = extractvalue { ptr, i64 } %18, 0
  call void @nrq_memory_deallocate_checked(ptr %19)
  store { ptr, i64 } zeroinitializer, ptr %1, align 8
  call void @nrq_runtime_shutdown()
  ret i64 0

20:                                               ; preds = %7, %0
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
