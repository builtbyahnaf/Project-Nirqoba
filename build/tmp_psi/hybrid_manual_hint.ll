; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare void @nrq_memory_deallocate_checked(ptr)

declare i32 @nrq_allocator_destroy(ptr)

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate_from(ptr captures(none), i64, i64) #1

declare ptr @nrq_allocator_create(i32, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  call void @nrq_runtime_abi_v1_production()
  %1 = call ptr @nrq_allocator_create(i32 2, i64 4096)
  %2 = ptrtoint ptr %1 to i64
  %3 = inttoptr i64 %2 to ptr
  %4 = call ptr @nrq_memory_allocate_from(ptr %3, i64 32, i64 8)
  store i64 9, ptr %4, align 8
  %5 = load i64, ptr %4, align 8
  %6 = call i32 @nrq_print_int(i64 %5)
  %7 = call i32 @nrq_allocator_destroy(ptr %3)
  call void @nrq_memory_deallocate_checked(ptr %4)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
