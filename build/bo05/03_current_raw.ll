; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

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

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_uint(i64) #0

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

; Function Attrs: nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_string(ptr captures(none), i64) #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_live_objects() #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collection_count() #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collected_bytes() #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_allocated_bytes() #2

; Function Attrs: nounwind willreturn
declare i64 @nrq_time_now_ms() #3

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() #4

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_disable() #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_safepoint() #4

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_open(ptr, i64, ptr) #5

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() #4

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) #2

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) #5

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) #5

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() #2

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() #4

define internal void @make_one_cycle(i64 %0) {
  %2 = alloca [3 x ptr], i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = alloca ptr, i64 1, align 8
  %6 = alloca ptr, i64 1, align 8
  store ptr null, ptr %6, align 8
  store ptr null, ptr %5, align 8
  store ptr null, ptr %4, align 8
  %7 = getelementptr [3 x ptr], ptr %2, i32 0, i32 0
  store ptr %6, ptr %7, align 8
  %8 = getelementptr [3 x ptr], ptr %2, i32 0, i32 1
  store ptr %5, ptr %8, align 8
  %9 = getelementptr [3 x ptr], ptr %2, i32 0, i32 2
  store ptr %4, ptr %9, align 8
  %10 = call i64 @nrq_gc_root_frame_open(ptr %2, i64 3, ptr @nrq_gc_roots_3_11_8_1_0_8_1_0_8_1_0)
  %11 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr %6, i64 1, i64 16, ptr @nrq_gc_layout_0, i64 1)
  call void @nrq_gc_root_store(ptr %5, ptr %11)
  %12 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr %4, i64 1, i64 16, ptr @nrq_gc_layout_0, i64 1)
  store ptr null, ptr %3, align 8
  store ptr %12, ptr %3, align 8
  %13 = load ptr, ptr %5, align 8
  %14 = getelementptr { ptr, i64 }, ptr %13, i32 0, i32 1
  store i64 %0, ptr %14, align 8
  %15 = add i64 %0, 1
  %16 = load ptr, ptr %3, align 8
  %17 = getelementptr { ptr, i64 }, ptr %16, i32 0, i32 1
  store i64 %15, ptr %17, align 8
  %18 = load ptr, ptr %3, align 8
  %19 = load ptr, ptr %5, align 8
  %20 = getelementptr { ptr, i64 }, ptr %19, i32 0, i32 0
  call void @nrq_gc_root_store(ptr %20, ptr %18)
  %21 = load ptr, ptr %5, align 8
  %22 = load ptr, ptr %3, align 8
  %23 = getelementptr { ptr, i64 }, ptr %22, i32 0, i32 0
  call void @nrq_gc_root_store(ptr %23, ptr %21)
  call void @nrq_gc_root_frame_end(i64 %10)
  ret void
}

define internal i64 @build_cycles(i64 %0) {
  %2 = alloca i64, i64 1, align 8
  store i64 64, ptr %2, align 4
  %3 = alloca i64, i64 1, align 8
  %4 = alloca i64, i64 1, align 8
  store i64 0, ptr %4, align 8
  store i64 0, ptr %3, align 8
  br label %5

5:                                                ; preds = %24, %18, %1
  %6 = load i64, ptr %3, align 8
  %7 = icmp slt i64 %6, %0
  br i1 %7, label %8, label %16

8:                                                ; preds = %5
  %9 = load i64, ptr %3, align 8
  %10 = mul i64 %9, 2
  call void @make_one_cycle(i64 %10)
  %11 = load i64, ptr %4, align 8
  %12 = load i64, ptr %3, align 8
  %13 = mul i64 %12, 4
  %14 = add i64 %13, 1
  %15 = add i64 %11, %14
  store i64 %15, ptr %4, align 8
  br label %18

16:                                               ; preds = %5
  %17 = load i64, ptr %4, align 8
  ret i64 %17

18:                                               ; preds = %8
  %19 = load i64, ptr %3, align 8
  %20 = add i64 %19, 1
  store i64 %20, ptr %3, align 8
  %21 = load i64, ptr %2, align 4
  %22 = sub i64 %21, 1
  store i64 %22, ptr %2, align 4
  %23 = icmp sle i64 %22, 0
  br i1 %23, label %24, label %5

24:                                               ; preds = %18
  call void @nrq_gc_safepoint()
  store i64 64, ptr %2, align 4
  br label %5
}

