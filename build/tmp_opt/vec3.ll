; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare ptr @nrq_args_build(i32, ptr) local_unnamed_addr

declare i64 @nrq_args_length(ptr) local_unnamed_addr

declare void @nrq_memory_deallocate_checked(ptr) local_unnamed_addr

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_root_unregister(ptr captures(none)) local_unnamed_addr #1

; Function Attrs: cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_memory_array_bounds_fail() local_unnamed_addr #2

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate_array(i64, i64, i64) local_unnamed_addr #3

define noundef i32 @main(i32 %0, ptr %1) local_unnamed_addr {
  %3 = tail call ptr @nrq_args_build(i32 %0, ptr %1)
  %4 = tail call i64 @nrq_args_length(ptr %3)
  %.fr.i = freeze i64 %4
  %5 = add i64 %.fr.i, 1000
  %6 = tail call ptr @nrq_memory_allocate_array(i64 %5, i64 8, i64 8)
  %.not.i.i = icmp eq ptr %6, null
  %7 = select i1 %.not.i.i, i64 0, i64 %5
  %8 = icmp sgt i64 %5, 0
  br i1 %8, label %.lr.ph.i.i.preheader, label %nrq_entry_args.exit

.lr.ph.i.i.preheader:                             ; preds = %2
  %9 = add i64 %.fr.i, 999
  %10 = tail call i64 @llvm.umin.i64(i64 %7, i64 %9)
  %min.iters.check = icmp ult i64 %10, 16
  br i1 %min.iters.check, label %.lr.ph.i.i.preheader34, label %vector.ph

vector.ph:                                        ; preds = %.lr.ph.i.i.preheader
  %11 = add nuw i64 %10, 1
  %n.mod.vf = and i64 %11, 15
  %12 = icmp eq i64 %n.mod.vf, 0
  %13 = select i1 %12, i64 16, i64 %n.mod.vf
  %n.vec = sub i64 %11, %13
  br label %vector.body

vector.body:                                      ; preds = %vector.body, %vector.ph
  %index = phi i64 [ 0, %vector.ph ], [ %index.next, %vector.body ]
  %vec.ind = phi <4 x i64> [ <i64 0, i64 1, i64 2, i64 3>, %vector.ph ], [ %vec.ind.next, %vector.body ]
  %step.add = add nuw <4 x i64> %vec.ind, splat (i64 4)
  %step.add.2 = add nuw <4 x i64> %vec.ind, splat (i64 8)
  %step.add.3 = add nuw <4 x i64> %vec.ind, splat (i64 12)
  %14 = getelementptr [8 x i8], ptr %6, i64 %index
  %15 = getelementptr i8, ptr %14, i64 32
  %16 = getelementptr i8, ptr %14, i64 64
  %17 = getelementptr i8, ptr %14, i64 96
  store <4 x i64> %vec.ind, ptr %14, align 8
  store <4 x i64> %step.add, ptr %15, align 8
  store <4 x i64> %step.add.2, ptr %16, align 8
  store <4 x i64> %step.add.3, ptr %17, align 8
  %index.next = add nuw i64 %index, 16
  %vec.ind.next = add nuw <4 x i64> %vec.ind, splat (i64 16)
  %18 = icmp eq i64 %index.next, %n.vec
  br i1 %18, label %.lr.ph.i.i.preheader34, label %vector.body, !llvm.loop !7

.lr.ph.i.i.preheader34:                           ; preds = %vector.body, %.lr.ph.i.i.preheader
  %.030.i.i.ph = phi i64 [ 0, %.lr.ph.i.i.preheader ], [ %n.vec, %vector.body ]
  br label %.lr.ph.i.i

.lr.ph.i.i:                                       ; preds = %.lr.ph.i.i.preheader34, %19
  %.030.i.i = phi i64 [ %21, %19 ], [ %.030.i.i.ph, %.lr.ph.i.i.preheader34 ]
  %exitcond.not.i.i = icmp eq i64 %.030.i.i, %7
  br i1 %exitcond.not.i.i, label %.loopexit.i.i, label %19

19:                                               ; preds = %.lr.ph.i.i
  %20 = getelementptr [8 x i8], ptr %6, i64 %.030.i.i
  store i64 %.030.i.i, ptr %20, align 8
  %21 = add nuw nsw i64 %.030.i.i, 1
  %exitcond35.not.i.i = icmp eq i64 %21, %5
  br i1 %exitcond35.not.i.i, label %iter.check, label %.lr.ph.i.i, !llvm.loop !10

iter.check:                                       ; preds = %19
  %min.iters.check3 = icmp ult i64 %5, 4
  br i1 %min.iters.check3, label %.lr.ph33.i.i.preheader, label %vector.main.loop.iter.check

vector.main.loop.iter.check:                      ; preds = %iter.check
  %min.iters.check4 = icmp ult i64 %5, 16
  br i1 %min.iters.check4, label %vec.epilog.ph, label %vector.ph5

vector.ph5:                                       ; preds = %vector.main.loop.iter.check
  %n.mod.vf6 = and i64 %5, 12
  %n.vec7 = and i64 %5, 9223372036854775792
  br label %vector.body8

vector.body8:                                     ; preds = %vector.body8, %vector.ph5
  %index9 = phi i64 [ 0, %vector.ph5 ], [ %index.next16, %vector.body8 ]
  %vec.phi = phi <4 x i64> [ zeroinitializer, %vector.ph5 ], [ %26, %vector.body8 ]
  %vec.phi10 = phi <4 x i64> [ zeroinitializer, %vector.ph5 ], [ %27, %vector.body8 ]
  %vec.phi11 = phi <4 x i64> [ zeroinitializer, %vector.ph5 ], [ %28, %vector.body8 ]
  %vec.phi12 = phi <4 x i64> [ zeroinitializer, %vector.ph5 ], [ %29, %vector.body8 ]
  %22 = getelementptr [8 x i8], ptr %6, i64 %index9
  %23 = getelementptr i8, ptr %22, i64 32
  %24 = getelementptr i8, ptr %22, i64 64
  %25 = getelementptr i8, ptr %22, i64 96
  %wide.load = load <4 x i64>, ptr %22, align 8
  %wide.load13 = load <4 x i64>, ptr %23, align 8
  %wide.load14 = load <4 x i64>, ptr %24, align 8
  %wide.load15 = load <4 x i64>, ptr %25, align 8
  %26 = add <4 x i64> %wide.load, %vec.phi
  %27 = add <4 x i64> %wide.load13, %vec.phi10
  %28 = add <4 x i64> %wide.load14, %vec.phi11
  %29 = add <4 x i64> %wide.load15, %vec.phi12
  %index.next16 = add nuw i64 %index9, 16
  %30 = icmp eq i64 %index.next16, %n.vec7
  br i1 %30, label %middle.block17, label %vector.body8, !llvm.loop !11

middle.block17:                                   ; preds = %vector.body8
  %bin.rdx = add <4 x i64> %27, %26
  %bin.rdx18 = add <4 x i64> %28, %bin.rdx
  %bin.rdx19 = add <4 x i64> %29, %bin.rdx18
  %31 = tail call i64 @llvm.vector.reduce.add.v4i64(<4 x i64> %bin.rdx19)
  %cmp.n = icmp eq i64 %5, %n.vec7
  br i1 %cmp.n, label %nrq_entry_args.exit, label %vec.epilog.iter.check

vec.epilog.iter.check:                            ; preds = %middle.block17
  %min.epilog.iters.check = icmp eq i64 %n.mod.vf6, 0
  br i1 %min.epilog.iters.check, label %.lr.ph33.i.i.preheader, label %vec.epilog.ph, !prof !12

vec.epilog.ph:                                    ; preds = %vector.main.loop.iter.check, %vec.epilog.iter.check
  %vec.epilog.resume.val = phi i64 [ %n.vec7, %vec.epilog.iter.check ], [ 0, %vector.main.loop.iter.check ]
  %bc.merge.rdx = phi i64 [ %31, %vec.epilog.iter.check ], [ 0, %vector.main.loop.iter.check ]
  %n.vec21 = and i64 %5, 9223372036854775804
  %32 = insertelement <4 x i64> <i64 poison, i64 0, i64 0, i64 0>, i64 %bc.merge.rdx, i64 0
  br label %vec.epilog.vector.body

vec.epilog.vector.body:                           ; preds = %vec.epilog.vector.body, %vec.epilog.ph
  %index22 = phi i64 [ %vec.epilog.resume.val, %vec.epilog.ph ], [ %index.next25, %vec.epilog.vector.body ]
  %vec.phi23 = phi <4 x i64> [ %32, %vec.epilog.ph ], [ %34, %vec.epilog.vector.body ]
  %33 = getelementptr [8 x i8], ptr %6, i64 %index22
  %wide.load24 = load <4 x i64>, ptr %33, align 8
  %34 = add <4 x i64> %wide.load24, %vec.phi23
  %index.next25 = add nuw i64 %index22, 4
  %35 = icmp eq i64 %index.next25, %n.vec21
  br i1 %35, label %vec.epilog.middle.block, label %vec.epilog.vector.body, !llvm.loop !13

vec.epilog.middle.block:                          ; preds = %vec.epilog.vector.body
  %36 = tail call i64 @llvm.vector.reduce.add.v4i64(<4 x i64> %34)
  %cmp.n26 = icmp eq i64 %5, %n.vec21
  br i1 %cmp.n26, label %nrq_entry_args.exit, label %.lr.ph33.i.i.preheader

.lr.ph33.i.i.preheader:                           ; preds = %iter.check, %vec.epilog.iter.check, %vec.epilog.middle.block
  %.132.i.i.ph = phi i64 [ 0, %iter.check ], [ %n.vec7, %vec.epilog.iter.check ], [ %n.vec21, %vec.epilog.middle.block ]
  %.02631.i.i.ph = phi i64 [ 0, %iter.check ], [ %31, %vec.epilog.iter.check ], [ %36, %vec.epilog.middle.block ]
  br label %.lr.ph33.i.i

.lr.ph33.i.i:                                     ; preds = %.lr.ph33.i.i.preheader, %.lr.ph33.i.i
  %.132.i.i = phi i64 [ %40, %.lr.ph33.i.i ], [ %.132.i.i.ph, %.lr.ph33.i.i.preheader ]
  %.02631.i.i = phi i64 [ %39, %.lr.ph33.i.i ], [ %.02631.i.i.ph, %.lr.ph33.i.i.preheader ]
  %37 = getelementptr [8 x i8], ptr %6, i64 %.132.i.i
  %38 = load i64, ptr %37, align 8
  %39 = add i64 %38, %.02631.i.i
  %40 = add nuw nsw i64 %.132.i.i, 1
  %exitcond36.not.i.i = icmp eq i64 %40, %5
  br i1 %exitcond36.not.i.i, label %nrq_entry_args.exit, label %.lr.ph33.i.i, !llvm.loop !14

.loopexit.i.i:                                    ; preds = %.lr.ph.i.i
  tail call void @nrq_memory_array_bounds_fail()
  unreachable

nrq_entry_args.exit:                              ; preds = %.lr.ph33.i.i, %middle.block17, %vec.epilog.middle.block, %2
  %.026.lcssa.i.i = phi i64 [ 0, %2 ], [ %36, %vec.epilog.middle.block ], [ %31, %middle.block17 ], [ %39, %.lr.ph33.i.i ]
  tail call void @nrq_gc_root_unregister(ptr %6)
  tail call void @nrq_memory_deallocate_checked(ptr %6)
  %41 = tail call i32 @nrq_print_int(i64 %.026.lcssa.i.i)
  ret i32 0
}

