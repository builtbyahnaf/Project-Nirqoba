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
@nrq_gc_fast_tls = external thread_local local_unnamed_addr global [976 x i8], align 64
@nrq_gc_inline_config = external local_unnamed_addr global [24 x i8], align 64
@nrq_alloc_site_0 = private global [8 x i8] zeroinitializer, align 8
@nrq_alloc_site_id_0 = private unnamed_addr global i32 0, align 4
@nrq_gc_layout_0_8 = private constant [2 x i64] [i64 0, i64 8], align 8

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_uint(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_string(ptr captures(none), i64) local_unnamed_addr #1

declare void @nrq_runtime_shutdown() local_unnamed_addr

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_live_objects() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collection_count() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collected_bytes() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_allocated_bytes() local_unnamed_addr #2

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_safepoint() local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn
declare i64 @nrq_time_now_ms() local_unnamed_addr #4

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() local_unnamed_addr #3

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_disable() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() local_unnamed_addr #0

; Function Attrs: cold nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) local_unnamed_addr #5

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() local_unnamed_addr #3

; Function Attrs: cold mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #6

; Function Attrs: cold nounwind memory(readwrite, errnomem: none, target_mem: none)
declare ptr @nrq_gc_pin_transfer(ptr) local_unnamed_addr #5

; Function Attrs: cold mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_unpin(ptr captures(none)) local_unnamed_addr #6

; Function Attrs: cold nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) local_unnamed_addr #5

; Function Attrs: cold mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_gc_layout_id(ptr captures(none)) local_unnamed_addr #7

; Function Attrs: cold nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_planned(ptr, i64, i64, ptr, i64, ptr, i32) local_unnamed_addr #5

; Function Attrs: cold mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() local_unnamed_addr #6

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() local_unnamed_addr #3

; Function Attrs: nounwind
define internal fastcc ptr @build_tree(i64 %0, i64 %1) unnamed_addr #8 {
  %3 = alloca { ptr, i64, [1 x ptr] }, align 8
  %4 = getelementptr inbounds nuw i8, ptr %3, i64 8
  store i64 1, ptr %4, align 8
  %5 = getelementptr inbounds nuw i8, ptr %3, i64 16
  store ptr null, ptr %5, align 8
  %6 = tail call align 64 ptr @llvm.threadlocal.address.p0(ptr @nrq_gc_fast_tls)
  %7 = getelementptr i8, ptr %6, i64 16
  %8 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  %9 = and i64 %8, 9
  %10 = icmp eq i64 %9, 0
  br i1 %10, label %11, label %122, !prof !7

11:                                               ; preds = %2
  %12 = load ptr, ptr %7, align 16
  store ptr %12, ptr %3, align 8
  store atomic ptr %3, ptr %7 release, align 16
  br label %13

13:                                               ; preds = %11, %122
  %14 = phi i64 [ %123, %122 ], [ 0, %11 ]
  %15 = phi i64 [ %124, %122 ], [ %8, %11 ]
  %16 = phi ptr [ null, %122 ], [ %12, %11 ]
  %17 = load atomic i32, ptr @nrq_alloc_site_id_0 acquire, align 4
  %18 = icmp ne i32 %17, 0
  %19 = and i64 %15, 4294967263
  %20 = icmp eq i64 %19, 0
  %21 = and i1 %20, %18
  br i1 %21, label %22, label %116, !prof !7

22:                                               ; preds = %13
  %23 = getelementptr i8, ptr %6, i64 8
  %24 = load ptr, ptr %6, align 64
  %25 = load ptr, ptr %23, align 8
  %26 = ptrtoint ptr %24 to i64
  %27 = ptrtoint ptr %25 to i64
  %28 = add i64 %26, 32
  %.not = icmp ugt i64 %28, %27
  br i1 %.not, label %.thread, label %30, !prof !8

.thread:                                          ; preds = %22
  %29 = call ptr @nrq_gc_allocate_array_planned(ptr nonnull %5, i64 1, i64 24, ptr nonnull @nrq_gc_layout_0_8, i64 2, ptr nonnull @nrq_alloc_site_0, i32 515)
  br label %119

