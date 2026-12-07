; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) local_unnamed_addr #0

declare void @nrq_runtime_shutdown() local_unnamed_addr

declare i32 @nrq_arena_destroy(ptr) local_unnamed_addr

declare i32 @nrq_arena_reset(ptr) local_unnamed_addr

declare ptr @nrq_arena_allocate(ptr, i64, i64) local_unnamed_addr

declare ptr @nrq_allocator_create(i32, i64) local_unnamed_addr

; Function Attrs: mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() local_unnamed_addr #0

define noundef i64 @main() local_unnamed_addr {
  tail call void @nrq_runtime_abi_v1_production()
  %1 = tail call ptr @nrq_allocator_create(i32 2, i64 1024)
  %2 = tail call ptr @nrq_arena_allocate(ptr %1, i64 128, i64 8)
  store i64 0, ptr %2, align 8
  %3 = getelementptr i8, ptr %2, i64 8
  store i64 1, ptr %3, align 8
  %4 = getelementptr i8, ptr %2, i64 16
  store i64 2, ptr %4, align 8
  %5 = getelementptr i8, ptr %2, i64 24
  store i64 3, ptr %5, align 8
  %6 = getelementptr i8, ptr %2, i64 32
  store i64 4, ptr %6, align 8
  %7 = getelementptr i8, ptr %2, i64 40
  store i64 5, ptr %7, align 8
  %8 = getelementptr i8, ptr %2, i64 48
  store i64 6, ptr %8, align 8
  %9 = getelementptr i8, ptr %2, i64 56
  store i64 7, ptr %9, align 8
  %10 = getelementptr i8, ptr %2, i64 64
  store i64 8, ptr %10, align 8
  %11 = getelementptr i8, ptr %2, i64 72
  store i64 9, ptr %11, align 8
  %12 = getelementptr i8, ptr %2, i64 80
  store i64 10, ptr %12, align 8
  %13 = getelementptr i8, ptr %2, i64 88
  store i64 11, ptr %13, align 8
  %14 = getelementptr i8, ptr %2, i64 96
  store i64 12, ptr %14, align 8
  %15 = getelementptr i8, ptr %2, i64 104
  store i64 13, ptr %15, align 8
  %16 = getelementptr i8, ptr %2, i64 112
  store i64 14, ptr %16, align 8
  %17 = getelementptr i8, ptr %2, i64 120
  store i64 15, ptr %17, align 8
  %18 = getelementptr i8, ptr %2, i64 128
  store i64 16, ptr %18, align 8
  %19 = getelementptr i8, ptr %2, i64 136
  store i64 17, ptr %19, align 8
  %20 = getelementptr i8, ptr %2, i64 144
  store i64 18, ptr %20, align 8
  %21 = getelementptr i8, ptr %2, i64 152
  store i64 19, ptr %21, align 8
  %22 = getelementptr i8, ptr %2, i64 160
  store i64 20, ptr %22, align 8
  %23 = getelementptr i8, ptr %2, i64 168
  store i64 21, ptr %23, align 8
  %24 = getelementptr i8, ptr %2, i64 176
  store i64 22, ptr %24, align 8
  %25 = getelementptr i8, ptr %2, i64 184
  store i64 23, ptr %25, align 8
  %26 = getelementptr i8, ptr %2, i64 192
  store i64 24, ptr %26, align 8
  %27 = getelementptr i8, ptr %2, i64 200
  store i64 25, ptr %27, align 8
  %28 = getelementptr i8, ptr %2, i64 208
  store i64 26, ptr %28, align 8
  %29 = getelementptr i8, ptr %2, i64 216
  store i64 27, ptr %29, align 8
  %30 = getelementptr i8, ptr %2, i64 224
  store i64 28, ptr %30, align 8
  %31 = getelementptr i8, ptr %2, i64 232
  store i64 29, ptr %31, align 8
  %32 = getelementptr i8, ptr %2, i64 240
  store i64 30, ptr %32, align 8
  %33 = getelementptr i8, ptr %2, i64 248
  store i64 31, ptr %33, align 8
  %34 = tail call i32 @nrq_print_int(i64 31)
  %35 = tail call i32 @nrq_arena_reset(ptr %1)
  %36 = tail call ptr @nrq_arena_allocate(ptr %1, i64 128, i64 8)
  store i64 77, ptr %36, align 8
  %37 = tail call i32 @nrq_print_int(i64 77)
  %38 = tail call i32 @nrq_arena_destroy(ptr %1)
  tail call void @nrq_runtime_shutdown()
  ret i64 42
}

attributes #0 = { mustprogress nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
