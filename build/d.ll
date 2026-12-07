; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@nrq_gc_roots_4_15_8_1_0_8_1_0_8_1_0_16_2_0_8 = private constant [15 x i64] [i64 4, i64 15, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0, i64 16, i64 2, i64 0, i64 8], align 8
@__nrq_strlit_0 = private constant [53 x i8] c"tests/integration/positive/gc_frame_roots/main.nrqba\00"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_development() local_unnamed_addr #0

declare void @nrq_gc_root_register_frame(ptr, i64, ptr) local_unnamed_addr

; Function Attrs: nounwind
declare void @nrq_gc_mutator_leave() local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #2

; Function Attrs: nounwind
declare void @nrq_gc_collect() local_unnamed_addr #1

; Function Attrs: nounwind
declare void @nrq_gc_root_copy(ptr, ptr, i64) local_unnamed_addr #1

; Function Attrs: nounwind
declare void @nrq_gc_root_store(ptr, ptr) local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_debug_tag_allocation(ptr, i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_debug_declare_site(i64, ptr captures(none), i64, i32) local_unnamed_addr #3

; Function Attrs: nounwind
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
declare i64 @nrq_gc_root_frame_begin() local_unnamed_addr #2

; Function Attrs: nounwind
declare void @nrq_gc_mutator_enter() local_unnamed_addr #1

define noundef i64 @main() local_unnamed_addr {
  %1 = alloca [4 x ptr], align 8
  %2 = alloca { ptr, ptr }, align 8
  %3 = alloca { ptr, ptr }, align 8
  %4 = alloca ptr, align 8
  %5 = alloca ptr, align 8
  %6 = alloca ptr, align 8
  tail call void @nrq_runtime_abi_v1_development()
  tail call void @nrq_gc_mutator_enter()
  call void @llvm.lifetime.start.p0(ptr nonnull %1)
  call void @llvm.lifetime.start.p0(ptr nonnull %2)
  call void @llvm.lifetime.start.p0(ptr nonnull %3)
  call void @llvm.lifetime.start.p0(ptr nonnull %4)
  call void @llvm.lifetime.start.p0(ptr nonnull %5)
  call void @llvm.lifetime.start.p0(ptr nonnull %6)
  %7 = tail call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %6, align 8
  store ptr null, ptr %5, align 8
  store ptr null, ptr %4, align 8
  %.fca.1.gep.i = getelementptr inbounds nuw i8, ptr %3, i64 8
  call void @llvm.memset.p0.i64(ptr noundef nonnull align 8 dereferenceable(16) %3, i8 0, i64 16, i1 false)
  store ptr %6, ptr %1, align 8
  %8 = getelementptr inbounds nuw i8, ptr %1, i64 8
  store ptr %5, ptr %8, align 8
  %9 = getelementptr inbounds nuw i8, ptr %1, i64 16
  store ptr %4, ptr %9, align 8
  %10 = getelementptr inbounds nuw i8, ptr %1, i64 24
  store ptr %3, ptr %10, align 8
  call void @nrq_gc_root_register_frame(ptr nonnull %1, i64 4, ptr nonnull @nrq_gc_roots_4_15_8_1_0_8_1_0_8_1_0_16_2_0_8)
  %11 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %6, i64 1, i64 8, ptr null, i64 0)
  call void @nrq_gc_debug_declare_site(i64 3175889819744004125, ptr nonnull @__nrq_strlit_0, i64 52, i32 11)
  call void @nrq_gc_debug_tag_allocation(ptr %11, i64 3175889819744004125)
  store ptr null, ptr %5, align 8
  call void @nrq_gc_root_store(ptr nonnull %5, ptr %11)
  %12 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %4, i64 1, i64 8, ptr null, i64 0)
  call void @nrq_gc_debug_declare_site(i64 3173056378278672053, ptr nonnull @__nrq_strlit_0, i64 52, i32 12)
  call void @nrq_gc_debug_tag_allocation(ptr %12, i64 3173056378278672053)
  %13 = load ptr, ptr %5, align 8
  store i64 7, ptr %13, align 8
  store i64 14, ptr %12, align 8
  %14 = load ptr, ptr %5, align 8
  call void @llvm.memset.p0.i64(ptr noundef nonnull align 8 dereferenceable(16) %3, i8 0, i64 16, i1 false)
  store ptr %14, ptr %2, align 8
  %.fca.1.gep7.i = getelementptr inbounds nuw i8, ptr %2, i64 8
  store ptr %12, ptr %.fca.1.gep7.i, align 8
  call void @nrq_gc_root_copy(ptr nonnull %3, ptr nonnull %2, i64 16)
  call void @nrq_gc_collect()
  %.fca.0.load.i = load ptr, ptr %3, align 8
  %.fca.1.load.i = load ptr, ptr %.fca.1.gep.i, align 8
  %.unpack.i = load i64, ptr %.fca.0.load.i, align 8
  %.unpack8.i = load i64, ptr %.fca.1.load.i, align 8
  %15 = add i64 %.unpack8.i, %.unpack.i
  call void @nrq_gc_root_frame_end(i64 %7)
  call void @llvm.lifetime.end.p0(ptr nonnull %1)
  call void @llvm.lifetime.end.p0(ptr nonnull %2)
  call void @llvm.lifetime.end.p0(ptr nonnull %3)
  call void @llvm.lifetime.end.p0(ptr nonnull %4)
  call void @llvm.lifetime.end.p0(ptr nonnull %5)
  call void @llvm.lifetime.end.p0(ptr nonnull %6)
  %16 = call i32 @nrq_print_int(i64 %15)
  call void @nrq_gc_mutator_leave()
  ret i64 0
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: write)
declare void @llvm.memset.p0.i64(ptr writeonly captures(none), i8, i64, i1 immarg) #4

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(ptr captures(none)) #5

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(ptr captures(none)) #5

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }
attributes #2 = { mustprogress nounwind willreturn }
attributes #3 = { mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #4 = { nocallback nofree nosync nounwind willreturn memory(argmem: write) }
attributes #5 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