30:                                               ; preds = %22
  %31 = getelementptr i8, ptr %24, i64 32
  store ptr %31, ptr %6, align 64
  %32 = zext i32 %17 to i64
  %33 = call i64 @llvm.fshl.i64(i64 %32, i64 %15, i64 32)
  store i64 %33, ptr %24, align 8
  %34 = getelementptr i8, ptr %24, i64 8
  %35 = getelementptr i8, ptr %6, i64 32
  %36 = load i64, ptr %35, align 32
  %37 = add i64 %36, 24
  store i64 %37, ptr %35, align 32
  %38 = getelementptr i8, ptr %6, i64 40
  %39 = load i64, ptr %38, align 8
  %40 = add i64 %39, 1
  store i64 %40, ptr %38, align 8
  store ptr %34, ptr %5, align 8
  br label %41

41:                                               ; preds = %30, %119
  %42 = phi ptr [ %120, %119 ], [ %34, %30 ]
  %43 = phi i64 [ %121, %119 ], [ %15, %30 ]
  %44 = and i64 %43, 1
  %45 = icmp eq i64 %44, 0
  br i1 %45, label %46, label %50, !prof !7

46:                                               ; preds = %41
  store ptr %42, ptr %5, align 8
  br label %47

47:                                               ; preds = %46, %50
  %48 = getelementptr i8, ptr %42, i64 16
  store i64 %1, ptr %48, align 8
  %49 = icmp sgt i64 %0, 0
  br i1 %49, label %52, label %87

50:                                               ; preds = %41
  call void @nrq_gc_root_store(ptr nonnull %5, ptr %42)
  %51 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %47

52:                                               ; preds = %47
  %53 = add nsw i64 %0, -1
  %54 = shl i64 %1, 1
  %55 = call fastcc ptr @build_tree(i64 %53, i64 %54)
  %56 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  %57 = and i64 %56, 1
  %58 = icmp eq i64 %57, 0
  %59 = getelementptr i8, ptr %6, i64 24
  %60 = load ptr, ptr %59, align 8
  %61 = icmp eq ptr %60, %55
  %62 = and i1 %58, %61
  br i1 %62, label %63, label %105, !prof !7

63:                                               ; preds = %52
  store ptr null, ptr %59, align 8
  br label %64

64:                                               ; preds = %63, %105
  %65 = phi i64 [ %106, %105 ], [ %56, %63 ]
  %66 = load ptr, ptr %5, align 8
  %67 = and i64 %65, 33
  %68 = icmp eq i64 %67, 0
  br i1 %68, label %69, label %107, !prof !7

69:                                               ; preds = %64
  store ptr %55, ptr %66, align 8
  br label %70

70:                                               ; preds = %69, %107
  %71 = or disjoint i64 %54, 1
  %72 = call fastcc ptr @build_tree(i64 %53, i64 %71)
  %73 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  %74 = and i64 %73, 1
  %75 = icmp eq i64 %74, 0
  %76 = load ptr, ptr %59, align 8
  %77 = icmp eq ptr %76, %72
  %78 = and i1 %75, %77
  br i1 %78, label %79, label %109, !prof !7

79:                                               ; preds = %70
  store ptr null, ptr %59, align 8
  br label %80

80:                                               ; preds = %79, %109
  %81 = phi i64 [ %110, %109 ], [ %73, %79 ]
  %82 = load ptr, ptr %5, align 8
  %83 = getelementptr i8, ptr %82, i64 8
  %84 = and i64 %81, 33
  %85 = icmp eq i64 %84, 0
  br i1 %85, label %86, label %111, !prof !7

86:                                               ; preds = %80
  store ptr %72, ptr %83, align 8
  br label %87

87:                                               ; preds = %111, %86, %47
  %88 = load ptr, ptr %5, align 8
  %89 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  %90 = and i64 %89, 1
  %91 = icmp eq i64 %90, 0
  %92 = getelementptr i8, ptr %6, i64 64
  %93 = load ptr, ptr %92, align 64
  %94 = icmp ne ptr %93, null
  %95 = getelementptr i8, ptr %6, i64 24
  %96 = load ptr, ptr %95, align 8
  %97 = icmp eq ptr %96, null
  %98 = and i1 %91, %94
  %99 = and i1 %98, %97
  br i1 %99, label %100, label %113, !prof !7

100:                                              ; preds = %87
  store ptr %88, ptr %95, align 8
  br label %101

101:                                              ; preds = %100, %113
  %102 = icmp eq i64 %14, 0
  br i1 %102, label %103, label %125, !prof !7

103:                                              ; preds = %101
  store atomic ptr %16, ptr %7 release, align 16
  br label %104

104:                                              ; preds = %103, %125
  ret ptr %88

105:                                              ; preds = %52
  call void @nrq_gc_unpin(ptr %55)
  %106 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %64

