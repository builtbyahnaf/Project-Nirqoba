; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

@nrq_gc_layout_8_16 = private constant [2 x i64] [i64 8, i64 16], align 8
@nrq_alloc_site_0 = private global [8 x i8] zeroinitializer, align 8
@nrq_alloc_site_id_0 = private global i32 0, align 4
@nrq_gc_layout_0 = private constant [1 x i64] zeroinitializer, align 8

declare void @nrq_runtime_shutdown()

declare void @nrq_array_free(ptr)

declare i32 @nrq_memory_shared_release(ptr)

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_memory_shared_retain(ptr)

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_shared_allocate(i64, i64) #0

; Function Attrs: cold nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare void @nrq_gc_root_frame_end(i64) #1

declare void @nrq_gc_register_shared_fields(ptr, ptr, i64)

declare ptr @nrq_gc_allocate_planned(ptr, i64, ptr, i64, ptr, i32)

; Function Attrs: cold nounwind memory(readwrite, errnomem: none, target_mem: none)
declare void @nrq_gc_root_register_typed(ptr, i64, ptr captures(none), i64) #2

; Function Attrs: cold nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none)
declare i64 @nrq_gc_root_frame_begin() #1

declare ptr @nrq_array_create(i64, i64, i64)

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #3

define i64 @main() {
  %1 = alloca ptr, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca ptr, i64 1, align 8
  %4 = alloca { ptr, i64, i64 }, i64 1, align 8
  call void @nrq_runtime_abi_v1_production()
  %5 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %6 = insertvalue { ptr, i64, i64 } undef, ptr %5, 0
  %7 = insertvalue { ptr, i64, i64 } %6, i64 0, 1
  %8 = insertvalue { ptr, i64, i64 } %7, i64 0, 2
  store { ptr, i64, i64 } %8, ptr %4, align 8
  store ptr null, ptr %3, align 8
  %9 = call i64 @nrq_gc_root_frame_begin()
  call void @nrq_gc_root_register_typed(ptr %3, i64 8, ptr @nrq_gc_layout_0, i64 1)
  %10 = call ptr @nrq_gc_allocate_planned(ptr %3, i64 16, ptr null, i64 0, ptr @nrq_alloc_site_0, i32 0)
  call void @nrq_gc_register_shared_fields(ptr %10, ptr @nrq_gc_layout_8_16, i64 2)
  call void @nrq_gc_root_frame_end(i64 %9)
  store ptr %10, ptr %2, align 8
  %11 = load ptr, ptr %2, align 8
  store { i64, ptr, ptr } { i64 1, ptr null, ptr null }, ptr %11, align 8
  %12 = call ptr @nrq_memory_shared_allocate(i64 4, i64 8)
  store ptr %12, ptr %1, align 8
  %13 = load ptr, ptr %1, align 8
  %14 = load ptr, ptr %2, align 8
  %15 = getelementptr { i64, ptr, ptr }, ptr %14, i32 0, i32 2
  %16 = call ptr @nrq_memory_shared_retain(ptr %13)
  store ptr %13, ptr %15, align 8
  %17 = load ptr, ptr %2, align 8
  %18 = load { ptr, i64, i64 }, ptr %4, align 8
  %19 = extractvalue { ptr, i64, i64 } %18, 1
  %20 = extractvalue { ptr, i64, i64 } %18, 2
  %21 = icmp eq i64 %19, %20
  br i1 %21, label %22, label %30

22:                                               ; preds = %0
  %23 = extractvalue { ptr, i64, i64 } %18, 0
  %24 = icmp eq i64 %20, 0
  %25 = mul i64 %20, 2
  %26 = select i1 %24, i64 8, i64 %25
  %27 = call ptr @nrq_array_reallocate(ptr %23, i64 %20, i64 %26, i64 8, i64 8)
  %28 = insertvalue { ptr, i64, i64 } %18, ptr %27, 0
  %29 = insertvalue { ptr, i64, i64 } %28, i64 %26, 2
  store { ptr, i64, i64 } %29, ptr %4, align 8
  br label %30

30:                                               ; preds = %22, %0
  %31 = load { ptr, i64, i64 }, ptr %4, align 8
  %32 = extractvalue { ptr, i64, i64 } %31, 0
  %33 = extractvalue { ptr, i64, i64 } %31, 1
  %34 = getelementptr ptr, ptr %32, i64 %33
  store ptr %17, ptr %34, align 8
  %35 = add i64 %33, 1
  %36 = insertvalue { ptr, i64, i64 } %31, i64 %35, 1
  store { ptr, i64, i64 } %36, ptr %4, align 8
  %37 = load ptr, ptr %1, align 8
  %38 = call i32 @nrq_memory_shared_release(ptr %37)
  store ptr null, ptr %1, align 8
  store ptr null, ptr %2, align 8
  %39 = load { ptr, i64, i64 }, ptr %4, align 8
  %40 = extractvalue { ptr, i64, i64 } %39, 0
  call void @nrq_array_free(ptr %40)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind }
attributes #1 = { cold nounwind willreturn memory(readwrite, argmem: none, errnomem: none, target_mem: none) }
attributes #2 = { cold nounwind memory(readwrite, errnomem: none, target_mem: none) }
attributes #3 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
