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

define internal ptr @make_buffer() {
  %1 = alloca ptr, i64 1, align 8
  %2 = call ptr @nrq_memory_allocate(i64 8, i64 1)
  store ptr %2, ptr %1, align 8
  %3 = load ptr, ptr %1, align 8
  store i8 7, ptr %3, align 1
  %4 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  ret ptr %4
}

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %2 = call ptr @make_buffer()
  store ptr %2, ptr %1, align 8
  %3 = load ptr, ptr %1, align 8
  %4 = load i8, ptr %3, align 1
  %5 = zext i8 %4 to i64
  %6 = call i32 @nrq_print_int(i64 %5)
  %7 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  call void @nrq_memory_deallocate_checked(ptr %7)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