107:                                              ; preds = %64
  call void @nrq_gc_root_store(ptr %66, ptr %55)
  %108 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %70

109:                                              ; preds = %70
  call void @nrq_gc_unpin(ptr %72)
  %110 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %80

111:                                              ; preds = %80
  call void @nrq_gc_root_store(ptr %83, ptr %72)
  %112 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %87

113:                                              ; preds = %87
  %114 = call ptr @nrq_gc_pin_transfer(ptr %88)
  %115 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %101

116:                                              ; preds = %13
  %117 = call ptr @nrq_gc_allocate_array_planned(ptr nonnull %5, i64 1, i64 24, ptr nonnull @nrq_gc_layout_0_8, i64 2, ptr nonnull @nrq_alloc_site_0, i32 515)
  %118 = icmp eq i32 %17, 0
  br i1 %118, label %codeRepl, label %119

codeRepl:                                         ; preds = %116
  call fastcc void @build_tree.cold.1() #14
  br label %119

119:                                              ; preds = %.thread, %codeRepl, %116
  %120 = phi ptr [ %29, %.thread ], [ %117, %codeRepl ], [ %117, %116 ]
  %121 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %41

122:                                              ; preds = %2
  %123 = tail call i64 @nrq_gc_root_frame_begin()
  call void @nrq_gc_root_register_typed(ptr nonnull %5, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %124 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %13

125:                                              ; preds = %101
  call void @nrq_gc_root_frame_end(i64 %14)
  br label %104
}

; Function Attrs: nofree nosync nounwind memory(read, inaccessiblemem: none, errnomem: none, target_mem: none)
define internal fastcc i64 @sum_tree(ptr nofree readonly captures(none) %0, i64 %1) unnamed_addr #9 {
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

define noundef i64 @main() local_unnamed_addr {
  %1 = alloca { ptr, i64, [1 x ptr] }, align 8
  %2 = getelementptr inbounds nuw i8, ptr %1, i64 8
  store i64 1, ptr %2, align 8
  %3 = getelementptr inbounds nuw i8, ptr %1, i64 16
  tail call void @nrq_runtime_abi_v1_production()
  tail call void @nrq_gc_mutator_enter()
  store ptr null, ptr %3, align 8
  %4 = tail call align 64 ptr @llvm.threadlocal.address.p0(ptr @nrq_gc_fast_tls)
  %5 = getelementptr i8, ptr %4, i64 16
  %6 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  %7 = and i64 %6, 9
  %8 = icmp eq i64 %7, 0
  br i1 %8, label %9, label %codeRepl, !prof !7

9:                                                ; preds = %0
  %10 = load ptr, ptr %5, align 16
  store ptr %10, ptr %1, align 8
  store atomic ptr %1, ptr %5 release, align 16
  br label %11

11:                                               ; preds = %codeRepl, %9
  %12 = phi i64 [ %101, %codeRepl ], [ 0, %9 ]
  %13 = phi ptr [ null, %codeRepl ], [ %10, %9 ]
  call void @nrq_gc_disable()
  call void @nrq_gc_collect()
  %14 = call i64 @nrq_time_now_ms()
  %15 = call fastcc ptr @build_tree(i64 20, i64 1)
  %16 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  %17 = and i64 %16, 1
  %18 = icmp eq i64 %17, 0
  %19 = getelementptr i8, ptr %4, i64 24
  %20 = load ptr, ptr %19, align 8
  %21 = icmp eq ptr %20, %15
  %22 = and i1 %18, %21
  br i1 %22, label %23, label %29, !prof !7

23:                                               ; preds = %11
  store ptr null, ptr %19, align 8
  br label %24

24:                                               ; preds = %23, %29
  %25 = phi i64 [ %30, %29 ], [ %16, %23 ]
  %26 = and i64 %25, 1
  %27 = icmp eq i64 %26, 0
  br i1 %27, label %28, label %31, !prof !7

28:                                               ; preds = %24
  store ptr %15, ptr %3, align 8
  br label %.backedge28.2

29:                                               ; preds = %11
  call void @nrq_gc_unpin(ptr %15)
  %30 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %24

31:                                               ; preds = %24
  call void @nrq_gc_root_store(ptr nonnull %3, ptr %15)
  %32 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  br label %.backedge28.2

.backedge28.2:                                    ; preds = %28, %31
  %33 = call i64 @nrq_time_now_ms()
  %34 = call i64 @nrq_time_now_ms()
  %35 = load ptr, ptr %3, align 8
  %36 = call fastcc i64 @sum_tree(ptr %35, i64 20)
  %37 = call i64 @nrq_time_now_ms()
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
  %38 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_0, i64 4)
  %39 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_1, i64 14)
  %40 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_2, i64 4)
  %41 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_3, i64 7)
  %42 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_4, i64 7)
  %43 = call i32 @nrq_print_int(i64 2097151)
  %44 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_5, i64 14)
  %45 = call i32 @nrq_print_int(i64 3)
  %46 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_6, i64 13)
  %47 = call i32 @nrq_print_int(i64 5)
  %48 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_7, i64 14)
  %49 = call i32 @nrq_print_int(i64 5)
  %50 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_8, i64 8)
  %51 = sub i64 %33, %14
  %52 = call i32 @nrq_print_int(i64 %51)
  %53 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 11)
  %54 = sub i64 %37, %34
  %55 = call i32 @nrq_print_int(i64 %54)
  %56 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 8)
  %57 = call i32 @nrq_print_int(i64 %36)
  br label %58

