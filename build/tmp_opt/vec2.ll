; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@nrq_gc_roots_2_8_1_0_8_1_0 = private constant [7 x i64] [i64 2, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0], align 8

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare ptr @nrq_args_build(i32, ptr) local_unnamed_addr

declare i64 @nrq_args_length(ptr) local_unnamed_addr

declare void @nrq_gc_root_register_frame(ptr, i64, ptr) local_unnamed_addr

; Function Attrs: nounwind
declare void @nrq_gc_mutator_leave() local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #2

; Function Attrs: nounwind
declare void @nrq_gc_safepoint() local_unnamed_addr #1

; Function Attrs: nounwind
declare void @nrq_gc_root_store(ptr, ptr) local_unnamed_addr #1

; Function Attrs: nounwind
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
declare i64 @nrq_gc_root_frame_begin() local_unnamed_addr #2

; Function Attrs: nounwind
declare void @nrq_gc_mutator_enter() local_unnamed_addr #1

define noundef i32 @main(i32 %0, ptr %1) local_unnamed_addr {
  %3 = alloca [2 x ptr], align 8
  %4 = alloca ptr, align 8
  %5 = alloca ptr, align 8
  %6 = tail call ptr @nrq_args_build(i32 %0, ptr %1)
  %7 = tail call i64 @nrq_args_length(ptr %6)
  %8 = add i64 %7, 1000
  call void @llvm.lifetime.start.p0(ptr nonnull %3)
  call void @llvm.lifetime.start.p0(ptr nonnull %4)
  call void @llvm.lifetime.start.p0(ptr nonnull %5)
  tail call void @nrq_gc_mutator_enter()
  %9 = tail call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %5, align 8
  store ptr null, ptr %4, align 8
  store ptr %5, ptr %3, align 8
  %10 = getelementptr inbounds nuw i8, ptr %3, i64 8
  store ptr %4, ptr %10, align 8
  call void @nrq_gc_root_register_frame(ptr nonnull %3, i64 2, ptr nonnull @nrq_gc_roots_2_8_1_0_8_1_0)
  %11 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %5, i64 %8, i64 8, ptr null, i64 0)
  store ptr null, ptr %4, align 8
  call void @nrq_gc_root_store(ptr nonnull %4, ptr %11)
  %12 = icmp sgt i64 %8, 0
  br i1 %12, label %.lr.ph.i.i, label %nrq_entry_args.exit

.preheader.i.i:                                   ; preds = %.backedge16.i.i
  %.pre25.i.i = load ptr, ptr %4, align 8
  br label %.lr.ph22.i.i

.lr.ph.i.i:                                       ; preds = %2, %.backedge16.i.i
  %.018.i.i = phi i64 [ %15, %.backedge16.i.i ], [ 0, %2 ]
  %.01017.i.i = phi i64 [ %.010.be.i.i, %.backedge16.i.i ], [ 64, %2 ]
  %13 = load ptr, ptr %4, align 8
  %14 = getelementptr [8 x i8], ptr %13, i64 %.018.i.i
  store i64 %.018.i.i, ptr %14, align 8
  %15 = add nuw nsw i64 %.018.i.i, 1
  %16 = add i64 %.01017.i.i, -1
  %17 = icmp eq i64 %16, 0
  br i1 %17, label %18, label %.backedge16.i.i

.backedge16.i.i:                                  ; preds = %18, %.lr.ph.i.i
  %.010.be.i.i = phi i64 [ 64, %18 ], [ %16, %.lr.ph.i.i ]
  %exitcond.not.i.i = icmp eq i64 %15, %8
  br i1 %exitcond.not.i.i, label %.preheader.i.i, label %.lr.ph.i.i

18:                                               ; preds = %.lr.ph.i.i
  call void @nrq_gc_safepoint()
  br label %.backedge16.i.i

