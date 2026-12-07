; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare void @nrq_memory_deallocate_checked(ptr)

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_reallocate(ptr captures(none), i64) #1

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate(i64, i64) #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %2 = call ptr @nrq_memory_allocate(i64 2, i64 1)
  store ptr %2, ptr %1, align 8
  %3 = load ptr, ptr %1, align 8
  store i8 1, ptr %3, align 1
  %4 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  %5 = call ptr @nrq_memory_reallocate(ptr %4, i64 4)
  store ptr %5, ptr %1, align 8
  %6 = load ptr, ptr %1, align 8
  %7 = getelementptr i8, ptr %6, i32 3
  store i8 7, ptr %7, align 1
  %8 = load ptr, ptr %1, align 8
  %9 = getelementptr i8, ptr %8, i32 3
  %10 = load i8, ptr %9, align 1
  %11 = zext i8 %10 to i64
  %12 = call i32 @nrq_print_int(i64 %11)
  %13 = load ptr, ptr %1, align 8
  call void @nrq_memory_deallocate_checked(ptr %13)
  store ptr null, ptr %1, align 8
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
