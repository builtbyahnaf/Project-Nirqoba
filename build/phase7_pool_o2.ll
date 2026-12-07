; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare void @nrq_runtime_shutdown() local_unnamed_addr

declare i32 @nrq_arena_destroy(ptr) local_unnamed_addr

declare void @nrq_memory_deallocate_checked(ptr) local_unnamed_addr

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate_from(ptr captures(none), i64, i64) local_unnamed_addr #1

declare ptr @nrq_allocator_create(i32, i64) local_unnamed_addr

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() local_unnamed_addr #0

define noundef i64 @main() local_unnamed_addr {
  tail call void @nrq_runtime_abi_v1_production()
  %1 = tail call ptr @nrq_allocator_create(i32 1, i64 64)
  %2 = tail call ptr @nrq_memory_allocate_from(ptr %1, i64 4, i64 8)
  store i64 123, ptr %2, align 8
  %3 = tail call i32 @nrq_print_int(i64 123)
  tail call void @nrq_memory_deallocate_checked(ptr nonnull %2)
  %4 = tail call ptr @nrq_memory_allocate_from(ptr %1, i64 4, i64 8)
  store i64 456, ptr %4, align 8
  %5 = tail call i32 @nrq_print_int(i64 456)
  tail call void @nrq_memory_deallocate_checked(ptr nonnull %4)
  %6 = tail call i32 @nrq_arena_destroy(ptr %1)
  tail call void @nrq_runtime_shutdown()
  ret i64 42
}

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