; Function Attrs: nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none)
declare i64 @llvm.umin.i64(i64, i64) #4

; Function Attrs: nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none)
declare i64 @llvm.vector.reduce.add.v4i64(<4 x i64>) #4

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn }
attributes #2 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind }
attributes #4 = { nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"native"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"alderlake"}
!4 = !{i32 1, !"nrqoba.target.features", !"+64bit,+adx,+aes,-amx-avx512,-amx-bf16,-amx-complex,-amx-fp16,-amx-fp8,-amx-int8,-amx-movrs,-amx-tile,+avx,-avx10.1,-avx10.2,+avx2,-avx512bf16,-avx512bitalg,-avx512bmm,-avx512bw,-avx512cd,-avx512dq,-avx512f,-avx512fp16,-avx512ifma,-avx512vbmi,-avx512vbmi2,-avx512vl,-avx512vnni,-avx512vp2intersect,-avx512vpopcntdq,-avxifma,-avxneconvert,+avxvnni,-avxvnniint16,-avxvnniint8,+bmi,+bmi2,-ccmp,-cf,-cldemote,+clflushopt,+clwb,-clzero,+cmov,-cmpccxadd,+crc32,+cx16,+cx8,-egpr,-enqcmd,+f16c,+fma,-fma4,+fsgsbase,+fxsr,+gfni,+hreset,+invpcid,-jmpabs,-kl,-lwp,+lzcnt,+mmx,+movbe,+movdir64b,+movdiri,-movrs,-mwaitx,-ndd,-nf,+pclmul,-pconfig,-pku,+popcnt,-ppx,-prefetchi,+prfchw,+ptwrite,-push2pop2,-raoint,+rdpid,-rdpru,+rdrnd,+rdseed,-rtm,+sahf,+serialize,-sgx,+sha,-sha512,+shstk,-sm3,-sm4,+sse,+sse2,+sse3,+sse4.1,+sse4.2,-sse4a,+ssse3,-tbm,-tsxldtrk,-uintr,-usermsr,+vaes,+vpclmulqdq,+waitpkg,-wbnoinvd,-widekl,-xop,+xsave,+xsavec,+xsaveopt,+xsaves,-zu"}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
!7 = distinct !{!7, !8, !9}
!8 = !{!"llvm.loop.isvectorized", i32 1}
!9 = !{!"llvm.loop.unroll.runtime.disable"}
!10 = distinct !{!10, !9, !8}
!11 = distinct !{!11, !8, !9}
!12 = !{!"branch_weights", i32 4, i32 12}
!13 = distinct !{!13, !8, !9}
!14 = distinct !{!14, !9, !8}
