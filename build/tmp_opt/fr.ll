; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

@nrq_gc_roots_4_8_1_0_8_1_0_8_1_0_16_2_0_8 = private constant [14 x i64] [i64 4, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0, i64 16, i64 2, i64 0, i64 8], align 8

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_gc_root_register_frame(ptr, i64, ptr)

; Function Attrs: nounwind
declare void @nrq_gc_mutator_leave() #1

; Function Attrs: nounwind willreturn
declare void @nrq_gc_root_frame_end(i64) #2

; Function Attrs: nounwind
declare void @nrq_gc_collect() #1

; Function Attrs: nounwind
declare void @nrq_gc_root_copy(ptr, ptr, i64) #1

; Function Attrs: nounwind
declare void @nrq_gc_root_store(ptr, ptr) #1

; Function Attrs: nounwind
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) #1

; Function Attrs: nounwind willreturn
declare i64 @nrq_gc_root_frame_begin() #2

; Function Attrs: nounwind
declare void @nrq_gc_mutator_enter() #1

define internal i64 @combine(i64 %0) {
  %2 = alloca [4 x ptr], i64 1, align 8
  %3 = alloca { ptr, ptr }, i64 1, align 8
  %4 = alloca { ptr, ptr }, i64 1, align 8
  %5 = alloca ptr, i64 1, align 8
  %6 = alloca ptr, i64 1, align 8
  %7 = alloca ptr, i64 1, align 8
  %8 = alloca ptr, i64 1, align 8
  call void @nrq_gc_mutator_enter()
  %9 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %8, align 8
  store ptr null, ptr %7, align 8
  store ptr null, ptr %6, align 8
  store { ptr, ptr } zeroinitializer, ptr %4, align 8
  %10 = getelementptr [4 x ptr], ptr %2, i32 0, i32 0
  store ptr %8, ptr %10, align 8
  %11 = getelementptr [4 x ptr], ptr %2, i32 0, i32 1
  store ptr %7, ptr %11, align 8
  %12 = getelementptr [4 x ptr], ptr %2, i32 0, i32 2
  store ptr %6, ptr %12, align 8
  %13 = getelementptr [4 x ptr], ptr %2, i32 0, i32 3
  store ptr %4, ptr %13, align 8
  call void @nrq_gc_root_register_frame(ptr %2, i64 4, ptr @nrq_gc_roots_4_8_1_0_8_1_0_8_1_0_16_2_0_8)
  %14 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr %8, i64 1, i64 8, ptr null, i64 0)
  store ptr null, ptr %7, align 8
  call void @nrq_gc_root_store(ptr %7, ptr %14)
  %15 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr %6, i64 1, i64 8, ptr null, i64 0)
  store ptr null, ptr %5, align 8
  store ptr %15, ptr %5, align 8
  %16 = load ptr, ptr %7, align 8
  %17 = getelementptr { i64 }, ptr %16, i32 0, i32 0
  store i64 %0, ptr %17, align 8
  %18 = mul i64 %0, 2
  %19 = load ptr, ptr %5, align 8
  %20 = getelementptr { i64 }, ptr %19, i32 0, i32 0
  store i64 %18, ptr %20, align 8
  %21 = load ptr, ptr %7, align 8
  %22 = load ptr, ptr %5, align 8
  %23 = insertvalue { ptr, ptr } undef, ptr %21, 0
  %24 = insertvalue { ptr, ptr } %23, ptr %22, 1
  store { ptr, ptr } zeroinitializer, ptr %4, align 8
  store { ptr, ptr } %24, ptr %3, align 8
  call void @nrq_gc_root_copy(ptr %4, ptr %3, i64 16)
  call void @nrq_gc_collect()
  %25 = load { ptr, ptr }, ptr %4, align 8
  %26 = extractvalue { ptr, ptr } %25, 0
  %27 = load { i64 }, ptr %26, align 8
  %28 = extractvalue { i64 } %27, 0
  %29 = extractvalue { ptr, ptr } %25, 1
  %30 = load { i64 }, ptr %29, align 8
  %31 = extractvalue { i64 } %30, 0
  %32 = add i64 %28, %31
  call void @nrq_gc_root_frame_end(i64 %9)
  call void @nrq_gc_mutator_leave()
  ret i64 %32
}

define i64 @main() {
  %1 = call i64 @combine(i64 7)
  %2 = call i32 @nrq_print_int(i64 %1)
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }
attributes #2 = { nounwind willreturn }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
