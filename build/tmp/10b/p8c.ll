; ModuleID = 'LLVMDialectModule'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_runtime_shutdown()

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_runtime_abi_v1_production() #0

declare i32 @nrq_cdmm_pool_destroy(ptr)

declare i32 @nrq_cdmm_pool_release(ptr, ptr)

declare i32 @nrq_array_live_count()

declare ptr @nrq_array_reallocate(ptr, i64, i64, i64, i64)

declare ptr @nrq_array_create(i64, i64, i64)

declare i32 @nrq_cdmm_pool_register_teardown(ptr, ptr, ptr)

declare noalias align 8 ptr @nrq_cdmm_pool_allocate(ptr)

declare ptr @nrq_cdmm_pool_create(i64, i64, i64, i32, ptr, ptr)

define internal i64 @fill() {
  %1 = alloca { ptr, i64, i64 }, i64 1, align 8
  %2 = alloca ptr, i64 1, align 8
  %3 = alloca { ptr, i64, i64 }, i64 1, align 8
  %4 = alloca ptr, i64 1, align 8
  %5 = alloca { ptr, i64, i64 }, i64 1, align 8
  %6 = alloca ptr, i64 1, align 8
  %7 = alloca { ptr, i64, i64 }, i64 1, align 8
  %8 = alloca ptr, i64 1, align 8
  %9 = call ptr @nrq_cdmm_pool_create(i64 8192, i64 8, i64 8, i32 0, ptr null, ptr null)
  store ptr %9, ptr %8, align 8
  %10 = load ptr, ptr %8, align 8
  %11 = call ptr @nrq_cdmm_pool_allocate(ptr %10)
  %12 = getelementptr { { ptr, i64, i64 } }, ptr %11, i32 0, i32 0
  %13 = ptrtoint ptr %12 to i64
  %14 = or i64 %13, 3
  %15 = inttoptr i64 %14 to ptr
  %16 = call i32 @nrq_cdmm_pool_register_teardown(ptr %10, ptr %11, ptr %15)
  %17 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %18 = insertvalue { ptr, i64, i64 } undef, ptr %17, 0
  %19 = insertvalue { ptr, i64, i64 } %18, i64 0, 1
  %20 = insertvalue { ptr, i64, i64 } %19, i64 0, 2
  store { ptr, i64, i64 } %20, ptr %7, align 8
  %21 = load { ptr, i64, i64 }, ptr %7, align 8
  %22 = extractvalue { ptr, i64, i64 } %21, 1
  %23 = extractvalue { ptr, i64, i64 } %21, 2
  %24 = icmp eq i64 %22, %23
  br i1 %24, label %25, label %33

25:                                               ; preds = %0
  %26 = extractvalue { ptr, i64, i64 } %21, 0
  %27 = icmp eq i64 %23, 0
  %28 = mul i64 %23, 2
  %29 = select i1 %27, i64 8, i64 %28
  %30 = call ptr @nrq_array_reallocate(ptr %26, i64 %23, i64 %29, i64 8, i64 8)
  %31 = insertvalue { ptr, i64, i64 } %21, ptr %30, 0
  %32 = insertvalue { ptr, i64, i64 } %31, i64 %29, 2
  store { ptr, i64, i64 } %32, ptr %7, align 8
  br label %33

33:                                               ; preds = %25, %0
  %34 = load { ptr, i64, i64 }, ptr %7, align 8
  %35 = extractvalue { ptr, i64, i64 } %34, 0
  %36 = extractvalue { ptr, i64, i64 } %34, 1
  %37 = getelementptr i64, ptr %35, i64 %36
  store i64 1, ptr %37, align 8
  %38 = add i64 %36, 1
  %39 = insertvalue { ptr, i64, i64 } %34, i64 %38, 1
  store { ptr, i64, i64 } %39, ptr %7, align 8
  %40 = load { ptr, i64, i64 }, ptr %7, align 8
  %41 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %40, 0
  store { { ptr, i64, i64 } } %41, ptr %11, align 8
  %42 = load ptr, ptr %8, align 8
  %43 = call ptr @nrq_cdmm_pool_allocate(ptr %42)
  %44 = getelementptr { { ptr, i64, i64 } }, ptr %43, i32 0, i32 0
  %45 = ptrtoint ptr %44 to i64
  %46 = or i64 %45, 3
  %47 = inttoptr i64 %46 to ptr
  %48 = call i32 @nrq_cdmm_pool_register_teardown(ptr %42, ptr %43, ptr %47)
  store ptr %43, ptr %6, align 8
  %49 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %50 = insertvalue { ptr, i64, i64 } undef, ptr %49, 0
  %51 = insertvalue { ptr, i64, i64 } %50, i64 0, 1
  %52 = insertvalue { ptr, i64, i64 } %51, i64 0, 2
  store { ptr, i64, i64 } %52, ptr %5, align 8
  %53 = load { ptr, i64, i64 }, ptr %5, align 8
  %54 = extractvalue { ptr, i64, i64 } %53, 1
  %55 = extractvalue { ptr, i64, i64 } %53, 2
  %56 = icmp eq i64 %54, %55
  br i1 %56, label %57, label %65

57:                                               ; preds = %33
  %58 = extractvalue { ptr, i64, i64 } %53, 0
  %59 = icmp eq i64 %55, 0
  %60 = mul i64 %55, 2
  %61 = select i1 %59, i64 8, i64 %60
  %62 = call ptr @nrq_array_reallocate(ptr %58, i64 %55, i64 %61, i64 8, i64 8)
  %63 = insertvalue { ptr, i64, i64 } %53, ptr %62, 0
  %64 = insertvalue { ptr, i64, i64 } %63, i64 %61, 2
  store { ptr, i64, i64 } %64, ptr %5, align 8
  br label %65

65:                                               ; preds = %57, %33
  %66 = load { ptr, i64, i64 }, ptr %5, align 8
  %67 = extractvalue { ptr, i64, i64 } %66, 0
  %68 = extractvalue { ptr, i64, i64 } %66, 1
  %69 = getelementptr i64, ptr %67, i64 %68
  store i64 2, ptr %69, align 8
  %70 = add i64 %68, 1
  %71 = insertvalue { ptr, i64, i64 } %66, i64 %70, 1
  store { ptr, i64, i64 } %71, ptr %5, align 8
  %72 = load { ptr, i64, i64 }, ptr %5, align 8
  %73 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %72, 0
  %74 = load ptr, ptr %6, align 8
  store { { ptr, i64, i64 } } %73, ptr %74, align 8
  %75 = load ptr, ptr %8, align 8
  %76 = call ptr @nrq_cdmm_pool_allocate(ptr %75)
  %77 = getelementptr { { ptr, i64, i64 } }, ptr %76, i32 0, i32 0
  %78 = ptrtoint ptr %77 to i64
  %79 = or i64 %78, 3
  %80 = inttoptr i64 %79 to ptr
  %81 = call i32 @nrq_cdmm_pool_register_teardown(ptr %75, ptr %76, ptr %80)
  store ptr %76, ptr %4, align 8
  %82 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %83 = insertvalue { ptr, i64, i64 } undef, ptr %82, 0
  %84 = insertvalue { ptr, i64, i64 } %83, i64 0, 1
  %85 = insertvalue { ptr, i64, i64 } %84, i64 0, 2
  store { ptr, i64, i64 } %85, ptr %3, align 8
  %86 = load { ptr, i64, i64 }, ptr %3, align 8
  %87 = extractvalue { ptr, i64, i64 } %86, 1
  %88 = extractvalue { ptr, i64, i64 } %86, 2
  %89 = icmp eq i64 %87, %88
  br i1 %89, label %90, label %98

90:                                               ; preds = %65
  %91 = extractvalue { ptr, i64, i64 } %86, 0
  %92 = icmp eq i64 %88, 0
  %93 = mul i64 %88, 2
  %94 = select i1 %92, i64 8, i64 %93
  %95 = call ptr @nrq_array_reallocate(ptr %91, i64 %88, i64 %94, i64 8, i64 8)
  %96 = insertvalue { ptr, i64, i64 } %86, ptr %95, 0
  %97 = insertvalue { ptr, i64, i64 } %96, i64 %94, 2
  store { ptr, i64, i64 } %97, ptr %3, align 8
  br label %98

98:                                               ; preds = %90, %65
  %99 = load { ptr, i64, i64 }, ptr %3, align 8
  %100 = extractvalue { ptr, i64, i64 } %99, 0
  %101 = extractvalue { ptr, i64, i64 } %99, 1
  %102 = getelementptr i64, ptr %100, i64 %101
  store i64 3, ptr %102, align 8
  %103 = add i64 %101, 1
  %104 = insertvalue { ptr, i64, i64 } %99, i64 %103, 1
  store { ptr, i64, i64 } %104, ptr %3, align 8
  %105 = load { ptr, i64, i64 }, ptr %3, align 8
  %106 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %105, 0
  %107 = load ptr, ptr %4, align 8
  store { { ptr, i64, i64 } } %106, ptr %107, align 8
  %108 = load ptr, ptr %8, align 8
  %109 = call ptr @nrq_cdmm_pool_allocate(ptr %108)
  %110 = getelementptr { { ptr, i64, i64 } }, ptr %109, i32 0, i32 0
  %111 = ptrtoint ptr %110 to i64
  %112 = or i64 %111, 3
  %113 = inttoptr i64 %112 to ptr
  %114 = call i32 @nrq_cdmm_pool_register_teardown(ptr %108, ptr %109, ptr %113)
  store ptr %109, ptr %2, align 8
  %115 = call ptr @nrq_array_create(i64 0, i64 8, i64 8)
  %116 = insertvalue { ptr, i64, i64 } undef, ptr %115, 0
  %117 = insertvalue { ptr, i64, i64 } %116, i64 0, 1
  %118 = insertvalue { ptr, i64, i64 } %117, i64 0, 2
  store { ptr, i64, i64 } %118, ptr %1, align 8
  %119 = load { ptr, i64, i64 }, ptr %1, align 8
  %120 = extractvalue { ptr, i64, i64 } %119, 1
  %121 = extractvalue { ptr, i64, i64 } %119, 2
  %122 = icmp eq i64 %120, %121
  br i1 %122, label %123, label %131

123:                                              ; preds = %98
  %124 = extractvalue { ptr, i64, i64 } %119, 0
  %125 = icmp eq i64 %121, 0
  %126 = mul i64 %121, 2
  %127 = select i1 %125, i64 8, i64 %126
  %128 = call ptr @nrq_array_reallocate(ptr %124, i64 %121, i64 %127, i64 8, i64 8)
  %129 = insertvalue { ptr, i64, i64 } %119, ptr %128, 0
  %130 = insertvalue { ptr, i64, i64 } %129, i64 %127, 2
  store { ptr, i64, i64 } %130, ptr %1, align 8
  br label %131

131:                                              ; preds = %123, %98
  %132 = load { ptr, i64, i64 }, ptr %1, align 8
  %133 = extractvalue { ptr, i64, i64 } %132, 0
  %134 = extractvalue { ptr, i64, i64 } %132, 1
  %135 = getelementptr i64, ptr %133, i64 %134
  store i64 4, ptr %135, align 8
  %136 = add i64 %134, 1
  %137 = insertvalue { ptr, i64, i64 } %132, i64 %136, 1
  store { ptr, i64, i64 } %137, ptr %1, align 8
  %138 = load { ptr, i64, i64 }, ptr %1, align 8
  %139 = insertvalue { { ptr, i64, i64 } } undef, { ptr, i64, i64 } %138, 0
  %140 = load ptr, ptr %2, align 8
  store { { ptr, i64, i64 } } %139, ptr %140, align 8
  %141 = call i32 @nrq_array_live_count()
  %142 = sext i32 %141 to i64
  %143 = call i32 @nrq_print_int(i64 %142)
  %144 = load { { ptr, i64, i64 } }, ptr %11, align 8
  %145 = extractvalue { { ptr, i64, i64 } } %144, 0, 1
  %146 = load ptr, ptr %6, align 8
  %147 = load { { ptr, i64, i64 } }, ptr %146, align 8
  %148 = extractvalue { { ptr, i64, i64 } } %147, 0, 1
  %149 = add i64 %145, %148
  %150 = load ptr, ptr %4, align 8
  %151 = load { { ptr, i64, i64 } }, ptr %150, align 8
  %152 = extractvalue { { ptr, i64, i64 } } %151, 0, 1
  %153 = add i64 %149, %152
  %154 = load ptr, ptr %2, align 8
  %155 = load { { ptr, i64, i64 } }, ptr %154, align 8
  %156 = extractvalue { { ptr, i64, i64 } } %155, 0, 1
  %157 = add i64 %153, %156
  %158 = load ptr, ptr %8, align 8
  %159 = call i32 @nrq_cdmm_pool_release(ptr %158, ptr %154)
  store ptr null, ptr %2, align 8
  %160 = load ptr, ptr %4, align 8
  %161 = load ptr, ptr %8, align 8
  %162 = call i32 @nrq_cdmm_pool_release(ptr %161, ptr %160)
  store ptr null, ptr %4, align 8
  %163 = load ptr, ptr %6, align 8
  %164 = load ptr, ptr %8, align 8
  %165 = call i32 @nrq_cdmm_pool_release(ptr %164, ptr %163)
  store ptr null, ptr %6, align 8
  %166 = load ptr, ptr %8, align 8
  %167 = call i32 @nrq_cdmm_pool_release(ptr %166, ptr %11)
  %168 = load ptr, ptr %8, align 8
  %169 = call i32 @nrq_cdmm_pool_destroy(ptr %168)
  ret i64 %157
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