define i64 @main() {
  %1 = alloca i64, i64 1, align 8
  %2 = alloca i64, i64 1, align 8
  store i64 64, ptr %2, align 4
  %3 = alloca i64, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  call void @nrq_gc_mutator_enter()
  call void @nrq_gc_disable()
  call void @nrq_gc_collect()
  store i64 0, ptr %3, align 8
  br label %4

4:                                                ; preds = %26, %20, %0
  %5 = load i64, ptr %3, align 8
  %6 = icmp slt i64 %5, 2
  br i1 %6, label %7, label %9

7:                                                ; preds = %4
  %8 = call i64 @build_cycles(i64 500000)
  call void @nrq_gc_collect()
  br label %20

9:                                                ; preds = %4
  %10 = call i32 @nrq_print_string(ptr @__nrq_str_0, i64 4)
  %11 = call i32 @nrq_print_string(ptr @__nrq_str_1, i64 24)
  %12 = call i32 @nrq_print_string(ptr @__nrq_str_2, i64 4)
  %13 = call i32 @nrq_print_string(ptr @__nrq_str_3, i64 7)
  %14 = call i32 @nrq_print_string(ptr @__nrq_str_4, i64 7)
  %15 = call i32 @nrq_print_int(i64 1000000)
  %16 = call i32 @nrq_print_string(ptr @__nrq_str_5, i64 13)
  %17 = call i32 @nrq_print_int(i64 2)
  %18 = call i32 @nrq_print_string(ptr @__nrq_str_6, i64 14)
  %19 = call i32 @nrq_print_int(i64 5)
  store i64 0, ptr %1, align 8
  br label %27

20:                                               ; preds = %7
  %21 = load i64, ptr %3, align 8
  %22 = add i64 %21, 1
  store i64 %22, ptr %3, align 8
  %23 = load i64, ptr %2, align 4
  %24 = sub i64 %23, 1
  store i64 %24, ptr %2, align 4
  %25 = icmp sle i64 %24, 0
  br i1 %25, label %26, label %4

26:                                               ; preds = %20
  call void @nrq_gc_safepoint()
  store i64 64, ptr %2, align 4
  br label %4

27:                                               ; preds = %68, %62, %9
  %28 = load i64, ptr %1, align 8
  %29 = icmp slt i64 %28, 5
  br i1 %29, label %30, label %61

30:                                               ; preds = %27
  %31 = call i64 @nrq_time_now_ms()
  %32 = call i64 @build_cycles(i64 500000)
  %33 = call i64 @nrq_time_now_ms()
  %34 = call i64 @nrq_gc_get_allocated_bytes()
  %35 = call i64 @nrq_gc_get_collected_bytes()
  %36 = call i64 @nrq_gc_get_collection_count()
  %37 = call i64 @nrq_gc_get_live_objects()
  %38 = call i64 @nrq_time_now_ms()
  call void @nrq_gc_collect()
  %39 = call i64 @nrq_time_now_ms()
  %40 = call i64 @nrq_gc_get_allocated_bytes()
  %41 = call i64 @nrq_gc_get_collected_bytes()
  %42 = call i64 @nrq_gc_get_collection_count()
  %43 = call i64 @nrq_gc_get_live_objects()
  %44 = sub i64 %37, %43
  %45 = call i32 @nrq_print_string(ptr @__nrq_str_7, i64 5)
  %46 = load i64, ptr %1, align 8
  %47 = call i32 @nrq_print_int(i64 %46)
  %48 = call i32 @nrq_print_string(ptr @__nrq_str_8, i64 8)
  %49 = sub i64 %33, %31
  %50 = call i32 @nrq_print_int(i64 %49)
  %51 = call i32 @nrq_print_string(ptr @__nrq_str_9, i64 10)
  %52 = sub i64 %39, %38
  %53 = call i32 @nrq_print_int(i64 %52)
  %54 = call i32 @nrq_print_string(ptr @__nrq_str_10, i64 8)
  %55 = call i32 @nrq_print_int(i64 %32)
  %56 = call i32 @nrq_print_string(ptr @__nrq_str_11, i64 10)
  %57 = call i32 @nrq_print_uint(i64 %43)
  %58 = call i32 @nrq_print_string(ptr @__nrq_str_12, i64 14)
  %59 = sdiv i64 %44, 2
  %60 = call i32 @nrq_print_int(i64 %59)
  br label %62

61:                                               ; preds = %27
  call void @nrq_gc_mutator_leave()
  ret i64 0

62:                                               ; preds = %30
  %63 = load i64, ptr %1, align 8
  %64 = add i64 %63, 1
  store i64 %64, ptr %1, align 8
  %65 = load i64, ptr %2, align 4
  %66 = sub i64 %65, 1
  store i64 %66, ptr %2, align 4
  %67 = icmp sle i64 %66, 0
  br i1 %67, label %68, label %27

68:                                               ; preds = %62
  call void @nrq_gc_safepoint()
  store i64 64, ptr %2, align 4
  br label %27
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind willreturn }
attributes #4 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #5 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
