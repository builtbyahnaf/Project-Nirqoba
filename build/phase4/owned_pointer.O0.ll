; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca [1 x i8], i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %3 = getelementptr [1 x i8], ptr %2, i32 0, i32 0
  store ptr %3, ptr %1, align 8
  %4 = load ptr, ptr %1, align 8
  %5 = getelementptr { i64 }, ptr %4, i64 0
  %6 = getelementptr { i64 }, ptr %5, i32 0, i32 0
  store i64 9, ptr %6, align 8
  %7 = load ptr, ptr %1, align 8
  %8 = getelementptr { i64 }, ptr %7, i64 0
  %9 = load { i64 }, ptr %8, align 8
  %10 = extractvalue { i64 } %9, 0
  %11 = call i32 @nrq_print_int(i64 %10)
  %12 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
