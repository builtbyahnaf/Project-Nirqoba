; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@__nrq_str_12 = private constant [15 x i8] c"CYCLES_CLEARED\00"
@__nrq_str_11 = private constant [11 x i8] c"LIVE_AFTER\00"
@__nrq_str_10 = private constant [9 x i8] c"CHECKSUM\00"
@__nrq_str_9 = private constant [11 x i8] c"COLLECT_MS\00"
@__nrq_str_8 = private constant [9 x i8] c"BUILD_MS\00"
@__nrq_str_7 = private constant [6 x i8] c"ROUND\00"
@__nrq_str_6 = private constant [15 x i8] c"MEASURE_ROUNDS\00"
@__nrq_str_5 = private constant [14 x i8] c"WARMUP_ROUNDS\00"
@__nrq_str_4 = private constant [8 x i8] c"OBJECTS\00"
@__nrq_str_3 = private constant [8 x i8] c"nirqoba\00"
@__nrq_str_2 = private constant [5 x i8] c"IMPL\00"
@__nrq_str_1 = private constant [25 x i8] c"cyclic_graph_reclamation\00"
@__nrq_str_0 = private constant [5 x i8] c"TEST\00"
@nrq_gc_roots_3_11_8_1_0_8_1_0_8_1_0 = private constant [11 x i64] [i64 3, i64 11, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0], align 8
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

; Function Attrs: mustprogress nounwind willreturn
declare i64 @nrq_time_now_ms() local_unnamed_addr #3

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_disable() local_unnamed_addr #2

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() local_unnamed_addr #0

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_safepoint() local_unnamed_addr #4

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_open(ptr, i64, ptr) local_unnamed_addr #5

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() local_unnamed_addr #4

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) local_unnamed_addr #2

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) local_unnamed_addr #5

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) local_unnamed_addr #5

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() local_unnamed_addr #4

; Function Attrs: nounwind memory(readwrite, target_mem: none)
define internal fastcc noundef i64 @build_cycles() unnamed_addr #6 {
  %1 = alloca [3 x ptr], align 8
  %2 = alloca ptr, align 8
  %3 = alloca ptr, align 8
  %4 = alloca ptr, align 8
  %5 = getelementptr inbounds nuw i8, ptr %1, i64 8
  %6 = getelementptr inbounds nuw i8, ptr %1, i64 16
  br label %7

7:                                                ; preds = %0, %.backedge
  %.0711 = phi i64 [ 0, %0 ], [ %18, %.backedge ]
  %.0810 = phi i64 [ 64, %0 ], [ %.08.be, %.backedge ]
  %8 = shl nuw i64 %.0711, 1
  call void @llvm.lifetime.start.p0(ptr nonnull %1)
  call void @llvm.lifetime.start.p0(ptr nonnull %2)
  call void @llvm.lifetime.start.p0(ptr nonnull %3)
  call void @llvm.lifetime.start.p0(ptr nonnull %4)
  store ptr null, ptr %4, align 8
  store ptr null, ptr %3, align 8
  store ptr null, ptr %2, align 8
  store ptr %4, ptr %1, align 8
  store ptr %3, ptr %5, align 8
  store ptr %2, ptr %6, align 8
  %9 = call i64 @nrq_gc_root_frame_open(ptr nonnull %1, i64 3, ptr nonnull @nrq_gc_roots_3_11_8_1_0_8_1_0_8_1_0)
  %10 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %4, i64 1, i64 16, ptr nonnull @nrq_gc_layout_0, i64 1)
  call void @nrq_gc_root_store(ptr nonnull %3, ptr %10)
  %11 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr nonnull %2, i64 1, i64 16, ptr nonnull @nrq_gc_layout_0, i64 1)
  %12 = load ptr, ptr %3, align 8
  %13 = getelementptr i8, ptr %12, i64 8
  store i64 %8, ptr %13, align 8
  %14 = or disjoint i64 %8, 1
  %15 = getelementptr i8, ptr %11, i64 8
  store i64 %14, ptr %15, align 8
  %16 = load ptr, ptr %3, align 8
  call void @nrq_gc_root_store(ptr %16, ptr %11)
  %17 = load ptr, ptr %3, align 8
  call void @nrq_gc_root_store(ptr %11, ptr %17)
  call void @nrq_gc_root_frame_end(i64 %9)
  call void @llvm.lifetime.end.p0(ptr nonnull %1)
  call void @llvm.lifetime.end.p0(ptr nonnull %2)
  call void @llvm.lifetime.end.p0(ptr nonnull %3)
  call void @llvm.lifetime.end.p0(ptr nonnull %4)
  %18 = add nuw nsw i64 %.0711, 1
  %19 = add nsw i64 %.0810, -1
  %20 = icmp slt i64 %.0810, 2
  br i1 %20, label %22, label %.backedge

.backedge:                                        ; preds = %7, %22
  %.08.be = phi i64 [ 64, %22 ], [ %19, %7 ]
  %exitcond.not = icmp eq i64 %18, 500000
  br i1 %exitcond.not, label %21, label %7

