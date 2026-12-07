; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_f64(double) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare void @nrq_memory_deallocate_checked(ptr) local_unnamed_addr

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_root_unregister(ptr captures(none)) local_unnamed_addr #1

; Function Attrs: cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_memory_array_bounds_fail() local_unnamed_addr #2

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate_array(i64, i64, i64) local_unnamed_addr #3

define double @dot(i64 %0, double %1) local_unnamed_addr {
  %.fr71 = freeze i64 %0
  %3 = tail call ptr @nrq_memory_allocate_array(i64 %.fr71, i64 8, i64 8)
  %.not = icmp eq ptr %3, null
  %4 = select i1 %.not, i64 0, i64 %.fr71
  %5 = tail call ptr @nrq_memory_allocate_array(i64 %.fr71, i64 8, i64 8)
  %.fr = freeze ptr %5
  %.not59 = icmp eq ptr %.fr, null
  %6 = select i1 %.not59, i64 0, i64 %.fr71
  %7 = icmp sgt i64 %.fr71, 0
  br i1 %7, label %.lr.ph.preheader, label %._crit_edge

.lr.ph.preheader:                                 ; preds = %2
  %.fr73 = ptrtoaddr ptr %.fr to i64
  %8 = ptrtoaddr ptr %3 to i64
  %9 = add nsw i64 %.fr71, -1
  %10 = tail call i64 @llvm.umin.i64(i64 %6, i64 %4)
  %11 = tail call i64 @llvm.umin.i64(i64 %10, i64 %9)
  %min.iters.check = icmp ult i64 %11, 2
  %12 = sub i64 %8, %.fr73
  %diff.check = icmp ugt i64 %12, -16
  %or.cond = select i1 %min.iters.check, i1 true, i1 %diff.check
  br i1 %or.cond, label %.lr.ph.preheader75, label %vector.ph

vector.ph:                                        ; preds = %.lr.ph.preheader
  %n.vec = and i64 %11, 9223372036854775806
  %broadcast.splatinsert = insertelement <2 x double> poison, double %1, i64 0
  %broadcast.splat = shufflevector <2 x double> %broadcast.splatinsert, <2 x double> poison, <2 x i32> zeroinitializer
  br label %vector.body

vector.body:                                      ; preds = %vector.body, %vector.ph
  %index = phi i64 [ 0, %vector.ph ], [ %index.next, %vector.body ]
  %vec.ind = phi <2 x i64> [ <i64 0, i64 1>, %vector.ph ], [ %vec.ind.next, %vector.body ]
  %13 = uitofp nneg <2 x i64> %vec.ind to <2 x double>
  %14 = getelementptr [8 x i8], ptr %3, i64 %index
  store <2 x double> %13, ptr %14, align 8
  %15 = fmul <2 x double> %broadcast.splat, %13
  %16 = getelementptr [8 x i8], ptr %.fr, i64 %index
  store <2 x double> %15, ptr %16, align 8
  %index.next = add nuw i64 %index, 2
  %vec.ind.next = add nuw nsw <2 x i64> %vec.ind, splat (i64 2)
  %17 = icmp eq i64 %index.next, %n.vec
  br i1 %17, label %.lr.ph.preheader75, label %vector.body, !llvm.loop !1

.lr.ph.preheader75:                               ; preds = %vector.body, %.lr.ph.preheader
  %.05762.ph = phi i64 [ 0, %.lr.ph.preheader ], [ %n.vec, %vector.body ]
  br label %.lr.ph

.lr.ph:                                           ; preds = %.lr.ph.preheader75, %21
  %.05762 = phi i64 [ %24, %21 ], [ %.05762.ph, %.lr.ph.preheader75 ]
  %exitcond.not = icmp eq i64 %.05762, %4
  br i1 %exitcond.not, label %.loopexit, label %18

18:                                               ; preds = %.lr.ph
  %19 = uitofp nneg i64 %.05762 to double
  %20 = getelementptr [8 x i8], ptr %3, i64 %.05762
  store double %19, ptr %20, align 8
  %exitcond67.not = icmp eq i64 %.05762, %6
  br i1 %exitcond67.not, label %.loopexit, label %21

21:                                               ; preds = %18
  %22 = fmul double %1, %19
  %23 = getelementptr [8 x i8], ptr %.fr, i64 %.05762
  store double %22, ptr %23, align 8
  %24 = add nuw nsw i64 %.05762, 1
  %exitcond68.not = icmp eq i64 %24, %.fr71
  br i1 %exitcond68.not, label %.lr.ph65.preheader, label %.lr.ph, !llvm.loop !5

.lr.ph65.preheader:                               ; preds = %21
  %xtraiter = and i64 %.fr71, 3
  %25 = icmp ult i64 %.fr71, 4
  br i1 %25, label %.lr.ph65.epil.preheader, label %.lr.ph65.preheader.new

.lr.ph65.preheader.new:                           ; preds = %.lr.ph65.preheader
  %unroll_iter = and i64 %.fr71, 9223372036854775804
  br label %.lr.ph65

.lr.ph65:                                         ; preds = %.lr.ph65, %.lr.ph65.preheader.new
  %.064 = phi i64 [ 0, %.lr.ph65.preheader.new ], [ %53, %.lr.ph65 ]
  %.05663 = phi double [ 0.000000e+00, %.lr.ph65.preheader.new ], [ %52, %.lr.ph65 ]
  %niter = phi i64 [ 0, %.lr.ph65.preheader.new ], [ %niter.next.3, %.lr.ph65 ]
  %26 = getelementptr [8 x i8], ptr %3, i64 %.064
  %27 = load double, ptr %26, align 8
  %28 = getelementptr [8 x i8], ptr %.fr, i64 %.064
  %29 = load double, ptr %28, align 8
  %30 = fmul double %27, %29
  %31 = fadd double %.05663, %30
  %32 = or disjoint i64 %.064, 1
  %33 = getelementptr [8 x i8], ptr %3, i64 %32
  %34 = load double, ptr %33, align 8
  %35 = getelementptr [8 x i8], ptr %.fr, i64 %32
  %36 = load double, ptr %35, align 8
  %37 = fmul double %34, %36
  %38 = fadd double %31, %37
  %39 = or disjoint i64 %.064, 2
  %40 = getelementptr [8 x i8], ptr %3, i64 %39
  %41 = load double, ptr %40, align 8
  %42 = getelementptr [8 x i8], ptr %.fr, i64 %39
  %43 = load double, ptr %42, align 8
  %44 = fmul double %41, %43
  %45 = fadd double %38, %44
  %46 = or disjoint i64 %.064, 3
  %47 = getelementptr [8 x i8], ptr %3, i64 %46
  %48 = load double, ptr %47, align 8
  %49 = getelementptr [8 x i8], ptr %.fr, i64 %46
  %50 = load double, ptr %49, align 8
  %51 = fmul double %48, %50
  %52 = fadd double %45, %51
  %53 = add nuw nsw i64 %.064, 4
  %niter.next.3 = add i64 %niter, 4
  %niter.ncmp.3 = icmp eq i64 %niter.next.3, %unroll_iter
  br i1 %niter.ncmp.3, label %._crit_edge.loopexit.unr-lcssa, label %.lr.ph65

._crit_edge.loopexit.unr-lcssa:                   ; preds = %.lr.ph65
  %lcmp.mod.not = icmp eq i64 %xtraiter, 0
  br i1 %lcmp.mod.not, label %._crit_edge, label %.lr.ph65.epil.preheader

.lr.ph65.epil.preheader:                          ; preds = %._crit_edge.loopexit.unr-lcssa, %.lr.ph65.preheader
  %.064.epil.init = phi i64 [ 0, %.lr.ph65.preheader ], [ %53, %._crit_edge.loopexit.unr-lcssa ]
  %.05663.epil.init = phi double [ 0.000000e+00, %.lr.ph65.preheader ], [ %52, %._crit_edge.loopexit.unr-lcssa ]
  %lcmp.mod77 = icmp ne i64 %xtraiter, 0
  tail call void @llvm.assume(i1 %lcmp.mod77)
  br label %.lr.ph65.epil

.lr.ph65.epil:                                    ; preds = %.lr.ph65.epil, %.lr.ph65.epil.preheader
  %.064.epil = phi i64 [ %60, %.lr.ph65.epil ], [ %.064.epil.init, %.lr.ph65.epil.preheader ]
  %.05663.epil = phi double [ %59, %.lr.ph65.epil ], [ %.05663.epil.init, %.lr.ph65.epil.preheader ]
  %epil.iter = phi i64 [ %epil.iter.next, %.lr.ph65.epil ], [ 0, %.lr.ph65.epil.preheader ]
  %54 = getelementptr [8 x i8], ptr %3, i64 %.064.epil
  %55 = load double, ptr %54, align 8
  %56 = getelementptr [8 x i8], ptr %.fr, i64 %.064.epil
  %57 = load double, ptr %56, align 8
  %58 = fmul double %55, %57
  %59 = fadd double %.05663.epil, %58
  %60 = add nuw nsw i64 %.064.epil, 1
  %epil.iter.next = add i64 %epil.iter, 1
  %epil.iter.cmp.not = icmp eq i64 %epil.iter.next, %xtraiter
  br i1 %epil.iter.cmp.not, label %._crit_edge, label %.lr.ph65.epil, !llvm.loop !7

._crit_edge:                                      ; preds = %._crit_edge.loopexit.unr-lcssa, %.lr.ph65.epil, %2
  %.056.lcssa = phi double [ 0.000000e+00, %2 ], [ %52, %._crit_edge.loopexit.unr-lcssa ], [ %59, %.lr.ph65.epil ]
  tail call void @nrq_gc_root_unregister(ptr %.fr)
  tail call void @nrq_memory_deallocate_checked(ptr %.fr)
  tail call void @nrq_gc_root_unregister(ptr %3)
  tail call void @nrq_memory_deallocate_checked(ptr %3)
  ret double %.056.lcssa

.loopexit:                                        ; preds = %18, %.lr.ph
  tail call void @nrq_memory_array_bounds_fail()
  unreachable
}

