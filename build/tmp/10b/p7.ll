; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_cdmm_arena_destroy(ptr)

declare i32 @nrq_array_live_count()

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

declare i32 @nrq_cdmm_arena_register_teardown(ptr, ptr, ptr)

declare noalias align 8 ptr @nrq_cdmm_arena_allocate(ptr, i64, i64)

declare ptr @nrq_cdmm_arena_create(i64, i64)

define internal i64 @fill() {
  %1 = alloca { ptr, i64, i64 }, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca { ptr, i64, i64 }, i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = alloca { ptr, i64, i64 }, i64 1, align 8
  %6 = alloca ptr, i64 1, align 8
  %7 = call ptr @nrq_cdmm_arena_create(i64 4096, i64 0)
  store ptr %7, ptr %6, align 8
  %8 = load ptr, ptr %6, align 8
  %9 = call ptr @nrq_cdmm_arena_allocate(ptr %8, i64 8192, i64 8)
  %10 = getelementptr { { ptr, i64, i64 } }, ptr %9, i32 0, i32 0
  %11 = ptrtoint ptr %10 to i64
  %12 = or i64 %11, 3
  %13 = inttoptr i64 %12 to ptr
  %14 = call i32 @nrq_cdmm_arena_register_teardown(ptr %8, ptr %9, ptr %13)
  %15 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %16 = insertvalue { ptr, i64, i64 } undef, ptr %15, 0
  %17 = insertvalue { ptr, i64, i64 } %16, i64 0, 1
  %18 = insertvalue { ptr, i64, i64 } %17, i64 0, 2
  store { ptr, i64, i64 } %18, ptr %5, align 8
  %19 = load { ptr, i64, i64 }, ptr %5, align 8
  %20 = extractvalue { ptr, i64, i64 } %19, 1
  %21 = extractvalue { ptr, i64, i64 } %19, 2
  %22 = icmp eq i64 %20, %21
  br i1 %22, label %23, label %31

23:                                               ; preds = %0
  %24 = extractvalue { ptr, i64, i64 } %19, 0
  %25 = icmp eq i64 %21, 0
  %26 = mul i64 %21, 2
  %27 = select i1 %25, i64 8, i64 %26
  %28 = call ptr @nrq_array_reallocate(ptr %24, i64 %21, i64 %27, i64 8, i64 8)
  %29 = insertvalue { ptr, i64, i64 } %19, ptr %28, 0
  %30 = insertvalue { ptr, i64, i64 } %29, i64 %27, 2
  store { ptr, i64, i64 } %30, ptr %5, align 8
  br label %31

31:                                               ; preds = %23, %0
  %32 = load { ptr, i64, i64 }, ptr %5, align 8
  %33 = extractvalue { ptr, i64, i64 } %32, 0
  %34 = extractvalue { ptr, i64, i64 } %32, 1
  %35 = getelementptr i64, ptr %33, i64 %34
  store i64 1, ptr %35, align 8
  %36 = add i64 %34, 1
  %37 = insertvalue { ptr, i64, i64 } %32, i64 %36, 1
  store { ptr, i64, i64 } %37, ptr %5, align 8
  %38 = load { ptr, i64, i64 }, ptr %5, align 8
  %39 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %38, 0
  store { { ptr, i64, i64 } } %39, ptr %9, align 8
  %40 = load ptr, ptr %6, align 8
  %41 = call ptr @nrq_cdmm_arena_allocate(ptr %40, i64 8192, i64 8)
  %42 = getelementptr { { ptr, i64, i64 } }, ptr %41, i32 0, i32 0
  %43 = ptrtoint ptr %42 to i64
  %44 = or i64 %43, 3
  %45 = inttoptr i64 %44 to ptr
  %46 = call i32 @nrq_cdmm_arena_register_teardown(ptr %40, ptr %41, ptr %45)
  store ptr %41, ptr %4, align 8
  %47 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %48 = insertvalue { ptr, i64, i64 } undef, ptr %47, 0
  %49 = insertvalue { ptr, i64, i64 } %48, i64 0, 1
  %50 = insertvalue { ptr, i64, i64 } %49, i64 0, 2
  store { ptr, i64, i64 } %50, ptr %3, align 8
  %51 = load { ptr, i64, i64 }, ptr %3, align 8
  %52 = extractvalue { ptr, i64, i64 } %51, 1
  %53 = extractvalue { ptr, i64, i64 } %51, 2
  %54 = icmp eq i64 %52, %53
  br i1 %54, label %55, label %63

55:                                               ; preds = %31
  %56 = extractvalue { ptr, i64, i64 } %51, 0
  %57 = icmp eq i64 %53, 0
  %58 = mul i64 %53, 2
  %59 = select i1 %57, i64 8, i64 %58
  %60 = call ptr @nrq_array_reallocate(ptr %56, i64 %53, i64 %59, i64 8, i64 8)
  %61 = insertvalue { ptr, i64, i64 } %51, ptr %60, 0
  %62 = insertvalue { ptr, i64, i64 } %61, i64 %59, 2
  store { ptr, i64, i64 } %62, ptr %3, align 8
  br label %63

63:                                               ; preds = %55, %31
  %64 = load { ptr, i64, i64 }, ptr %3, align 8
  %65 = extractvalue { ptr, i64, i64 } %64, 0
  %66 = extractvalue { ptr, i64, i64 } %64, 1
  %67 = getelementptr i64, ptr %65, i64 %66
  store i64 2, ptr %67, align 8
  %68 = add i64 %66, 1
  %69 = insertvalue { ptr, i64, i64 } %64, i64 %68, 1
  store { ptr, i64, i64 } %69, ptr %3, align 8
  %70 = load { ptr, i64, i64 }, ptr %3, align 8
  %71 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %70, 0
  %72 = load ptr, ptr %4, align 8
  store { { ptr, i64, i64 } } %71, ptr %72, align 8
  %73 = load ptr, ptr %6, align 8
  %74 = call ptr @nrq_cdmm_arena_allocate(ptr %73, i64 8192, i64 8)
  %75 = getelementptr { { ptr, i64, i64 } }, ptr %74, i32 0, i32 0
  %76 = ptrtoint ptr %75 to i64
  %77 = or i64 %76, 3
  %78 = inttoptr i64 %77 to ptr
  %79 = call i32 @nrq_cdmm_arena_register_teardown(ptr %73, ptr %74, ptr %78)
  store ptr %74, ptr %2, align 8
  %80 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %81 = insertvalue { ptr, i64, i64 } undef, ptr %80, 0
  %82 = insertvalue { ptr, i64, i64 } %81, i64 0, 1
  %83 = insertvalue { ptr, i64, i64 } %82, i64 0, 2
  store { ptr, i64, i64 } %83, ptr %1, align 8
  %84 = load { ptr, i64, i64 }, ptr %1, align 8
  %85 = extractvalue { ptr, i64, i64 } %84, 1
  %86 = extractvalue { ptr, i64, i64 } %84, 2
  %87 = icmp eq i64 %85, %86
  br i1 %87, label %88, label %96

88:                                               ; preds = %63
  %89 = extractvalue { ptr, i64, i64 } %84, 0
  %90 = icmp eq i64 %86, 0
  %91 = mul i64 %86, 2
  %92 = select i1 %90, i64 8, i64 %91
  %93 = call ptr @nrq_array_reallocate(ptr %89, i64 %86, i64 %92, i64 8, i64 8)
  %94 = insertvalue { ptr, i64, i64 } %84, ptr %93, 0
  %95 = insertvalue { ptr, i64, i64 } %94, i64 %92, 2
  store { ptr, i64, i64 } %95, ptr %1, align 8
  br label %96

96:                                               ; preds = %88, %63
  %97 = load { ptr, i64, i64 }, ptr %1, align 8
  %98 = extractvalue { ptr, i64, i64 } %97, 0
  %99 = extractvalue { ptr, i64, i64 } %97, 1
  %100 = getelementptr i64, ptr %98, i64 %99
  store i64 3, ptr %100, align 8
  %101 = add i64 %99, 1
  %102 = insertvalue { ptr, i64, i64 } %97, i64 %101, 1
  store { ptr, i64, i64 } %102, ptr %1, align 8
  %103 = load { ptr, i64, i64 }, ptr %1, align 8
  %104 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %103, 0
  %105 = load ptr, ptr %2, align 8
  store { { ptr, i64, i64 } } %104, ptr %105, align 8
  %106 = call i32 @nrq_array_live_count()
  %107 = sext i32 %106 to i64
  %108 = call i32 @nrq_print_int(i64 %107)
  %109 = load { { ptr, i64, i64 } }, ptr %9, align 8
  %110 = extractvalue { { ptr, i64, i64 } } %109, 0, 1
  %111 = load ptr, ptr %4, align 8
  %112 = load { { ptr, i64, i64 } }, ptr %111, align 8
  %113 = extractvalue { { ptr, i64, i64 } } %112, 0, 1
  %114 = add i64 %110, %113
  %115 = load ptr, ptr %2, align 8
  %116 = load { { ptr, i64, i64 } }, ptr %115, align 8
  %117 = extractvalue { { ptr, i64, i64 } } %116, 0, 1
  %118 = add i64 %114, %117
  store ptr null, ptr %2, align 8
  store ptr null, ptr %4, align 8
  %119 = load ptr, ptr %6, align 8
  %120 = call i32 @nrq_cdmm_arena_destroy(ptr %119)
  ret i64 %118
}

define i64 @main() {
  call void @nrq_runtime_abi_v1_production()
  %1 = call i64 @fill()
  %2 = call i32 @nrq_print_int(i64 %1)
  %3 = call i32 @nrq_array_live_count()
  %4 = sext i32 %3 to i64
  %5 = call i32 @nrq_print_int(i64 %4)
  call void @nrq_runtime_shutdown()
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
