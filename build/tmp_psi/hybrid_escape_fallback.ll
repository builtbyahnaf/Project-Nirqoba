; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare void @nrq_memory_deallocate_checked(ptr)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate(i64, i64) #1

define internal ptr @make(i64 %0) {
  %2 = mul i64 %0, 8
  %3 = call ptr @nrq_memory_allocate(i64 %2, i64 8)
  store i64 21, ptr %3, align 8
  %4 = getelementptr i64, ptr %3, i32 1
  store i64 21, ptr %4, align 8
  ret ptr %3
}

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %2 = call ptr @make(i64 2)
  store ptr %2, ptr %1, align 8
  %3 = load ptr, ptr %1, align 8
  %4 = load i64, ptr %3, align 8
  %5 = getelementptr i64, ptr %3, i32 1
  %6 = load i64, ptr %5, align 8
  %7 = add i64 %4, %6
  %8 = call i32 @nrq_print_int(i64 %7)
  %9 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  call void @nrq_memory_deallocate_checked(ptr %9)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