define i64 @byte_sum(i64 %0) local_unnamed_addr {
  %.fr = freeze i64 %0
  %2 = tail call ptr @nrq_memory_allocate_array(i64 %.fr, i64 1, i64 1)
  %.not = icmp eq ptr %2, null
  %3 = select i1 %.not, i64 0, i64 %.fr
  %4 = icmp sgt i64 %.fr, 0
  br i1 %4, label %.lr.ph, label %._crit_edge

.lr.ph:                                           ; preds = %1, %5
  %.02934 = phi i64 [ %8, %5 ], [ 0, %1 ]
  %exitcond.not = icmp eq i64 %.02934, %3
  br i1 %exitcond.not, label %.loopexit, label %5

5:                                                ; preds = %.lr.ph
  %.urem = urem i64 %.02934, 251
  %6 = trunc nuw i64 %.urem to i8
  %7 = getelementptr i8, ptr %2, i64 %.02934
  store i8 %6, ptr %7, align 1
  %8 = add nuw nsw i64 %.02934, 1
  %exitcond39.not = icmp eq i64 %8, %.fr
  br i1 %exitcond39.not, label %.lr.ph37.preheader, label %.lr.ph

.lr.ph37.preheader:                               ; preds = %5
  %xtraiter = and i64 %.fr, 7
  %9 = icmp ult i64 %.fr, 8
  br i1 %9, label %.lr.ph37.epil.preheader, label %.lr.ph37.preheader.new

.lr.ph37.preheader.new:                           ; preds = %.lr.ph37.preheader
  %unroll_iter = and i64 %.fr, 9223372036854775800
  br label %.lr.ph37

.lr.ph37:                                         ; preds = %.lr.ph37, %.lr.ph37.preheader.new
  %.036 = phi i64 [ 0, %.lr.ph37.preheader.new ], [ %49, %.lr.ph37 ]
  %.03035 = phi i64 [ 0, %.lr.ph37.preheader.new ], [ %48, %.lr.ph37 ]
  %niter = phi i64 [ 0, %.lr.ph37.preheader.new ], [ %niter.next.7, %.lr.ph37 ]
  %10 = getelementptr i8, ptr %2, i64 %.036
  %11 = load i8, ptr %10, align 1
  %12 = zext i8 %11 to i64
  %13 = add i64 %.03035, %12
  %14 = getelementptr i8, ptr %2, i64 %.036
  %15 = getelementptr i8, ptr %14, i64 1
  %16 = load i8, ptr %15, align 1
  %17 = zext i8 %16 to i64
  %18 = add i64 %13, %17
  %19 = getelementptr i8, ptr %2, i64 %.036
  %20 = getelementptr i8, ptr %19, i64 2
  %21 = load i8, ptr %20, align 1
  %22 = zext i8 %21 to i64
  %23 = add i64 %18, %22
  %24 = getelementptr i8, ptr %2, i64 %.036
  %25 = getelementptr i8, ptr %24, i64 3
  %26 = load i8, ptr %25, align 1
  %27 = zext i8 %26 to i64
  %28 = add i64 %23, %27
  %29 = getelementptr i8, ptr %2, i64 %.036
  %30 = getelementptr i8, ptr %29, i64 4
  %31 = load i8, ptr %30, align 1
  %32 = zext i8 %31 to i64
  %33 = add i64 %28, %32
  %34 = getelementptr i8, ptr %2, i64 %.036
  %35 = getelementptr i8, ptr %34, i64 5
  %36 = load i8, ptr %35, align 1
  %37 = zext i8 %36 to i64
  %38 = add i64 %33, %37
  %39 = getelementptr i8, ptr %2, i64 %.036
  %40 = getelementptr i8, ptr %39, i64 6
  %41 = load i8, ptr %40, align 1
  %42 = zext i8 %41 to i64
  %43 = add i64 %38, %42
  %44 = getelementptr i8, ptr %2, i64 %.036
  %45 = getelementptr i8, ptr %44, i64 7
  %46 = load i8, ptr %45, align 1
  %47 = zext i8 %46 to i64
  %48 = add i64 %43, %47
  %49 = add nuw nsw i64 %.036, 8
  %niter.next.7 = add i64 %niter, 8
  %niter.ncmp.7 = icmp eq i64 %niter.next.7, %unroll_iter
  br i1 %niter.ncmp.7, label %._crit_edge.loopexit.unr-lcssa, label %.lr.ph37

._crit_edge.loopexit.unr-lcssa:                   ; preds = %.lr.ph37
  %lcmp.mod.not = icmp eq i64 %xtraiter, 0
  br i1 %lcmp.mod.not, label %._crit_edge, label %.lr.ph37.epil.preheader

.lr.ph37.epil.preheader:                          ; preds = %._crit_edge.loopexit.unr-lcssa, %.lr.ph37.preheader
  %.036.epil.init = phi i64 [ 0, %.lr.ph37.preheader ], [ %49, %._crit_edge.loopexit.unr-lcssa ]
  %.03035.epil.init = phi i64 [ 0, %.lr.ph37.preheader ], [ %48, %._crit_edge.loopexit.unr-lcssa ]
  %lcmp.mod44 = icmp ne i64 %xtraiter, 0
  tail call void @llvm.assume(i1 %lcmp.mod44)
  br label %.lr.ph37.epil

.lr.ph37.epil:                                    ; preds = %.lr.ph37.epil, %.lr.ph37.epil.preheader
  %.036.epil = phi i64 [ %54, %.lr.ph37.epil ], [ %.036.epil.init, %.lr.ph37.epil.preheader ]
  %.03035.epil = phi i64 [ %53, %.lr.ph37.epil ], [ %.03035.epil.init, %.lr.ph37.epil.preheader ]
  %epil.iter = phi i64 [ %epil.iter.next, %.lr.ph37.epil ], [ 0, %.lr.ph37.epil.preheader ]
  %50 = getelementptr i8, ptr %2, i64 %.036.epil
  %51 = load i8, ptr %50, align 1
  %52 = zext i8 %51 to i64
  %53 = add i64 %.03035.epil, %52
  %54 = add nuw nsw i64 %.036.epil, 1
  %epil.iter.next = add i64 %epil.iter, 1
  %epil.iter.cmp.not = icmp eq i64 %epil.iter.next, %xtraiter
  br i1 %epil.iter.cmp.not, label %._crit_edge, label %.lr.ph37.epil, !llvm.loop !9

._crit_edge:                                      ; preds = %._crit_edge.loopexit.unr-lcssa, %.lr.ph37.epil, %1
  %.030.lcssa = phi i64 [ 0, %1 ], [ %48, %._crit_edge.loopexit.unr-lcssa ], [ %53, %.lr.ph37.epil ]
  tail call void @nrq_gc_root_unregister(ptr %2)
  tail call void @nrq_memory_deallocate_checked(ptr %2)
  ret i64 %.030.lcssa

.loopexit:                                        ; preds = %.lr.ph
  tail call void @nrq_memory_array_bounds_fail()
  unreachable
}

