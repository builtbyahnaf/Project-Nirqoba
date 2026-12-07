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

define i64 @sum_products(i64 %0) local_unnamed_addr {
  %.fr71 = freeze i64 %0
  %2 = tail call ptr @nrq_memory_allocate_array(i64 %.fr71, i64 8, i64 8)
  %.not = icmp eq ptr %2, null
  %3 = select i1 %.not, i64 0, i64 %.fr71
  %4 = tail call ptr @nrq_memory_allocate_array(i64 %.fr71, i64 8, i64 8)
  %.fr = freeze ptr %4
  %.not59 = icmp eq ptr %.fr, null
  %5 = select i1 %.not59, i64 0, i64 %.fr71
  %6 = icmp sgt i64 %.fr71, 0
  br i1 %6, label %.lr.ph.preheader, label %._crit_edge

.lr.ph.preheader:                                 ; preds = %1
  %.fr73 = ptrtoaddr ptr %.fr to i64
  %7 = ptrtoaddr ptr %2 to i64
  %8 = add nsw i64 %.fr71, -1
  %9 = tail call i64 @llvm.umin.i64(i64 %5, i64 %3)
  %10 = tail call i64 @llvm.umin.i64(i64 %9, i64 %8)
  %min.iters.check = icmp ult i64 %10, 4
  %11 = sub i64 %7, %.fr73
  %diff.check = icmp ugt i64 %11, -32
  %or.cond = select i1 %min.iters.check, i1 true, i1 %diff.check
  br i1 %or.cond, label %.lr.ph.preheader91, label %vector.ph

.lr.ph.preheader91:                               ; preds = %vector.body, %.lr.ph.preheader
  %.05662.ph = phi i64 [ 0, %.lr.ph.preheader ], [ %n.vec, %vector.body ]
  br label %.lr.ph

vector.ph:                                        ; preds = %.lr.ph.preheader
  %12 = add nuw i64 %10, 1
  %n.mod.vf = and i64 %12, 3
  %13 = icmp eq i64 %n.mod.vf, 0
  %14 = select i1 %13, i64 4, i64 %n.mod.vf
  %n.vec = sub i64 %12, %14
  br label %vector.body

vector.body:                                      ; preds = %vector.body, %vector.ph
  %index = phi i64 [ 0, %vector.ph ], [ %index.next, %vector.body ]
  %vec.ind = phi <2 x i64> [ <i64 0, i64 1>, %vector.ph ], [ %vec.ind.next, %vector.body ]
  %15 = mul <2 x i64> %vec.ind, splat (i64 3)
  %16 = mul <2 x i64> %vec.ind, splat (i64 3)
  %17 = add <2 x i64> %16, splat (i64 6)
  %18 = getelementptr [8 x i8], ptr %2, i64 %index
  %19 = getelementptr i8, ptr %18, i64 16
  store <2 x i64> %15, ptr %18, align 4
  store <2 x i64> %17, ptr %19, align 4
  %20 = add nuw nsw <2 x i64> %vec.ind, splat (i64 1)
  %21 = add nuw <2 x i64> %vec.ind, splat (i64 3)
  %22 = getelementptr [8 x i8], ptr %.fr, i64 %index
  %23 = getelementptr i8, ptr %22, i64 16
  store <2 x i64> %20, ptr %22, align 4
  store <2 x i64> %21, ptr %23, align 4
  %index.next = add nuw i64 %index, 4
  %vec.ind.next = add nuw <2 x i64> %vec.ind, splat (i64 4)
  %24 = icmp eq i64 %index.next, %n.vec
  br i1 %24, label %.lr.ph.preheader91, label %vector.body, !llvm.loop !1

.lr.ph65.preheader:                               ; preds = %38
  %min.iters.check75 = icmp ult i64 %.fr71, 4
  br i1 %min.iters.check75, label %.lr.ph65.preheader88, label %vector.ph76

vector.ph76:                                      ; preds = %.lr.ph65.preheader
  %n.vec78 = and i64 %.fr71, 9223372036854775804
  br label %vector.body79

vector.body79:                                    ; preds = %vector.body79, %vector.ph76
  %index80 = phi i64 [ 0, %vector.ph76 ], [ %index.next85, %vector.body79 ]
  %vec.phi = phi <2 x i64> [ zeroinitializer, %vector.ph76 ], [ %31, %vector.body79 ]
  %vec.phi81 = phi <2 x i64> [ zeroinitializer, %vector.ph76 ], [ %32, %vector.body79 ]
  %25 = getelementptr [8 x i8], ptr %2, i64 %index80
  %26 = getelementptr i8, ptr %25, i64 16
  %wide.load = load <2 x i64>, ptr %25, align 4
  %wide.load82 = load <2 x i64>, ptr %26, align 4
  %27 = getelementptr [8 x i8], ptr %.fr, i64 %index80
  %28 = getelementptr i8, ptr %27, i64 16
  %wide.load83 = load <2 x i64>, ptr %27, align 4
  %wide.load84 = load <2 x i64>, ptr %28, align 4
  %29 = mul <2 x i64> %wide.load83, %wide.load
  %30 = mul <2 x i64> %wide.load84, %wide.load82
  %31 = add <2 x i64> %29, %vec.phi
  %32 = add <2 x i64> %30, %vec.phi81
  %index.next85 = add nuw i64 %index80, 4
  %33 = icmp eq i64 %index.next85, %n.vec78
  br i1 %33, label %middle.block86, label %vector.body79, !llvm.loop !4

middle.block86:                                   ; preds = %vector.body79
  %bin.rdx = add <2 x i64> %32, %31
  %34 = tail call i64 @llvm.vector.reduce.add.v2i64(<2 x i64> %bin.rdx)
  %cmp.n = icmp eq i64 %.fr71, %n.vec78
  br i1 %cmp.n, label %._crit_edge, label %.lr.ph65.preheader88

.lr.ph65.preheader88:                             ; preds = %.lr.ph65.preheader, %middle.block86
  %.064.ph = phi i64 [ 0, %.lr.ph65.preheader ], [ %n.vec78, %middle.block86 ]
  %.05763.ph = phi i64 [ 0, %.lr.ph65.preheader ], [ %34, %middle.block86 ]
  br label %.lr.ph65

.lr.ph:                                           ; preds = %.lr.ph.preheader91, %38
  %.05662 = phi i64 [ %39, %38 ], [ %.05662.ph, %.lr.ph.preheader91 ]
  %exitcond.not = icmp eq i64 %.05662, %3
  br i1 %exitcond.not, label %.loopexit, label %35

35:                                               ; preds = %.lr.ph
  %36 = mul i64 %.05662, 3
  %37 = getelementptr [8 x i8], ptr %2, i64 %.05662
  store i64 %36, ptr %37, align 4
  %exitcond67.not = icmp eq i64 %.05662, %5
  br i1 %exitcond67.not, label %.loopexit, label %38

38:                                               ; preds = %35
  %39 = add nuw nsw i64 %.05662, 1
  %40 = getelementptr [8 x i8], ptr %.fr, i64 %.05662
  store i64 %39, ptr %40, align 4
  %exitcond68.not = icmp eq i64 %39, %.fr71
  br i1 %exitcond68.not, label %.lr.ph65.preheader, label %.lr.ph, !llvm.loop !5

.lr.ph65:                                         ; preds = %.lr.ph65.preheader88, %.lr.ph65
  %.064 = phi i64 [ %47, %.lr.ph65 ], [ %.064.ph, %.lr.ph65.preheader88 ]
  %.05763 = phi i64 [ %46, %.lr.ph65 ], [ %.05763.ph, %.lr.ph65.preheader88 ]
  %41 = getelementptr [8 x i8], ptr %2, i64 %.064
  %42 = load i64, ptr %41, align 4
  %43 = getelementptr [8 x i8], ptr %.fr, i64 %.064
  %44 = load i64, ptr %43, align 4
  %45 = mul i64 %44, %42
  %46 = add i64 %45, %.05763
  %47 = add nuw nsw i64 %.064, 1
  %exitcond69.not = icmp eq i64 %47, %.fr71
  br i1 %exitcond69.not, label %._crit_edge, label %.lr.ph65, !llvm.loop !6

._crit_edge:                                      ; preds = %.lr.ph65, %middle.block86, %1
  %.057.lcssa = phi i64 [ 0, %1 ], [ %34, %middle.block86 ], [ %46, %.lr.ph65 ]
  tail call void @nrq_gc_root_unregister(ptr %.fr)
  tail call void @nrq_memory_deallocate_checked(ptr %.fr)
  tail call void @nrq_gc_root_unregister(ptr %2)
  tail call void @nrq_memory_deallocate_checked(ptr %2)
  ret i64 %.057.lcssa

.loopexit:                                        ; preds = %35, %.lr.ph
  tail call void @nrq_memory_array_bounds_fail()
  unreachable
}

define noundef i64 @main() local_unnamed_addr {
  %1 = tail call i64 @sum_products(i64 64)
  %2 = tail call i32 @nrq_print_int(i64 %1)
  ret i64 0
}

; Function Attrs: nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none)
declare i64 @llvm.umin.i64(i64, i64) #4

; Function Attrs: nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none)
declare i64 @llvm.vector.reduce.add.v2i64(<2 x i64>) #4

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
!4 = distinct !{!4, !2, !3}
!5 = distinct !{!5, !2}
!6 = distinct !{!6, !3, !2}
