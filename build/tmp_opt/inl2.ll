; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@nrq_gc_layout_0 = private constant [1 x i64] zeroinitializer, align 8

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare ptr @nrq_args_build(i32, ptr) local_unnamed_addr

declare i64 @nrq_args_length(ptr) local_unnamed_addr

; Function Attrs: nounwind
declare void @nrq_gc_safepoint() local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_unpin(ptr captures(none)) local_unnamed_addr #2

; Function Attrs: nounwind
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) local_unnamed_addr #1

; Function Attrs: nounwind
declare void @nrq_gc_mutator_leave() local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #2

; Function Attrs: nounwind
declare ptr @nrq_gc_pin_transfer(ptr) local_unnamed_addr #1

; Function Attrs: nounwind
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
declare i64 @nrq_gc_root_frame_begin() local_unnamed_addr #2

; Function Attrs: nounwind
declare void @nrq_gc_mutator_enter() local_unnamed_addr #1

define noundef i32 @main(i32 %0, ptr %1) local_unnamed_addr {
  %3 = alloca ptr, align 8
  %4 = tail call ptr @nrq_args_build(i32 %0, ptr %1)
  %5 = tail call i64 @nrq_args_length(ptr %4)
  %6 = add i64 %5, 4
  tail call void @nrq_gc_mutator_enter()
  %7 = icmp sgt i64 %6, 0
  br i1 %7, label %.lr.ph.i.i, label %nrq_entry_args.exit

.lr.ph.i.i:                                       ; preds = %2, %.backedge.i.i
  %.011.i.i = phi i64 [ %11, %.backedge.i.i ], [ 0, %2 ]
  %.0610.i.i = phi i64 [ %12, %.backedge.i.i ], [ 0, %2 ]
  %.079.i.i = phi i64 [ %.07.be.i.i, %.backedge.i.i ], [ 64, %2 ]
  call void @llvm.lifetime.start.p0(ptr nonnull %3)
  call void @nrq_gc_mutator_enter()
  %8 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %3, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %3, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %9 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %3, i64 1, i64 8, ptr null, i64 0)
  store i64 %.0610.i.i, ptr %9, align 8
  %10 = call ptr @nrq_gc_pin_transfer(ptr nonnull %9)
  call void @nrq_gc_root_frame_end(i64 %8)
  call void @nrq_gc_mutator_leave()
  call void @llvm.lifetime.end.p0(ptr nonnull %3)
  call void @nrq_gc_unpin(ptr nonnull %9)
  %.unpack.i.i = load i64, ptr %9, align 8
  %11 = add i64 %.unpack.i.i, %.011.i.i
  %12 = add nuw nsw i64 %.0610.i.i, 1
  %13 = add i64 %.079.i.i, -1
  %14 = icmp eq i64 %13, 0
  br i1 %14, label %15, label %.backedge.i.i

.backedge.i.i:                                    ; preds = %15, %.lr.ph.i.i
  %.07.be.i.i = phi i64 [ 64, %15 ], [ %13, %.lr.ph.i.i ]
  %exitcond.not.i.i = icmp eq i64 %12, %6
  br i1 %exitcond.not.i.i, label %nrq_entry_args.exit, label %.lr.ph.i.i

15:                                               ; preds = %.lr.ph.i.i
  call void @nrq_gc_safepoint()
  br label %.backedge.i.i

nrq_entry_args.exit:                              ; preds = %.backedge.i.i, %2
  %.0.lcssa.i.i = phi i64 [ 0, %2 ], [ %11, %.backedge.i.i ]
  call void @nrq_gc_mutator_leave()
  %16 = call i32 @nrq_print_int(i64 %.0.lcssa.i.i)
  ret i32 0
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(ptr captures(none)) #3

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(ptr captures(none)) #3

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }
attributes #2 = { mustprogress nounwind willreturn }
attributes #3 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