define i64 @clamped(i64 %0) local_unnamed_addr {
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
  br i1 %13, label %.lr.ph.preheader89, label %vector.body, !llvm.loop !10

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
  br i1 %exitcond79.not, label %.lr.ph77, label %.lr.ph, !llvm.loop !11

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
  %1 = tail call double @dot(i64 64, double 2.000000e+00)
  %2 = tail call i32 @nrq_print_f64(double %1)
  %3 = tail call ptr @nrq_memory_allocate_array(i64 64, i64 1, i64 1)
  %.not.i = icmp eq ptr %3, null
  %4 = select i1 %.not.i, i64 0, i64 64
  br i1 %.not.i, label %.lr.ph.i.preheader, label %vector.ph

vector.ph:                                        ; preds = %0
  %5 = tail call i64 @llvm.umin.i64(i64 %4, i64 63)
  %6 = add nuw nsw i64 %5, 1
  %n.mod.vf = and i64 %6, 15
  %7 = icmp eq i64 %n.mod.vf, 0
  %8 = select i1 %7, i64 16, i64 %n.mod.vf
  %n.vec = sub nsw i64 %6, %8
  br label %vector.body

vector.body:                                      ; preds = %vector.body, %vector.ph
  %index = phi i64 [ 0, %vector.ph ], [ %index.next, %vector.body ]
  %vec.ind = phi <16 x i8> [ <i8 0, i8 1, i8 2, i8 3, i8 4, i8 5, i8 6, i8 7, i8 8, i8 9, i8 10, i8 11, i8 12, i8 13, i8 14, i8 15>, %vector.ph ], [ %vec.ind.next, %vector.body ]
  %9 = getelementptr i8, ptr %3, i64 %index
  store <16 x i8> %vec.ind, ptr %9, align 1
  %index.next = add nuw i64 %index, 16
  %vec.ind.next = add <16 x i8> %vec.ind, splat (i8 16)
  %10 = icmp eq i64 %index.next, %n.vec
  br i1 %10, label %.lr.ph.i.preheader, label %vector.body, !llvm.loop !12

.lr.ph.i.preheader:                               ; preds = %vector.body, %0
  %.02934.i.ph = phi i64 [ 0, %0 ], [ %n.vec, %vector.body ]
  br label %.lr.ph.i

.lr.ph.i:                                         ; preds = %.lr.ph.i.preheader, %11
  %.02934.i = phi i64 [ %14, %11 ], [ %.02934.i.ph, %.lr.ph.i.preheader ]
  %exitcond.not.i = icmp eq i64 %.02934.i, %4
  br i1 %exitcond.not.i, label %.loopexit.i, label %11

11:                                               ; preds = %.lr.ph.i
  %12 = trunc nuw i64 %.02934.i to i8
  %13 = getelementptr i8, ptr %3, i64 %.02934.i
  store i8 %12, ptr %13, align 1
  %14 = add nuw nsw i64 %.02934.i, 1
  %exitcond39.not.i = icmp eq i64 %14, 64
  br i1 %exitcond39.not.i, label %.lr.ph37.i, label %.lr.ph.i, !llvm.loop !13

.lr.ph37.i:                                       ; preds = %11, %.lr.ph37.i
  %.036.i = phi i64 [ %54, %.lr.ph37.i ], [ 0, %11 ]
  %.03035.i = phi i64 [ %53, %.lr.ph37.i ], [ 0, %11 ]
  %15 = getelementptr i8, ptr %3, i64 %.036.i
  %16 = load i8, ptr %15, align 1
  %17 = zext i8 %16 to i64
  %18 = add i64 %.03035.i, %17
  %19 = getelementptr i8, ptr %3, i64 %.036.i
  %20 = getelementptr i8, ptr %19, i64 1
  %21 = load i8, ptr %20, align 1
  %22 = zext i8 %21 to i64
  %23 = add i64 %18, %22
  %24 = getelementptr i8, ptr %3, i64 %.036.i
  %25 = getelementptr i8, ptr %24, i64 2
  %26 = load i8, ptr %25, align 1
  %27 = zext i8 %26 to i64
  %28 = add i64 %23, %27
  %29 = getelementptr i8, ptr %3, i64 %.036.i
  %30 = getelementptr i8, ptr %29, i64 3
  %31 = load i8, ptr %30, align 1
  %32 = zext i8 %31 to i64
  %33 = add i64 %28, %32
  %34 = getelementptr i8, ptr %3, i64 %.036.i
  %35 = getelementptr i8, ptr %34, i64 4
  %36 = load i8, ptr %35, align 1
  %37 = zext i8 %36 to i64
  %38 = add i64 %33, %37
  %39 = getelementptr i8, ptr %3, i64 %.036.i
  %40 = getelementptr i8, ptr %39, i64 5
  %41 = load i8, ptr %40, align 1
  %42 = zext i8 %41 to i64
  %43 = add i64 %38, %42
  %44 = getelementptr i8, ptr %3, i64 %.036.i
  %45 = getelementptr i8, ptr %44, i64 6
  %46 = load i8, ptr %45, align 1
  %47 = zext i8 %46 to i64
  %48 = add i64 %43, %47
  %49 = getelementptr i8, ptr %3, i64 %.036.i
  %50 = getelementptr i8, ptr %49, i64 7
  %51 = load i8, ptr %50, align 1
  %52 = zext i8 %51 to i64
  %53 = add i64 %48, %52
  %54 = add nuw nsw i64 %.036.i, 8
  %exitcond40.not.i.7 = icmp eq i64 %54, 64
  br i1 %exitcond40.not.i.7, label %byte_sum.exit, label %.lr.ph37.i

.loopexit.i:                                      ; preds = %.lr.ph.i
  tail call void @nrq_memory_array_bounds_fail()
  unreachable

byte_sum.exit:                                    ; preds = %.lr.ph37.i
  tail call void @nrq_gc_root_unregister(ptr nonnull %3)
  tail call void @nrq_memory_deallocate_checked(ptr nonnull %3)
  %55 = tail call i32 @nrq_print_int(i64 %53)
  %56 = tail call i64 @clamped(i64 64)
  %57 = tail call i32 @nrq_print_int(i64 %56)
  ret i64 0
}

; Function Attrs: nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none)
declare i64 @llvm.umin.i64(i64, i64) #4

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: write)
declare void @llvm.assume(i1 noundef) #5

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn }
attributes #2 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind }
attributes #4 = { nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none) }
attributes #5 = { nocallback nofree nosync nounwind willreturn memory(inaccessiblemem: write) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = distinct !{!1, !2, !3, !4}
!2 = !{!"llvm.loop.isvectorized", i32 1}
!3 = !{!"llvm.loop.vectorize.body", i32 1}
!4 = !{!"llvm.loop.unroll.runtime.disable"}
!5 = distinct !{!5, !2, !6}
!6 = !{!"llvm.loop.vectorize.epilogue", i32 1}
!7 = distinct !{!7, !8}
!8 = !{!"llvm.loop.unroll.disable"}
!9 = distinct !{!9, !8}
!10 = distinct !{!10, !2, !3, !4}
!11 = distinct !{!11, !4, !2, !6}
!12 = distinct !{!12, !2, !3, !4}
!13 = distinct !{!13, !4, !2, !6}
