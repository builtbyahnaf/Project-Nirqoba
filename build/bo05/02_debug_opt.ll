; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@__nrq_str_15 = private constant [18 x i8] c"COLLECTIONS_DELTA\00"
@__nrq_str_14 = private constant [11 x i8] c"LIVE_AFTER\00"
@__nrq_str_13 = private constant [11 x i8] c"COLLECT_MS\00"
@__nrq_str_12 = private constant [6 x i8] c"ROUND\00"
@__nrq_str_11 = private constant [11 x i8] c"ROOT_VALUE\00"
@__nrq_str_10 = private constant [9 x i8] c"CHECKSUM\00"
@__nrq_str_9 = private constant [12 x i8] c"TRAVERSE_MS\00"
@__nrq_str_8 = private constant [9 x i8] c"BUILD_MS\00"
@__nrq_str_7 = private constant [15 x i8] c"MEASURE_ROUNDS\00"
@__nrq_str_6 = private constant [14 x i8] c"COLLECT_BATCH\00"
@__nrq_str_5 = private constant [15 x i8] c"WARMUP_BATCHES\00"
@__nrq_str_4 = private constant [8 x i8] c"OBJECTS\00"
@__nrq_str_3 = private constant [8 x i8] c"nirqoba\00"
@__nrq_str_2 = private constant [5 x i8] c"IMPL\00"
@__nrq_str_1 = private constant [15 x i8] c"mark_and_sweep\00"
@__nrq_str_0 = private constant [5 x i8] c"TEST\00"
@nrq_gc_layout_0 = private constant [1 x i64] zeroinitializer, align 8
@nrq_gc_roots_2_8_8_1_0_8_1_0 = private constant [8 x i64] [i64 2, i64 8, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0], align 8
@__nrq_strlit_0 = private constant [57 x i8] c"benchmarks\\stress_test_2\\nirqoba\\02_mark_and_sweep.nrqba\00"
@nrq_gc_layout_0_8 = private constant [2 x i64] [i64 0, i64 8], align 8

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_uint(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_string(ptr captures(none), i64) local_unnamed_addr #1

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_live_objects() local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collection_count() local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collected_bytes() local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_allocated_bytes() local_unnamed_addr #3

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_safepoint() local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn
declare i64 @nrq_time_now_ms() local_unnamed_addr #5

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_disable() local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_development() local_unnamed_addr #0

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_open(ptr, i64, ptr) local_unnamed_addr #2

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #3

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare ptr @nrq_gc_pin_transfer(ptr) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_unpin(ptr captures(none)) local_unnamed_addr #3

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_debug_tag_allocation(ptr, i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_debug_declare_site(i64, ptr captures(none), i64, i32) local_unnamed_addr #1

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() local_unnamed_addr #3

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() local_unnamed_addr #4

; Function Attrs: nounwind memory(readwrite, target_mem: none)
define internal fastcc ptr @build_tree(i64 %0, i64 %1) unnamed_addr #6 {
  %3 = alloca [2 x ptr], align 8
  %4 = alloca ptr, align 8
  %5 = alloca ptr, align 8
  store ptr null, ptr %5, align 8
  store ptr null, ptr %4, align 8
  store ptr %5, ptr %3, align 8
  %6 = getelementptr inbounds nuw i8, ptr %3, i64 8
  store ptr %4, ptr %6, align 8
  %7 = call i64 @nrq_gc_root_frame_open(ptr nonnull %3, i64 2, ptr nonnull @nrq_gc_roots_2_8_8_1_0_8_1_0)
  %8 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %5, i64 1, i64 24, ptr nonnull @nrq_gc_layout_0_8, i64 2)
  call void @nrq_gc_debug_declare_site(i64 -7045170010840298672, ptr nonnull @__nrq_strlit_0, i64 56, i32 22)
  call void @nrq_gc_debug_tag_allocation(ptr %8, i64 -7045170010840298672)
  call void @nrq_gc_root_store(ptr nonnull %4, ptr %8)
  %9 = getelementptr i8, ptr %8, i64 16
  store i64 %1, ptr %9, align 8
  %10 = icmp sgt i64 %0, 0
  br i1 %10, label %11, label %20

11:                                               ; preds = %2
  %12 = add nsw i64 %0, -1
  %13 = shl i64 %1, 1
  %14 = call fastcc ptr @build_tree(i64 %12, i64 %13)
  call void @nrq_gc_unpin(ptr %14)
  %15 = load ptr, ptr %4, align 8
  call void @nrq_gc_root_store(ptr %15, ptr %14)
  %16 = or disjoint i64 %13, 1
  %17 = call fastcc ptr @build_tree(i64 %12, i64 %16)
  call void @nrq_gc_unpin(ptr %17)
  %18 = load ptr, ptr %4, align 8
  %19 = getelementptr i8, ptr %18, i64 8
  call void @nrq_gc_root_store(ptr %19, ptr %17)
  br label %20

20:                                               ; preds = %11, %2
  %21 = load ptr, ptr %4, align 8
  %22 = call ptr @nrq_gc_pin_transfer(ptr %21)
  call void @nrq_gc_root_frame_end(i64 %7)
  ret ptr %21
}