21:                                               ; preds = %.backedge
  ret i64 499999500000

22:                                               ; preds = %7
  call void @nrq_gc_safepoint()
  br label %.backedge
}

; Function Attrs: nounwind
define noundef i64 @main() local_unnamed_addr #7 {
.backedge.4:
  tail call void @nrq_runtime_abi_v1_production()
  tail call void @nrq_gc_mutator_enter()
  tail call void @nrq_gc_disable()
  tail call void @nrq_gc_collect()
  %0 = tail call fastcc i64 @build_cycles()
  tail call void @nrq_gc_collect()
  %1 = tail call fastcc i64 @build_cycles()
  tail call void @nrq_gc_collect()
  %2 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_0, i64 4)
  %3 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_1, i64 24)
  %4 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_2, i64 4)
  %5 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_3, i64 7)
  %6 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_4, i64 7)
  %7 = tail call i32 @nrq_print_int(i64 1000000)
  %8 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_5, i64 13)
  %9 = tail call i32 @nrq_print_int(i64 2)
  %10 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_6, i64 14)
  %11 = tail call i32 @nrq_print_int(i64 5)
  %12 = tail call i64 @nrq_time_now_ms()
  %13 = tail call fastcc i64 @build_cycles()
  %14 = tail call i64 @nrq_time_now_ms()
  %15 = tail call i64 @nrq_gc_get_allocated_bytes()
  %16 = tail call i64 @nrq_gc_get_collected_bytes()
  %17 = tail call i64 @nrq_gc_get_collection_count()
  %18 = tail call i64 @nrq_gc_get_live_objects()
  %19 = tail call i64 @nrq_time_now_ms()
  tail call void @nrq_gc_collect()
  %20 = tail call i64 @nrq_time_now_ms()
  %21 = tail call i64 @nrq_gc_get_allocated_bytes()
  %22 = tail call i64 @nrq_gc_get_collected_bytes()
  %23 = tail call i64 @nrq_gc_get_collection_count()
  %24 = tail call i64 @nrq_gc_get_live_objects()
  %25 = sub i64 %18, %24
  %26 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_7, i64 5)
  %27 = tail call i32 @nrq_print_int(i64 0)
  %28 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_8, i64 8)
  %29 = sub i64 %14, %12
  %30 = tail call i32 @nrq_print_int(i64 %29)
  %31 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 10)
  %32 = sub i64 %20, %19
  %33 = tail call i32 @nrq_print_int(i64 %32)
  %34 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 8)
  %35 = tail call i32 @nrq_print_int(i64 %13)
  %36 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 10)
  %37 = tail call i32 @nrq_print_uint(i64 %24)
  %38 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 14)
  %39 = sdiv i64 %25, 2
  %40 = tail call i32 @nrq_print_int(i64 %39)
  %41 = tail call i64 @nrq_time_now_ms()
  %42 = tail call fastcc i64 @build_cycles()
  %43 = tail call i64 @nrq_time_now_ms()
  %44 = tail call i64 @nrq_gc_get_allocated_bytes()
  %45 = tail call i64 @nrq_gc_get_collected_bytes()
  %46 = tail call i64 @nrq_gc_get_collection_count()
  %47 = tail call i64 @nrq_gc_get_live_objects()
  %48 = tail call i64 @nrq_time_now_ms()
  tail call void @nrq_gc_collect()
  %49 = tail call i64 @nrq_time_now_ms()
  %50 = tail call i64 @nrq_gc_get_allocated_bytes()
  %51 = tail call i64 @nrq_gc_get_collected_bytes()
  %52 = tail call i64 @nrq_gc_get_collection_count()
  %53 = tail call i64 @nrq_gc_get_live_objects()
  %54 = sub i64 %47, %53
  %55 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_7, i64 5)
  %56 = tail call i32 @nrq_print_int(i64 1)
  %57 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_8, i64 8)
  %58 = sub i64 %43, %41
  %59 = tail call i32 @nrq_print_int(i64 %58)
  %60 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 10)
  %61 = sub i64 %49, %48
  %62 = tail call i32 @nrq_print_int(i64 %61)
  %63 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 8)
  %64 = tail call i32 @nrq_print_int(i64 %42)
  %65 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 10)
  %66 = tail call i32 @nrq_print_uint(i64 %53)
  %67 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 14)
  %68 = sdiv i64 %54, 2
  %69 = tail call i32 @nrq_print_int(i64 %68)
  %70 = tail call i64 @nrq_time_now_ms()
  %71 = tail call fastcc i64 @build_cycles()
  %72 = tail call i64 @nrq_time_now_ms()
  %73 = tail call i64 @nrq_gc_get_allocated_bytes()
  %74 = tail call i64 @nrq_gc_get_collected_bytes()
  %75 = tail call i64 @nrq_gc_get_collection_count()
  %76 = tail call i64 @nrq_gc_get_live_objects()
  %77 = tail call i64 @nrq_time_now_ms()
  tail call void @nrq_gc_collect()
  %78 = tail call i64 @nrq_time_now_ms()
  %79 = tail call i64 @nrq_gc_get_allocated_bytes()
  %80 = tail call i64 @nrq_gc_get_collected_bytes()
  %81 = tail call i64 @nrq_gc_get_collection_count()
  %82 = tail call i64 @nrq_gc_get_live_objects()
  %83 = sub i64 %76, %82
  %84 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_7, i64 5)
  %85 = tail call i32 @nrq_print_int(i64 2)
  %86 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_8, i64 8)
  %87 = sub i64 %72, %70
  %88 = tail call i32 @nrq_print_int(i64 %87)
  %89 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 10)
  %90 = sub i64 %78, %77
  %91 = tail call i32 @nrq_print_int(i64 %90)
  %92 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 8)
  %93 = tail call i32 @nrq_print_int(i64 %71)
  %94 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 10)
  %95 = tail call i32 @nrq_print_uint(i64 %82)
  %96 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 14)
  %97 = sdiv i64 %83, 2
  %98 = tail call i32 @nrq_print_int(i64 %97)
  %99 = tail call i64 @nrq_time_now_ms()
  %100 = tail call fastcc i64 @build_cycles()
  %101 = tail call i64 @nrq_time_now_ms()
  %102 = tail call i64 @nrq_gc_get_allocated_bytes()
  %103 = tail call i64 @nrq_gc_get_collected_bytes()
  %104 = tail call i64 @nrq_gc_get_collection_count()
  %105 = tail call i64 @nrq_gc_get_live_objects()
  %106 = tail call i64 @nrq_time_now_ms()
  tail call void @nrq_gc_collect()
  %107 = tail call i64 @nrq_time_now_ms()
  %108 = tail call i64 @nrq_gc_get_allocated_bytes()
  %109 = tail call i64 @nrq_gc_get_collected_bytes()
  %110 = tail call i64 @nrq_gc_get_collection_count()
  %111 = tail call i64 @nrq_gc_get_live_objects()
  %112 = sub i64 %105, %111
  %113 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_7, i64 5)
  %114 = tail call i32 @nrq_print_int(i64 3)
  %115 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_8, i64 8)
  %116 = sub i64 %101, %99
  %117 = tail call i32 @nrq_print_int(i64 %116)
  %118 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 10)
  %119 = sub i64 %107, %106
  %120 = tail call i32 @nrq_print_int(i64 %119)
  %121 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 8)
  %122 = tail call i32 @nrq_print_int(i64 %100)
  %123 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 10)
  %124 = tail call i32 @nrq_print_uint(i64 %111)
  %125 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 14)
  %126 = sdiv i64 %112, 2
  %127 = tail call i32 @nrq_print_int(i64 %126)
  %128 = tail call i64 @nrq_time_now_ms()
  %129 = tail call fastcc i64 @build_cycles()
  %130 = tail call i64 @nrq_time_now_ms()
  %131 = tail call i64 @nrq_gc_get_allocated_bytes()
  %132 = tail call i64 @nrq_gc_get_collected_bytes()
  %133 = tail call i64 @nrq_gc_get_collection_count()
  %134 = tail call i64 @nrq_gc_get_live_objects()
  %135 = tail call i64 @nrq_time_now_ms()
  tail call void @nrq_gc_collect()
  %136 = tail call i64 @nrq_time_now_ms()
  %137 = tail call i64 @nrq_gc_get_allocated_bytes()
  %138 = tail call i64 @nrq_gc_get_collected_bytes()
  %139 = tail call i64 @nrq_gc_get_collection_count()
  %140 = tail call i64 @nrq_gc_get_live_objects()
  %141 = sub i64 %134, %140
  %142 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_7, i64 5)
  %143 = tail call i32 @nrq_print_int(i64 4)
  %144 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_8, i64 8)
  %145 = sub i64 %130, %128
  %146 = tail call i32 @nrq_print_int(i64 %145)
  %147 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_9, i64 10)
  %148 = sub i64 %136, %135
  %149 = tail call i32 @nrq_print_int(i64 %148)
  %150 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_10, i64 8)
  %151 = tail call i32 @nrq_print_int(i64 %129)
  %152 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_11, i64 10)
  %153 = tail call i32 @nrq_print_uint(i64 %140)
  %154 = tail call i32 @nrq_print_string(ptr nonnull @__nrq_str_12, i64 14)
  %155 = sdiv i64 %141, 2
  %156 = tail call i32 @nrq_print_int(i64 %155)
  tail call void @nrq_gc_mutator_leave()
  ret i64 0
}

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.start.p0(ptr captures(none)) #8

; Function Attrs: nocallback nofree nosync nounwind willreturn memory(argmem: readwrite)
declare void @llvm.lifetime.end.p0(ptr captures(none)) #8

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { mustprogress nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #3 = { mustprogress nounwind willreturn }
attributes #4 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #5 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }
attributes #6 = { nounwind memory(readwrite, target_mem: none) }
attributes #7 = { nounwind }
attributes #8 = { nocallback nofree nosync nounwind willreturn memory(argmem: readwrite) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
