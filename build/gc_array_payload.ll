; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@nrq_gc_roots_3_11_8_1_0_8_1_0_8_1_0 = private constant [11 x i64] [i64 3, i64 11, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0], align 8
@nrq_gc_layout_8 = private constant [1 x i64] [i64 8], align 8

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_open(ptr, i64, ptr) local_unnamed_addr #1

declare void @nrq_runtime_shutdown() local_unnamed_addr

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #3

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() local_unnamed_addr #2

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) local_unnamed_addr #1

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #1

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() local_unnamed_addr #0

define noundef i64 @main() local_unnamed_addr {
  %1 = alloca [3 x ptr], align 8
  %2 = alloca ptr, align 8
  %3 = alloca ptr, align 8
  %4 = alloca ptr, align 8
  tail call void @nrq_runtime_abi_v1_production()
  tail call void @nrq_gc_mutator_enter()
  store ptr null, ptr %4, align 8
  store ptr null, ptr %3, align 8
  store ptr null, ptr %2, align 8
  store ptr %4, ptr %1, align 8
  %5 = getelementptr inbounds nuw i8, ptr %1, i64 8
  store ptr %3, ptr %5, align 8
  %6 = getelementptr inbounds nuw i8, ptr %1, i64 16
  store ptr %2, ptr %6, align 8
  %7 = call i64 @nrq_gc_root_frame_open(ptr nonnull %1, i64 3, ptr nonnull @nrq_gc_roots_3_11_8_1_0_8_1_0_8_1_0)
  %8 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %4, i64 2, i64 16, ptr nonnull @nrq_gc_layout_8, i64 1)
  call void @nrq_gc_root_store(ptr nonnull %3, ptr %8)
  store i64 1, ptr %8, align 8
  %9 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %2, i64 1, i64 8, ptr null, i64 0)
  %10 = load ptr, ptr %3, align 8
  %11 = getelementptr i8, ptr %10, i64 8
  call void @nrq_gc_root_store(ptr %11, ptr %9)
  %12 = load ptr, ptr %3, align 8
  %.elt1 = getelementptr inbounds nuw i8, ptr %12, i64 8
  %.unpack2 = load ptr, ptr %.elt1, align 8
  store i64 42, ptr %.unpack2, align 8
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  %13 = load ptr, ptr %3, align 8
  %.unpack = load i64, ptr %13, align 8
  %14 = call i32 @nrq_print_int(i64 %.unpack)
  %15 = load ptr, ptr %3, align 8
  %.elt6 = getelementptr inbounds nuw i8, ptr %15, i64 8
  %.unpack7 = load ptr, ptr %.elt6, align 8
  %.unpack8 = load i64, ptr %.unpack7, align 8
  %16 = call i32 @nrq_print_int(i64 %.unpack8)
  call void @nrq_gc_root_frame_end(i64 %7)
  call void @nrq_gc_mutator_leave()
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }
attributes #2 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #3 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
