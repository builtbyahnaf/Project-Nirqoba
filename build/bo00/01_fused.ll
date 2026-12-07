; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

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

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() #3

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_disable() #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

; Function Attrs: nounwind willreturn
declare i64 @nrq_time_now_ms() #4

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_open(ptr, i64, ptr) #5

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_safepoint() #3

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) #5

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_unpin(ptr captures(none)) #2

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) #5

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() #3

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) #2

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare ptr @nrq_gc_pin_transfer(ptr) #5

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) #5

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() #2

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() #3

define internal ptr @make_node(i64 %0) {
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %4, align 8
  call void @nrq_gc_root_register_typed(ptr %4, i64 8, ptr @nrq_gc_layout_0, i64 1)
  %6 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr %4, i64 1, i64 16, ptr @nrq_gc_layout_0, i64 1)
  store ptr null, ptr %3, align 8
  store ptr %6, ptr %3, align 8
  %7 = load ptr, ptr %3, align 8
  %8 = getelementptr { ptr, i64 }, ptr %7, i32 0, i32 1
  store i64 %0, ptr %8, align 8
  %9 = load ptr, ptr %3, align 8
  store ptr %9, ptr %2, align 8
  %10 = load ptr, ptr %2, align 8
  %11 = call ptr @nrq_gc_pin_transfer(ptr %10)
  %12 = load ptr, ptr %2, align 8
  call void @nrq_gc_root_frame_end(i64 %5)
  ret ptr %12
}

define internal ptr @build_chain(i64 %0) {
  %2 = alloca [2 x ptr], i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca i64, i64 1, align 8
  store i64 64, ptr %4, align 4
  %5 = alloca ptr, i64 1, align 8
  %6 = alloca i64, i64 1, align 8
  %7 = alloca ptr, i64 1, align 8
  %8 = alloca ptr, i64 1, align 8
  %9 = alloca ptr, i64 1, align 8
  store ptr null, ptr %8, align 8
  store ptr null, ptr %7, align 8
  %10 = getelementptr [2 x ptr], ptr %2, i32 0, i32 0
  store ptr %8, ptr %10, align 8
  %11 = getelementptr [2 x ptr], ptr %2, i32 0, i32 1
  store ptr %7, ptr %11, align 8
  %12 = call i64 @nrq_gc_root_frame_open(ptr %2, i64 2, ptr @nrq_gc_roots_2_8_8_1_0_8_1_0)
  %13 = call ptr @make_node(i64 0)
  store ptr %13, ptr %9, align 8
  %14 = load ptr, ptr %9, align 8
  store ptr null, ptr %8, align 8
  call void @nrq_gc_root_store(ptr %8, ptr %13)
  store ptr null, ptr %7, align 8
  call void @nrq_gc_root_store(ptr %7, ptr %13)
  store i64 1, ptr %6, align 8
  call void @nrq_gc_unpin(ptr %14)
  br label %15

15:                                               ; preds = %38, %32, %1
  %16 = load i64, ptr %6, align 8
  %17 = icmp slt i64 %16, %0
  br i1 %17, label %18, label %27

18:                                               ; preds = %15
  %19 = load i64, ptr %6, align 8
  %20 = call ptr @make_node(i64 %19)
  store ptr %20, ptr %5, align 8
  %21 = load ptr, ptr %5, align 8
  %22 = load ptr, ptr %7, align 8
  %23 = getelementptr { ptr, i64 }, ptr %22, i32 0, i32 0
  call void @nrq_gc_root_store(ptr %23, ptr %20)
  %24 = load ptr, ptr %7, align 8
  %25 = load { ptr, i64 }, ptr %24, align 8
  %26 = extractvalue { ptr, i64 } %25, 0
  call void @nrq_gc_root_store(ptr %7, ptr %26)
  call void @nrq_gc_unpin(ptr %21)
  br label %32

27:                                               ; preds = %15
  %28 = load ptr, ptr %8, align 8
  store ptr %28, ptr %3, align 8
  %29 = load ptr, ptr %3, align 8
  %30 = call ptr @nrq_gc_pin_transfer(ptr %29)
  %31 = load ptr, ptr %3, align 8
  call void @nrq_gc_root_frame_end(i64 %12)
  ret ptr %31

32:                                               ; preds = %18
  %33 = load i64, ptr %6, align 8
  %34 = add i64 %33, 1
  store i64 %34, ptr %6, align 8
  %35 = load i64, ptr %4, align 4
  %36 = sub i64 %35, 1
  store i64 %36, ptr %4, align 4
  %37 = icmp sle i64 %36, 0
  br i1 %37, label %38, label %15

38:                                               ; preds = %32
  call void @nrq_gc_safepoint()
  store i64 64, ptr %4, align 4
  br label %15
}

