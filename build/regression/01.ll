; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@__nrq_str_12 = private constant [11 x i8] c"LIVE_AFTER\00"
@__nrq_str_11 = private constant [9 x i8] c"CHECKSUM\00"
@__nrq_str_10 = private constant [11 x i8] c"COLLECT_MS\00"
@__nrq_str_9 = private constant [6 x i8] c"ROUND\00"
@__nrq_str_8 = private constant [15 x i8] c"MEASURE_ROUNDS\00"
@__nrq_str_7 = private constant [14 x i8] c"WARMUP_ROUNDS\00"
@__nrq_str_6 = private constant [8 x i8] c"OBJECTS\00"
@__nrq_str_5 = private constant [8 x i8] c"nirqoba\00"
@__nrq_str_4 = private constant [5 x i8] c"IMPL\00"
@__nrq_str_3 = private constant [26 x i8] c"managed_object_allocation\00"
@__nrq_str_2 = private constant [5 x i8] c"TEST\00"
@__nrq_str_1 = private constant [12 x i8] c"TRAVERSE_MS\00"
@__nrq_str_0 = private constant [9 x i8] c"ALLOC_MS\00"
@nrq_gc_roots_2_8_8_1_0_8_1_0 = private constant [8 x i64] [i64 2, i64 8, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0], align 8
@nrq_gc_layout_0 = private constant [1 x i64] zeroinitializer, align 8

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_uint(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_string(ptr captures(none), i64) local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_live_objects() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collection_count() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collected_bytes() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_allocated_bytes() local_unnamed_addr #2

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_disable() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn
declare i64 @nrq_time_now_ms() local_unnamed_addr #4

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_open(ptr, i64, ptr) local_unnamed_addr #5

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_safepoint() local_unnamed_addr #3

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) local_unnamed_addr #5

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_unpin(ptr captures(none)) local_unnamed_addr #2

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) local_unnamed_addr #5

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #2

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare ptr @nrq_gc_pin_transfer(ptr) local_unnamed_addr #5

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #5

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() local_unnamed_addr #2

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() local_unnamed_addr #3

; Function Attrs: nounwind
define internal fastcc i64 @measure_round(i64 range(i64 0, 2) %0) unnamed_addr #6 {
  %2 = alloca ptr, align 8
  %3 = alloca ptr, align 8
  %4 = alloca ptr, align 8
  %5 = alloca [2 x ptr], align 8
  %6 = alloca ptr, align 8
  %7 = alloca ptr, align 8
  %8 = tail call i64 @nrq_time_now_ms()
  call void @llvm.lifetime.start.p0(ptr nonnull %5)
  call void @llvm.lifetime.start.p0(ptr nonnull %6)
  call void @llvm.lifetime.start.p0(ptr nonnull %7)
  store ptr null, ptr %7, align 8
  store ptr null, ptr %6, align 8
  store ptr %7, ptr %5, align 8
  %9 = getelementptr inbounds nuw i8, ptr %5, i64 8
  store ptr %6, ptr %9, align 8
  %10 = call i64 @nrq_gc_root_frame_open(ptr nonnull %5, i64 2, ptr nonnull @nrq_gc_roots_2_8_8_1_0_8_1_0)
  call void @llvm.lifetime.start.p0(ptr nonnull %4)
  %11 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %4, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %4, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %12 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %4, i64 1, i64 16, ptr nonnull @nrq_gc_layout_0, i64 1)
  %13 = getelementptr i8, ptr %12, i64 8
  store i64 0, ptr %13, align 8
  %14 = call ptr @nrq_gc_pin_transfer(ptr %12)
  call void @nrq_gc_root_frame_end(i64 %11)
  call void @llvm.lifetime.end.p0(ptr nonnull %4)
  call void @nrq_gc_unpin(ptr %12)
  call void @nrq_gc_root_store(ptr nonnull %7, ptr %12)
  call void @nrq_gc_root_store(ptr nonnull %6, ptr %12)
  br label %15

15:                                               ; preds = %.backedge.i, %1
  %.012.i = phi i64 [ 64, %1 ], [ %.0.be.i, %.backedge.i ]
  %.0711.i = phi i64 [ 1, %1 ], [ %22, %.backedge.i ]
  call void @llvm.lifetime.start.p0(ptr nonnull %3)
  %16 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %3, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %3, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %17 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %3, i64 1, i64 16, ptr nonnull @nrq_gc_layout_0, i64 1)
  %18 = getelementptr i8, ptr %17, i64 8
  store i64 %.0711.i, ptr %18, align 8
  %19 = call ptr @nrq_gc_pin_transfer(ptr %17)
  call void @nrq_gc_root_frame_end(i64 %16)
  call void @llvm.lifetime.end.p0(ptr nonnull %3)
  call void @nrq_gc_unpin(ptr %17)
  %20 = load ptr, ptr %6, align 8
  call void @nrq_gc_root_store(ptr %20, ptr %17)
  %21 = load ptr, ptr %6, align 8
  %.unpack.i = load ptr, ptr %21, align 8
  call void @nrq_gc_root_store(ptr nonnull %6, ptr %.unpack.i)
  %22 = add nuw nsw i64 %.0711.i, 1
  %23 = add nsw i64 %.012.i, -1
  %24 = icmp slt i64 %.012.i, 2
  br i1 %24, label %25, label %.backedge.i

