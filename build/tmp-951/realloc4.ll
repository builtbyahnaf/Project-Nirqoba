; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare void @nrq_runtime_shutdown() local_unnamed_addr

declare void @nrq_memory_deallocate_checked(ptr) local_unnamed_addr

; Function Attrs: nounwind
declare noalias align 8 ptr @nrq_memory_allocate(i64, i64) local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() local_unnamed_addr #0

define noundef i64 @main() local_unnamed_addr {
.lr.ph.i:
  tail call void @nrq_runtime_abi_v1_production()
  %0 = tail call ptr @nrq_memory_allocate(i64 24, i64 8)
  %1 = tail call ptr @nrq_memory_allocate(i64 16, i64 8)
  %2 = getelementptr i8, ptr %0, i64 8
  store i64 2, ptr %2, align 8
  %3 = getelementptr i8, ptr %0, i64 16
  store i64 4, ptr %1, align 8, !noalias !7
  %4 = getelementptr i8, ptr %1, i64 8
  store i64 7, ptr %4, align 8, !noalias !10
  tail call void @llvm.experimental.noalias.scope.decl(metadata !13)
  %5 = tail call ptr @nrq_memory_allocate(i64 32, i64 8), !noalias !13
  tail call void @llvm.memcpy.p0.p0.i64(ptr noundef nonnull align 8 dereferenceable(16) %5, ptr noundef nonnull align 8 dereferenceable(16) %1, i64 16, i1 false), !noalias !13
  store ptr %5, ptr %0, align 8, !alias.scope !13
  store i64 4, ptr %3, align 8, !alias.scope !13
  tail call void @nrq_memory_deallocate_checked(ptr nonnull %5), !noalias !13
  %6 = tail call i32 @nrq_print_int(i64 4)
  %7 = load i64, ptr %5, align 8
  %8 = tail call i32 @nrq_print_int(i64 %7)
  %9 = getelementptr i8, ptr %5, i64 8
  %10 = load i64, ptr %9, align 8
  %11 = tail call i32 @nrq_print_int(i64 %10)
  tail call void @nrq_memory_deallocate_checked(ptr nonnull %5)
  tail call void @nrq_memory_deallocate_checked(ptr nonnull %0)
  tail call void @nrq_runtime_shutdown()
  ret i64 0
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite)
declare void @llvm.experimental.noalias.scope.decl(metadata) #2

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.memcpy.p0.p0.i64(ptr noalias writeonly captures(none), ptr noalias readonly captures(none), i64, i1 immarg) #3

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }
attributes #2 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: readwrite) }
attributes #3 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
!7 = !{!8}
!8 = distinct !{!8, !9, !"realloc4.fill__int: argument 0"}
!9 = distinct !{!9, !"realloc4.fill__int"}
!10 = !{!11}
!11 = distinct !{!11, !12, !"realloc4.fill__int: argument 0"}
!12 = distinct !{!12, !"realloc4.fill__int"}
!13 = !{!14}
!14 = distinct !{!14, !15, !"realloc4.regrow__int: argument 0"}
!15 = distinct !{!15, !"realloc4.regrow__int"}
