; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

@nrq_gc_layout_0 = private constant [1 x i64] zeroinitializer, align 8
@nrq_gc_layout_8 = private constant [1 x i64] [i64 8], align 8

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_store(ptr, ptr) #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_unpin(ptr captures(none)) #2

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_collect() #3

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) #1

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() #3

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) #2

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare ptr @nrq_gc_pin_transfer(ptr) #1

; Function Attrs: nounwind memory(readwrite, errnomem: none, target_mem: none)
declare noalias ptr @nrq_gc_allocate_array_typed_rooted(ptr, i64, i64, ptr, i64) #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() #2

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() #3

define internal ptr @make_child() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  call void @nrq_gc_mutator_enter()
  %4 = call i64 @nrq_gc_root_frame_begin()
  store ptr null, ptr %3, align 8
  call void @nrq_gc_root_register_typed(ptr %3, i64 8, ptr @nrq_gc_layout_0, i64 1)
  %5 = call ptr @nrq_gc_allocate_array_typed_rooted(ptr %3, i64 1, i64 16, ptr @nrq_gc_layout_8, i64 1)
  store ptr null, ptr %2, align 8
  store ptr %5, ptr %2, align 8
  %6 = load ptr, ptr %2, align 8
  %7 = getelementptr { i64, ptr }, ptr %6, i64 0
  %8 = getelementptr { i64, ptr }, ptr %7, i32 0, i32 0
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

; Function Attrs: memory(readwrite, argmem: none, errnomem: none, target_mem: none)
define internal i64 @collect_now() #4 {
  call void @nrq_gc_collect()
  ret i64 0
}

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca [64 x i8], i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  call void @nrq_gc_mutator_enter()
  %4 = call i64 @nrq_gc_root_frame_begin()
  %5 = getelementptr [64 x i8], ptr %3, i32 0, i32 0
  call void @nrq_gc_root_register_typed(ptr %5, i64 16, ptr @nrq_gc_layout_8, i64 1)
  store ptr %5, ptr %2, align 8
  %6 = call ptr @make_child()
  store ptr %6, ptr %1, align 8
  %7 = getelementptr i8, ptr %1, i64 0
  %8 = load ptr, ptr %7, align 8
  call void @nrq_gc_unpin(ptr %8)
  %9 = load ptr, ptr %2, align 8
  %10 = getelementptr { i64, ptr }, ptr %9, i64 0
  %11 = getelementptr { i64, ptr }, ptr %10, i32 0, i32 1
  call void @nrq_gc_root_store(ptr %11, ptr %6)
  %12 = call i64 @collect_now()
  %13 = load ptr, ptr %2, align 8
  %14 = getelementptr { i64, ptr }, ptr %13, i64 0
  %15 = load { i64, ptr }, ptr %14, align 8
  %16 = extractvalue { i64, ptr } %15, 1
  %17 = getelementptr { i64, ptr }, ptr %16, i64 0
  %18 = load { i64, ptr }, ptr %17, align 8
  %19 = extractvalue { i64, ptr } %18, 0
  %20 = call i32 @nrq_print_int(i64 %19)
  %21 = load ptr, ptr %2, align 8
  store ptr null, ptr %2, align 8
  call void @nrq_gc_root_frame_end(i64 %4)
  call void @nrq_gc_mutator_leave()
  call void @nrq_runtime_shutdown()
  ret i64 %12
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind memory(readwrite, errnomem: none, target_mem: none) }
attributes #2 = { nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #4 = { memory(readwrite, argmem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