.backedge.i:                                      ; preds = %25, %15
  %.0.be.i = phi i64 [ 64, %25 ], [ %23, %15 ]
  %exitcond.not.i = icmp eq i64 %22, 1000000
  br i1 %exitcond.not.i, label %build_chain.exit, label %15

25:                                               ; preds = %15
  call void @nrq_gc_safepoint()
  br label %.backedge.i

build_chain.exit:                                 ; preds = %.backedge.i
  %26 = load ptr, ptr %7, align 8
  %27 = call ptr @nrq_gc_pin_transfer(ptr %26)
  call void @nrq_gc_root_frame_end(i64 %10)
  call void @llvm.lifetime.end.p0(ptr nonnull %5)
  call void @llvm.lifetime.end.p0(ptr nonnull %6)
  call void @llvm.lifetime.end.p0(ptr nonnull %7)
  call void @nrq_gc_unpin(ptr %26)
  %28 = call i64 @nrq_time_now_ms()
  %29 = call i64 @nrq_time_now_ms()
  call void @llvm.lifetime.start.p0(ptr nonnull %2)
  %30 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %2, align 8
  call void @nrq_gc_root_register_typed(ptr nonnull %2, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  call void @nrq_gc_root_store(ptr nonnull %2, ptr %26)
  br label %31

31:                                               ; preds = %.backedge.i4, %build_chain.exit
  %.012.i2 = phi i64 [ 64, %build_chain.exit ], [ %.0.be.i5, %.backedge.i4 ]
  %.0511.i = phi i64 [ 0, %build_chain.exit ], [ %33, %.backedge.i4 ]
  %.0610.i = phi i64 [ 0, %build_chain.exit ], [ %34, %.backedge.i4 ]
  %32 = load ptr, ptr %2, align 8
  %.unpack.i3 = load ptr, ptr %32, align 8
  %.elt8.i = getelementptr inbounds nuw i8, ptr %32, i64 8
  %.unpack9.i = load i64, ptr %.elt8.i, align 8
  %33 = add i64 %.unpack9.i, %.0511.i
  call void @nrq_gc_root_store(ptr nonnull %2, ptr %.unpack.i3)
  %34 = add nuw nsw i64 %.0610.i, 1
  %35 = add nsw i64 %.012.i2, -1
  %36 = icmp slt i64 %.012.i2, 2
  br i1 %36, label %37, label %.backedge.i4

.backedge.i4:                                     ; preds = %37, %31
  %.0.be.i5 = phi i64 [ 64, %37 ], [ %35, %31 ]
  %exitcond.not.i6 = icmp eq i64 %34, 1000000
  br i1 %exitcond.not.i6, label %sum_chain.exit, label %31

37:                                               ; preds = %31
  call void @nrq_gc_safepoint()
  br label %.backedge.i4

sum_chain.exit:                                   ; preds = %.backedge.i4
  call void @nrq_gc_root_frame_end(i64 %30)
  call void @llvm.lifetime.end.p0(ptr nonnull %2)
  %38 = call i64 @nrq_time_now_ms()
  %.not = icmp eq i64 %0, 0
  br i1 %.not, label %46, label %39

39:                                               ; preds = %sum_chain.exit
  %40 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_0, i64 8)
  %41 = sub i64 %28, %8
  %42 = call i32 @nrq_print_int(i64 %41)
  %43 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_1, i64 11)
  %44 = sub i64 %38, %29
  %45 = call i32 @nrq_print_int(i64 %44)
  br label %46

46:                                               ; preds = %39, %sum_chain.exit
  ret i64 %33
}

