; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

@nrq_gc_roots_2_8_1_0_8_1_0 = private constant [7 x i64] [i64 2, i64 8, i64 1, i64 0, i64 8, i64 1, i64 0], align 8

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
declare void @nrq_gc_root_store(ptr, ptr) #1

; Function Attrs: nounwind
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) #1

; Function Attrs: nounwind willreturn
declare i64 @nrq_gc_root_frame_begin() #2

; Function Attrs: nounwind
declare void @nrq_gc_mutator_enter() #1

define internal i64 @inner(i64 %0) {
  %2 = alloca [2 x ptr], i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %4, align 8
  store ptr null, ptr %3, align 8
  %6 = getelementptr [2 x ptr], ptr %2, i32 0, i32 0
  store ptr %4, ptr %6, align 8
  %7 = getelementptr [2 x ptr], ptr %2, i32 0, i32 1
  store ptr %3, ptr %7, align 8
  call void @nrq_gc_root_register_frame(ptr %2, i64 2, ptr @nrq_gc_roots_2_8_1_0_8_1_0)
  %8 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr %4, i64 1, i64 8, ptr null, i64 0)
  store ptr null, ptr %3, align 8
  call void @nrq_gc_root_store(ptr %3, ptr %8)
  %9 = getelementptr { i64 }, ptr %8, i32 0, i32 0
  store i64 %0, ptr %9, align 8
  call void @nrq_gc_collect()
  %10 = load ptr, ptr %3, align 8
  %11 = load { i64 }, ptr %10, align 8
  %12 = extractvalue { i64 } %11, 0
  call void @nrq_gc_root_frame_end(i64 %5)
  ret i64 %12
}

define internal i64 @middle(ptr %0, i64 %1) {
  %3 = alloca ptr, i64 1, align 8
  store ptr null, ptr %3, align 8
  store ptr %0, ptr %3, align 8
  %4 = load ptr, ptr %3, align 8
  %5 = load { i64 }, ptr %4, align 8
  %6 = extractvalue { i64 } %5, 0
  %7 = add i64 %1, %6
  %8 = call i64 @inner(i64 %7)
  ret i64 %8
}

define i64 @main() {
  %1 = alloca [2 x ptr], i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  call void @nrq_gc_mutator_enter()
  %4 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %3, align 8
  store ptr null, ptr %2, align 8
  %5 = getelementptr [2 x ptr], ptr %1, i32 0, i32 0
  store ptr %3, ptr %5, align 8
  %6 = getelementptr [2 x ptr], ptr %1, i32 0, i32 1
  store ptr %2, ptr %6, align 8
  call void @nrq_gc_root_register_frame(ptr %1, i64 2, ptr @nrq_gc_roots_2_8_1_0_8_1_0)
  %7 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr %3, i64 1, i64 8, ptr null, i64 0)
  store ptr null, ptr %2, align 8
  call void @nrq_gc_root_store(ptr %2, ptr %7)
  %8 = getelementptr { i64 }, ptr %7, i32 0, i32 0
  store i64 5, ptr %8, align 8
  %9 = load ptr, ptr %2, align 8
  %10 = call i64 @middle(ptr %9, i64 1)
  %11 = call i32 @nrq_print_int(i64 %10)
  call void @nrq_gc_root_frame_end(i64 %4)
  call void @nrq_gc_mutator_leave()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }
attributes #2 = { nounwind willreturn }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
