; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

@nrq_alloc_site_0 = private global [8 x i8] zeroinitializer, align 8
@nrq_alloc_site_id_0 = private global i32 0, align 4
@nrq_gc_layout_0 = private constant [1 x i64] zeroinitializer, align 8

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare void @nrq_array_free(ptr)

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

; Function Attrs: cold nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) #1

declare ptr @nrq_gc_allocate_planned(ptr, i64, ptr, i64, ptr, i32)

; Function Attrs: cold nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) #2

; Function Attrs: cold nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() #1

declare ptr @nrq_array_create(i64, i64, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca { ptr, i64, i64 }, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %4 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %5 = insertvalue { ptr, i64, i64 } undef, ptr %4, 0
  %6 = insertvalue { ptr, i64, i64 } %5, i64 0, 1
  %7 = insertvalue { ptr, i64, i64 } %6, i64 0, 2
  store { ptr, i64, i64 } %7, ptr %3, align 8
  store ptr null, ptr %2, align 8
  %8 = call i64 @nrq_gc_root_frame_begin()
  call void @nrq_gc_root_register_typed(ptr %2, i64 8, ptr @nrq_gc_layout_0, i64 1)
  %9 = call ptr @nrq_gc_allocate_planned(ptr %2, i64 32, ptr null, i64 0, ptr @nrq_alloc_site_0, i32 0)
  call void @nrq_gc_root_frame_end(i64 %8)
  store ptr %9, ptr %1, align 8
  %10 = load ptr, ptr %1, align 8
  store { i64, ptr } { i64 7, ptr null }, ptr %10, align 8
  %11 = load ptr, ptr %1, align 8
  %12 = load { ptr, i64, i64 }, ptr %3, align 8
  %13 = extractvalue { ptr, i64, i64 } %12, 1
  %14 = extractvalue { ptr, i64, i64 } %12, 2
  %15 = icmp eq i64 %13, %14
  br i1 %15, label %16, label %24

16:                                               ; preds = %0
  %17 = extractvalue { ptr, i64, i64 } %12, 0
  %18 = icmp eq i64 %14, 0
  %19 = mul i64 %14, 2
  %20 = select i1 %18, i64 8, i64 %19
  %21 = call ptr @nrq_array_reallocate(ptr %17, i64 %14, i64 %20, i64 8, i64 8)
  %22 = insertvalue { ptr, i64, i64 } %12, ptr %21, 0
  %23 = insertvalue { ptr, i64, i64 } %22, i64 %20, 2
  store { ptr, i64, i64 } %23, ptr %3, align 8
  br label %24

24:                                               ; preds = %16, %0
  %25 = load { ptr, i64, i64 }, ptr %3, align 8
  %26 = extractvalue { ptr, i64, i64 } %25, 0
  %27 = extractvalue { ptr, i64, i64 } %25, 1
  %28 = getelementptr ptr, ptr %26, i64 %27
  store ptr %11, ptr %28, align 8
  %29 = add i64 %27, 1
  %30 = insertvalue { ptr, i64, i64 } %25, i64 %29, 1
  store { ptr, i64, i64 } %30, ptr %3, align 8
  %31 = load ptr, ptr %1, align 8
  %32 = load { i64, ptr }, ptr %31, align 8
  %33 = extractvalue { i64, ptr } %32, 0
  %34 = call i32 @nrq_print_int(i64 %33)
  %35 = load { ptr, i64, i64 }, ptr %3, align 8
  %36 = extractvalue { ptr, i64, i64 } %35, 1
  %37 = call i32 @nrq_print_int(i64 %36)
  store ptr null, ptr %1, align 8
  %38 = load { ptr, i64, i64 }, ptr %3, align 8
  %39 = extractvalue { ptr, i64, i64 } %38, 0
  call void @nrq_array_free(ptr %39)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { cold nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #2 = { cold nounwind memory(readwrite, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