; Function Attrs: nofree nosync nounwind memory(read, inaccessiblemem: none, errnomem: none, target_mem: none)
define internal fastcc i64 @sum_tree(ptr nofree readonly captures(none) %0, i64 %1) unnamed_addr #7 {
  %3 = icmp eq i64 %1, 0
  br i1 %3, label %common.ret, label %tailrecurse

common.ret:                                       ; preds = %tailrecurse, %2
  %accumulator.tr.lcssa = phi i64 [ 0, %2 ], [ %7, %tailrecurse ]
  %.tr.lcssa = phi ptr [ %0, %2 ], [ %.unpack9, %tailrecurse ]
  %.elt15 = getelementptr inbounds nuw i8, ptr %.tr.lcssa, i64 16
  %.unpack16 = load i64, ptr %.elt15, align 8
  %accumulator.ret.tr = add i64 %.unpack16, %accumulator.tr.lcssa
  ret i64 %accumulator.ret.tr

tailrecurse:                                      ; preds = %2, %tailrecurse
  %.tr1720 = phi i64 [ %4, %tailrecurse ], [ %1, %2 ]
  %.tr19 = phi ptr [ %.unpack9, %tailrecurse ], [ %0, %2 ]
  %accumulator.tr18 = phi i64 [ %7, %tailrecurse ], [ 0, %2 ]
  %.unpack = load ptr, ptr %.tr19, align 8
  %.elt5 = getelementptr inbounds nuw i8, ptr %.tr19, i64 16
  %.unpack6 = load i64, ptr %.elt5, align 8
  %4 = add i64 %.tr1720, -1
  %5 = tail call fastcc i64 @sum_tree(ptr %.unpack, i64 %4)
  %.elt8 = getelementptr inbounds nuw i8, ptr %.tr19, i64 8
  %.unpack9 = load ptr, ptr %.elt8, align 8
  %6 = add i64 %.unpack6, %accumulator.tr18
  %7 = add i64 %6, %5
  %8 = icmp eq i64 %4, 0
  br i1 %8, label %common.ret, label %tailrecurse
}

; Function Attrs: nounwind
define noundef i64 @main() local_unnamed_addr #8 {
.backedge27.2:
  %0 = alloca ptr, align 8
  tail call void @nrq_runtime_abi_v1_development()
  tail call void @nrq_gc_mutator_enter()
  %1 = tail call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %0, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %0, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  call void @nrq_gc_disable()
  call void @nrq_gc_collect()
  %2 = call i64 @nrq_time_now_ms()
  %3 = call fastcc ptr @build_tree(i64 20, i64 1)
  call void @nrq_gc_unpin(ptr %3)
  call void @nrq_gc_root_store(ptr nonnull %0, ptr %3)
  %4 = call i64 @nrq_time_now_ms()
  %5 = call i64 @nrq_time_now_ms()
  %6 = load ptr, ptr %0, align 8
  %7 = call fastcc i64 @sum_tree(ptr %6, i64 20)
  %8 = call i64 @nrq_time_now_ms()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  call void @nrq_gc_collect()
  %9 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_0, i64 4)
  %10 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_1, i64 14)
  %11 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_2, i64 4)
  %12 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_3, i64 7)
  %13 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_4, i64 7)
  %14 = call i32 @nrq_print_int(i64 2097151)
  %15 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_5, i64 14)
  %16 = call i32 @nrq_print_int(i64 3)
  %17 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_6, i64 13)
  %18 = call i32 @nrq_print_int(i64 5)
  %19 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_7, i64 14)
  %20 = call i32 @nrq_print_int(i64 5)
  %21 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_8, i64 8)
  %22 = sub i64 %4, %2
  %23 = call i32 @nrq_print_int(i64 %22)
  %24 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 11)
  %25 = sub i64 %8, %5
  %26 = call i32 @nrq_print_int(i64 %25)
  %27 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 8)
  %28 = call i32 @nrq_print_int(i64 %7)
  br label %29

29:                                               ; preds = %.backedge27.2, %.backedge25
  %.235 = phi i64 [ 46, %.backedge27.2 ], [ %.2.be, %.backedge25 ]
  %.01634 = phi i64 [ 0, %.backedge27.2 ], [ %65, %.backedge25 ]
  %30 = call i64 @nrq_gc_get_allocated_bytes()
  %31 = call i64 @nrq_gc_get_collected_bytes()
  %32 = call i64 @nrq_gc_get_collection_count()
  %33 = call i64 @nrq_gc_get_live_objects()
  %34 = call i64 @nrq_time_now_ms()
  call void @nrq_gc_collect()
  %35 = icmp slt i64 %.235, 2
  br i1 %35, label %.backedge.thread, label %.backedge

