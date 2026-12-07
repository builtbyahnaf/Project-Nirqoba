; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_unregister(ptr captures(none)) local_unnamed_addr #1

; Function Attrs: cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_memory_array_bounds_fail() local_unnamed_addr #2

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() local_unnamed_addr #0

; Function Attrs: nounwind memory(readwrite, target_mem: none)
define noundef i64 @main() local_unnamed_addr #4 {
  %1 = alloca ptr, align 8
  tail call void @nrq_runtime_abi_v1_production()
  %2 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %1, i64 4, i64 16, ptr null, i64 0)
  %3 = getelementptr i8, ptr %2, i64 -16
  %4 = load i32, ptr %3, align 4
  %5 = icmp ugt i32 %4, 5
  br i1 %5, label %6, label %10

6:                                                ; preds = %0
  %7 = getelementptr i8, ptr %2, i64 40
  %8 = load i64, ptr %7, align 8
  %9 = call i32 @nrq_print_int(i64 %8)
  call void @nrq_gc_root_unregister(ptr nonnull %2)
  ret i64 0

10:                                               ; preds = %0
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #2 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }
attributes #4 = { nounwind memory(readwrite, target_mem: none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
