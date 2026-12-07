; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@nrq_gc_roots_2_8_1_0_8_1_0 = private constant [7 x i64] [i64 2, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0], align 8

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare void @nrq_gc_root_register_frame(ptr, i64, ptr) local_unnamed_addr

; Function Attrs: nounwind
declare void @nrq_gc_mutator_leave() local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #2

; Function Attrs: nounwind
declare void @nrq_gc_root_store(ptr, ptr) local_unnamed_addr #1

; Function Attrs: nounwind
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
declare i64 @nrq_gc_root_frame_begin() local_unnamed_addr #2

; Function Attrs: nounwind
declare void @nrq_gc_mutator_enter() local_unnamed_addr #1

define noundef i64 @main() local_unnamed_addr {
  %1 = alloca [2 x ptr], align 8
  %2 = alloca ptr, align 8
  %3 = alloca ptr, align 8
  call void @llvm.lifetime.start.p0(ptr nonnull %1)
  call void @llvm.lifetime.start.p0(ptr nonnull %2)
  call void @llvm.lifetime.start.p0(ptr nonnull %3)
  tail call void @nrq_gc_mutator_enter()
  %4 = tail call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %3, align 8
  store ptr null, ptr %2, align 8
  store ptr %3, ptr %1, align 8
  %5 = getelementptr inbounds nuw i8, ptr %1, i64 8
  store ptr %2, ptr %5, align 8
  call void @nrq_gc_root_register_frame(ptr nonnull %1, i64 2, ptr nonnull @nrq_gc_roots_2_8_1_0_8_1_0)
  %6 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %3, i64 8, i64 8, ptr null, i64 0)
  store ptr null, ptr %2, align 8
  call void @nrq_gc_root_store(ptr nonnull %2, ptr %6)
  %7 = load ptr, ptr %2, align 8
  store i64 0, ptr %7, align 8
  %.pre.i = load ptr, ptr %2, align 8
  %8 = getelementptr i8, ptr %.pre.i, i64 8
  store i64 1, ptr %8, align 8
  %.pre21.i = load ptr, ptr %2, align 8
  %9 = getelementptr i8, ptr %.pre21.i, i64 16
  store i64 2, ptr %9, align 8
  %.pre22.i = load ptr, ptr %2, align 8
  %10 = getelementptr i8, ptr %.pre22.i, i64 24
  store i64 3, ptr %10, align 8
  %.pre23.i = load ptr, ptr %2, align 8
  %11 = getelementptr i8, ptr %.pre23.i, i64 32
  store i64 4, ptr %11, align 8
  %.pre24.i = load ptr, ptr %2, align 8
  %12 = getelementptr i8, ptr %.pre24.i, i64 40
  store i64 5, ptr %12, align 8
  %.pre25.i = load ptr, ptr %2, align 8
  %13 = getelementptr i8, ptr %.pre25.i, i64 48
  store i64 6, ptr %13, align 8
  %.pre26.i = load ptr, ptr %2, align 8
  %14 = getelementptr i8, ptr %.pre26.i, i64 56
  store i64 7, ptr %14, align 8
  %.pre27.i = load ptr, ptr %2, align 8
  %.pre28.i = load i64, ptr %.pre27.i, align 8
  %.phi.trans.insert.i = getelementptr i8, ptr %.pre27.i, i64 8
  %.pre29.i = load i64, ptr %.phi.trans.insert.i, align 8
  %.phi.trans.insert30.i = getelementptr i8, ptr %.pre27.i, i64 16
  %.pre31.i = load i64, ptr %.phi.trans.insert30.i, align 8
  %.phi.trans.insert32.i = getelementptr i8, ptr %.pre27.i, i64 24
  %.pre33.i = load i64, ptr %.phi.trans.insert32.i, align 8
  %.phi.trans.insert34.i = getelementptr i8, ptr %.pre27.i, i64 32
  %.pre35.i = load i64, ptr %.phi.trans.insert34.i, align 8
  %.phi.trans.insert36.i = getelementptr i8, ptr %.pre27.i, i64 40
  %.pre37.i = load i64, ptr %.phi.trans.insert36.i, align 8
  %.phi.trans.insert38.i = getelementptr i8, ptr %.pre27.i, i64 48
  %.pre39.i = load i64, ptr %.phi.trans.insert38.i, align 8
  %.phi.trans.insert40.i = getelementptr i8, ptr %.pre27.i, i64 56
  %.pre41.i = load i64, ptr %.phi.trans.insert40.i, align 8
  %15 = add i64 %.pre29.i, %.pre28.i
  %16 = add i64 %15, %.pre31.i
  %17 = add i64 %16, %.pre33.i
  %18 = add i64 %17, %.pre35.i
  %19 = add i64 %18, %.pre37.i
  %20 = add i64 %19, %.pre39.i
  %21 = add i64 %20, %.pre41.i
  call void @nrq_gc_root_frame_end(i64 %4)
  call void @nrq_gc_mutator_leave()
  call void @llvm.lifetime.end.p0(ptr nonnull %1)
  call void @llvm.lifetime.end.p0(ptr nonnull %2)
  call void @llvm.lifetime.end.p0(ptr nonnull %3)
  %22 = call i32 @nrq_print_int(i64 %21)
  ret i64 0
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
