; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_arena_destroy(ptr)

declare i32 @nrq_arena_reset(ptr)

declare ptr @nrq_allocator_create(i32, i64)

define internal i64 @fill() {
  %1 = call ptr @nrq_allocator_create(i32 1, i64 40)
  br label %2

2:                                                ; preds = %4, %0
  br label %3

3:                                                ; preds = %2
  br label %4

4:                                                ; preds = %3
  br label %2
}

define i64 @main() {
  call void @nrq_runtime_abi_v1_production()
  %1 = call i64 @fill()
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
