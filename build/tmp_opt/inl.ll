; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@nrq_gc_layout_0 = private constant [1 x i64] zeroinitializer, align 8

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_unpin(ptr captures(none)) local_unnamed_addr #1

; Function Attrs: nounwind
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) local_unnamed_addr #2

; Function Attrs: nounwind
declare void @nrq_gc_mutator_leave() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #1

; Function Attrs: nounwind
declare ptr @nrq_gc_pin_transfer(ptr) local_unnamed_addr #2

; Function Attrs: nounwind
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn
declare i64 @nrq_gc_root_frame_begin() local_unnamed_addr #1

; Function Attrs: nounwind
declare void @nrq_gc_mutator_enter() local_unnamed_addr #2

; Function Attrs: nounwind
define noundef i64 @main() local_unnamed_addr #2 {
  %1 = alloca ptr, align 8
  tail call void @nrq_gc_mutator_enter()
  call void @llvm.lifetime.start.p0(ptr nonnull %1)
  tail call void @nrq_gc_mutator_enter()
  %2 = tail call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %1, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %1, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %3 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %1, i64 1, i64 8, ptr null, i64 0)
  store i64 0, ptr %3, align 8
  %4 = call ptr @nrq_gc_pin_transfer(ptr nonnull %3)
  call void @nrq_gc_root_frame_end(i64 %2)
  call void @nrq_gc_mutator_leave()
  call void @llvm.lifetime.end.p0(ptr nonnull %1)
  call void @nrq_gc_unpin(ptr nonnull %3)
  %.unpack.i = load i64, ptr %3, align 8
  call void @llvm.lifetime.start.p0(ptr nonnull %1)
  call void @nrq_gc_mutator_enter()
  %5 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %1, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %1, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %6 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %1, i64 1, i64 8, ptr null, i64 0)
  store i64 1, ptr %6, align 8
  %7 = call ptr @nrq_gc_pin_transfer(ptr nonnull %6)
  call void @nrq_gc_root_frame_end(i64 %5)
  call void @nrq_gc_mutator_leave()
  call void @llvm.lifetime.end.p0(ptr nonnull %1)
  call void @nrq_gc_unpin(ptr nonnull %6)
  %.unpack.1.i = load i64, ptr %6, align 8
  call void @llvm.lifetime.start.p0(ptr nonnull %1)
  call void @nrq_gc_mutator_enter()
  %8 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %1, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %1, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %9 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %1, i64 1, i64 8, ptr null, i64 0)
  store i64 2, ptr %9, align 8
  %10 = call ptr @nrq_gc_pin_transfer(ptr nonnull %9)
  call void @nrq_gc_root_frame_end(i64 %8)
  call void @nrq_gc_mutator_leave()
  call void @llvm.lifetime.end.p0(ptr nonnull %1)
  call void @nrq_gc_unpin(ptr nonnull %9)
  %.unpack.2.i = load i64, ptr %9, align 8
  call void @llvm.lifetime.start.p0(ptr nonnull %1)
  call void @nrq_gc_mutator_enter()
  %11 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %1, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %1, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %12 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %1, i64 1, i64 8, ptr null, i64 0)
  store i64 3, ptr %12, align 8
  %13 = call ptr @nrq_gc_pin_transfer(ptr nonnull %12)
  call void @nrq_gc_root_frame_end(i64 %11)
  call void @nrq_gc_mutator_leave()
  call void @llvm.lifetime.end.p0(ptr nonnull %1)
  call void @nrq_gc_unpin(ptr nonnull %12)
  %.unpack.3.i = load i64, ptr %12, align 8
  %14 = add i64 %.unpack.1.i, %.unpack.i
  %15 = add i64 %14, %.unpack.2.i
  %16 = add i64 %15, %.unpack.3.i
  call void @nrq_gc_mutator_leave()
  %17 = call i32 @nrq_print_int(i64 %16)
  ret i64 0
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(ptr captures(none)) #3

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(ptr captures(none)) #3

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn }
attributes #2 = { nounwind }
attributes #3 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
