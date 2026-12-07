DEBUG field store: target=owned_ptr<int> slot=owned_ptr<int> live=0 ownedPtr=1
DEBUG field store: target=int slot=int live=1 ownedPtr=0
DEBUG field store: target=int slot=int live=1 ownedPtr=0
DEBUG field store: target=owned_ptr<int> slot=owned_ptr<int> live=1 ownedPtr=1
DEBUG field store: target=int slot=int live=1 ownedPtr=0
; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"
target datalayout = "e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-pc-windows-msvc"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare void @nrq_memory_deallocate_checked(ptr)

; Function Attrs: nounwind
declare noalias align 8 ptr @nrq_memory_allocate(i64, i64) #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  call void @nrq_runtime_abi_v1_production()
  %1 = call ptr @nrq_memory_allocate(i64 24, i64 8)
  %2 = call ptr @nrq_memory_allocate(i64 16, i64 8)
  %3 = getelementptr { ptr, i64, i64 }, ptr %1, i64 0
  %4 = getelementptr { ptr, i64, i64 }, ptr %3, i32 0, i32 0
  store ptr %2, ptr %4, align 8
  %5 = getelementptr { ptr, i64, i64 }, ptr %1, i64 0
  %6 = getelementptr { ptr, i64, i64 }, ptr %5, i32 0, i32 1
  store i64 2, ptr %6, align 8
  %7 = getelementptr { ptr, i64, i64 }, ptr %1, i64 0
  %8 = getelementptr { ptr, i64, i64 }, ptr %7, i32 0, i32 2
  store i64 2, ptr %8, align 8
  call void @realloc4.fill__int(ptr %1, i64 0, i64 4)
  call void @realloc4.fill__int(ptr %1, i64 1, i64 7)
  call void @realloc4.regrow__int(ptr %1)
  %9 = getelementptr { ptr, i64, i64 }, ptr %1, i64 0
  %10 = load { ptr, i64, i64 }, ptr %9, align 8
  %11 = extractvalue { ptr, i64, i64 } %10, 2
  %12 = call i32 @nrq_print_int(i64 %11)
  %13 = call i64 @realloc4.read__int(ptr %1, i64 0)
  %14 = call i32 @nrq_print_int(i64 %13)
  %15 = call i64 @realloc4.read__int(ptr %1, i64 1)
  %16 = call i32 @nrq_print_int(i64 %15)
  call void @nrq_drop_payload_Buffer_int_(ptr %1)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

; Function Attrs: memory(argmem: readwrite)
define internal void @realloc4.fill__int(ptr noalias captures(none) %0, i64 %1, i64 %2) #2 {
  %4 = getelementptr { ptr, i64, i64 }, ptr %0, i64 0
  %5 = load { ptr, i64, i64 }, ptr %4, align 8
  %6 = extractvalue { ptr, i64, i64 } %5, 0
  %7 = getelementptr i64, ptr %6, i64 %1
  store i64 %2, ptr %7, align 8
  ret void
}

define internal void @realloc4.regrow__int(ptr noalias %0) {
  %2 = alloca i64, i64 1, align 8
  %3 = getelementptr { ptr, i64, i64 }, ptr %0, i64 0
  %4 = load { ptr, i64, i64 }, ptr %3, align 8
  %5 = extractvalue { ptr, i64, i64 } %4, 2
  %6 = mul i64 %5, 2
  %7 = mul i64 8, %6
  %8 = call ptr @nrq_memory_allocate(i64 %7, i64 8)
  store i64 0, ptr %2, align 8
  br label %9

9:                                                ; preds = %15, %1
  %10 = load i64, ptr %2, align 8
  %11 = getelementptr { ptr, i64, i64 }, ptr %0, i64 0
  %12 = load { ptr, i64, i64 }, ptr %11, align 8
  %13 = extractvalue { ptr, i64, i64 } %12, 1
  %14 = icmp slt i64 %10, %13
  br i1 %14, label %15, label %26

15:                                               ; preds = %9
  %16 = getelementptr { ptr, i64, i64 }, ptr %0, i64 0
  %17 = load { ptr, i64, i64 }, ptr %16, align 8
  %18 = extractvalue { ptr, i64, i64 } %17, 0
  %19 = load i64, ptr %2, align 8
  %20 = getelementptr i64, ptr %18, i64 %19
  %21 = load i64, ptr %20, align 8
  %22 = load i64, ptr %2, align 8
  %23 = getelementptr i64, ptr %8, i64 %22
  store i64 %21, ptr %23, align 8
  %24 = load i64, ptr %2, align 8
  %25 = add i64 %24, 1
  store i64 %25, ptr %2, align 8
  br label %9

26:                                               ; preds = %9
  %27 = getelementptr { ptr, i64, i64 }, ptr %0, i64 0
  %28 = getelementptr { ptr, i64, i64 }, ptr %27, i32 0, i32 0
  %29 = load ptr, ptr %28, align 8
  call void @nrq_memory_deallocate_checked(ptr %29)
  store ptr %8, ptr %28, align 8
  %30 = getelementptr { ptr, i64, i64 }, ptr %0, i64 0
  %31 = getelementptr { ptr, i64, i64 }, ptr %30, i32 0, i32 2
  store i64 %6, ptr %31, align 8
  call void @nrq_memory_deallocate_checked(ptr %8)
  ret void
}

; Function Attrs: memory(argmem: read)
define internal i64 @realloc4.read__int(ptr readonly captures(none) %0, i64 %1) #3 {
  %3 = getelementptr { ptr, i64, i64 }, ptr %0, i64 0
  %4 = load { ptr, i64, i64 }, ptr %3, align 8
  %5 = extractvalue { ptr, i64, i64 } %4, 0
  %6 = getelementptr i64, ptr %5, i64 %1
  %7 = load i64, ptr %6, align 8
  ret i64 %7
}

define internal void @nrq_drop_payload_Buffer_int_(ptr %0) {
  %2 = icmp eq ptr %0, null
  br i1 %2, label %6, label %3

3:                                                ; preds = %1
  %4 = getelementptr { ptr, i64, i64 }, ptr %0, i32 0, i32 0
  %5 = load ptr, ptr %4, align 8
  call void @nrq_memory_deallocate_checked(ptr %5)
  call void @nrq_memory_deallocate_checked(ptr %0)
  br label %6

6:                                                ; preds = %3, %1
  ret void
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind }
attributes #2 = { memory(argmem: readwrite) }
attributes #3 = { memory(argmem: read) }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6}

!0 = !{i32 2, !"Debug Info Version", i32 3}
!1 = !{i32 1, !"nrqoba.target.profile", !"portable"}
!2 = !{i32 1, !"nrqoba.target.triple", !"x86_64-pc-windows-msvc"}
!3 = !{i32 1, !"nrqoba.target.cpu", !"generic"}
!4 = !{i32 1, !"nrqoba.target.features", !""}
!5 = !{i32 1, !"nrqoba.ipo.mode", !"standard"}
!6 = !{i32 1, !"nrqoba.ipo.strategy", !"whole-program"}
