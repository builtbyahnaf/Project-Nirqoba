; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare void @nrq_memory_deallocate_checked(ptr) local_unnamed_addr

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_root_unregister(ptr captures(none)) local_unnamed_addr #1

; Function Attrs: cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_memory_array_bounds_fail() local_unnamed_addr #2

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate_array(i64, i64, i64) local_unnamed_addr #3

define i64 @clamp(i64 %0) local_unnamed_addr {
  %.fr = freeze i64 %0
  %2 = tail call ptr @nrq_memory_allocate_array(i64 %.fr, i64 8, i64 8)
  %.not = icmp eq ptr %2, null
  %3 = select i1 %.not, i64 0, i64 %.fr
  %4 = tail call ptr @nrq_memory_allocate_array(i64 %.fr, i64 8, i64 8)
  %.not72 = icmp eq ptr %4, null
  %5 = select i1 %.not72, i64 0, i64 %.fr
  %6 = icmp sgt i64 %.fr, 0
  br i1 %6, label %.lr.ph.preheader, label %._crit_edge

.lr.ph.preheader:                                 ; preds = %1
  %7 = add nsw i64 %.fr, -1
  %umin = tail call i64 @llvm.umin.i64(i64 %7, i64 %3)
  %min.iters.check = icmp ult i64 %umin, 4
  br i1 %min.iters.check, label %.lr.ph.preheader89, label %vector.ph

vector.ph:                                        ; preds = %.lr.ph.preheader
  %8 = add nuw i64 %umin, 1
  %n.mod.vf = and i64 %8, 3
  %9 = icmp eq i64 %n.mod.vf, 0
  %10 = select i1 %9, i64 4, i64 %n.mod.vf
  %n.vec = sub i64 %8, %10
  br label %vector.body

vector.body:                                      ; preds = %vector.body, %vector.ph
  %index = phi i64 [ 0, %vector.ph ], [ %index.next, %vector.body ]
  %vec.ind = phi <2 x i64> [ <i64 0, i64 1>, %vector.ph ], [ %vec.ind.next, %vector.body ]
  %step.add = add nuw <2 x i64> %vec.ind, splat (i64 2)
  %11 = getelementptr [8 x i8], ptr %2, i64 %index
  %12 = getelementptr i8, ptr %11, i64 16
  store <2 x i64> %vec.ind, ptr %11, align 4
  store <2 x i64> %step.add, ptr %12, align 4
  %index.next = add nuw i64 %index, 4
  %vec.ind.next = add nuw <2 x i64> %vec.ind, splat (i64 4)
  %13 = icmp eq i64 %index.next, %n.vec
  br i1 %13, label %.lr.ph.preheader89, label %vector.body, !llvm.loop !1

.lr.ph.preheader89:                               ; preds = %vector.body, %.lr.ph.preheader
  %.06975.ph = phi i64 [ 0, %.lr.ph.preheader ], [ %n.vec, %vector.body ]
  br label %.lr.ph

.lr.ph:                                           ; preds = %.lr.ph.preheader89, %14
  %.06975 = phi i64 [ %16, %14 ], [ %.06975.ph, %.lr.ph.preheader89 ]
  %exitcond.not = icmp eq i64 %.06975, %3
  br i1 %exitcond.not, label %.loopexit, label %14

14:                                               ; preds = %.lr.ph
  %15 = getelementptr [8 x i8], ptr %2, i64 %.06975
  store i64 %.06975, ptr %15, align 4
  %16 = add nuw nsw i64 %.06975, 1
  %exitcond79.not = icmp eq i64 %16, %.fr
  br i1 %exitcond79.not, label %.lr.ph77, label %.lr.ph, !llvm.loop !4

.lr.ph77:                                         ; preds = %14, %26
  %.076 = phi i64 [ %28, %26 ], [ 0, %14 ]
  %exitcond80.not = icmp eq i64 %.076, %.fr
  br i1 %exitcond80.not, label %.loopexit, label %17

._crit_edge:                                      ; preds = %1
  %.not73 = icmp eq i64 %5, 0
  br i1 %.not73, label %.loopexit, label %._crit_edge.thread

17:                                               ; preds = %.lr.ph77
  %18 = getelementptr [8 x i8], ptr %2, i64 %.076
  %19 = load i64, ptr %18, align 4
  %20 = icmp sgt i64 %19, 10
  %21 = icmp ult i64 %.076, %5
  br i1 %20, label %23, label %22

22:                                               ; preds = %17
  br i1 %21, label %26, label %.loopexit

23:                                               ; preds = %17
  br i1 %21, label %24, label %.loopexit

24:                                               ; preds = %23
  %25 = add nsw i64 %19, -10
  br label %26

26:                                               ; preds = %22, %24
  %.sink = phi i64 [ %25, %24 ], [ 0, %22 ]
  %27 = getelementptr [8 x i8], ptr %4, i64 %.076
  store i64 %.sink, ptr %27, align 4
  %28 = add nuw nsw i64 %.076, 1
  %exitcond81.not = icmp eq i64 %28, %.fr
  br i1 %exitcond81.not, label %._crit_edge.thread, label %.lr.ph77

._crit_edge.thread:                               ; preds = %26, %._crit_edge
  %29 = load i64, ptr %4, align 4
  tail call void @nrq_gc_root_unregister(ptr nonnull %4)
  tail call void @nrq_memory_deallocate_checked(ptr nonnull %4)
  tail call void @nrq_gc_root_unregister(ptr %2)
  tail call void @nrq_memory_deallocate_checked(ptr %2)
  ret i64 %29

.loopexit:                                        ; preds = %.lr.ph, %23, %22, %.lr.ph77, %._crit_edge
  tail call void @nrq_memory_array_bounds_fail()
  unreachable
}

define noundef i64 @main() local_unnamed_addr {
  %1 = tail call i64 @clamp(i64 64)
  %2 = tail call i32 @nrq_print_int(i64 %1)
  ret i64 0
}

; Function Attrs: nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none)
declare i64 @llvm.umin.i64(i64, i64) #4

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn }
attributes #2 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind }
attributes #4 = { nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = distinct !{!1, !2, !3}
!2 = !{!"llvm.loop.isvectorized", i32 1}
!3 = !{!"llvm.loop.unroll.runtime.disable"}
!4 = distinct !{!4, !3, !2}