; Function Attrs: nounwind
define noundef i64 @main() local_unnamed_addr #6 {
.backedge.4:
  tail call void @nrq_runtime_abi_v1_production()
  tail call void @nrq_gc_mutator_enter()
  tail call void @nrq_gc_disable()
  tail call void @nrq_gc_collect()
  %0 = tail call fastcc i64 @measure_round(i64 0)
  tail call void @nrq_gc_collect()
  %1 = tail call fastcc i64 @measure_round(i64 0)
  tail call void @nrq_gc_collect()
  %2 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_2, i64 4)
  %3 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_3, i64 25)
  %4 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_4, i64 4)
  %5 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_5, i64 7)
  %6 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_6, i64 7)
  %7 = tail call i32 @nrq_print_int(i64 1000000)
  %8 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_7, i64 13)
  %9 = tail call i32 @nrq_print_int(i64 2)
  %10 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_8, i64 14)
  %11 = tail call i32 @nrq_print_int(i64 5)
  %12 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 5)
  %13 = tail call i32 @nrq_print_int(i64 0)
  %14 = tail call fastcc i64 @measure_round(i64 1)
  %15 = tail call i64 @nrq_time_now_ms()
  tail call void @nrq_gc_collect()
  %16 = tail call i64 @nrq_time_now_ms()
  %17 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 10)
  %18 = sub i64 %16, %15
  %19 = tail call i32 @nrq_print_int(i64 %18)
  %20 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 8)
  %21 = tail call i32 @nrq_print_int(i64 %14)
  %22 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 10)
  %23 = tail call i64 @nrq_gc_get_allocated_bytes()
  %24 = tail call i64 @nrq_gc_get_collected_bytes()
  %25 = tail call i64 @nrq_gc_get_collection_count()
  %26 = tail call i64 @nrq_gc_get_live_objects()
  %27 = tail call i32 @nrq_print_uint(i64 %26)
  %28 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 5)
  %29 = tail call i32 @nrq_print_int(i64 1)
  %30 = tail call fastcc i64 @measure_round(i64 1)
  %31 = tail call i64 @nrq_time_now_ms()
  tail call void @nrq_gc_collect()
  %32 = tail call i64 @nrq_time_now_ms()
  %33 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 10)
  %34 = sub i64 %32, %31
  %35 = tail call i32 @nrq_print_int(i64 %34)
  %36 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 8)
  %37 = tail call i32 @nrq_print_int(i64 %30)
  %38 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 10)
  %39 = tail call i64 @nrq_gc_get_allocated_bytes()
  %40 = tail call i64 @nrq_gc_get_collected_bytes()
  %41 = tail call i64 @nrq_gc_get_collection_count()
  %42 = tail call i64 @nrq_gc_get_live_objects()
  %43 = tail call i32 @nrq_print_uint(i64 %42)
  %44 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 5)
  %45 = tail call i32 @nrq_print_int(i64 2)
  %46 = tail call fastcc i64 @measure_round(i64 1)
  %47 = tail call i64 @nrq_time_now_ms()
  tail call void @nrq_gc_collect()
  %48 = tail call i64 @nrq_time_now_ms()
  %49 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 10)
  %50 = sub i64 %48, %47
  %51 = tail call i32 @nrq_print_int(i64 %50)
  %52 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 8)
  %53 = tail call i32 @nrq_print_int(i64 %46)
  %54 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 10)
  %55 = tail call i64 @nrq_gc_get_allocated_bytes()
  %56 = tail call i64 @nrq_gc_get_collected_bytes()
  %57 = tail call i64 @nrq_gc_get_collection_count()
  %58 = tail call i64 @nrq_gc_get_live_objects()
  %59 = tail call i32 @nrq_print_uint(i64 %58)
  %60 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 5)
  %61 = tail call i32 @nrq_print_int(i64 3)
  %62 = tail call fastcc i64 @measure_round(i64 1)
  %63 = tail call i64 @nrq_time_now_ms()
  tail call void @nrq_gc_collect()
  %64 = tail call i64 @nrq_time_now_ms()
  %65 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 10)
  %66 = sub i64 %64, %63
  %67 = tail call i32 @nrq_print_int(i64 %66)
  %68 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 8)
  %69 = tail call i32 @nrq_print_int(i64 %62)
  %70 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 10)
  %71 = tail call i64 @nrq_gc_get_allocated_bytes()
  %72 = tail call i64 @nrq_gc_get_collected_bytes()
  %73 = tail call i64 @nrq_gc_get_collection_count()
  %74 = tail call i64 @nrq_gc_get_live_objects()
  %75 = tail call i32 @nrq_print_uint(i64 %74)
  %76 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 5)
  %77 = tail call i32 @nrq_print_int(i64 4)
  %78 = tail call fastcc i64 @measure_round(i64 1)
  %79 = tail call i64 @nrq_time_now_ms()
  tail call void @nrq_gc_collect()
  %80 = tail call i64 @nrq_time_now_ms()
  %81 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 10)
  %82 = sub i64 %80, %79
  %83 = tail call i32 @nrq_print_int(i64 %82)
  %84 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 8)
  %85 = tail call i32 @nrq_print_int(i64 %78)
  %86 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 10)
  %87 = tail call i64 @nrq_gc_get_allocated_bytes()
  %88 = tail call i64 @nrq_gc_get_collected_bytes()
  %89 = tail call i64 @nrq_gc_get_collection_count()
  %90 = tail call i64 @nrq_gc_get_live_objects()
  %91 = tail call i32 @nrq_print_uint(i64 %90)
  tail call void @nrq_gc_mutator_leave()
  ret i64 0
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(ptr captures(none)) #7

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(ptr captures(none)) #7

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #4 = { mustprogress nounwind willreturn }
attributes #5 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }
attributes #6 = { nounwind }
attributes #7 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
