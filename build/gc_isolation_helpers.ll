; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare void @nrq_memory_deallocate_checked(ptr)

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate(i64, i64) #1

; Function Attrs: nounwind willreturn
declare i32 @nrq_system_cpu_count() #2

define internal i64 @add_one(i64 %0) {
  %2 = alloca ptr, i64 1, align 8
  %3 = call i32 @nrq_system_cpu_count()
  %4 = mul i32 %3, 4
  %5 = sext i32 %4 to i64
  %6 = call ptr @nrq_memory_allocate(i64 %5, i64 8)
  store ptr %6, ptr %2, align 8
  %7 = add i64 %0, 1
  %8 = load ptr, ptr %2, align 8
  %9 = getelementptr i64, ptr %8, i64 0
  store i64 %7, ptr %9, align 8
  %10 = load ptr, ptr %2, align 8
  %11 = getelementptr i64, ptr %10, i64 0
  %12 = load i64, ptr %11, align 8
  %13 = load ptr, ptr %2, align 8
  store ptr null, ptr %2, align 8
  call void @nrq_memory_deallocate_checked(ptr %13)
  ret i64 %12
}

define i64 @main() {
  %1 = alloca i64, i64 1, align 8
  %2 = alloca i64, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  store i64 0, ptr %2, align 8
  store i64 0, ptr %1, align 8
  br label %3

3:                                                ; preds = %6, %0
  %4 = load i64, ptr %1, align 8
  %5 = icmp slt i64 %4, 3
  br i1 %5, label %6, label %11

6:                                                ; preds = %3
  %7 = load i64, ptr %2, align 8
  %8 = call i64 @add_one(i64 %7)
  store i64 %8, ptr %2, align 8
  %9 = load i64, ptr %1, align 8
  %10 = add i64 %9, 1
  store i64 %10, ptr %1, align 8
  br label %3

11:                                               ; preds = %3
  %12 = load i64, ptr %2, align 8
  %13 = add i64 %12, 39
  call void @nrq_runtime_shutdown()
  ret i64 %13
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }
attributes #2 = { nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
