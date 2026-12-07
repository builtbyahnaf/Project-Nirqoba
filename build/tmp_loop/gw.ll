; ModuleID = 'build/tmp_loop/cond_raw.ll'
source_filename = "LLVMDialectModule"

; Function Attrs: nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare i32 @nrq_print_int(i64) #0

declare void @nrq_memory_deallocate_checked(ptr)

; Function Attrs: nounwind willreturn
declare void @nrq_gc_root_unregister(ptr captures(none)) #1

; Function Attrs: cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none)
declare void @nrq_memory_array_bounds_fail() #2

; Function Attrs: nounwind
declare noalias ptr @nrq_memory_allocate_array(i64, i64, i64) #3

define i64 @clamp(i64 %0) {
  %2 = alloca i64, i64 1, align 8
  %3 = alloca i64, i64 1, align 8
  %4 = alloca { ptr, i64 }, i64 1, align 8
  %5 = alloca { ptr, i64 }, i64 1, align 8
  %6 = alloca i64, i64 1, align 8
  store i64 %0, ptr %6, align 4
  %7 = load i64, ptr %6, align 4
  %8 = call ptr @nrq_memory_allocate_array(i64 %7, i64 8, i64 8)
  %9 = icmp ne ptr %8, null
  %10 = select i1 %9, i64 %7, i64 0
  %11 = insertvalue { ptr, i64 } undef, ptr %8, 0
  %12 = insertvalue { ptr, i64 } %11, i64 %10, 1
  store { ptr, i64 } %12, ptr %5, align 8
  %13 = load i64, ptr %6, align 4
  %14 = call ptr @nrq_memory_allocate_array(i64 %13, i64 8, i64 8)
  %15 = icmp ne ptr %14, null
  %16 = select i1 %15, i64 %13, i64 0
  %17 = insertvalue { ptr, i64 } undef, ptr %14, 0
  %18 = insertvalue { ptr, i64 } %17, i64 %16, 1
  store { ptr, i64 } %18, ptr %4, align 8
  store i64 0, ptr %3, align 4
  br label %19

19:                                               ; preds = %30, %1
  %20 = load i64, ptr %3, align 4
  %21 = load i64, ptr %6, align 4
  %22 = icmp slt i64 %20, %21
  br i1 %22, label %23, label %29

23:                                               ; preds = %19
  %24 = load i64, ptr %3, align 4
  %25 = load { ptr, i64 }, ptr %5, align 8
  %26 = extractvalue { ptr, i64 } %25, 0
  %27 = extractvalue { ptr, i64 } %25, 1
  %28 = icmp ult i64 %24, %27
  br i1 %28, label %30, label %.loopexit1

29:                                               ; preds = %19
  store i64 0, ptr %2, align 4
  br label %34

30:                                               ; preds = %23
  %31 = getelementptr i64, ptr %26, i64 %24
  store i64 %24, ptr %31, align 4
  %32 = load i64, ptr %3, align 4
  %33 = add i64 %32, 1
  store i64 %33, ptr %3, align 4
  br label %19

34:                                               ; preds = %76, %29
  %35 = load i64, ptr %2, align 4
  %36 = load i64, ptr %6, align 4
  %37 = icmp slt i64 %35, %36
  br i1 %37, label %38, label %44

38:                                               ; preds = %34
  %39 = load { ptr, i64 }, ptr %5, align 8
  %40 = load i64, ptr %2, align 4
  %41 = extractvalue { ptr, i64 } %39, 0
  %42 = extractvalue { ptr, i64 } %39, 1
  %43 = icmp ult i64 %40, %42
  br i1 %43, label %49, label %.loopexit

44:                                               ; preds = %34
  %45 = load { ptr, i64 }, ptr %4, align 8
  %46 = extractvalue { ptr, i64 } %45, 0
  %47 = extractvalue { ptr, i64 } %45, 1
  %48 = icmp ult i64 0, %47
  br i1 %48, label %81, label %87

49:                                               ; preds = %38
  %50 = getelementptr i64, ptr %41, i64 %40
  %51 = load i64, ptr %50, align 4
  %52 = icmp sgt i64 %51, 10
  br i1 %52, label %53, label %59

53:                                               ; preds = %49
  %54 = load { ptr, i64 }, ptr %5, align 8
  %55 = load i64, ptr %2, align 4
  %56 = extractvalue { ptr, i64 } %54, 0
  %57 = extractvalue { ptr, i64 } %54, 1
  %58 = icmp ult i64 %55, %57
  br i1 %58, label %65, label %.loopexit

59:                                               ; preds = %49
  %60 = load { ptr, i64 }, ptr %4, align 8
  %61 = extractvalue { ptr, i64 } %60, 0
  %62 = load i64, ptr %2, align 4
  %63 = extractvalue { ptr, i64 } %60, 1
  %64 = icmp ult i64 %62, %63
  br i1 %64, label %79, label %.loopexit

65:                                               ; preds = %53
  %66 = getelementptr i64, ptr %56, i64 %55
  %67 = load i64, ptr %66, align 4
  %68 = sub i64 %67, 10
  %69 = load { ptr, i64 }, ptr %4, align 8
  %70 = extractvalue { ptr, i64 } %69, 0
  %71 = load i64, ptr %2, align 4
  %72 = extractvalue { ptr, i64 } %69, 1
  %73 = icmp ult i64 %71, %72
  br i1 %73, label %74, label %.loopexit

74:                                               ; preds = %65
  %75 = getelementptr i64, ptr %70, i64 %71
  store i64 %68, ptr %75, align 4
  br label %76

76:                                               ; preds = %79, %74
  %77 = load i64, ptr %2, align 4
  %78 = add i64 %77, 1
  store i64 %78, ptr %2, align 4
  br label %34

79:                                               ; preds = %59
  %80 = getelementptr i64, ptr %61, i64 %62
  store i64 0, ptr %80, align 4
  br label %76

81:                                               ; preds = %44
  %82 = load i64, ptr %46, align 4
  %83 = load { ptr, i64 }, ptr %4, align 8
  %84 = extractvalue { ptr, i64 } %83, 0
  call void @nrq_gc_root_unregister(ptr %84)
  call void @nrq_memory_deallocate_checked(ptr %84)
  store { ptr, i64 } zeroinitializer, ptr %4, align 8
  %85 = load { ptr, i64 }, ptr %5, align 8
  %86 = extractvalue { ptr, i64 } %85, 0
  call void @nrq_gc_root_unregister(ptr %86)
  call void @nrq_memory_deallocate_checked(ptr %86)
  store { ptr, i64 } zeroinitializer, ptr %5, align 8
  ret i64 %82

.loopexit:                                        ; preds = %38, %53, %59, %65
  br label %87

.loopexit1:                                       ; preds = %23
  br label %87

87:                                               ; preds = %.loopexit1, %.loopexit, %44
  call void @nrq_memory_array_bounds_fail()
  unreachable
}

define i64 @main() {
  %1 = call i64 @clamp(i64 64)
  %2 = call i32 @nrq_print_int(i64 %1)
  ret i64 0
}

attributes #0 = { nounwind willreturn memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #1 = { nounwind willreturn }
attributes #2 = { cold noreturn nounwind memory(readwrite, argmem: none, inaccessiblemem: none, errnomem: none, target_mem: none) }
attributes #3 = { nounwind }

!llvm.module.flags = !{!0}

!0 = !{i32 2, !"Debug Info Version", i32 3}
