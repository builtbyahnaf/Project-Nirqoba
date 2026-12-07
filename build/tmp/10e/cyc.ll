; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

@nrq_alloc_site_0 = private global [8 x i8] zeroinitializer, align 8
@nrq_alloc_site_id_0 = private global i32 0, align 4

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

declare void @nrq_array_free(ptr)

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_gc_allocate_planned(ptr, i64, ptr, i64, ptr, i32)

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
  %8 = call ptr @nrq_gc_allocate_planned(ptr %2, i64 32, ptr null, i64 0, ptr @nrq_alloc_site_0, i32 0)
  store ptr %8, ptr %1, align 8
  %9 = load ptr, ptr %1, align 8
  store { i64, ptr } { i64 7, ptr null }, ptr %9, align 8
  %10 = load ptr, ptr %1, align 8
  %11 = load { ptr, i64, i64 }, ptr %3, align 8
  %12 = extractvalue { ptr, i64, i64 } %11, 1
  %13 = extractvalue { ptr, i64, i64 } %11, 2
  %14 = icmp eq i64 %12, %13
  br i1 %14, label %15, label %23

15:                                               ; preds = %0
  %16 = extractvalue { ptr, i64, i64 } %11, 0
  %17 = icmp eq i64 %13, 0
  %18 = mul i64 %13, 2
  %19 = select i1 %17, i64 8, i64 %18
  %20 = call ptr @nrq_array_reallocate(ptr %16, i64 %13, i64 %19, i64 8, i64 8)
  %21 = insertvalue { ptr, i64, i64 } %11, ptr %20, 0
  %22 = insertvalue { ptr, i64, i64 } %21, i64 %19, 2
  store { ptr, i64, i64 } %22, ptr %3, align 8
  br label %23

23:                                               ; preds = %15, %0
  %24 = load { ptr, i64, i64 }, ptr %3, align 8
  %25 = extractvalue { ptr, i64, i64 } %24, 0
  %26 = extractvalue { ptr, i64, i64 } %24, 1
  %27 = getelementptr ptr, ptr %25, i64 %26
  store ptr %10, ptr %27, align 8
  %28 = add i64 %26, 1
  %29 = insertvalue { ptr, i64, i64 } %24, i64 %28, 1
  store { ptr, i64, i64 } %29, ptr %3, align 8
  %30 = load ptr, ptr %1, align 8
  %31 = load { i64, ptr }, ptr %30, align 8
  %32 = extractvalue { i64, ptr } %31, 0
  %33 = call i32 @nrq_print_int(i64 %32)
  %34 = load { ptr, i64, i64 }, ptr %3, align 8
  %35 = extractvalue { ptr, i64, i64 } %34, 1
  %36 = call i32 @nrq_print_int(i64 %35)
  store ptr null, ptr %1, align 8
  %37 = load { ptr, i64, i64 }, ptr %3, align 8
  %38 = extractvalue { ptr, i64, i64 } %37, 0
  call void @nrq_array_free(ptr %38)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
