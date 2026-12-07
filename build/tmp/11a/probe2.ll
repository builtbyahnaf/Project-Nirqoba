; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare i32 @nrq_memory_shared_release(ptr)

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_shared_allocate(i64, i64) #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca { i64, ptr }, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %3 = call ptr @nrq_memory_shared_allocate(i64 8, i64 8)
  %4 = call ptr @nrq_memory_shared_allocate(i64 8, i64 8)
  store ptr %4, ptr %2, align 8
  store i64 5, ptr %3, align 8
  %5 = load ptr, ptr %2, align 8
  store i64 6, ptr %5, align 8
  %6 = insertvalue { i64, ptr } { i64 1, ptr undef }, ptr %3, 1
  store { i64, ptr } %6, ptr %1, align 8
  %7 = load ptr, ptr %2, align 8
  %8 = getelementptr { i64, ptr }, ptr %1, i32 0, i32 1
  store ptr %7, ptr %8, align 8
  %9 = load { i64, ptr }, ptr %1, align 8
  %10 = extractvalue { i64, ptr } %9, 0
  %11 = call i32 @nrq_print_int(i64 %10)
  %12 = load { i64, ptr }, ptr %1, align 8
  %13 = extractvalue { i64, ptr } %12, 1
  %14 = load i64, ptr %13, align 8
  %15 = call i32 @nrq_print_int(i64 %14)
  %16 = load { i64, ptr }, ptr %1, align 8
  %17 = extractvalue { i64, ptr } %16, 1
  %18 = call i32 @nrq_memory_shared_release(ptr %17)
  store { i64, ptr } zeroinitializer, ptr %1, align 8
  %19 = load ptr, ptr %2, align 8
  %20 = call i32 @nrq_memory_shared_release(ptr %19)
  store ptr null, ptr %2, align 8
  %21 = call i32 @nrq_memory_shared_release(ptr %3)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
