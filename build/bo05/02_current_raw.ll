; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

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
@nrq_gc_layout_0_8 = private constant [2 x i64] [i64 0, i64 8], align 8

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_uint(i64) #0

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

; Function Attrs: nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_string(ptr captures(none), i64) #1

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_live_objects() #3

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collection_count() #3

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collected_bytes() #3

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_allocated_bytes() #3

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_safepoint() #4

; Function Attrs: nounwind willreturn
declare i64 @nrq_time_now_ms() #5

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() #4

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_disable() #3

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_open(ptr, i64, ptr) #2

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() #4

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) #3

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare ptr @nrq_gc_pin_transfer(ptr) #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_unpin(ptr captures(none)) #3

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) #2

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() #3

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() #4

define internal ptr @build_tree(i64 %0, i64 %1) {
  %3 = alloca [2 x ptr], i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = alloca ptr, i64 1, align 8
  %6 = alloca ptr, i64 1, align 8
  %7 = alloca ptr, i64 1, align 8
  %8 = alloca ptr, i64 1, align 8
  store ptr null, ptr %8, align 8
  store ptr null, ptr %7, align 8
  %9 = getelementptr [2 x ptr], ptr %3, i32 0, i32 0
  store ptr %8, ptr %9, align 8
  %10 = getelementptr [2 x ptr], ptr %3, i32 0, i32 1
  store ptr %7, ptr %10, align 8
  %11 = call i64 @nrq_gc_root_frame_open(ptr %3, i64 2, ptr @nrq_gc_roots_2_8_8_1_0_8_1_0)
  %12 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr %8, i64 1, i64 24, ptr @nrq_gc_layout_0_8, i64 2)
  call void @nrq_gc_root_store(ptr %7, ptr %12)
  %13 = getelementptr { ptr, ptr, i64 }, ptr %12, i32 0, i32 2
  store i64 %1, ptr %13, align 8
  %14 = icmp sgt i64 %0, 0
  br i1 %14, label %15, label %27

15:                                               ; preds = %2
  %16 = sub i64 %0, 1
  %17 = mul i64 %1, 2
  %18 = call ptr @build_tree(i64 %16, i64 %17)
  store ptr %18, ptr %6, align 8
  %19 = load ptr, ptr %6, align 8
  call void @nrq_gc_unpin(ptr %19)
  %20 = load ptr, ptr %7, align 8
  %21 = getelementptr { ptr, ptr, i64 }, ptr %20, i32 0, i32 0
  call void @nrq_gc_root_store(ptr %21, ptr %18)
  %22 = add i64 %17, 1
  %23 = call ptr @build_tree(i64 %16, i64 %22)
  store ptr %23, ptr %5, align 8
  %24 = load ptr, ptr %5, align 8
  call void @nrq_gc_unpin(ptr %24)
  %25 = load ptr, ptr %7, align 8
  %26 = getelementptr { ptr, ptr, i64 }, ptr %25, i32 0, i32 1
  call void @nrq_gc_root_store(ptr %26, ptr %23)
  br label %27

27:                                               ; preds = %15, %2
  %28 = load ptr, ptr %7, align 8
  store ptr %28, ptr %4, align 8
  %29 = load ptr, ptr %4, align 8
  %30 = call ptr @nrq_gc_pin_transfer(ptr %29)
  %31 = load ptr, ptr %4, align 8
  call void @nrq_gc_root_frame_end(i64 %11)
  ret ptr %31
}

; Function Attrs: memory(read, inaccessiblemem: readwrite, errnomem: none, target_mem: none)
define internal i64 @sum_tree(ptr %0, i64 %1) #6 {
  %3 = alloca ptr, i64 1, align 8
  store ptr null, ptr %3, align 8
  store ptr %0, ptr %3, align 8
  %4 = icmp eq i64 %1, 0
  br i1 %4, label %5, label %9

5:                                                ; preds = %2
  %6 = load ptr, ptr %3, align 8
  %7 = load { ptr, ptr, i64 }, ptr %6, align 8
  %8 = extractvalue { ptr, ptr, i64 } %7, 2
  ret i64 %8

