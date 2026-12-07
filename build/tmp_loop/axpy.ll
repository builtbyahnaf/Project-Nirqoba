; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_root_unregister(ptr captures(none)) local_unnamed_addr #1

; Function Attrs: nounwind
define noundef i64 @main() local_unnamed_addr #2 {
vector.ph:
  %0 = alloca [64 x i64], align 8
  %1 = alloca [64 x i64], align 8
  br label %vector.body

vector.body:                                      ; preds = %vector.body, %vector.ph
  %index = phi i64 [ 0, %vector.ph ], [ %index.next, %vector.body ]
  %vec.ind = phi <2 x i64> [ <i64 0, i64 1>, %vector.ph ], [ %vec.ind.next, %vector.body ]
  %2 = mul nuw nsw <2 x i64> %vec.ind, splat (i64 3)
  %3 = mul nuw <2 x i64> %vec.ind, splat (i64 3)
  %4 = add nuw <2 x i64> %3, splat (i64 6)
  %5 = getelementptr [8 x i8], ptr %1, i64 %index
  %6 = getelementptr i8, ptr %5, i64 16
  store <2 x i64> %2, ptr %5, align 8
  store <2 x i64> %4, ptr %6, align 8
  %7 = add nuw nsw <2 x i64> %vec.ind, splat (i64 1)
  %8 = add nuw <2 x i64> %vec.ind, splat (i64 3)
  %9 = getelementptr [8 x i8], ptr %0, i64 %index
  %10 = getelementptr i8, ptr %9, i64 16
  store <2 x i64> %7, ptr %9, align 8
  store <2 x i64> %8, ptr %10, align 8
  %index.next = add nuw i64 %index, 4
  %vec.ind.next = add nuw <2 x i64> %vec.ind, splat (i64 4)
  %11 = icmp eq i64 %index.next, 64
  br i1 %11, label %vector.body59, label %vector.body, !llvm.loop !1

vector.body59:                                    ; preds = %vector.body, %vector.body59
  %index60 = phi i64 [ %index.next65, %vector.body59 ], [ 0, %vector.body ]
  %vec.phi = phi <2 x i64> [ %18, %vector.body59 ], [ zeroinitializer, %vector.body ]
  %vec.phi61 = phi <2 x i64> [ %19, %vector.body59 ], [ zeroinitializer, %vector.body ]
  %12 = getelementptr [8 x i8], ptr %1, i64 %index60
  %13 = getelementptr i8, ptr %12, i64 16
  %wide.load = load <2 x i64>, ptr %12, align 8
  %wide.load62 = load <2 x i64>, ptr %13, align 8
  %14 = getelementptr [8 x i8], ptr %0, i64 %index60
  %15 = getelementptr i8, ptr %14, i64 16
  %wide.load63 = load <2 x i64>, ptr %14, align 8
  %wide.load64 = load <2 x i64>, ptr %15, align 8
  %16 = mul <2 x i64> %wide.load63, %wide.load
  %17 = mul <2 x i64> %wide.load64, %wide.load62
  %18 = add <2 x i64> %16, %vec.phi
  %19 = add <2 x i64> %17, %vec.phi61
  %index.next65 = add nuw i64 %index60, 4
  %20 = icmp eq i64 %index.next65, 64
  br i1 %20, label %middle.block66, label %vector.body59, !llvm.loop !4

middle.block66:                                   ; preds = %vector.body59
  %bin.rdx = add <2 x i64> %19, %18
  %21 = tail call i64 @llvm.vector.reduce.add.v2i64(<2 x i64> %bin.rdx)
  %22 = tail call i32 @nrq_print_int(i64 %21)
  call void @nrq_gc_root_unregister(ptr nonnull %0)
  call void @nrq_gc_root_unregister(ptr nonnull %1)
  ret i64 0
}

; Function Attrs: nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none)
declare i64 @llvm.vector.reduce.add.v2i64(<2 x i64>) #3

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn }
attributes #2 = { nounwind }
attributes #3 = { nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = distinct !{!1, !2, !3}
!2 = !{!"llvm.loop.isvectorized", i32 1}
!3 = !{!"llvm.loop.unroll.runtime.disable"}
!4 = distinct !{!4, !2, !3}