36:                                               ; preds = %.backedge25
  %37 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 10)
  %38 = load ptr, ptr %0, align 8
  %.elt23 = getelementptr inbounds nuw i8, ptr %38, i64 16
  %.unpack24 = load i64, ptr %.elt23, align 8
  %39 = call i32 @nrq_print_int(i64 %.unpack24)
  call void @nrq_gc_root_frame_end(i64 %1)
  call void @nrq_gc_mutator_leave()
  ret i64 0

.backedge:                                        ; preds = %29
  call void @nrq_gc_collect()
  %40 = icmp eq i64 %.235, 2
  br i1 %40, label %41, label %.backedge.1

41:                                               ; preds = %.backedge
  call void @nrq_gc_safepoint()
  br label %.backedge.1.thread

.backedge.1.thread:                               ; preds = %41, %.backedge.thread
  %.3.be.1.ph = phi i64 [ 60, %.backedge.thread ], [ 61, %41 ]
  call void @nrq_gc_collect()
  br label %.backedge.2.thread

.backedge.1:                                      ; preds = %.backedge
  call void @nrq_gc_collect()
  %42 = icmp slt i64 %.235, 4
  br i1 %42, label %43, label %.backedge.2

43:                                               ; preds = %.backedge.1
  call void @nrq_gc_safepoint()
  br label %.backedge.2.thread

.backedge.2.thread:                               ; preds = %43, %.backedge.1.thread
  %.3.be.2.ph = phi i64 [ %.3.be.1.ph, %.backedge.1.thread ], [ 62, %43 ]
  call void @nrq_gc_collect()
  br label %.backedge.3.thread

.backedge.2:                                      ; preds = %.backedge.1
  call void @nrq_gc_collect()
  %44 = icmp eq i64 %.235, 4
  br i1 %44, label %45, label %.backedge.3

45:                                               ; preds = %.backedge.2
  call void @nrq_gc_safepoint()
  br label %.backedge.3.thread

.backedge.3.thread:                               ; preds = %45, %.backedge.2.thread
  %.3.be.3.ph = phi i64 [ %.3.be.2.ph, %.backedge.2.thread ], [ 63, %45 ]
  call void @nrq_gc_collect()
  br label %.backedge.4

.backedge.3:                                      ; preds = %.backedge.2
  call void @nrq_gc_collect()
  %46 = add nsw i64 %.235, -5
  %47 = icmp slt i64 %.235, 6
  br i1 %47, label %48, label %.backedge.4

48:                                               ; preds = %.backedge.3
  call void @nrq_gc_safepoint()
  br label %.backedge.4

.backedge.4:                                      ; preds = %.backedge.3.thread, %48, %.backedge.3
  %.3.be.4 = phi i64 [ 64, %48 ], [ %46, %.backedge.3 ], [ %.3.be.3.ph, %.backedge.3.thread ]
  %49 = call i64 @nrq_time_now_ms()
  %50 = call i64 @nrq_gc_get_allocated_bytes()
  %51 = call i64 @nrq_gc_get_collected_bytes()
  %52 = call i64 @nrq_gc_get_collection_count()
  %53 = call i64 @nrq_gc_get_live_objects()
  %54 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 5)
  %55 = call i32 @nrq_print_int(i64 %.01634)
  %56 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_13, i64 10)
  %57 = sub i64 %49, %34
  %58 = sdiv i64 %57, 5
  %59 = call i32 @nrq_print_int(i64 %58)
  %60 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_14, i64 10)
  %61 = call i32 @nrq_print_uint(i64 %53)
  %62 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_15, i64 17)
  %63 = sub i64 %52, %32
  %64 = call i32 @nrq_print_uint(i64 %63)
  %65 = add nuw nsw i64 %.01634, 1
  %66 = add nsw i64 %.3.be.4, -1
  %67 = icmp samesign ult i64 %.3.be.4, 2
  br i1 %67, label %68, label %.backedge25

.backedge25:                                      ; preds = %.backedge.4, %68
  %.2.be = phi i64 [ 64, %68 ], [ %66, %.backedge.4 ]
  %exitcond.not = icmp eq i64 %65, 5
  br i1 %exitcond.not, label %36, label %29

.backedge.thread:                                 ; preds = %29
  call void @nrq_gc_safepoint()
  call void @nrq_gc_collect()
  br label %.backedge.1.thread

68:                                               ; preds = %.backedge.4
  call void @nrq_gc_safepoint()
  br label %.backedge25
}

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }
attributes #3 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #4 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #5 = { mustprogress nounwind willreturn }
attributes #6 = { nounwind memory(readwrite, target_mem: none) }
attributes #7 = { nofree nosync nounwind memory(read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #8 = { nounwind }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