58:                                               ; preds = %.backedge28.2, %.backedge26
  %.236 = phi i64 [ 46, %.backedge28.2 ], [ %.2.be, %.backedge26 ]
  %.01535 = phi i64 [ 0, %.backedge28.2 ], [ %97, %.backedge26 ]
  %59 = call i64 @nrq_gc_get_allocated_bytes()
  %60 = call i64 @nrq_gc_get_collected_bytes()
  %61 = call i64 @nrq_gc_get_collection_count()
  %62 = call i64 @nrq_gc_get_live_objects()
  %63 = call i64 @nrq_time_now_ms()
  call void @nrq_gc_collect()
  %64 = icmp slt i64 %.236, 2
  br i1 %64, label %.backedge.thread, label %.backedge

65:                                               ; preds = %.backedge26
  %66 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 10)
  %67 = load ptr, ptr %3, align 8
  %.elt24 = getelementptr inbounds nuw i8, ptr %67, i64 16
  %.unpack25 = load i64, ptr %.elt24, align 8
  %68 = call i32 @nrq_print_int(i64 %.unpack25)
  %69 = icmp eq i64 %12, 0
  br i1 %69, label %70, label %102, !prof !7

70:                                               ; preds = %65
  store atomic ptr %13, ptr %5 release, align 16
  br label %71

71:                                               ; preds = %70, %102
  call void @nrq_gc_mutator_leave()
  call void @nrq_runtime_shutdown()
  ret i64 0

.backedge:                                        ; preds = %58
  call void @nrq_gc_collect()
  %72 = icmp eq i64 %.236, 2
  br i1 %72, label %73, label %.backedge.1

73:                                               ; preds = %.backedge
  call void @nrq_gc_safepoint()
  br label %.backedge.1.thread

.backedge.1.thread:                               ; preds = %73, %.backedge.thread
  %.3.be.1.ph = phi i64 [ 60, %.backedge.thread ], [ 61, %73 ]
  call void @nrq_gc_collect()
  br label %.backedge.2.thread

.backedge.1:                                      ; preds = %.backedge
  call void @nrq_gc_collect()
  %74 = icmp slt i64 %.236, 4
  br i1 %74, label %75, label %.backedge.2

75:                                               ; preds = %.backedge.1
  call void @nrq_gc_safepoint()
  br label %.backedge.2.thread

.backedge.2.thread:                               ; preds = %75, %.backedge.1.thread
  %.3.be.2.ph = phi i64 [ %.3.be.1.ph, %.backedge.1.thread ], [ 62, %75 ]
  call void @nrq_gc_collect()
  br label %.backedge.3.thread

.backedge.2:                                      ; preds = %.backedge.1
  call void @nrq_gc_collect()
  %76 = icmp eq i64 %.236, 4
  br i1 %76, label %77, label %.backedge.3

77:                                               ; preds = %.backedge.2
  call void @nrq_gc_safepoint()
  br label %.backedge.3.thread

.backedge.3.thread:                               ; preds = %77, %.backedge.2.thread
  %.3.be.3.ph = phi i64 [ %.3.be.2.ph, %.backedge.2.thread ], [ 63, %77 ]
  call void @nrq_gc_collect()
  br label %.backedge.4

.backedge.3:                                      ; preds = %.backedge.2
  call void @nrq_gc_collect()
  %78 = add nsw i64 %.236, -5
  %79 = icmp slt i64 %.236, 6
  br i1 %79, label %80, label %.backedge.4

