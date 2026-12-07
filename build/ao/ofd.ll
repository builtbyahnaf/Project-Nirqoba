; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare void @nrq_memory_deallocate_checked(ptr) local_unnamed_addr

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_unregister(ptr captures(none)) local_unnamed_addr #1

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate(i64, i64) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() local_unnamed_addr #0

define noundef i64 @main() local_unnamed_addr {
  tail call void @nrq_runtime_abi_v1_production()
  %1 = tail call ptr @nrq_memory_allocate(i64 4, i64 8)
  store i64 5, ptr %1, align 8
  %2 = tail call i32 @nrq_print_int(i64 12)
  %3 = tail call ptr @nrq_memory_allocate(i64 2, i64 8)
  store i64 3, ptr %3, align 8
  %4 = tail call i32 @nrq_print_int(i64 3)
  tail call void @nrq_gc_root_unregister(ptr nonnull %3)
  tail call void @nrq_memory_deallocate_checked(ptr nonnull %3)
  tail call void @nrq_memory_deallocate_checked(ptr null)
  tail call void @nrq_gc_root_unregister(ptr nonnull %1)
  tail call void @nrq_memory_deallocate_checked(ptr nonnull %1)
  ret i64 0
}

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