9:                                                ; preds = %2
  %10 = load ptr, ptr %3, align 8
  %11 = load { ptr, ptr, i64 }, ptr %10, align 8
  %12 = extractvalue { ptr, ptr, i64 } %11, 2
  %13 = extractvalue { ptr, ptr, i64 } %11, 0
  %14 = sub i64 %1, 1
  %15 = call i64 @sum_tree(ptr %13, i64 %14)
  %16 = add i64 %12, %15
  %17 = load ptr, ptr %3, align 8
  %18 = load { ptr, ptr, i64 }, ptr %17, align 8
  %19 = extractvalue { ptr, ptr, i64 } %18, 1
  %20 = call i64 @sum_tree(ptr %19, i64 %14)
  %21 = add i64 %16, %20
  ret i64 %21
}

define i64 @main() {
  %1 = alloca i64, i64 1, align 8
  %2 = alloca i64, i64 1, align 8
  %3 = alloca i64, i64 1, align 8
  store i64 64, ptr %3, align 4
  %4 = alloca i64, i64 1, align 8
  %5 = alloca i64, i64 1, align 8
  %6 = alloca ptr, i64 1, align 8
  %7 = alloca ptr, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  call void @nrq_gc_mutator_enter()
  %8 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %6, align 8
  call void @nrq_gc_root_register_typed(ptr %6, i64 8, ptr @nrq_gc_layout_0, i64 1)
  call void @nrq_gc_disable()
  call void @nrq_gc_collect()
  %9 = call i64 @nrq_time_now_ms()
  %10 = call ptr @build_tree(i64 20, i64 1)
  store ptr %10, ptr %7, align 8
  %11 = load ptr, ptr %7, align 8
  call void @nrq_gc_unpin(ptr %11)
  call void @nrq_gc_root_store(ptr %6, ptr %10)
  %12 = call i64 @nrq_time_now_ms()
  %13 = call i64 @nrq_time_now_ms()
  %14 = load ptr, ptr %6, align 8
  %15 = call i64 @sum_tree(ptr %14, i64 20)
  %16 = call i64 @nrq_time_now_ms()
  store i64 0, ptr %5, align 8
  br label %17

17:                                               ; preds = %60, %54, %0
  %18 = load i64, ptr %5, align 8
  %19 = icmp slt i64 %18, 3
  br i1 %19, label %20, label %21

20:                                               ; preds = %17
  store i64 0, ptr %4, align 8
  br label %42

21:                                               ; preds = %17
  %22 = call i32 @nrq_print_string(ptr @__nrq_str_0, i64 4)
  %23 = call i32 @nrq_print_string(ptr @__nrq_str_1, i64 14)
  %24 = call i32 @nrq_print_string(ptr @__nrq_str_2, i64 4)
  %25 = call i32 @nrq_print_string(ptr @__nrq_str_3, i64 7)
  %26 = call i32 @nrq_print_string(ptr @__nrq_str_4, i64 7)
  %27 = call i32 @nrq_print_int(i64 2097151)
  %28 = call i32 @nrq_print_string(ptr @__nrq_str_5, i64 14)
  %29 = call i32 @nrq_print_int(i64 3)
  %30 = call i32 @nrq_print_string(ptr @__nrq_str_6, i64 13)
  %31 = call i32 @nrq_print_int(i64 5)
  %32 = call i32 @nrq_print_string(ptr @__nrq_str_7, i64 14)
  %33 = call i32 @nrq_print_int(i64 5)
  %34 = call i32 @nrq_print_string(ptr @__nrq_str_8, i64 8)
  %35 = sub i64 %12, %9
  %36 = call i32 @nrq_print_int(i64 %35)
  %37 = call i32 @nrq_print_string(ptr @__nrq_str_9, i64 11)
  %38 = sub i64 %16, %13
  %39 = call i32 @nrq_print_int(i64 %38)
  %40 = call i32 @nrq_print_string(ptr @__nrq_str_10, i64 8)
  %41 = call i32 @nrq_print_int(i64 %15)
  store i64 0, ptr %2, align 8
  br label %61

42:                                               ; preds = %53, %47, %20
  %43 = load i64, ptr %4, align 8
  %44 = icmp slt i64 %43, 5
  br i1 %44, label %45, label %46

45:                                               ; preds = %42
  call void @nrq_gc_collect()
  br label %47

46:                                               ; preds = %42
  br label %54

47:                                               ; preds = %45
  %48 = load i64, ptr %4, align 8
  %49 = add i64 %48, 1
  store i64 %49, ptr %4, align 8
  %50 = load i64, ptr %3, align 4
  %51 = sub i64 %50, 1
  store i64 %51, ptr %3, align 4
  %52 = icmp sle i64 %51, 0
  br i1 %52, label %53, label %42

53:                                               ; preds = %47
  call void @nrq_gc_safepoint()
  store i64 64, ptr %3, align 4
  br label %42

54:                                               ; preds = %46
  %55 = load i64, ptr %5, align 8
  %56 = add i64 %55, 1
  store i64 %56, ptr %5, align 8
  %57 = load i64, ptr %3, align 4
  %58 = sub i64 %57, 1
  store i64 %58, ptr %3, align 4
  %59 = icmp sle i64 %58, 0
  br i1 %59, label %60, label %17

60:                                               ; preds = %54
  call void @nrq_gc_safepoint()
  store i64 64, ptr %3, align 4
  br label %17

61:                                               ; preds = %111, %105, %21
  %62 = load i64, ptr %2, align 8
  %63 = icmp slt i64 %62, 5
  br i1 %63, label %64, label %70

64:                                               ; preds = %61
  %65 = call i64 @nrq_gc_get_allocated_bytes()
  %66 = call i64 @nrq_gc_get_collected_bytes()
  %67 = call i64 @nrq_gc_get_collection_count()
  %68 = call i64 @nrq_gc_get_live_objects()
  %69 = call i64 @nrq_time_now_ms()
  store i64 0, ptr %1, align 8
  br label %76

70:                                               ; preds = %61
  %71 = call i32 @nrq_print_string(ptr @__nrq_str_11, i64 10)
  %72 = load ptr, ptr %6, align 8
  %73 = load { ptr, ptr, i64 }, ptr %72, align 8
  %74 = extractvalue { ptr, ptr, i64 } %73, 2
  %75 = call i32 @nrq_print_int(i64 %74)
  call void @nrq_gc_root_frame_end(i64 %8)
  call void @nrq_gc_mutator_leave()
  ret i64 0

76:                                               ; preds = %104, %98, %64
  %77 = load i64, ptr %1, align 8
  %78 = icmp slt i64 %77, 5
  br i1 %78, label %79, label %80

79:                                               ; preds = %76
  call void @nrq_gc_collect()
  br label %98

80:                                               ; preds = %76
  %81 = call i64 @nrq_time_now_ms()
  %82 = call i64 @nrq_gc_get_allocated_bytes()
  %83 = call i64 @nrq_gc_get_collected_bytes()
  %84 = call i64 @nrq_gc_get_collection_count()
  %85 = call i64 @nrq_gc_get_live_objects()
  %86 = call i32 @nrq_print_string(ptr @__nrq_str_12, i64 5)
  %87 = load i64, ptr %2, align 8
  %88 = call i32 @nrq_print_int(i64 %87)
  %89 = call i32 @nrq_print_string(ptr @__nrq_str_13, i64 10)
  %90 = sub i64 %81, %69
  %91 = sdiv i64 %90, 5
  %92 = call i32 @nrq_print_int(i64 %91)
  %93 = call i32 @nrq_print_string(ptr @__nrq_str_14, i64 10)
  %94 = call i32 @nrq_print_uint(i64 %85)
  %95 = call i32 @nrq_print_string(ptr @__nrq_str_15, i64 17)
  %96 = sub i64 %84, %67
  %97 = call i32 @nrq_print_uint(i64 %96)
  br label %105

98:                                               ; preds = %79
  %99 = load i64, ptr %1, align 8
  %100 = add i64 %99, 1
  store i64 %100, ptr %1, align 8
  %101 = load i64, ptr %3, align 4
  %102 = sub i64 %101, 1
  store i64 %102, ptr %3, align 4
  %103 = icmp sle i64 %102, 0
  br i1 %103, label %104, label %76

104:                                              ; preds = %98
  call void @nrq_gc_safepoint()
  store i64 64, ptr %3, align 4
  br label %76

105:                                              ; preds = %80
  %106 = load i64, ptr %2, align 8
  %107 = add i64 %106, 1
  store i64 %107, ptr %2, align 8
  %108 = load i64, ptr %3, align 4
  %109 = sub i64 %108, 1
  store i64 %109, ptr %3, align 4
  %110 = icmp sle i64 %109, 0
  br i1 %110, label %111, label %61

111:                                              ; preds = %105
  call void @nrq_gc_safepoint()
  store i64 64, ptr %3, align 4
  br label %61
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }
attributes #3 = { nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #4 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #5 = { nounwind willreturn }
attributes #6 = { memory(read, inaccessiblemem: readwrite, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
