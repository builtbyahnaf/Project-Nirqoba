; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@nrq_gc_layout_0 = private constant [1 x i64] zeroinitializer, align 8

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_uint(i64) #0

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_live_objects() #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collection_count() #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_collected_bytes() #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_get_allocated_bytes() #1

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() #2

declare i32 @nrq_memory_shared_release(ptr)

declare ptr @nrq_memory_shared_retain(ptr)

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) #3

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_unpin(ptr captures(none)) #1

declare ptr @nrq_memory_shared_allocate_rooted(i64, i64, i64, ptr, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) #3

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) #1

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare ptr @nrq_gc_pin_transfer(ptr) #3

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) #3

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() #1

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() #2

define internal ptr @make_child() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  call void @nrq_gc_mutator_enter()
  %4 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %3, align 8
  call void @nrq_gc_root_register_typed(ptr %3, i64 8, ptr @nrq_gc_layout_0, i64 1)
  %5 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr %3, i64 1, i64 8, ptr null, i64 0)
  store ptr null, ptr %2, align 8
  store ptr %5, ptr %2, align 8
  %6 = load ptr, ptr %2, align 8
  %7 = getelementptr { i64 }, ptr %6, i64 0
  %8 = getelementptr { i64 }, ptr %7, i32 0, i32 0
  store i64 73, ptr %8, align 8
  %9 = load ptr, ptr %2, align 8
  store ptr %9, ptr %1, align 8
  %10 = getelementptr i8, ptr %1, i64 0
  %11 = load ptr, ptr %10, align 8
  %12 = call ptr @nrq_gc_pin_transfer(ptr %11)
  %13 = load ptr, ptr %1, align 8
  call void @nrq_gc_root_frame_end(i64 %4)
  call void @nrq_gc_mutator_leave()
  ret ptr %13
}

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  call void @nrq_gc_mutator_enter()
  %4 = call ptr @nrq_memory_shared_allocate_rooted(i64 16, i64 8, i64 8, ptr @nrq_gc_layout_0, i64 1)
  store ptr %4, ptr %3, align 8
  %5 = call ptr @make_child()
  store ptr %5, ptr %2, align 8
  %6 = getelementptr i8, ptr %2, i64 0
  %7 = load ptr, ptr %6, align 8
  call void @nrq_gc_unpin(ptr %7)
  %8 = load ptr, ptr %3, align 8
  %9 = getelementptr { ptr }, ptr %8, i64 0
  %10 = getelementptr { ptr }, ptr %9, i32 0, i32 0
  call void @nrq_gc_root_store(ptr %10, ptr %5)
  %11 = load ptr, ptr %3, align 8
  %12 = call ptr @nrq_memory_shared_retain(ptr %11)
  store ptr %12, ptr %1, align 8
  %13 = load ptr, ptr %1, align 8
  store ptr null, ptr %1, align 8
  %14 = call i32 @nrq_memory_shared_release(ptr %13)
  call void @nrq_gc_collect()
  %15 = load ptr, ptr %3, align 8
  %16 = getelementptr { ptr }, ptr %15, i64 0
  %17 = load { ptr }, ptr %16, align 8
  %18 = extractvalue { ptr } %17, 0
  %19 = getelementptr { i64 }, ptr %18, i64 0
  %20 = load { i64 }, ptr %19, align 8
  %21 = extractvalue { i64 } %20, 0
  %22 = call i32 @nrq_print_int(i64 %21)
  %23 = load ptr, ptr %3, align 8
  store ptr null, ptr %3, align 8
  %24 = call i32 @nrq_memory_shared_release(ptr %23)
  call void @nrq_gc_collect()
  %25 = call i64 @nrq_gc_get_allocated_bytes()
  %26 = insertvalue { i64, i64, i64, i64 } undef, i64 %25, 0
  %27 = call i64 @nrq_gc_get_collected_bytes()
  %28 = insertvalue { i64, i64, i64, i64 } %26, i64 %27, 1
  %29 = call i64 @nrq_gc_get_collection_count()
  %30 = insertvalue { i64, i64, i64, i64 } %28, i64 %29, 2
  %31 = call i64 @nrq_gc_get_live_objects()
  %32 = insertvalue { i64, i64, i64, i64 } %30, i64 %31, 3
  %33 = extractvalue { i64, i64, i64, i64 } %32, 3
  %34 = call i32 @nrq_print_uint(i64 %33)
  call void @nrq_gc_mutator_leave()
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #2 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