80:                                               ; preds = %.backedge.3
  call void @nrq_gc_safepoint()
  br label %.backedge.4

.backedge.4:                                      ; preds = %.backedge.3.thread, %80, %.backedge.3
  %.3.be.4 = phi i64 [ 64, %80 ], [ %78, %.backedge.3 ], [ %.3.be.3.ph, %.backedge.3.thread ]
  %81 = call i64 @nrq_time_now_ms()
  %82 = call i64 @nrq_gc_get_allocated_bytes()
  %83 = call i64 @nrq_gc_get_collected_bytes()
  %84 = call i64 @nrq_gc_get_collection_count()
  %85 = call i64 @nrq_gc_get_live_objects()
  %86 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 5)
  %87 = call i32 @nrq_print_int(i64 %.01535)
  %88 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_13, i64 10)
  %89 = sub i64 %81, %63
  %90 = sdiv i64 %89, 5
  %91 = call i32 @nrq_print_int(i64 %90)
  %92 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_14, i64 10)
  %93 = call i32 @nrq_print_uint(i64 %85)
  %94 = call i32 @nrq_print_string(ptr nonnull @__nrq_str_15, i64 17)
  %95 = sub i64 %84, %61
  %96 = call i32 @nrq_print_uint(i64 %95)
  %97 = add nuw nsw i64 %.01535, 1
  %98 = add nsw i64 %.3.be.4, -1
  %99 = icmp samesign ult i64 %.3.be.4, 2
  br i1 %99, label %100, label %.backedge26

.backedge26:                                      ; preds = %.backedge.4, %100
  %.2.be = phi i64 [ 64, %100 ], [ %98, %.backedge.4 ]
  %exitcond.not = icmp eq i64 %97, 5
  br i1 %exitcond.not, label %65, label %58

.backedge.thread:                                 ; preds = %58
  call void @nrq_gc_safepoint()
  call void @nrq_gc_collect()
  br label %.backedge.1.thread

100:                                              ; preds = %.backedge.4
  call void @nrq_gc_safepoint()
  br label %.backedge26

codeRepl:                                         ; preds = %0
  %101 = call fastcc i64 @main.cold.1(ptr nonnull %3) #14
  br label %11

102:                                              ; preds = %65
  call void @nrq_gc_root_frame_end(i64 %12)
  br label %71
}

; Function Attrs: mustprogress nocallback nofree nosync nounwind speculatable willreturn memory(none)
declare nonnull ptr @llvm.threadlocal.address.p0(ptr nonnull) #10

; Function Attrs: cold minsize mustprogress nounwind willreturn
define internal fastcc void @build_tree.cold.1() unnamed_addr #11 !prof !9 {
newFuncRoot:
  %0 = load ptr, ptr @nrq_alloc_site_0, align 8
  %1 = tail call i32 @nrq_gc_layout_id(ptr %0)
  store atomic i32 %1, ptr @nrq_alloc_site_id_0 release, align 4
  ret void
}

; Function Attrs: cold minsize nounwind
define internal fastcc i64 @main.cold.1(ptr %0) unnamed_addr #12 !prof !9 {
newFuncRoot:
  %1 = tail call i64 @nrq_gc_root_frame_begin()
  tail call void @nrq_gc_root_register_typed(ptr %0, i64 8, ptr nonnull @nrq_gc_layout_0, i64 1)
  %2 = load atomic i64, ptr @nrq_gc_inline_config acquire, align 64
  ret i64 %1
}

; Function Attrs: nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none)
declare i64 @llvm.fshl.i64(i64, i64, i64) #13

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #4 = { mustprogress nounwind willreturn }
attributes #5 = { cold nounwind memory(readwrite, errnomem: none, target_mem: none) }
attributes #6 = { cold mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #7 = { cold mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #8 = { nounwind }
attributes #9 = { nofree nosync nounwind memory(read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #10 = { mustprogress nocallback nofree nosync nounwind speculatable willreturn memory(none) }
attributes #11 = { cold minsize mustprogress nounwind willreturn }
attributes #12 = { cold minsize nounwind }
attributes #13 = { nocallback nocreateundeforpoison nofree nosync nounwind speculatable willreturn memory(none) }
attributes #14 = { noinline }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
!7 = !{!"branch_weights", i32 2000, i32 1}
!8 = !{!"branch_weights", i32 1, i32 2000}
!9 = !{!"function_entry_count", i64 0}