.lr.ph22.i.i:                                     ; preds = %.backedge.i.i, %.preheader.i.i
  %19 = phi ptr [ %26, %.backedge.i.i ], [ %.pre25.i.i, %.preheader.i.i ]
  %.121.i.i = phi i64 [ %23, %.backedge.i.i ], [ 0, %.preheader.i.i ]
  %.11120.i.i = phi i64 [ %.111.be.i.i, %.backedge.i.i ], [ %.010.be.i.i, %.preheader.i.i ]
  %.01219.i.i = phi i64 [ %22, %.backedge.i.i ], [ 0, %.preheader.i.i ]
  %20 = getelementptr [8 x i8], ptr %19, i64 %.121.i.i
  %21 = load i64, ptr %20, align 8
  %22 = add i64 %21, %.01219.i.i
  %23 = add nuw nsw i64 %.121.i.i, 1
  %24 = add i64 %.11120.i.i, -1
  %25 = icmp eq i64 %24, 0
  br i1 %25, label %27, label %.backedge.i.i

.backedge.i.i:                                    ; preds = %27, %.lr.ph22.i.i
  %26 = phi ptr [ %19, %.lr.ph22.i.i ], [ %.pre.i.i, %27 ]
  %.111.be.i.i = phi i64 [ %24, %.lr.ph22.i.i ], [ 64, %27 ]
  %exitcond24.not.i.i = icmp eq i64 %23, %8
  br i1 %exitcond24.not.i.i, label %nrq_entry_args.exit, label %.lr.ph22.i.i

27:                                               ; preds = %.lr.ph22.i.i
  call void @nrq_gc_safepoint()
  %.pre.i.i = load ptr, ptr %4, align 8
  br label %.backedge.i.i

nrq_entry_args.exit:                              ; preds = %.backedge.i.i, %2
  %.012.lcssa.i.i = phi i64 [ 0, %2 ], [ %22, %.backedge.i.i ]
  call void @nrq_gc_root_frame_end(i64 %9)
  call void @nrq_gc_mutator_leave()
  call void @llvm.lifetime.end.p0(ptr nonnull %3)
  call void @llvm.lifetime.end.p0(ptr nonnull %4)
  call void @llvm.lifetime.end.p0(ptr nonnull %5)
  %28 = call i32 @nrq_print_int(i64 %.012.lcssa.i.i)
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
!1 = !{i32 1, !"nrqoba.target.profile", !"native"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"alderlake"}
!4 = !{i32 1, !"nrqoba.target.features", !"+64bit,+adx,+aes,-amx-avx512,-amx-bf16,-amx-complex,-amx-fp16,-amx-fp8,-amx-int8,-amx-movrs,-amx-tile,+avx,-avx10.1,-avx10.2,+avx2,-avx512bf16,-avx512bitalg,-avx512bmm,-avx512bw,-avx512cd,-avx512dq,-avx512f,-avx512fp16,-avx512ifma,-avx512vbmi,-avx512vbmi2,-avx512vl,-avx512vnni,-avx512vp2intersect,-avx512vpopcntdq,-avxifma,-avxneconvert,+avxvnni,-avxvnniint16,-avxvnniint8,+bmi,+bmi2,-ccmp,-cf,-cldemote,+clflushopt,+clwb,-clzero,+cmov,-cmpccxadd,+crc32,+cx16,+cx8,-egpr,-enqcmd,+f16c,+fma,-fma4,+fsgsbase,+fxsr,+gfni,+hreset,+invpcid,-jmpabs,-kl,-lwp,+lzcnt,+mmx,+movbe,+movdir64b,+movdiri,-movrs,-mwaitx,-ndd,-nf,+pclmul,-pconfig,-pku,+popcnt,-ppx,-prefetchi,+prfchw,+ptwrite,-push2pop2,-raoint,+rdpid,-rdpru,+rdrnd,+rdseed,-rtm,+sahf,+serialize,-sgx,+sha,-sha512,+shstk,-sm3,-sm4,+sse,+sse2,+sse3,+sse4.1,+sse4.2,-sse4a,+ssse3,-tbm,-tsxldtrk,-uintr,-usermsr,+vaes,+vpclmulqdq,+waitpkg,-wbnoinvd,-widekl,-xop,+xsave,+xsavec,+xsaveopt,+xsaves,-zu"}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
