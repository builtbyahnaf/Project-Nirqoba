; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@nrq_gc_layout_0 = private constant [1 x i64] zeroinitializer, align 8

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

; Function Attrs: nounwind
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) local_unnamed_addr #1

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

; Function Attrs: nounwind
define noundef i64 @main() local_unnamed_addr #1 {
  %1 = alloca ptr, align 8
  %2 = alloca ptr, align 8
  call void @llvm.lifetime.start.p0(ptr nonnull %1)
  call void @llvm.lifetime.start.p0(ptr nonnull %2)
  tail call void @nrq_gc_mutator_enter()
  %3 = tail call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %2, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %2, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  store ptr null, ptr %1, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %1, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %4 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %2, i64 10, i64 8, ptr null, i64 0)
  store ptr null, ptr %1, align 8
  call void @nrq_gc_root_store(ptr nonnull %1, ptr %4)
  %5 = load ptr, ptr %1, align 8
  store i64 0, ptr %5, align 8
  %.pre.i = load ptr, ptr %1, align 8
  %6 = getelementptr i8, ptr %.pre.i, i64 8
  store i64 3, ptr %6, align 8
  %.pre22.i = load ptr, ptr %1, align 8
  %7 = getelementptr i8, ptr %.pre22.i, i64 16
  store i64 6, ptr %7, align 8
  %.pre23.i = load ptr, ptr %1, align 8
  %8 = getelementptr i8, ptr %.pre23.i, i64 24
  store i64 9, ptr %8, align 8
  %.pre24.i = load ptr, ptr %1, align 8
  %9 = getelementptr i8, ptr %.pre24.i, i64 32
  store i64 12, ptr %9, align 8
  %.pre25.i = load ptr, ptr %1, align 8
  %10 = getelementptr i8, ptr %.pre25.i, i64 40
  store i64 15, ptr %10, align 8
  %.pre26.i = load ptr, ptr %1, align 8
  %11 = getelementptr i8, ptr %.pre26.i, i64 48
  store i64 18, ptr %11, align 8
  %.pre27.i = load ptr, ptr %1, align 8
  %12 = getelementptr i8, ptr %.pre27.i, i64 56
  store i64 21, ptr %12, align 8
  %.pre28.i = load ptr, ptr %1, align 8
  %13 = getelementptr i8, ptr %.pre28.i, i64 64
  store i64 24, ptr %13, align 8
  %.pre29.i = load ptr, ptr %1, align 8
  %14 = getelementptr i8, ptr %.pre29.i, i64 72
  store i64 27, ptr %14, align 8
  %.pre30.i = load ptr, ptr %1, align 8
  %.unpack.pre.i = load i64, ptr %.pre30.i, align 8
  %.phi.trans.insert.i = getelementptr i8, ptr %.pre30.i, i64 8
  %.unpack.1.pre.i = load i64, ptr %.phi.trans.insert.i, align 8
  %.phi.trans.insert33.i = getelementptr i8, ptr %.pre30.i, i64 16
  %.unpack.2.pre.i = load i64, ptr %.phi.trans.insert33.i, align 8
  %.phi.trans.insert35.i = getelementptr i8, ptr %.pre30.i, i64 24
  %.unpack.3.pre.i = load i64, ptr %.phi.trans.insert35.i, align 8
  %.phi.trans.insert37.i = getelementptr i8, ptr %.pre30.i, i64 32
  %.unpack.4.pre.i = load i64, ptr %.phi.trans.insert37.i, align 8
  %.phi.trans.insert39.i = getelementptr i8, ptr %.pre30.i, i64 40
  %.unpack.5.pre.i = load i64, ptr %.phi.trans.insert39.i, align 8
  %.phi.trans.insert41.i = getelementptr i8, ptr %.pre30.i, i64 48
  %.unpack.6.pre.i = load i64, ptr %.phi.trans.insert41.i, align 8
  %.phi.trans.insert43.i = getelementptr i8, ptr %.pre30.i, i64 56
  %.unpack.7.pre.i = load i64, ptr %.phi.trans.insert43.i, align 8
  %.phi.trans.insert45.i = getelementptr i8, ptr %.pre30.i, i64 64
  %.unpack.8.pre.i = load i64, ptr %.phi.trans.insert45.i, align 8
  %.phi.trans.insert47.i = getelementptr i8, ptr %.pre30.i, i64 72
  %.unpack.9.pre.i = load i64, ptr %.phi.trans.insert47.i, align 8
  %15 = add i64 %.unpack.pre.i, 210
  %16 = add i64 %15, %.unpack.1.pre.i
  %17 = add i64 %16, %.unpack.2.pre.i
  %18 = add i64 %17, %.unpack.3.pre.i
  %19 = add i64 %18, %.unpack.4.pre.i
  %20 = add i64 %19, %.unpack.5.pre.i
  %21 = add i64 %20, %.unpack.6.pre.i
  %22 = add i64 %21, %.unpack.7.pre.i
  %23 = add i64 %22, %.unpack.8.pre.i
  %24 = add i64 %23, %.unpack.9.pre.i
  call void @nrq_gc_root_frame_end(i64 %3)
  call void @nrq_gc_mutator_leave()
  call void @llvm.lifetime.end.p0(ptr nonnull %1)
  call void @llvm.lifetime.end.p0(ptr nonnull %2)
  %25 = call i32 @nrq_print_int(i64 %24)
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