define internal i64 @sum_chain(ptr %0, i64 %1) {
  %3 = alloca i64, i64 1, align 8
  store i64 64, ptr %3, align 4
  %4 = alloca i64, i64 1, align 8
  %5 = alloca ptr, i64 1, align 8
  %6 = alloca i64, i64 1, align 8
  %7 = alloca ptr, i64 1, align 8
  %8 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %5, align 8
  call void @nrq_gc_root_register_typed(ptr %5, i64 8, ptr @nrq_gc_layout_0, i64 1)
  store ptr null, ptr %7, align 8
  store ptr %0, ptr %7, align 8
  store i64 0, ptr %6, align 8
  %9 = load ptr, ptr %7, align 8
  store ptr null, ptr %5, align 8
  call void @nrq_gc_root_store(ptr %5, ptr %9)
  store i64 0, ptr %4, align 8
  br label %10

10:                                               ; preds = %30, %24, %2
  %11 = load i64, ptr %4, align 8
  %12 = icmp slt i64 %11, %1
  br i1 %12, label %13, label %22

13:                                               ; preds = %10
  %14 = load i64, ptr %6, align 8
  %15 = load ptr, ptr %5, align 8
  %16 = load { ptr, i64 }, ptr %15, align 8
  %17 = extractvalue { ptr, i64 } %16, 1
  %18 = add i64 %14, %17
  store i64 %18, ptr %6, align 8
  %19 = load ptr, ptr %5, align 8
  %20 = load { ptr, i64 }, ptr %19, align 8
  %21 = extractvalue { ptr, i64 } %20, 0
  call void @nrq_gc_root_store(ptr %5, ptr %21)
  br label %24

22:                                               ; preds = %10
  %23 = load i64, ptr %6, align 8
  call void @nrq_gc_root_frame_end(i64 %8)
  ret i64 %23

24:                                               ; preds = %13
  %25 = load i64, ptr %4, align 8
  %26 = add i64 %25, 1
  store i64 %26, ptr %4, align 8
  %27 = load i64, ptr %3, align 4
  %28 = sub i64 %27, 1
  store i64 %28, ptr %3, align 4
  %29 = icmp sle i64 %28, 0
  br i1 %29, label %30, label %10

30:                                               ; preds = %24
  call void @nrq_gc_safepoint()
  store i64 64, ptr %3, align 4
  br label %10
}

define internal i64 @measure_round(i64 %0, i64 %1) {
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = call i64 @nrq_time_now_ms()
  %6 = call ptr @build_chain(i64 %0)
  store ptr %6, ptr %4, align 8
  %7 = load ptr, ptr %4, align 8
  store ptr null, ptr %3, align 8
  store ptr %6, ptr %3, align 8
  %8 = call i64 @nrq_time_now_ms()
  %9 = call i64 @nrq_time_now_ms()
  %10 = load ptr, ptr %3, align 8
  %11 = call i64 @sum_chain(ptr %10, i64 %0)
  %12 = call i64 @nrq_time_now_ms()
  %13 = icmp ne i64 %1, 0
  call void @nrq_gc_unpin(ptr %7)
  br i1 %13, label %14, label %21

14:                                               ; preds = %2
  %15 = call i32 @nrq_print_string(ptr @__nrq_str_0, i64 8)
  %16 = sub i64 %8, %5
  %17 = call i32 @nrq_print_int(i64 %16)
  %18 = call i32 @nrq_print_string(ptr @__nrq_str_1, i64 11)
  %19 = sub i64 %12, %9
  %20 = call i32 @nrq_print_int(i64 %19)
  br label %21

21:                                               ; preds = %14, %2
  ret i64 %11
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
  %8 = call i64 @measure_round(i64 1000000, i64 0)
  call void @nrq_gc_collect()
  br label %20

9:                                                ; preds = %4
  %10 = call i32 @nrq_print_string(ptr @__nrq_str_2, i64 4)
  %11 = call i32 @nrq_print_string(ptr @__nrq_str_3, i64 25)
  %12 = call i32 @nrq_print_string(ptr @__nrq_str_4, i64 4)
  %13 = call i32 @nrq_print_string(ptr @__nrq_str_5, i64 7)
  %14 = call i32 @nrq_print_string(ptr @__nrq_str_6, i64 7)
  %15 = call i32 @nrq_print_int(i64 1000000)
  %16 = call i32 @nrq_print_string(ptr @__nrq_str_7, i64 13)
  %17 = call i32 @nrq_print_int(i64 2)
  %18 = call i32 @nrq_print_string(ptr @__nrq_str_8, i64 14)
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

27:                                               ; preds = %55, %49, %9
  %28 = load i64, ptr %1, align 8
  %29 = icmp slt i64 %28, 5
  br i1 %29, label %30, label %48

30:                                               ; preds = %27
  %31 = call i32 @nrq_print_string(ptr @__nrq_str_9, i64 5)
  %32 = load i64, ptr %1, align 8
  %33 = call i32 @nrq_print_int(i64 %32)
  %34 = call i64 @measure_round(i64 1000000, i64 1)
  %35 = call i64 @nrq_time_now_ms()
  call void @nrq_gc_collect()
  %36 = call i64 @nrq_time_now_ms()
  %37 = call i32 @nrq_print_string(ptr @__nrq_str_10, i64 10)
  %38 = sub i64 %36, %35
  %39 = call i32 @nrq_print_int(i64 %38)
  %40 = call i32 @nrq_print_string(ptr @__nrq_str_11, i64 8)
  %41 = call i32 @nrq_print_int(i64 %34)
  %42 = call i32 @nrq_print_string(ptr @__nrq_str_12, i64 10)
  %43 = call i64 @nrq_gc_get_allocated_bytes()
  %44 = call i64 @nrq_gc_get_collected_bytes()
  %45 = call i64 @nrq_gc_get_collection_count()
  %46 = call i64 @nrq_gc_get_live_objects()
  %47 = call i32 @nrq_print_uint(i64 %46)
  br label %49

48:                                               ; preds = %27
  call void @nrq_gc_mutator_leave()
  ret i64 0

49:                                               ; preds = %30
  %50 = load i64, ptr %1, align 8
  %51 = add i64 %50, 1
  store i64 %51, ptr %1, align 8
  %52 = load i64, ptr %2, align 4
  %53 = sub i64 %52, 1
  store i64 %53, ptr %2, align 4
  %54 = icmp sle i64 %53, 0
  br i1 %54, label %55, label %27

55:                                               ; preds = %49
  call void @nrq_gc_safepoint()
  store i64 64, ptr %2, align 4
  br label %27
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind willreturn memory(readwrite, argmem: read, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #4 = { nounwind willreturn }
attributes #5 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
