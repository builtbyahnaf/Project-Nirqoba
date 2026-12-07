; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

declare void @nrq_runtime_shutdown()

declare void @nrq_memory_deallocate_checked(ptr)

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate(i64, i64) #0

; Function Attrs: nounwind willreturn
declare i32 @nrq_system_cpu_count() #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #2

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %2 = call i32 @nrq_system_cpu_count()
  %3 = mul i32 %2, 4
  %4 = sext i32 %3 to i64
  %5 = call ptr @nrq_memory_allocate(i64 %4, i64 8)
  store ptr %5, ptr %1, align 8
  %6 = load ptr, ptr %1, align 8
  %7 = getelementptr i64, ptr %6, i64 0
  store i64 17, ptr %7, align 8
  %8 = load ptr, ptr %1, align 8
  %9 = getelementptr i64, ptr %8, i64 0
  %10 = load i64, ptr %9, align 8
  %11 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  call void @nrq_memory_deallocate_checked(ptr %11)
  %12 = add i64 %10, 25
  call void @nrq_runtime_shutdown()
  ret i64 %12
}

attributes #0 = { nounwind }
attributes #1 = { nounwind willreturn }
attributes #2 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
