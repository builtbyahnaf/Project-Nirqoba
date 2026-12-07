; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

@nrq_alloc_site_0 = private global [8 x i8] zeroinitializer, align 8
@nrq_alloc_site_id_0 = private global i32 0, align 4
@nrq_gc_layout_16 = private constant [1 x i64] [i64 16], align 8

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_leave() #1

; Function Attrs: cold nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) #2

declare void @nrq_array_free(ptr)

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

; Function Attrs: cold nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_copy(ptr, ptr, i64) #3

declare ptr @nrq_gc_allocate_planned(ptr, i64, ptr, i64, ptr, i32)

declare ptr @nrq_array_create(i64, i64, i64)

; Function Attrs: cold nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() #2

; Function Attrs: nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_mutator_enter() #1

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca { i64, ptr, ptr }, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca { ptr, i64, i64 }, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  call void @nrq_gc_mutator_enter()
  %5 = call i64 @nrq_gc_root_frame_begin()
  %6 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %7 = insertvalue { ptr, i64, i64 } undef, ptr %6, 0
  %8 = insertvalue { ptr, i64, i64 } %7, i64 0, 1
  %9 = insertvalue { ptr, i64, i64 } %8, i64 0, 2
  store { ptr, i64, i64 } %9, ptr %4, align 8
  %10 = call ptr @nrq_gc_allocate_planned(ptr %3, i64 32, ptr @nrq_gc_layout_16, i64 1, ptr @nrq_alloc_site_0, i32 8)
  store ptr %10, ptr %2, align 8
  %11 = load ptr, ptr %2, align 8
  store { i64, ptr, ptr } { i64 3, ptr null, ptr null }, ptr %1, align 8
  call void @nrq_gc_root_copy(ptr %11, ptr %1, i64 24)
  %12 = load ptr, ptr %2, align 8
  %13 = load { ptr, i64, i64 }, ptr %4, align 8
  %14 = extractvalue { ptr, i64, i64 } %13, 1
  %15 = extractvalue { ptr, i64, i64 } %13, 2
  %16 = icmp eq i64 %14, %15
  br i1 %16, label %17, label %25

17:                                               ; preds = %0
  %18 = extractvalue { ptr, i64, i64 } %13, 0
  %19 = icmp eq i64 %15, 0
  %20 = mul i64 %15, 2
  %21 = select i1 %19, i64 8, i64 %20
  %22 = call ptr @nrq_array_reallocate(ptr %18, i64 %15, i64 %21, i64 8, i64 8)
  %23 = insertvalue { ptr, i64, i64 } %13, ptr %22, 0
  %24 = insertvalue { ptr, i64, i64 } %23, i64 %21, 2
  store { ptr, i64, i64 } %24, ptr %4, align 8
  br label %25

25:                                               ; preds = %17, %0
  %26 = load { ptr, i64, i64 }, ptr %4, align 8
  %27 = extractvalue { ptr, i64, i64 } %26, 0
  %28 = extractvalue { ptr, i64, i64 } %26, 1
  %29 = getelementptr ptr, ptr %27, i64 %28
  store ptr %12, ptr %29, align 8
  %30 = add i64 %28, 1
  %31 = insertvalue { ptr, i64, i64 } %26, i64 %30, 1
  store { ptr, i64, i64 } %31, ptr %4, align 8
  %32 = load ptr, ptr %2, align 8
  %33 = load { i64, ptr, ptr }, ptr %32, align 8
  %34 = extractvalue { i64, ptr, ptr } %33, 0
  %35 = call i32 @nrq_print_int(i64 %34)
  store ptr null, ptr %2, align 8
  %36 = load { ptr, i64, i64 }, ptr %4, align 8
  %37 = extractvalue { ptr, i64, i64 } %36, 0
  call void @nrq_array_free(ptr %37)
  call void @nrq_gc_root_frame_end(i64 %5)
  call void @nrq_gc_mutator_leave()
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #2 = { cold nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #3 = { cold nounwind memory(readwrite, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
