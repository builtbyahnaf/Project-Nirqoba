; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@nrq_gc_layout_0 = private constant [1 x i64] zeroinitializer, align 8

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare void @nrq_runtime_shutdown() local_unnamed_addr

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_unregister(ptr captures(none)) local_unnamed_addr #2

declare void @nrq_memory_deallocate_checked(ptr) local_unnamed_addr

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() local_unnamed_addr #1

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) local_unnamed_addr #3

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #3

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) local_unnamed_addr #3

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate(i64, i64) local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare i32 @nrq_system_cpu_count() local_unnamed_addr #5

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() local_unnamed_addr #2

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() local_unnamed_addr #0

define noundef i64 @main() local_unnamed_addr {
  %1 = alloca ptr, align 8
  tail call void @nrq_runtime_abi_v1_production()
  tail call void @nrq_gc_mutator_enter()
  %2 = tail call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %1, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %1, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %3 = call i32 @nrq_system_cpu_count()
  %4 = shl i32 %3, 6
  %5 = sext i32 %4 to i64
  %6 = call ptr @nrq_memory_allocate(i64 %5, i64 8)
  call void @nrq_gc_root_register_typed(ptr %6, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %7 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %1, i64 1, i64 8, ptr null, i64 0)
  call void @nrq_gc_root_store(ptr %6, ptr %7)
  %.unpack = load ptr, ptr %6, align 8
  store i64 7, ptr %.unpack, align 8
  call void @nrq_gc_collect()
  %.unpack4 = load ptr, ptr %6, align 8
  %.unpack5 = load i64, ptr %.unpack4, align 8
  %8 = call i32 @nrq_print_int(i64 %.unpack5)
  call void @nrq_gc_root_unregister(ptr nonnull %6)
  call void @nrq_memory_deallocate_checked(ptr nonnull %6)
  call void @nrq_gc_root_frame_end(i64 %2)
  call void @nrq_gc_mutator_leave()
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #2 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }
attributes #4 = { nounwind }
attributes #5 = { mustprogress nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
