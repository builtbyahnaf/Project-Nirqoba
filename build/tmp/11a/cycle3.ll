; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_uint(i64) #0

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() #1

declare i64 @nrq_memory_shared_count(ptr)

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_shared_allocate(i64, i64) #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_memory_shared_release(ptr)

declare ptr @nrq_memory_shared_retain(ptr)

define internal i64 @build(ptr %0) {
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca [32 x i8], i64 1, align 8
  %4 = getelementptr [32 x i8], ptr %3, i32 0, i32 0
  store ptr %4, ptr %2, align 8
  %5 = load ptr, ptr %2, align 8
  store { i64, ptr, ptr } { i64 1, ptr null, ptr null }, ptr %5, align 8
  %6 = load ptr, ptr %2, align 8
  %7 = getelementptr { i64, ptr, ptr }, ptr %6, i32 0, i32 2
  %8 = call ptr @nrq_memory_shared_retain(ptr %0)
  %9 = load ptr, ptr %7, align 8
  %10 = call i32 @nrq_memory_shared_release(ptr %9)
  store ptr %0, ptr %7, align 8
  %11 = load ptr, ptr %2, align 8
  %12 = load { i64, ptr, ptr }, ptr %11, align 8
  %13 = extractvalue { i64, ptr, ptr } %12, 0
  store ptr null, ptr %2, align 8
  %14 = call i32 @nrq_memory_shared_release(ptr %0)
  ret i64 %13
}

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %2 = call ptr @nrq_memory_shared_allocate(i64 8, i64 8)
  store ptr %2, ptr %1, align 8
  %3 = load ptr, ptr %1, align 8
  store i64 41, ptr %3, align 8
  %4 = load ptr, ptr %1, align 8
  %5 = call ptr @nrq_memory_shared_retain(ptr %4)
  %6 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  %7 = call i64 @build(ptr %6)
  %8 = call i32 @nrq_print_int(i64 %7)
  %9 = call i64 @nrq_memory_shared_count(ptr %5)
  %10 = call i32 @nrq_print_uint(i64 %9)
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  %11 = call i64 @nrq_memory_shared_count(ptr %5)
  %12 = call i32 @nrq_print_uint(i64 %11)
  %13 = call i32 @nrq_memory_shared_release(ptr %5)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
